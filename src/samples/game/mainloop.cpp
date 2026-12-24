#include "audio.h"
#include "camera.h"
#include "file.h"
#include "gameobject.h"
#include "light.h"
#include "material.h"
#include "matrix.h"
#include "mathutil.h"
#include "mesh.h"
#include "renderer.h"
#include "scene.h"
#include "shader.h"
#include "texture.h"
#include "transform.h"
#include "vec3.h"
#include "window.h"

#include "game.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

double GetMilliseconds();

struct Resources
{
    static constexpr unsigned MaxSceneMeshes = 30;

    teShader unlitShader;
    teShader fullscreenShader;
    teScene scene;
    teShader skyboxShader;
    teShader momentsShader;
    teShader depthNormalsShader;
    teShader lightCullShader;
    teShader standardShader;
    teTextureCube skyTex;
    teTexture2D defaultTexture2D;
    teTexture2D defaultNormalMap;
    teTexture2D whiteTex;
    teMesh cubeMesh;
    teGameObject camera3d;
    teMaterial hilightMaterial;
    teMesh sceneMeshes[ MaxSceneMeshes ];
    teMaterial materials[ 100 ];
    int materialCount = 0;
    teTexture2D textures[ 100 ];
    int textureCount = 0;
    teAudioClip audioClipClick;
    teAudioClip audioClip2;
    unsigned entities[ 10000 ];
    char entityTargets[ 10000 ][ 25 ] = {};
} gResources;

struct InputState
{
    int x = 0;
    int y = 0;
    float deltaX = 0;
    float deltaY = 0;
    int lastMouseX = 0;
    int lastMouseY = 0;
    Vec3 moveDir;
    bool isLeftMouseDown = false;
    bool isRightMouseDown = false;
} gInput;

struct GameState
{
    double theTime = 0;
    double dt = 0;
    unsigned width = 0;
    unsigned height = 0;
    Vec3 doorOriginalPosition;
    unsigned doorFrame = 0;
    unsigned doorGo = 0;
} gGameState;

void ZeroMem( char* dst, size_t size )
{
    for (size_t i = 0; i < size; ++i)
    {
        dst[ i ] = 0;
    }
}

