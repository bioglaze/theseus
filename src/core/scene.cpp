#include "scene.h"
#include "camera.h"
#include "file.h"
#include "frustum.h"
#include "gameobject.h"
#include "light.h"
#include "material.h"
#include "matrix.h"
#include "mesh.h"
#include "quaternion.h"
#include "renderer.h"
#include "shader.h"
#include "te_stdlib.h"
#include "texture.h"
#include "transform.h"
#include "vec3.h"
#include <stdint.h>

void BeginRendering( teTexture2D& color, teTexture2D& depth, teClearFlag clearFlag, const float* clearColor );
void EndRendering( teTexture2D& color, teTexture2D& depth );
void PushGroupMarker( const char* name );
void PopGroupMarker();
void DrawLines();

void MeshRendererSetCulled( unsigned gameObjectIndex, unsigned subMeshIndex, bool isCulled );
bool MeshRendererIsCulled( unsigned gameObjectIndex, unsigned subMeshIndex );
void TransformSolveLocalMatrix( unsigned index, bool isCamera );
void teTransformGetComputedLocalToClipMatrix( unsigned index, Matrix& outLocalToClip );
void teTransformGetComputedLocalToViewMatrix( unsigned index, Matrix& outLocalToView );
void teTransformSetComputedLocalToShadowClipMatrix( unsigned index, const Matrix& localToShadowClip );
void teTransformGetComputedLocalToShadowClipMatrix( unsigned index, Matrix& outLocalToShadowClip );
void Draw( const teShader& shader, unsigned positionOffset, unsigned uvOffset, unsigned normalOffset, unsigned tangentOffset, unsigned indexCount, unsigned indexOffset, teBlendMode blendMode, teCullMode cullMode, teDepthMode depthMode, teTopology topology, teFillMode fillMode, unsigned textureIndex, teTextureSampler sampler, unsigned normalMapIndex, unsigned shadowMapIndex, unsigned roughnessMapIndex, unsigned meshIndex, unsigned subMeshIndex  );
void TransformSetComputedLocalToClip( unsigned index, const Matrix& localToClip );
void TransformSetComputedLocalToView( unsigned index, const Matrix& localToView );
void teGetCorners( const Vec3& min, const Vec3& max, Vec3 outCorners[ 8 ] );
void GetMinMax( const Vec3* aPoints, int count, Vec3& outMin, Vec3& outMax );
unsigned teMeshGetPositionOffset( const teMesh& mesh, unsigned subMeshIndex );
unsigned teMeshGetNormalOffset( const teMesh& mesh, unsigned subMeshIndex );
unsigned teMeshGetIndexOffset( const teMesh& mesh, unsigned subMeshIndex );
unsigned teMeshGetUVOffset( const teMesh& mesh, unsigned subMeshIndex );
unsigned teMeshGetTangentOffset( const teMesh& mesh, unsigned subMeshIndex );
void AddPointLight( unsigned index );
void RemovePointLight( unsigned index );
void RemoveSpotLight( unsigned index );
void AddSpotLight( unsigned index );
void CullLights( const teShader& shader, const Matrix& localToView, const Matrix& viewToClip, unsigned widthPixels, unsigned heightPixels, unsigned depthNormalsTextureIndex );
void RendererGetSize( unsigned& outWidth, unsigned& outHeight );
void SetPointLightPosition( unsigned goIndex, const Vec3& positionWS );
void SetSpotLightPosition( unsigned goIndex, const Vec3& positionWS );

struct ShadowCaster
{
    teTexture2D color;
    teTexture2D depth;
    unsigned cameraIndex{ MaxSceneGameObjects - 1 };
    Vec3 lightDirection;
    unsigned shadowDim = 0;
};

struct SceneImpl
{
    unsigned gameObjects[ MaxSceneGameObjects ] = {};
    ShadowCaster shadowCaster;
    Vec3 directionalLightColor;
    Vec3 directionalLightDirection;
    Vec3 directionalLightPosition;
};

SceneImpl scenes[ 2 ];
unsigned sceneIndex = 0;
teMesh quadMesh;

unsigned teSceneGetGameObjectIndex( const teScene& scene, unsigned i )
{
    return scenes[ scene.index ].gameObjects[ i ];
}

teScene teCreateScene( unsigned directionalShadowMapDimension )
{
    teAssert( sceneIndex < 2 );

    teScene outScene;
    outScene.index = sceneIndex++;

    for (unsigned i = 0; i < MaxSceneGameObjects; ++i)
    {
        scenes[ outScene.index ].gameObjects[ i ] = 0;
    }

    if (directionalShadowMapDimension != 0)
    {
        const unsigned cameraGOIndex = scenes[ outScene.index ].gameObjects[ scenes[ outScene.index ].shadowCaster.cameraIndex ];

        scenes[ outScene.index ].shadowCaster.color = teCreateTexture2D( directionalShadowMapDimension, directionalShadowMapDimension, teTextureFlags::RenderTexture, teTextureFormat::R32G32F, "dir shadow color" );
        scenes[ outScene.index ].shadowCaster.depth = teCreateTexture2D( directionalShadowMapDimension, directionalShadowMapDimension, teTextureFlags::RenderTexture, teTextureFormat::Depth32F_S8, "dir shadow depth" );

        teCameraGetColorTexture( cameraGOIndex ) = scenes[ outScene.index ].shadowCaster.color;
        teCameraGetDepthTexture( cameraGOIndex ) = scenes[ outScene.index ].shadowCaster.depth;        
    }

    scenes[ outScene.index ].shadowCaster.shadowDim = directionalShadowMapDimension;
    
    quadMesh = teCreateQuadMesh();

    return outScene;
}

void teSceneSetupDirectionalLight( const teScene& scene, const Vec3& color, const Vec3& direction )
{
    scenes[ scene.index ].shadowCaster.lightDirection = direction;
    scenes[ scene.index ].directionalLightDirection = direction;
    scenes[ scene.index ].directionalLightColor = color;
}

void teSceneAdd( const teScene& scene, unsigned gameObjectIndex )
{
    teAssert( scene.index < 2 );

    if ((teGameObjectGetComponents( gameObjectIndex ) & teComponent::Camera) != 0)
    {
        teAssert( teCameraGetColorTexture( gameObjectIndex ).index != 0 ); // Camera must have a render texture!
    }

    for (unsigned i = 0; i < MaxSceneGameObjects; ++i)
    {
        if (scenes[ scene.index ].gameObjects[ i ] == gameObjectIndex)
        {
            return;
        }
    }

    for (unsigned i = 0; i < MaxSceneGameObjects; ++i)
    {
        if (scenes[ scene.index ].gameObjects[ i ] == 0)
        {
            scenes[ scene.index ].gameObjects[ i ] = gameObjectIndex;
            return;
        }
    }

    teAssert( !"Too many game objects!" );
}

void teSceneRemove( const teScene& scene, unsigned gameObjectIndex )
{
    teAssert( scene.index < 2 );

    for (unsigned i = 0; i < MaxSceneGameObjects; ++i)
    {
        if (scenes[ scene.index ].gameObjects[ i ] == gameObjectIndex)
        {
            if (teGameObjectGetComponents( gameObjectIndex ) & teComponent::PointLight)
            {
                RemovePointLight( gameObjectIndex );
            }
            
            if (teGameObjectGetComponents( gameObjectIndex ) & teComponent::SpotLight)
            {
                RemoveSpotLight( gameObjectIndex );
            }

            scenes[ scene.index ].gameObjects[ i ] = 0;
        }
    }
}