void ReadMaterials()
{
    unsigned handle = teReadDirectory( "assets/materials" );
    char* path = nullptr;

    while (teGetNextFile( handle, &path ))
    {
        char matPath[ 260 ] = {};
        snprintf( matPath, sizeof( matPath ), "assets/materials/%s", path );
        const bool isMaterial = strstr( matPath, ".mat" );

        teFile matFile;

        if (isMaterial)
        {
            matFile = teLoadFile( matPath );
        }

        if (matFile.data && isMaterial)
        {
            gResources.materials[ gResources.materialCount ] = teCreateMaterial( gResources.standardShader );
            teMaterialSetTexture2D( gResources.materials[ gResources.materialCount ], gResources.defaultTexture2D, 0 );

            char line[ 255 ] = {};
            unsigned cursor = 0;
            unsigned i = 0;

            while (cursor < matFile.size)
            {
                line[ i ] = matFile.data[ cursor ];
                ++i;

                if (matFile.data[ cursor ] == '\n')
                {
                    line[ i - 1 ] = 0;
                    i = 0;

                    if (strstr( line, "name" ) == line)
                    {
                        char name[ 100 ] = {};
                        unsigned nameCursor = 0;
                        size_t offset = strlen( "name " );

                        while (line[ nameCursor + offset ] != '\r' && line[ nameCursor + offset ] != '\n' &&
                            line[ nameCursor + offset ] != 0 && nameCursor < 100)
                        {
                            name[ nameCursor ] = line[ nameCursor + offset ];
                            ++nameCursor;
                        }

                        if (nameCursor >= sizeof( gResources.materials[ gResources.materialCount ].name ))
                        {
                            nameCursor = sizeof( gResources.materials[ gResources.materialCount ].name ) - 1;
                        }

                        strncpy( gResources.materials[ gResources.materialCount ].name, name, sizeof( gResources.materials[ gResources.materialCount ].name ) );
                        gResources.materials[ gResources.materialCount ].name[ nameCursor ] = 0;
                    }
                    else if (strstr( line, "albedo" ) == line)
                    {
                        char name[ 100 ] = {};
                        unsigned nameCursor = 0;
                        size_t offset = strlen( "albedo " );

                        while (line[ nameCursor + offset ] != '\r' && line[ nameCursor + offset ] != '\n' &&
                            line[ nameCursor + offset ] != 0)
                        {
                            name[ nameCursor ] = line[ nameCursor + offset ];
                            ++nameCursor;
                        }
                        char texPath[ 260 ] = {};
                        snprintf( texPath, 256, "assets/textures/%s", name );
                        teFile texFile = teLoadFile( texPath );
                        if (texFile.data)
                        {
                            gResources.textures[ gResources.textureCount ] = teLoadTexture( texFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
                            teMaterialSetTexture2D( gResources.materials[ gResources.materialCount ], gResources.textures[ gResources.textureCount ], 0 );
                            ++gResources.textureCount;
                            free( texFile.data );
                        }
                    }
                    else if (strstr( line, "normal" ) == line)
                    {
                        char name[ 100 ] = {};
                        unsigned nameCursor = 0;
                        size_t offset = strlen( "normal " );

                        while (line[ nameCursor + offset ] != '\r' && line[ nameCursor + offset ] != '\n' &&
                            line[ nameCursor + offset ] != 0)
                        {
                            name[ nameCursor ] = line[ nameCursor + offset ];
                            ++nameCursor;
                        }
                        char texPath[ 260 ] = {};
                        snprintf( texPath, 256, "assets/textures/%s", name );
                        teFile texFile = teLoadFile( texPath );
                        if (texFile.data)
                        {
                            gResources.textures[ gResources.textureCount ] = teLoadTexture( texFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
                            teMaterialSetTexture2D( gResources.materials[ gResources.materialCount ], gResources.textures[ gResources.textureCount ], 1 );
                            ++gResources.textureCount;
                            free( texFile.data );
                        }
                    }
                    else if (strstr( line, "roughness" ) == line)
                    {
                        char name[ 100 ] = {};
                        unsigned nameCursor = 0;
                        size_t offset = strlen( "roughness " );

                        while (line[ nameCursor + offset ] != '\r' && line[ nameCursor + offset ] != '\n' &&
                            line[ nameCursor + offset ] != 0)
                        {
                            name[ nameCursor ] = line[ nameCursor + offset ];
                            ++nameCursor;
                        }
                        char texPath[ 260 ] = {};
                        snprintf( texPath, 256, "assets/textures/%s", name );
                        teFile texFile = teLoadFile( texPath );
                        if (texFile.data)
                        {
                            gResources.textures[ gResources.textureCount ] = teLoadTexture( texFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
                            teMaterialSetTexture2D( gResources.materials[ gResources.materialCount ], gResources.textures[ gResources.textureCount ], 2 );
                            ++gResources.textureCount;
                            free( texFile.data );
                        }
                    }
                }

                ++cursor;
            }

            free( matFile.data );

            ++gResources.materialCount;
        }
    }

    teCloseDirectory( handle );
}

void GameSceneReadArraySizes( const teFile& sceneFile, unsigned& outGoCount )
{
    outGoCount = 0;

    char line[ 255 ] = {};
    unsigned cursor = 0;
    unsigned i = 0;

    while (cursor < sceneFile.size)
    {
        line[ i ] = sceneFile.data[ cursor ];
        ++i;

        if (sceneFile.data[ cursor ] == '\n')
        {
            line[ i - 1 ] = 0;
            i = 0;
            if (strstr( line, "gameobject" ) == line)
            {
                ++outGoCount;
            }

            ZeroMem( line, 255 );
        }

        ++cursor;
    }
}

int ParseFloat( const char* begin, float& outValue )
{
    char buf[ 80 ] = {};
    int offset = 0;

    while (begin[ offset ] != 0 && begin[ offset ] != ' ' && begin[ offset ] != '\n' && begin[ offset ] != '\r')
    {
        buf[ offset ] = begin[ offset ];
        ++offset;
    }

    outValue = (float)atof( buf );

    return offset;
}

int ParseInt( const char* begin, int& outValue )
{
    char buf[ 80 ] = {};
    int offset = 0;

    while (begin[ offset ] != 0 && begin[ offset ] != ' ' && begin[ offset ] != '\n' && begin[ offset ] != '\r')
    {
        buf[ offset ] = begin[ offset ];
        ++offset;
    }

    outValue = (int)atoi( buf );

    return offset;
}

void GameSceneReadScene( const teFile& sceneFile, teGameObject* gos )
{
    unsigned goCount = 0;

    char line[ 255 ] = {};
    unsigned cursor = 0;
    unsigned i = 0;

    while (cursor < sceneFile.size)
    {
        line[ i ] = sceneFile.data[ cursor ];
        ++i;

        if (sceneFile.data[ cursor ] == '\n')
        {
            line[ i - 1 ] = 0;
            i = 0;

            if (strstr( line, "gameobject" ) == line)
            {
                char name[ 100 ] = {};
                unsigned nameCursor = 0;
                unsigned offset = (unsigned)strlen( "gameobject " );

                while (nameCursor + offset < strlen( line ) &&
                    line[ nameCursor + offset ] != '\r' && line[ nameCursor + offset ] != '\n')
                {
                    name[ nameCursor ] = line[ nameCursor + offset ];
                    ++nameCursor;
                }

                gos[ goCount ] = teCreateGameObject( "gameobject", teComponent::Transform );
                teGameObjectSetName( gos[ goCount ].index, name );
                ++goCount;
            }            
            else if (strstr(line, "entityTarget") == line)
            {
                unsigned nameCursor = 0;
                unsigned offset = (unsigned)strlen( "entityTarget " );

                while (nameCursor + offset < strlen( line ) &&
                    line[ nameCursor + offset ] != '\r' && line[ nameCursor + offset ] != '\n')
                {
                    gResources.entityTargets[ gos[ goCount - 1 ].index ][ nameCursor ] = line[ nameCursor + offset ];
                    ++nameCursor;
                }
            }
            else if (strstr(line, "entityName") == line)
            {
                
            }
            else if (strstr( line, "entity" ) == line)
            {
                char name[ 100 ] = {};
                unsigned nameCursor = 0;
                unsigned offset = (unsigned)strlen( "entity " );

                while (nameCursor + offset < strlen( line ) &&
                    line[ nameCursor + offset ] != '\r' && line[ nameCursor + offset ] != '\n')
                {
                    name[ nameCursor ] = line[ nameCursor + offset ];
                    ++nameCursor;
                }
                
                if (strcmp( name, "start" ) == 0)
                {
                    Vec3 pos = teTransformGetLocalPosition( gos[ goCount - 1 ].index );
                    pos.y += 1;
                    teTransformSetLocalPosition( gResources.camera3d.index, pos );
                }
                else if (strcmp( name, "door" ) == 0)
                {
                    gResources.entities[ gos[ goCount - 1 ].index ] = EntityDoor;
                    gGameState.doorGo = gos[ goCount - 1 ].index;
                    gGameState.doorOriginalPosition = teTransformGetLocalPosition( gGameState.doorGo );
                }
                else if (strcmp( name, "button" ) == 0)
                {
                    gResources.entities[ gos[ goCount - 1 ].index ] = EntityButton;
                }
            }
            else if (strstr( line, "position" ) == line)
            {
                unsigned offset = (unsigned)strlen( "position " );

                float x, y, z;
                offset += ParseFloat( line + offset, x ) + 1;
                offset += ParseFloat( line + offset, y ) + 1;
                offset += ParseFloat( line + offset, z ) + 1;

                teTransformSetLocalPosition( gos[ goCount - 1 ].index, Vec3( x, y, z ) );
            }
            else if (strstr( line, "scale" ) == line)
            {
                float scale;
                int offset = (unsigned)strlen( "scale " );
                offset += ParseFloat( line + offset, scale ) + 1;

                teTransformSetLocalScale( gos[ goCount - 1 ].index, scale );
            }
            else if (strstr( line, "pointlight" ) == line)
            {
                float r, g, b, radius, intensity;
                int offset = (unsigned)strlen( "pointlight " );
                offset += ParseFloat( line + offset, r ) + 1;
                offset += ParseFloat( line + offset, g ) + 1;
                offset += ParseFloat( line + offset, b ) + 1;
                offset += ParseFloat( line + offset, radius ) + 1;
                offset += ParseFloat( line + offset, intensity );

                teGameObjectAddComponent( gos[ goCount - 1 ].index, teComponent::PointLight );
                tePointLightSetParams( gos[ goCount - 1 ].index, radius, Vec3( r, g, b ), intensity );
            }
            else if (strstr( line, "spotlight" ) == line)
            {
                float r, g, b, cullingRadius, coneAngleDeg;
                int offset = (unsigned)strlen( "spotlight " );
                offset += ParseFloat( line + offset, r ) + 1;
                offset += ParseFloat( line + offset, g ) + 1;
                offset += ParseFloat( line + offset, b ) + 1;
                offset += ParseFloat( line + offset, cullingRadius ) + 1;
                offset += ParseFloat( line + offset, coneAngleDeg );

                Vec3 position = teTransformGetLocalPosition( gos[ goCount - 1 ].index );
                Vec3 direction = teTransformGetViewDirection( gos[ goCount - 1 ].index );
                
                teGameObjectAddComponent( gos[ goCount - 1 ].index, teComponent::SpotLight );
                teSpotLightSetParams( gos[ goCount - 1 ].index, position, Vec3( r, g, b ), coneAngleDeg, direction, cullingRadius );
            }
            else if (strstr( line, "meshrenderer" ) == line)
            {
                char name[ 100 ] = {};
                unsigned nameCursor = 0;
                unsigned offset = (unsigned)strlen( "meshrenderer " );

                while (nameCursor + offset < strlen( line ) &&
                    line[ nameCursor + offset ] != '\r' && line[ nameCursor + offset ] != '\n')
                {
                    name[ nameCursor ] = line[ nameCursor + offset ];
                    ++nameCursor;
                }
                
                teGameObjectAddComponent( gos[ goCount - 1 ].index, teComponent::MeshRenderer );

                bool found = false;
                unsigned meshIndex = 0;

                for (unsigned m = 0; m < Resources::MaxSceneMeshes; ++m)
                {
                    if (strcmp( gResources.sceneMeshes[ m ].path, name ) == 0)
                    {
                        found = true;
                        meshIndex = m;
                        break;
                    }
                }

                if (!found)
                {
                    unsigned freeIndex = 0;

                    for (unsigned m = 0; m < Resources::MaxSceneMeshes; ++m)
                    {
                        if (gResources.sceneMeshes[ m ].path[ 0 ] == 0)
                        {
                            break;
                        }

                        ++freeIndex;
                    }
                    teFile meshFile = teLoadFile( name );
                    gResources.sceneMeshes[ freeIndex ] = teLoadMesh( meshFile );
                    meshIndex = freeIndex;
                }

                teMeshRendererSetMesh( gos[ goCount - 1 ].index, &gResources.sceneMeshes[ meshIndex ] );

                for (unsigned m = 0; m < teMeshGetSubMeshCount( &gResources.sceneMeshes[ meshIndex ] ); ++m)
                {
                    teMeshRendererSetMaterial( gos[ goCount - 1 ].index, gResources.materials[ 0 ], m );
                }
            }
            else if (strstr( line, "submesh_material" ) == line)
            {
                char name[ 100 ] = {};
                unsigned nameCursor = 0;
                unsigned offset = (unsigned)strlen( "submesh_material " );

                int subMesh;
                offset += ParseInt( line + offset, subMesh ) + 1;

                while (nameCursor + offset < strlen( line ) &&
                    line[ nameCursor + offset ] != '\r' && line[ nameCursor + offset ] != '\n')
                {
                    name[ nameCursor ] = line[ nameCursor + offset ];
                    ++nameCursor;
                }

                bool found = false;

                for (int m = 0; m < gResources.materialCount; ++m)
                {
                    if (strcmp( gResources.materials[ m ].name, name ) == 0)
                    {
                        teMeshRendererSetMaterial( gos[ goCount - 1 ].index, gResources.materials[ m ], subMesh );
                        found = true;
                    }
                }

                if (!found)
                {
                    printf( "Could not find material '%s'\n", name );
                }
            }
        }

        ++cursor;
    }
}

void LoadResources( unsigned width, unsigned height )
{
    teFile standardVsFile = teLoadFile( "shaders/standard_vs.spv" );
    teFile standardPsFile = teLoadFile( "shaders/standard_ps.spv" );
    gResources.standardShader = teCreateShader( standardVsFile, standardPsFile, "standardVS", "standardPS" );

    teFile unlitVsFile = teLoadFile( "shaders/unlit_vs.spv" );
    teFile unlitPsFile = teLoadFile( "shaders/unlit_ps.spv" );
    gResources.unlitShader = teCreateShader( unlitVsFile, unlitPsFile, "unlitVS", "unlitPS" );

    teFile fullscreenVsFile = teLoadFile( "shaders/fullscreen_vs.spv" );
    teFile fullscreenPsFile = teLoadFile( "shaders/fullscreen_ps.spv" );
    gResources.fullscreenShader = teCreateShader( fullscreenVsFile, fullscreenPsFile, "fullscreenVS", "fullscreenPS" );

    teFile skyboxVsFile = teLoadFile( "shaders/skybox_vs.spv" );
    teFile skyboxPsFile = teLoadFile( "shaders/skybox_ps.spv" );
    gResources.skyboxShader = teCreateShader( skyboxVsFile, skyboxPsFile, "skyboxVS", "skyboxPS" );

    teFile momentsVsFile = teLoadFile( "shaders/moments_vs.spv" );
    teFile momentsPsFile = teLoadFile( "shaders/moments_ps.spv" );
    gResources.momentsShader = teCreateShader( momentsVsFile, momentsPsFile, "momentsVS", "momentsPS" );

    teFile depthNormalsVsFile = teLoadFile( "shaders/depthnormals_vs.spv" );
    teFile depthNormalsPsFile = teLoadFile( "shaders/depthnormals_ps.spv" );
    gResources.depthNormalsShader = teCreateShader( depthNormalsVsFile, depthNormalsPsFile, "depthNormalsVS", "depthNormalsPS" );

    teFile lightCullFile = teLoadFile( "shaders/lightculler.spv" );
    gResources.lightCullShader = teCreateComputeShader( lightCullFile, "cullLights", 16, 16 );

    teFile backFile = teLoadFile( "assets/textures/skybox/back.dds" );
    teFile frontFile = teLoadFile( "assets/textures/skybox/front.dds" );
    teFile leftFile = teLoadFile( "assets/textures/skybox/left.dds" );
    teFile rightFile = teLoadFile( "assets/textures/skybox/right.dds" );
    teFile topFile = teLoadFile( "assets/textures/skybox/top.dds" );
    teFile bottomFile = teLoadFile( "assets/textures/skybox/bottom.dds" );
    gResources.skyTex = teLoadTexture( rightFile, leftFile, topFile, bottomFile, backFile, frontFile, 0 );

    teFile brickFile = teLoadFile( "assets/textures/brickwall_d.dds" );
    //teFile brickFile = teLoadFile( "assets/textures/test/manhole_diamond_bc4_with_mips.dds" );
    gResources.defaultTexture2D = teLoadTexture( brickFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );

    teFile whiteFile = teLoadFile( "assets/textures/white.tga" );    
    gResources.whiteTex = teLoadTexture( whiteFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );

    teFile defaultNormalFile = teLoadFile( "assets/textures/default_n.dds" );
    gResources.defaultNormalMap = teLoadTexture( defaultNormalFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
    teFile cubeFile = teLoadFile( "assets/meshes/cube.t3d" );
    gResources.cubeMesh = teLoadMesh( cubeFile );

    gResources.scene = teCreateScene( 2048 );

    gResources.camera3d = teCreateGameObject( "camera3d", teComponent::Transform | teComponent::Camera );
    Vec3 cameraPos = { 0, 2, 10 };
    Vec4 clearColor = { 0, 0, 0, 1 };
    teClearFlag clearFlag = teClearFlag::DepthAndColor;
    teTransformSetLocalPosition( gResources.camera3d.index, cameraPos );
    teCameraSetProjection( gResources.camera3d.index, 45, width / (float)height, 0.1f, 800.0f );
    teCameraSetClear( gResources.camera3d.index, clearFlag, clearColor );
    teCameraGetColorTexture( gResources.camera3d.index ) = teCreateTexture2D( width, height, teTextureFlags::RenderTexture, teTextureFormat::R16G16B16A16F, "camera3d color" );
    teCameraGetDepthTexture( gResources.camera3d.index ) = teCreateTexture2D( width, height, teTextureFlags::RenderTexture, teTextureFormat::Depth32F_S8, "camera3d depth" );
    teCameraGetDepthNormalsTexture( gResources.camera3d.index ) = teCreateTexture2D( width, height, teTextureFlags::RenderTexture, teTextureFormat::R32G32B32A32F, "camera3d depthNormals" );

    gResources.materials[ 0 ] = teCreateMaterial( gResources.standardShader );
    teMaterialSetTexture2D( gResources.materials[ 0 ], gResources.defaultTexture2D, 0 );
    teMaterialSetTexture2D( gResources.materials[ 0 ], gResources.defaultNormalMap, 1 );
    ++gResources.materialCount;

    gResources.hilightMaterial = teCreateMaterial( gResources.standardShader );
    teMaterialSetTexture2D( gResources.hilightMaterial, gResources.whiteTex, 0 );
    teMaterialSetTexture2D( gResources.hilightMaterial, gResources.defaultNormalMap, 1 );

    ReadMaterials();

    teSceneAdd( gResources.scene, gResources.camera3d.index );

    teFile sceneFile = teLoadFile( "spotlight_test.tscene" );
    unsigned goCount = 0;
    GameSceneReadArraySizes( sceneFile, goCount );
    teGameObject* sceneGos = (teGameObject*)malloc( goCount * sizeof( teGameObject ) );
    GameSceneReadScene( sceneFile, sceneGos );

    for (unsigned i = 0; i < goCount; ++i)
    {
        teSceneAdd( gResources.scene, sceneGos[ i ].index );
    }

    teSceneSetupDirectionalLight( gResources.scene, Vec3( 1, 1, 1 ), Vec3( 0.02f, -1, 0.02f ).Normalized() );

    teFinalizeMeshBuffers();

    teFile wavFile1 = teLoadFile( "assets/audio/click.wav" );
    gResources.audioClipClick = teLoadAudioClip( wavFile1 );

    teFile wavFile2 = teLoadFile( "assets/audio/LRMonoPhase4.wav" );
    gResources.audioClip2 = teLoadAudioClip( wavFile2 );

    //tePlayAudioClip( gResources.audioClipClick );
    //tePlayAudioClip( gResources.audioClip2 );
}

void GetColliders( unsigned screenX, unsigned screenY, unsigned width, unsigned height, teScene scene, unsigned cameraIndex, int& outClosestSceneGo, unsigned& outClosestSubMesh )
{
    Vec3 rayOrigin, rayTarget;
    ScreenPointToRay( screenX, screenY, (float)width, (float)height, cameraIndex, rayOrigin, rayTarget );

    outClosestSceneGo = -1;
    float closestDistance = 99999.0f;
    outClosestSubMesh = 666;

    for (unsigned go = 0; go < MaxSceneGameObjects; ++go)
    {
        unsigned sceneGo = teSceneGetGameObjectIndex( scene, go );

        if ((teGameObjectGetComponents( sceneGo ) & teComponent::MeshRenderer) == 0)
        {
            continue;
        }

        for (unsigned subMesh = 0; subMesh < teMeshGetSubMeshCount( teMeshRendererGetMesh( sceneGo ) ); ++subMesh)
        {
            Vec3 mMinLocal, mMaxLocal;
            Vec3 mMinWorld, mMaxWorld;
            Vec3 mAABB[ 8 ];

            teMeshGetSubMeshLocalAABB( *teMeshRendererGetMesh( sceneGo ), subMesh, mMinLocal, mMaxLocal );
            teGetCorners( mMinLocal, mMaxLocal, mAABB );

            for (int v = 0; v < 8; ++v)
            {
                Matrix::TransformPoint( mAABB[ v ], teTransformGetMatrix( sceneGo ), mAABB[ v ] );
            }

            GetMinMax( mAABB, 8, mMinWorld, mMaxWorld );

            const float meshDistance = IntersectRayAABB( rayOrigin, rayTarget, mMinWorld, mMaxWorld );

            if (meshDistance > 0 && meshDistance < closestDistance)
            {
                closestDistance = meshDistance;
                outClosestSceneGo = sceneGo;
                outClosestSubMesh = subMesh;
            }
        }
    }
}

void Init( unsigned width, unsigned height )
{
    teCreateWindow( width, height, "Game" );
    teWindowGetSize( width, height );
    teCreateRenderer( 1, width, height );

    InitAudio();

    LoadResources( width, height );

    gGameState.theTime = GetMilliseconds();
    gGameState.width = width;
    gGameState.height = height;
}

void Tick()
{
    double lastTime = gGameState.theTime;
    gGameState.theTime = GetMilliseconds();
    gGameState.dt = gGameState.theTime - lastTime;

    if (gGameState.dt < 0)
    {
        gGameState.dt = 0;
    }

    bool fpsCamera = true;
    const float speed = fpsCamera ? 0.025f : 0.05f;

    Vec3 oldCameraPos = teTransformGetLocalPosition( gResources.camera3d.index );

    teTransformMoveForward( gResources.camera3d.index, gInput.moveDir.z * (float)gGameState.dt * speed, false, fpsCamera, false );
    teTransformMoveRight( gResources.camera3d.index, gInput.moveDir.x * (float)gGameState.dt * speed );
    teTransformMoveUp( gResources.camera3d.index, gInput.moveDir.y * (float)gGameState.dt * speed );

    Vec3 cameraPos = teTransformGetLocalPosition( gResources.camera3d.index );
    bool collisionDetection = true;

    float aabbHeight = 0.0f;

    if (collisionDetection && teScenePointInsideAABB( gResources.scene, cameraPos, aabbHeight ))
    {
        const float maxStepHeight = 1.0f;
        bool resolved = false;
        float eyeHeight = -1.0f;

        // Try to teleport on top of the AABB if it's not too high.
        if (aabbHeight - (oldCameraPos.y - eyeHeight) <= maxStepHeight)
        {
            Vec3 steppedPos = cameraPos;
            steppedPos.y = aabbHeight + 0.01f - eyeHeight;
            float unused;

            if (!teScenePointInsideAABB( gResources.scene, steppedPos, unused ))
            {
                teTransformSetLocalPosition( gResources.camera3d.index, steppedPos );
                resolved = true;
            }
        }

        if (!resolved)
        {
            // Slide: try moving along one axis at a time.
            teTransformSetLocalPosition( gResources.camera3d.index, oldCameraPos );
            teTransformMoveForward( gResources.camera3d.index, gInput.moveDir.z * (float)gGameState.dt * speed, false, fpsCamera, true );
            cameraPos = teTransformGetLocalPosition( gResources.camera3d.index );

            if (teScenePointInsideAABB( gResources.scene, cameraPos, aabbHeight ))
            {
                teTransformSetLocalPosition( gResources.camera3d.index, oldCameraPos );
                teTransformMoveForward( gResources.camera3d.index, gInput.moveDir.z * (float)gGameState.dt * speed, true, fpsCamera, false );
                cameraPos = teTransformGetLocalPosition( gResources.camera3d.index );

                if (teScenePointInsideAABB( gResources.scene, cameraPos, aabbHeight ))
                {
                    teTransformSetLocalPosition( gResources.camera3d.index, oldCameraPos );
                }
            }
        }
    }

    if (gGameState.doorFrame != 0)
    {
        teTransformSetLocalPosition( gGameState.doorGo, gGameState.doorOriginalPosition + Vec3( 0, 0, gGameState.doorFrame * 0.1f ) );
        ++gGameState.doorFrame;
    }
    
    if (gGameState.doorFrame > 40)
    {
        gGameState.doorFrame = 40;
    }
}

void Render()
{
    teBeginFrame();

    Vec3 dirLightShadowCasterPosition = Vec3( 0, 45, 0 );
    teSceneRender( gResources.scene, &gResources.skyboxShader, &gResources.skyTex, &gResources.cubeMesh, gResources.momentsShader, dirLightShadowCasterPosition, gResources.depthNormalsShader, gResources.lightCullShader );

    teBeginSwapchainRendering();

    ShaderParams shaderParams{};
    shaderParams.tilesXY[ 0 ] = 2.0f;
    shaderParams.tilesXY[ 1 ] = 2.0f;
    shaderParams.tilesXY[ 2 ] = -1.0f;
    shaderParams.tilesXY[ 3 ] = -1.0f;
    shaderParams.tint[ 0 ] = 1.0f;
    shaderParams.tint[ 1 ] = 1.0f;
    shaderParams.tint[ 2 ] = 1.0f;
    shaderParams.tint[ 3 ] = 1.0f;
    teDrawQuad( gResources.fullscreenShader, teCameraGetColorTexture( gResources.camera3d.index ), shaderParams, teBlendMode::Off );

    teEndSwapchainRendering();
    
    teEndFrame();
}

void HandleEvent( const teWindowEvent& event )
{
    constexpr float MinInteractDistance = 5.0f;

    if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::S)
    {
        gInput.moveDir.z = -0.5f;
    }
    else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::S)
    {
        gInput.moveDir.z = 0;
    }
    else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::W)
    {
        gInput.moveDir.z = 0.5f;
    }
    else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::W)
    {
        gInput.moveDir.z = 0;
    }
    else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::A)
    {
        gInput.moveDir.x = -0.5f;
    }
    else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::A)
    {
        gInput.moveDir.x = 0;
    }
    else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::D)
    {
        gInput.moveDir.x = 0.5f;
    }
    else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::D)
    {
        gInput.moveDir.x = 0;
    }
    else if (event.type == teWindowEvent::Type::FocusLoss)
    {
        gInput.moveDir = Vec3( 0, 0, 0 );
        gInput.isLeftMouseDown = false;
        gInput.isRightMouseDown = false;
    }
    // The rest of the keycodes are for debugging
    else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Q)
    {
        gInput.moveDir.y = -0.5f;
    }
    else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::Q)
    {
        gInput.moveDir.y = 0;
    }
    else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::E)
    {
        gInput.moveDir.y = 0.5f;
    }
    else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::E)
    {
        gInput.moveDir.y = 0;
    }
    else if (event.type == teWindowEvent::Type::Mouse1Down)
    {
        int closestSceneGo = 0;
        unsigned closestSubMesh = 0;
        GetColliders( event.x, event.y, gGameState.width, gGameState.height, gResources.scene, gResources.camera3d.index, closestSceneGo, closestSubMesh );
        
        if (closestSceneGo != -1 && (gResources.entities[ closestSceneGo ] == EntityButton))
        {
            float distance = (teTransformGetLocalPosition( closestSceneGo ) - teTransformGetLocalPosition( gResources.camera3d.index )).Length();

            if (distance < MinInteractDistance)
            {
                tePlayAudioClip( gResources.audioClipClick );
                gGameState.doorFrame = 1;
            }
        }

        gInput.x = event.x;
        gInput.y = event.y;
        gInput.lastMouseX = gInput.x;
        gInput.lastMouseY = gInput.y;
        gInput.deltaX = 0;
        gInput.deltaY = 0;

        gInput.isLeftMouseDown = true;
    }
    else if (event.type == teWindowEvent::Type::Mouse1Up)
    {
        gInput.isLeftMouseDown = false;
    }
    else if (event.type == teWindowEvent::Type::Mouse2Down)
    {
        gInput.x = event.x;
        gInput.y = event.y;
        gInput.isRightMouseDown = true;
        gInput.lastMouseX = gInput.x;
        gInput.lastMouseY = gInput.y;
        gInput.deltaX = 0;
        gInput.deltaY = 0;
    }
    else if (event.type == teWindowEvent::Type::Mouse2Up)
    {
        gInput.x = event.x;
        gInput.y = event.y;
        gInput.isRightMouseDown = false;
        gInput.deltaX = 0;
        gInput.deltaY = 0;
        gInput.lastMouseX = gInput.x;
        gInput.lastMouseY = gInput.y;
    }
    else if (event.type == teWindowEvent::Type::MouseMove)
    {
        gInput.x = event.x;
        gInput.y = event.y;
        gInput.deltaX = float( gInput.x - gInput.lastMouseX );
        gInput.deltaY = float( gInput.y - gInput.lastMouseY );
        gInput.lastMouseX = gInput.x;
        gInput.lastMouseY = gInput.y;

        if (gInput.isRightMouseDown || gInput.isLeftMouseDown)
        {
            const float mouseSensitivity = 0.0167f; // radians per pixel
            teTransformOffsetRotate( gResources.camera3d.index, Vec3( 0, 1, 0 ), -gInput.deltaX * mouseSensitivity );
            teTransformOffsetRotate( gResources.camera3d.index, Vec3( 1, 0, 0 ), -gInput.deltaY * mouseSensitivity );
        }

        int closestSceneGo = 0;
        unsigned closestSubMesh = 0;
        GetColliders( event.x, event.y, gGameState.width, gGameState.height, gResources.scene, gResources.camera3d.index, closestSceneGo, closestSubMesh );
        
        if (closestSceneGo != -1 && (gResources.entities[ closestSceneGo ] == EntityButton))
        {
            float distance = (teTransformGetLocalPosition( closestSceneGo ) - teTransformGetLocalPosition( gResources.camera3d.index ) ).Length();

            if (distance < MinInteractDistance)
            {
                teMeshRendererSetMaterial( closestSceneGo, gResources.hilightMaterial, 1 );
            }
        }
        else
        {
            for (int i = 0; i < 10000; ++i)
            {
                if (gResources.entities[ i ] == EntityButton)
                {
                    teMeshRendererSetMaterial( i, gResources.materials[ 0 ], 1 );
                }
            }
        }
    }
}