static void UpdateTransformsAndCull( const teScene& scene, unsigned cameraGOIndex )
{
    for (unsigned gameObjectIndex = 0; gameObjectIndex < MaxSceneGameObjects; ++gameObjectIndex)
    {
        if (scenes[ scene.index ].gameObjects[ gameObjectIndex ] == 0 ||
            (teGameObjectGetComponents( scenes[ scene.index ].gameObjects[ gameObjectIndex ] ) & teComponent::MeshRenderer) == 0)
        {
            continue;
        }

        TransformSolveLocalMatrix( scenes[ scene.index ].gameObjects[ gameObjectIndex ], false );

        const Matrix localToWorld = teTransformGetMatrix( scenes[ scene.index ].gameObjects[ gameObjectIndex ] );

        Matrix localToView;
        Matrix localToClip;
        Matrix::Multiply( localToWorld, teTransformGetMatrix( cameraGOIndex ), localToView );
        Matrix::Multiply( localToView, teCameraGetProjection( cameraGOIndex ), localToClip );

        TransformSetComputedLocalToClip( scenes[ scene.index ].gameObjects[ gameObjectIndex ], localToClip );
        TransformSetComputedLocalToView( scenes[ scene.index ].gameObjects[ gameObjectIndex ], localToView );

        Matrix localToShadowClip;

        if (cameraGOIndex != scenes[ scene.index ].shadowCaster.cameraIndex)
        {
            unsigned goIndex = scenes[ scene.index ].gameObjects[ scenes[ scene.index ].shadowCaster.cameraIndex ];

            Matrix::Multiply( localToWorld, teTransformGetMatrix( goIndex ), localToShadowClip );
            Matrix::Multiply( localToShadowClip, teCameraGetProjection( goIndex ), localToShadowClip );
        }

        teTransformSetComputedLocalToShadowClipMatrix( scenes[ scene.index ].gameObjects[ gameObjectIndex ], localToShadowClip );

        const teMesh* mesh = teMeshRendererGetMesh( scenes[ scene.index ].gameObjects[ gameObjectIndex ] );

        for (unsigned subMeshIndex = 0; subMeshIndex < teMeshGetSubMeshCount( mesh ); ++subMeshIndex)
        {
            Vec3 meshAabbMinWorld, meshAabbMaxWorld;
            teMeshGetSubMeshLocalAABB( *mesh, subMeshIndex, meshAabbMinWorld, meshAabbMaxWorld );

            Vec3 meshAabbWorld[ 8 ];
            teGetCorners( meshAabbMinWorld, meshAabbMaxWorld, meshAabbWorld );

            for (unsigned v = 0; v < 8; ++v)
            {
                Vec3 res;
                Matrix::TransformPoint( meshAabbWorld[ v ], localToWorld, res );
                meshAabbWorld[ v ] = res;
            }

            GetMinMax( meshAabbWorld, 8, meshAabbMinWorld, meshAabbMaxWorld );

            MeshRendererSetCulled( scenes[ scene.index ].gameObjects[ gameObjectIndex ], subMeshIndex, !BoxInFrustum( cameraGOIndex, meshAabbMinWorld, meshAabbMaxWorld ) );
        }
    }
}

static void RenderSky( unsigned cameraGOIndex, const teShader* skyboxShader, const teTextureCube* skyboxTexture, const teMesh* skyboxMesh )
{
    Matrix localToView;
    Matrix localToShadowClip;

    Matrix localToClip;
    Matrix cameraToWorld;
    teTransformGetLocalRotation( cameraGOIndex ).GetMatrix( cameraToWorld );
    Matrix view;
    cameraToWorld.Transpose( view );
    const Matrix& projection = teCameraGetProjection( cameraGOIndex );
    Matrix::Multiply( view, projection, localToClip );
    ShaderParams shaderParams{};
    
    for (unsigned i = 0; i < 16; ++i)
    {
        shaderParams.localToView[ i ] = localToView.m[ i ];
    }

    Matrix worldToView;
    UpdateUBO( localToClip.m, localToShadowClip.m, localToView.m, shaderParams, Vec4( 0, 0, 0, 1 ), Vec4( 1, 1, 1, 1 ), Vec4( 1, 1, 1, 1 ), 0, worldToView.m );

    PushGroupMarker( "Skybox" );
    unsigned indexOffset = teMeshGetIndexOffset( *skyboxMesh, 0 );
    unsigned indexCount = teMeshGetIndexCount( *skyboxMesh, 0 );
    unsigned positionOffset = teMeshGetPositionOffset( *skyboxMesh, 0 );
    unsigned normalOffset = teMeshGetNormalOffset( *skyboxMesh, 0 );
    unsigned uvOffset = teMeshGetUVOffset( *skyboxMesh, 0 );
    
    Draw( *skyboxShader, positionOffset, uvOffset, normalOffset, 0, indexCount, indexOffset, teBlendMode::Off, teCullMode::Off, teDepthMode::NoneWriteOff, teTopology::Triangles, teFillMode::Solid, skyboxTexture->index, teTextureSampler::LinearRepeat, 0, skyboxTexture->index, 0, 0, 0 );

    PopGroupMarker();
}

void teDrawQuad( const teShader& shader, teTexture2D texture, const ShaderParams& shaderParams, teBlendMode blendMode )
{
    Matrix identity;
    UpdateUBO( identity.m, identity.m, identity.m, shaderParams, Vec4( 0, 0, 0, 1 ), Vec4( 1, 1, 1, 1 ), Vec4( 1, 1, 1, 1 ), 0, identity.m );

    PushGroupMarker( "Fullscreen Quad" );
    unsigned indexOffset = teMeshGetIndexOffset( quadMesh, 0 );
    unsigned indexCount = teMeshGetIndexCount( quadMesh, 0 );
    unsigned positionOffset = teMeshGetPositionOffset( quadMesh, 0 );
    unsigned normalOffset = teMeshGetNormalOffset( quadMesh, 0 );
    unsigned uvOffset = teMeshGetUVOffset( quadMesh, 0 );

    Draw( shader, positionOffset, uvOffset, normalOffset, 0, indexCount, indexOffset, blendMode, teCullMode::Off, teDepthMode::NoneWriteOff, teTopology::Triangles, teFillMode::Solid, texture.index, teTextureSampler::LinearRepeat, 0, texture.index, 0, 0, 0 );

    PopGroupMarker();
}

static void RenderMeshes( const teScene& scene, teBlendMode blendMode, unsigned shadowMapIndex, const teShader* overrideShader, unsigned cameraGOIndex )
{
    unsigned width, height;
    RendererGetSize( width, height );

    Vec4 lightDir;
    lightDir.x = scenes[ scene.index ].directionalLightDirection.x;
    lightDir.y = scenes[ scene.index ].directionalLightDirection.y;
    lightDir.z = scenes[ scene.index ].directionalLightDirection.z;

    Matrix lightDirToVS;
    Vec3 lightDirWS = Vec3( lightDir.x, lightDir.y, lightDir.z );
    Vec3 lightDirVS;
    Matrix::TransformDirection( lightDirWS, teTransformGetMatrix( cameraGOIndex ), &lightDirVS );
    lightDir.x = lightDirVS.x;
    lightDir.y = lightDirVS.y;
    lightDir.z = lightDirVS.z;

    for (unsigned gameObjectIndex = 0; gameObjectIndex < MaxSceneGameObjects; ++gameObjectIndex)
    {
        if (scenes[ scene.index ].gameObjects[ gameObjectIndex ] == 0 ||
            (teGameObjectGetComponents( scenes[ scene.index ].gameObjects[ gameObjectIndex ] ) & teComponent::MeshRenderer) == 0)
        {
            continue;
        }

        if (!teMeshRendererIsEnabled( scenes[ scene.index ].gameObjects[ gameObjectIndex ] ))
        {
            continue;
        }
        
        Matrix localToClip;
        teTransformGetComputedLocalToClipMatrix( scenes[ scene.index ].gameObjects[ gameObjectIndex ], localToClip );

        Matrix localToView;
        teTransformGetComputedLocalToViewMatrix( scenes[ scene.index ].gameObjects[ gameObjectIndex ], localToView );

        Matrix localToShadowClip;
        teTransformGetComputedLocalToShadowClipMatrix( scenes[ scene.index ].gameObjects[ gameObjectIndex ], localToShadowClip );

        Matrix localToWorld = teTransformGetMatrix( scenes[ scene.index ].gameObjects[ gameObjectIndex ] );

        const teMesh* mesh = teMeshRendererGetMesh( scenes[ scene.index ].gameObjects[ gameObjectIndex ] );

        for (unsigned subMeshIndex = 0; subMeshIndex < teMeshGetSubMeshCount( mesh ); ++subMeshIndex)
        {
            const teMaterial& material = teMeshRendererGetMaterial( scenes[ scene.index ].gameObjects[ gameObjectIndex ], subMeshIndex );

            if (MeshRendererIsCulled( scenes[ scene.index ].gameObjects[ gameObjectIndex ], subMeshIndex ) || material.blendMode != blendMode)
            {
                continue;
            }

            ShaderParams shaderParams{};
            Vec4 tint = teMaterialGetTint( material );
            shaderParams.tint[ 0 ] = tint.x;
            shaderParams.tint[ 1 ] = tint.y;
            shaderParams.tint[ 2 ] = tint.z;
            shaderParams.tint[ 3 ] = tint.w;
            
            Vec4 lightColor;
            lightColor.x = scenes[ scene.index ].directionalLightColor.x;
            lightColor.y = scenes[ scene.index ].directionalLightColor.y;
            lightColor.z = scenes[ scene.index ].directionalLightColor.z;

            Vec4 lightPosition;
            lightPosition.x = scenes[ scene.index ].directionalLightPosition.x;
            lightPosition.y = scenes[ scene.index ].directionalLightPosition.y;
            lightPosition.z = scenes[ scene.index ].directionalLightPosition.z;

            for (unsigned i = 0; i < 16; ++i)
            {
                shaderParams.localToView[ i ] = localToView.m[ i ];
                //shaderParams.clipToView[ i ] = clipToView.m[ i ];
            }

            shaderParams.tilesXY[ 0 ] = (float)width;
            shaderParams.tilesXY[ 1 ] = (float)height;

            Matrix worldToView = teTransformGetMatrix( cameraGOIndex );
            UpdateUBO( localToClip.m, localToShadowClip.m, localToWorld.m, shaderParams, lightDir, lightColor, lightPosition, scenes[ scene.index ].shadowCaster.shadowDim, worldToView.m );

            const teShader shader = overrideShader ? *overrideShader : teMaterialGetShader( material );

            unsigned indexOffset = teMeshGetIndexOffset( *mesh, subMeshIndex );
            unsigned indexCount = teMeshGetIndexCount( *mesh, subMeshIndex );
            unsigned positionOffset = teMeshGetPositionOffset( *mesh, subMeshIndex );
            unsigned normalOffset = teMeshGetNormalOffset( *mesh, subMeshIndex );
            unsigned uvOffset = teMeshGetUVOffset( *mesh, subMeshIndex );
            unsigned tangentOffset = teMeshGetTangentOffset( *mesh, subMeshIndex );

            teTexture2D texture = teMaterialGetTexture2D( material, 0 );
            teTexture2D normalMap = teMaterialGetTexture2D( material, 1 );
            teTexture2D roughnessMap = teMaterialGetTexture2D( material, 2 );
            
            Draw( shader, positionOffset, uvOffset, normalOffset, tangentOffset, indexCount, indexOffset, material.blendMode, material.cullMode, material.depthMode, mesh->topology, material.fillMode, texture.index, texture.sampler, normalMap.index, shadowMapIndex, roughnessMap.index, mesh->index, subMeshIndex );
        }
    }
}

static void RenderDepthAndNormals( const teScene& scene, unsigned cameraGOIndex, const teShader* shader )
{
    Vec4 clearColor;

    teTexture2D& depthNormals = teCameraGetDepthNormalsTexture( cameraGOIndex );
    teTexture2D& depth = teCameraGetDepthTexture( cameraGOIndex );

    teAssert( depthNormals.index != 0 ); // Camera must have a render target!

    BeginRendering( depthNormals, depth, teClearFlag::DepthAndColor, &clearColor.x );
    PushGroupMarker( "DepthNormals");

    RenderMeshes( scene, teBlendMode::Off, 0, shader, cameraGOIndex );
    RenderMeshes( scene, teBlendMode::Alpha, 0, shader, cameraGOIndex );

    PopGroupMarker();
    EndRendering( depthNormals, depth );
}

// \param skyboxShader if not null, skybox is rendered using it, skyboxMesh and skyboxTexture.
// \param momentsShader if not null, overrides material's shader
// \param depthNormalsShader if not null, overrides material's shader
static void RenderSceneWithCamera( const teScene& scene, unsigned cameraGOIndex, const teShader* skyboxShader, 
    const teTextureCube* skyboxTexture, const teMesh* skyboxMesh, unsigned shadowMapindex, const char* profileMarker, 
    const teShader* momentsShader, const teShader* depthNormalsShader, const teShader* cullLightsShader )
{
    teTexture2D& color = teCameraGetColorTexture( cameraGOIndex );
    teTexture2D& depth = teCameraGetDepthTexture( cameraGOIndex );

    teAssert( color.index != 0 ); // Camera must have a render target!

    TransformSolveLocalMatrix( cameraGOIndex, true );
    UpdateFrustum( cameraGOIndex, teTransformGetLocalPosition( cameraGOIndex ), teTransformGetViewDirection( cameraGOIndex ) );
    UpdateTransformsAndCull( scene, cameraGOIndex );

    if (teCameraGetDepthNormalsTexture( cameraGOIndex ).index != 0 && depthNormalsShader)
    {
        RenderDepthAndNormals( scene, cameraGOIndex, depthNormalsShader );
    }

    if (cullLightsShader)
    {
        for (unsigned gameObjectIndex = 0; gameObjectIndex < MaxSceneGameObjects; ++gameObjectIndex)
        {
            if ((teGameObjectGetComponents( scenes[ scene.index ].gameObjects[ gameObjectIndex ] ) & teComponent::PointLight) != 0)
            {
                SetPointLightPosition( scenes[ scene.index ].gameObjects[ gameObjectIndex ], teTransformGetLocalPosition( scenes[ scene.index ].gameObjects[ gameObjectIndex ] ) );
            }
            if ((teGameObjectGetComponents( scenes[ scene.index ].gameObjects[ gameObjectIndex ] ) & teComponent::SpotLight) != 0)
            {
                SetSpotLightPosition( scenes[ scene.index ].gameObjects[ gameObjectIndex ], teTransformGetLocalPosition( scenes[ scene.index ].gameObjects[ gameObjectIndex ] ) );
            }
        }
	
        unsigned width, height;
        RendererGetSize( width, height );

        Matrix viewToClip = teCameraGetProjection( cameraGOIndex );
        Matrix worldToView = teTransformGetMatrix( cameraGOIndex );
        CullLights( *cullLightsShader, worldToView, viewToClip, width, height, teCameraGetDepthNormalsTexture( cameraGOIndex ).index );
    }

    teClearFlag clearFlag;
    Vec4 clearColor;
    teCameraGetClear( cameraGOIndex, clearFlag, clearColor );
    BeginRendering( color, depth, clearFlag, &clearColor.x );

    PushGroupMarker( profileMarker );

    if (skyboxShader && skyboxTexture && skyboxMesh)
    {
        RenderSky( cameraGOIndex, skyboxShader, skyboxTexture, skyboxMesh );
    }

    RenderMeshes( scene, teBlendMode::Off, shadowMapindex, momentsShader, cameraGOIndex );
    RenderMeshes( scene, teBlendMode::Alpha, shadowMapindex, momentsShader, cameraGOIndex );

    PopGroupMarker();

    // render lines begin
    if (!momentsShader)
    {
        Matrix localToView;
        Matrix localToShadowClip;
        Matrix localToClip;
        Matrix localToWorld;

        Matrix::Multiply( localToWorld, teTransformGetMatrix( cameraGOIndex ), localToView );
        Matrix::Multiply( localToView, teCameraGetProjection( cameraGOIndex ), localToClip );

        ShaderParams shaderParams{};
        shaderParams.tint[ 0 ] = 1;
        shaderParams.tint[ 1 ] = 1;
        shaderParams.tint[ 2 ] = 1;
        shaderParams.tint[ 3 ] = 1;

        Matrix identity;
        UpdateUBO( localToClip.m, localToShadowClip.m, localToWorld.m, shaderParams, Vec4( 0, 0, 0, 1 ), Vec4( 1, 1, 1, 1 ), Vec4( 1, 1, 1, 1 ), 0, identity.m );

        DrawLines();
    }
    // render lines end

    EndRendering( color, depth );
}

static void RenderDirLightShadow( const teScene& scene, const teShader& momentsShader, const Vec3& dirLightPosition, unsigned& outShadowMapIndex )
{
    const bool castShadowMap = scenes[ scene.index ].shadowCaster.color.index != 0;

    if (castShadowMap)
    {
        scenes[ scene.index ].directionalLightPosition = dirLightPosition;

        unsigned index = scenes[ scene.index ].gameObjects[ scenes[ scene.index ].shadowCaster.cameraIndex ];
        teTransformLookAt( index, dirLightPosition, dirLightPosition + scenes[ scene.index ].shadowCaster.lightDirection, {0, 1, 0});
        teCameraSetProjection( index, 45, 1, 0.1f, 400.0f );
        teCameraSetClear( index, teClearFlag::DepthAndColor, Vec4( 400.0f, 400.0f * 400.0f, 0, 0 ) );

        RenderSceneWithCamera( scene, index, nullptr, nullptr, nullptr, 0, "Shadow Map", &momentsShader, nullptr, nullptr );
    }

    outShadowMapIndex = castShadowMap ? scenes[ scene.index ].shadowCaster.color.index : 0;
}

void teSceneRender( const teScene& scene, const teShader* skyboxShader, const teTextureCube* skyboxTexture, const teMesh* skyboxMesh, const teShader& momentsShader, const Vec3& dirLightPosition, const teShader& depthNormalsShader, const teShader& lightCullShader )
{
    unsigned shadowMapIndex = 0;
    RenderDirLightShadow( scene, momentsShader, dirLightPosition, shadowMapIndex );

    int cameraIndex = -1;

    for (unsigned i = 0; i < MaxSceneGameObjects; ++i)
    {
        if (scenes[ scene.index ].gameObjects[ i ] != 0 &&
            (teGameObjectGetComponents( scenes[ scene.index ].gameObjects[ i ] ) & teComponent::Camera) != 0)
        {
            cameraIndex = i;
            break;
        }
    }

    if (cameraIndex != -1)
    {
        RenderSceneWithCamera( scene, scenes[ scene.index ].gameObjects[ cameraIndex ], skyboxShader, skyboxTexture, skyboxMesh, shadowMapIndex, "Camera", nullptr, &depthNormalsShader, &lightCullShader );
    }
}

bool teScenePointInsideAABB( const teScene& scene, const Vec3& point, float& outAABBHeight )
{
    for (unsigned gameObjectIndex = 0; gameObjectIndex < MaxSceneGameObjects; ++gameObjectIndex)
    {
        if (scenes[ scene.index ].gameObjects[ gameObjectIndex ] != 0 &&
            (teGameObjectGetComponents( scenes[ scene.index ].gameObjects[ gameObjectIndex ] ) & teComponent::Transform) != 0 &&
            (teGameObjectGetComponents( scenes[ scene.index ].gameObjects[ gameObjectIndex ] ) & teComponent::MeshRenderer) != 0)
        {
            const Matrix localToWorld = teTransformGetMatrix( scenes[ scene.index ].gameObjects[ gameObjectIndex ] );

            const teMesh* mesh = teMeshRendererGetMesh( scenes[ scene.index ].gameObjects[ gameObjectIndex ] );

            for (unsigned subMeshIndex = 0; subMeshIndex < teMeshGetSubMeshCount( mesh ); ++subMeshIndex)
            {
                Vec3 meshAabbMinWorld, meshAabbMaxWorld;
                teMeshGetSubMeshLocalAABB( *mesh, subMeshIndex, meshAabbMinWorld, meshAabbMaxWorld );

                // TODO: This could use the results of updateFrustumsAndCull() instead of calculating this again.
                Vec3 meshAabbWorld[ 8 ];
                teGetCorners( meshAabbMinWorld, meshAabbMaxWorld, meshAabbWorld );

                for (unsigned v = 0; v < 8; ++v)
                {
                    Vec3 res;
                    Matrix::TransformPoint( meshAabbWorld[ v ], localToWorld, res );
                    meshAabbWorld[ v ] = res;
                }

                GetMinMax( meshAabbWorld, 8, meshAabbMinWorld, meshAabbMaxWorld );

                if (point.x > meshAabbMinWorld.x && point.x < meshAabbMaxWorld.x &&
                    point.y > meshAabbMinWorld.y && point.y < meshAabbMaxWorld.y &&
                    point.z > meshAabbMinWorld.z && point.z < meshAabbMaxWorld.z )
                {
                    outAABBHeight = meshAabbMaxWorld.y;

                    //tePrint( "min: %f, %f, %f\n", meshAabbMinWorld.x, meshAabbMinWorld.y, meshAabbMinWorld.z );
                    //tePrint( "max: %f, %f, %f\n", meshAabbMaxWorld.x, meshAabbMaxWorld.y, meshAabbMaxWorld.z );
                    return true;
                }
            }
        }
    }

    return false;
}
