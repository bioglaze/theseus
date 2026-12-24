#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "camera.h"
#include "file.h"
#include "gameobject.h"
#include "light.h"
#include "material.h"
#include "mathutil.h"
#include "matrix.h"
#include "mesh.h"
#include "renderer.h"
#include "scene.h"
#include "shader.h"
#include "texture.h"
#include "transform.h"
#include "vec3.h"
#include "imgui.h"

#include "game.h"

void GetOpenPath( char* path, const char* extension );
void GetSavePath( char* path, const char* extension );
void LoadUsdScene( teScene& scene, const char* path, int outEntityTypes[], char* outEntityNames[], char* entityTargets[] );
void SaveUsdScene( const teScene& scene, const char* path, int entityTypes[], char* entityNames[], char* entityTargets[] );

constexpr unsigned MaxSelectedObjects = 10;
constexpr unsigned MaxMaterials = 20;
constexpr unsigned MaxTextures = 40;

constexpr unsigned EditorCameraGoIndex = 1;

unsigned selectedGoIndex = EditorCameraGoIndex;

struct FontTextureUpdate
{
    unsigned width = 0;
    unsigned height = 0;
    unsigned char* pixels = nullptr;
    int index = -1;
};

struct LoadedMesh
{
    teFile file;
    teMesh mesh;
};

constexpr unsigned MaxLoadedMeshes = 100;
LoadedMesh gLoadedMeshes[ MaxLoadedMeshes ];
unsigned gLoadedMeshCount = 0;

struct SceneView
{
    unsigned width = 0;
    unsigned height = 0;

    teShader unlitShader;
    teShader standardShader;
    teShader fullscreenShader;
    teShader fullscreenAdditiveShader;
    teShader momentsShader;
    teShader depthNormalsShader;
    teShader lightCullShader;
    teGameObject cubeGo;
    teGameObject translateGizmoGo;

    teTexture2D fontTex;
    teTexture2D gliderTex;
    teTexture2D defaultNormalTex;
    teTexture2D redTex;
    teTexture2D greenTex;
    teTexture2D blueTex;
    teTexture2D lightTex;

    teMesh cubeMesh;
    teMesh translateGizmoMesh;
    teMaterial material;
    teMaterial standardMaterial;
    teMaterial redMaterial;
    teMaterial greenMaterial;
    teMaterial blueMaterial;
    teScene scene;

    teShader skyboxShader;

    teShader uiShader;

    teTextureCube skyTex;
    teGameObject camera3d;
    teGameObject selectedGos[ MaxSelectedObjects ];

    teMaterial materials[ MaxMaterials ];
    unsigned materialCount = 0;
    teTexture2D textures[ MaxTextures ];
    unsigned textureCount = 0;
    Vec3 lineBuffer[ 100 ];
    bool flipSprites = false;
    char openFilePath[ 280 ];
    int gizmoAxisSelected = -1;
    int selectedMaterialIndex = -1;
    float gridStep = -1.0f;
    
    float lightDir[ 3 ] = { 0.02f, -1, 0.02f };
    float lightColor[ 3 ] = { 1, 1, 1 };

    char* entityNames[ MaxSceneGameObjects ] = {};
    char* entityTargets[ MaxSceneGameObjects ] = {};
    int entityTypes[ MaxSceneGameObjects ] = {};
};

SceneView sceneView;

struct ImGUIImplCustom
{
    teTexture2D textures[ 10 ];
    unsigned textureCount = 0;
    const char* name = "jeejee";
    FontTextureUpdate fontTexUpdate;
};

ImGUIImplCustom imguiImpl;

teMesh* GetLoadedMesh( const char* path )
{
    for (unsigned i = 0; i < gLoadedMeshCount; ++i)
    {
        if (strstr( gLoadedMeshes[ i ].file.path, path))
        {
            return &gLoadedMeshes[ i ].mesh;
        }
    }

    printf( "Could not find mesh path: %s\n", path );

    return nullptr;
}

void ReadMeshes()
{
    unsigned handle = teReadDirectory( "assets/meshes" );
    char* path = nullptr;

    while (teGetNextFile( handle, &path ))
    {
        if (!strstr( path, ".t3d" ))
        {
            continue;
        }
        
        char meshPath[ 260 ] = {};
        snprintf( meshPath, sizeof( meshPath ), "assets/meshes/%s", path );

        gLoadedMeshes[ gLoadedMeshCount ].file = teLoadFile( meshPath );
        gLoadedMeshes[ gLoadedMeshCount ].mesh = teLoadMesh( gLoadedMeshes[ gLoadedMeshCount ].file );
        ++gLoadedMeshCount;
    }
}

void ExportGameScene( const char* path )
{
    FILE* outFile = fopen( path, "wb" );
    if (!outFile)
    {
        printf( "Unable to open file %s for writing!\n", path );
        return;
    }

    unsigned goCount = MaxSceneGameObjects;

    for (unsigned i = 0; i < goCount; ++i)
    {
        unsigned goIndex = teSceneGetGameObjectIndex( sceneView.scene, i );

        if (goIndex != 0 && goIndex != sceneView.translateGizmoGo.index && goIndex != sceneView.camera3d.index)
        {
            fprintf( outFile, "gameobject %s\n", teGameObjectGetName( goIndex ) );
            fprintf( outFile, "position %f %f %f\n", teTransformGetLocalPosition( goIndex ).x, teTransformGetLocalPosition( goIndex ).y, teTransformGetLocalPosition( goIndex ).z );
            fprintf( outFile, "scale %f\n", *teTransformAccessLocalScale( goIndex ) );
            
            if ((teGameObjectGetComponents( goIndex ) & teComponent::MeshRenderer) && teMeshRendererGetMesh( goIndex ))
            {
                fprintf( outFile, "meshrenderer %s\n", teMeshRendererGetMesh( goIndex )->path );
            }

            if (teGameObjectGetComponents( goIndex ) & teComponent::PointLight)
            {
                float* color = tePointLightAccessColor( goIndex );
                float* radius = tePointLightAccessRadius( goIndex );
                float* intensity = tePointLightAccessIntensity( goIndex );

                fprintf( outFile, "pointlight %f %f %f %f %f\n", color[ 0 ], color[ 1 ], color[ 2 ], *radius, *intensity );
            }

            if (teGameObjectGetComponents( goIndex ) & teComponent::SpotLight)
            {
                float* color = teSpotLightAccessColor( goIndex );
                float* radius = teSpotLightAccessRadius( goIndex );
                float* coneAngle = teSpotLightAccessConeAngle( goIndex );

                fprintf( outFile, "spotlight %f %f %f %f %f\n", color[ 0 ], color[ 1 ], color[ 2 ], *radius, *coneAngle );
            }

            for (unsigned subMesh = 0; subMesh < teMeshGetSubMeshCount( teMeshRendererGetMesh( goIndex ) ); ++subMesh)
            {
                fprintf( outFile, "submesh_material %u %s\n", subMesh, teMeshRendererGetMaterial( goIndex, subMesh ).name );
            }

            fprintf( outFile, "entity %s\n", EntityTypeToString( sceneView.entityTypes[ goIndex ] ) );
            fprintf( outFile, "entityName %s\n", sceneView.entityNames[ goIndex ] );
            fprintf( outFile, "entityTarget %s\n", sceneView.entityTargets[ goIndex ] );
        }
    }

    fclose( outFile );
}

teMaterial& GetMaterial( const char* name )
{
    for (unsigned i = 0; i < sceneView.materialCount; ++i)
    {
        if (strcmp( sceneView.materials[ i ].name, name ) == 0)
        {
            return sceneView.materials[ i ];
        }
    }

    printf( "Could not find material %s\n", name );
    return sceneView.materials[ 0 ];
}

void UnselectGizmo()
{
    sceneView.gizmoAxisSelected = -1;
}

bool SceneViewNothingSelected()
{
    return selectedGoIndex == EditorCameraGoIndex;
}

unsigned GetTranslateGizmoGoIndex()
{
    return sceneView.translateGizmoGo.index;
}

void RenderImGUIDrawData( const teShader& shader, const teTexture2D& fontTex )
{
    ImDrawData* drawData = ImGui::GetDrawData();

    int fbWidth = (int)(drawData->DisplaySize.x * drawData->FramebufferScale.x);
    int fbHeight = (int)(drawData->DisplaySize.y * drawData->FramebufferScale.y);
    // Don't render when minimized.
    if (fbWidth <= 0 || fbHeight <= 0)
        return;

    if (drawData->Textures != nullptr)
    {
        for (ImTextureData* tex : *drawData->Textures)
        {
            if (tex->Status != ImTextureStatus_OK)
            {
                if (tex->Status == ImTextureStatus_WantCreate)
                {
                    assert( imguiImpl.textureCount < 10 );

                    imguiImpl.textures[ imguiImpl.textureCount ] = teCreateTexture2D( tex->Width, tex->Height, 0, teTextureFormat::RGBA_sRGB, "default" );

                    tex->SetStatus( ImTextureStatus_OK );
                    tex->SetTexID( imguiImpl.textureCount + 1 );

                    imguiImpl.fontTexUpdate.index = imguiImpl.textureCount;
                    imguiImpl.fontTexUpdate.width = tex->Width;
                    imguiImpl.fontTexUpdate.height = tex->Height;
                    imguiImpl.fontTexUpdate.pixels = (unsigned char*)malloc( tex->GetSizeInBytes() );
                    memcpy( imguiImpl.fontTexUpdate.pixels, tex->GetPixels(), tex->GetSizeInBytes() );

                    ++imguiImpl.textureCount;
                }
                if (tex->Status == ImTextureStatus_WantUpdates)
                {
                    assert( imguiImpl.textureCount < 10 );

                    imguiImpl.textures[ imguiImpl.textureCount ] = teCreateTexture2D( tex->Width, tex->Height, 0, teTextureFormat::RGBA_sRGB, "default" );

                    tex->SetStatus( ImTextureStatus_OK );
                    tex->SetTexID( imguiImpl.textureCount + 1 );

                    imguiImpl.fontTexUpdate.index = imguiImpl.textureCount;
                    imguiImpl.fontTexUpdate.width = tex->Width;
                    imguiImpl.fontTexUpdate.height = tex->Height;
                    imguiImpl.fontTexUpdate.pixels = (unsigned char*)malloc( tex->GetSizeInBytes() );
                    memcpy( imguiImpl.fontTexUpdate.pixels, tex->GetPixels(), tex->GetSizeInBytes() );                    
                }
            }
        }
    }

    if (drawData->TotalVtxCount > 0)
    {
        unsigned vertexBytes = drawData->TotalVtxCount * sizeof( ImDrawVert );
        unsigned indexBytes = drawData->TotalIdxCount * sizeof( ImDrawIdx );

        void* vertexMemory = nullptr;
        void* indexMemory = nullptr;
        teMapUiMemory( vertexBytes, indexBytes, &vertexMemory, &indexMemory );
        ImDrawVert* vtxDst = (ImDrawVert*)vertexMemory;
        ImDrawIdx* idxDst = (ImDrawIdx*)indexMemory;

        for (int n = 0; n < drawData->CmdLists.Size; ++n)
        {
            const ImDrawList* cmdList = drawData->CmdLists[ n ];
            memcpy( vtxDst, cmdList->VtxBuffer.Data, cmdList->VtxBuffer.Size * sizeof( ImDrawVert ) );
            memcpy( idxDst, cmdList->IdxBuffer.Data, cmdList->IdxBuffer.Size * sizeof( ImDrawIdx ) );
            vtxDst += cmdList->VtxBuffer.Size;
            idxDst += cmdList->IdxBuffer.Size;
        }

        teUnmapUiMemory( vertexBytes, indexBytes );
    }

    // Will project scissor/clipping rectangles into framebuffer space
    ImVec2 clipOff = drawData->DisplayPos;         // (0,0) unless using multi-viewports
    ImVec2 clipScale = drawData->FramebufferScale; // (1,1) unless using retina display which are often (2,2)
    int globalVtxOffset = 0;
    int globalIdxOffset = 0;

    for (int n = 0; n < drawData->CmdLists.Size; ++n)
    {
        const ImDrawList* cmdList = drawData->CmdLists[ n ];

        for (int c = 0; c < cmdList->CmdBuffer.Size; ++c)
        {
            const ImDrawCmd* pcmd = &cmdList->CmdBuffer[ c ];

            if (pcmd->UserCallback != nullptr)
            {
                printf( "UserCallback not implemented\n" );
                pcmd->UserCallback( cmdList, pcmd );
            }
            else
            {
                // Project scissor/clipping rectangles into framebuffer space
                ImVec2 clipMin( (pcmd->ClipRect.x - clipOff.x) * clipScale.x, (pcmd->ClipRect.y - clipOff.y) * clipScale.y );
                ImVec2 clipMax( (pcmd->ClipRect.z - clipOff.x) * clipScale.x, (pcmd->ClipRect.w - clipOff.y) * clipScale.y );

                // Clamp to viewport as vkCmdSetScissor() won't accept values that are off bounds
                if (clipMin.x < 0.0f) { clipMin.x = 0.0f; }
                if (clipMin.y < 0.0f) { clipMin.y = 0.0f; }
                if (clipMax.x > fbWidth) { clipMax.x = (float)fbWidth; }
                if (clipMax.y > fbHeight) { clipMax.y = (float)fbHeight; }
                if (clipMax.x <= clipMin.x || clipMax.y <= clipMin.y)
                    continue;

                teUIDrawCall( shader, fontTex, (int)drawData->DisplaySize.x, (int)drawData->DisplaySize.y, (int32_t)clipMin.x, (int32_t)clipMin.y, (uint32_t)(clipMax.x - clipMin.x), (uint32_t)(clipMax.y - clipMin.y), pcmd->ElemCount, pcmd->IdxOffset + globalIdxOffset, pcmd->VtxOffset + globalVtxOffset );
            }
        }

        globalIdxOffset += cmdList->IdxBuffer.Size;
        globalVtxOffset += cmdList->VtxBuffer.Size;
    }
}

void GetColliders( unsigned screenX, unsigned screenY, bool skipGizmo, int& outClosestSceneGo, unsigned& outClosestSubMesh )
{
    // Try to select a light under pointer.
    {
        for (unsigned i = 0; i < MaxSceneGameObjects; ++i)
        {
            unsigned goIndex = teSceneGetGameObjectIndex( sceneView.scene, i );

            if (goIndex != 0 && goIndex != sceneView.translateGizmoGo.index && goIndex != sceneView.camera3d.index &&
                ( (teGameObjectGetComponents( goIndex ) & teComponent::PointLight) || (teGameObjectGetComponents( goIndex ) & teComponent::SpotLight)))
            {
                Vec3 screenPoint;
                bool isFront = teCameraGetScreenPoint( sceneView.camera3d.index, teTransformGetLocalPosition( goIndex ), (float)sceneView.width, (float)sceneView.height, screenPoint );
                float x = screenPoint.x;
                float y = sceneView.height - screenPoint.y;

                if (screenX > x && screenX < x + 100 &&
                    screenY > y && screenY < y + 100 && isFront)
                {
                    outClosestSceneGo = goIndex;
                    return;
                }
            }
        }
    }

    Vec3 rayOrigin, rayTarget;
    ScreenPointToRay( screenX, screenY, (float)sceneView.width, (float)sceneView.height, sceneView.camera3d.index, rayOrigin, rayTarget );

    outClosestSceneGo = -1;
    float closestDistance = 99999.0f;
    outClosestSubMesh = 666;

    for (unsigned go = 0; go < MaxSceneGameObjects; ++go)
    {
        unsigned sceneGo = teSceneGetGameObjectIndex( sceneView.scene, go );

        if ((teGameObjectGetComponents( sceneGo ) & teComponent::MeshRenderer) == 0)
        {
            continue;
        }

        if (skipGizmo && sceneGo == sceneView.translateGizmoGo.index)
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

void SelectObject( unsigned x, unsigned y )
{
    selectedGoIndex = EditorCameraGoIndex;
    unsigned closestSubMesh = 666;
    int closestSceneGo = -1;

    GetColliders( x, y, true, closestSceneGo, closestSubMesh );

    if (closestSceneGo != -1)
    {
        selectedGoIndex = closestSceneGo;
        teTransformSetLocalPosition( sceneView.translateGizmoGo.index, teTransformGetLocalPosition( selectedGoIndex ) );
    }

    teMeshRendererSetEnabled( sceneView.translateGizmoGo.index, closestSceneGo != -1 );

    sceneView.selectedGos[ 0 ].index = selectedGoIndex;
}

void SceneMoveSelection( Vec3 amount )
{
    if (selectedGoIndex != EditorCameraGoIndex)
    {
        const Vec3 viewDir = teTransformGetViewDirection( sceneView.camera3d.index );
        const float sign = viewDir.z > 0.0f ? 1.0f : -1.0f;

        teTransformMoveRight( selectedGoIndex, amount.x * sign );
        teTransformMoveUp( selectedGoIndex, amount.y );
        teTransformSetLocalPosition( sceneView.translateGizmoGo.index, teTransformGetLocalPosition( selectedGoIndex ) );
    }
}

void SceneViewDuplicate()
{
    if (selectedGoIndex != EditorCameraGoIndex)
    {
        const unsigned components = teGameObjectGetComponents( selectedGoIndex );        
        teGameObject go = teCreateGameObject( "gameobject", components );
        teTransformSetLocalPosition( go.index, teTransformGetLocalPosition( selectedGoIndex ) );
        teTransformSetLocalScale( go.index, *teTransformAccessLocalScale( selectedGoIndex ) );
        teTransformSetLocalRotation( go.index, teTransformGetLocalRotation( selectedGoIndex ) );

        if (components & teComponent::MeshRenderer)
        {
            teMeshRendererSetMesh( go.index, teMeshRendererGetMesh( selectedGoIndex ) );
            teMeshRendererSetEnabled( go.index, teMeshRendererIsEnabled( selectedGoIndex ) );

            for (unsigned i = 0; i < teMeshGetSubMeshCount( teMeshRendererGetMesh( selectedGoIndex ) ); ++i)
            {
                teMeshRendererSetMaterial( go.index, teMeshRendererGetMaterial( selectedGoIndex, i ), i );
            }
        }
        
        if (components & teComponent::PointLight)
        {
            Vec3 color, position;
            float radius, intensity;
            tePointLightGetParams( selectedGoIndex, position, radius, color, intensity );
            tePointLightSetParams( go.index, radius, color, intensity );
        }

        if (components & teComponent::SpotLight)
        {
            float* coneAngle = teSpotLightAccessConeAngle( selectedGoIndex );
            *teSpotLightAccessConeAngle( go.index ) = *coneAngle;
            float* radius = teSpotLightAccessRadius( selectedGoIndex );
            *teSpotLightAccessRadius( go.index ) = *radius;
            float* color = teSpotLightAccessColor( selectedGoIndex );
            teSpotLightAccessColor( go.index )[ 0 ] = color[ 0 ];
            teSpotLightAccessColor( go.index )[ 1 ] = color[ 1 ];
            teSpotLightAccessColor( go.index )[ 2 ] = color[ 2 ];
            teSpotLightAccessColor( go.index )[ 3 ] = color[ 3 ];
        }

        sceneView.entityTypes[ go.index ] = sceneView.entityTypes[ selectedGoIndex ];

        if (sceneView.entityNames[ selectedGoIndex ] != 0)
        {
            strcpy( sceneView.entityNames[ go.index ], sceneView.entityNames[ selectedGoIndex ] );
        }

        teGameObjectSetName( go.index, teGameObjectGetName( selectedGoIndex ) );

        teSceneAdd( sceneView.scene, go.index );
    }
}

void SceneMouseMove( float x, float y, float dx, float dy, bool isLeftMouseDown )
{
    if (x < 0)
    {
        x = 0;
    }
    
    if (y < 0)
    {
        y = 0;
    }
    
    teMaterialSetTint( sceneView.greenMaterial, { 1, 1, 1, 1 } );
    teMaterialSetTint( sceneView.redMaterial, { 1, 1, 1, 1 } );
    teMaterialSetTint( sceneView.blueMaterial, { 1, 1, 1, 1 } );

    unsigned closestSubMesh = 666;
    int closestSceneGo = -1;

    GetColliders( (unsigned)x, (unsigned)y, false, closestSceneGo, closestSubMesh );

    if (closestSceneGo == (int)sceneView.translateGizmoGo.index)
    {
        if (closestSubMesh == 0)
        {
            teMaterialSetTint( sceneView.greenMaterial, { 2, 2, 2, 1 } );
        }
        if (closestSubMesh == 2)
        {
            teMaterialSetTint( sceneView.redMaterial, { 2, 2, 2, 1 } );
        }
        if (closestSubMesh == 1)
        {
            teMaterialSetTint( sceneView.blueMaterial, { 2, 2, 2, 1 } );
        }
    }

    if (!isLeftMouseDown)
    {
        return;
    }

    const Vec3 viewDir = teTransformGetViewDirection( sceneView.camera3d.index );
    const float sign = viewDir.z > 0.0f ? 1.0f : -1.0f;

    float distanceToGizmo = (teTransformGetLocalPosition( sceneView.translateGizmoGo.index ) - teTransformGetLocalPosition( sceneView.camera3d.index ) ).Length();

    float acc = distanceToGizmo / 20.0f * 0.05f; // This value has been tested on macOS to be better than nothing.
    //printf("distance: %f, acc: %f\n", distanceToGizmo, acc);

    if (sceneView.gizmoAxisSelected == 0)
    {
        teMaterialSetTint( sceneView.greenMaterial, { 2, 2, 2, 1 } );
        teTransformMoveUp( selectedGoIndex, -dy * 0.5f * acc );
        teTransformSetLocalPosition( sceneView.translateGizmoGo.index, teTransformGetLocalPosition( selectedGoIndex ) );
    }
    else if (sceneView.gizmoAxisSelected == 2)
    {
        teMaterialSetTint( sceneView.redMaterial, { 2, 2, 2, 1 } );
        teTransformMoveRight( selectedGoIndex, dx * 0.5f * sign * acc );
        teTransformSetLocalPosition( sceneView.translateGizmoGo.index, teTransformGetLocalPosition( selectedGoIndex ) );
    }
    else if (sceneView.gizmoAxisSelected == 1)
    {
        const float signX = viewDir.x > 0.0f ? 1.0f : -1.0f;
        teMaterialSetTint( sceneView.blueMaterial, { 2, 2, 2, 1 } );
        teTransformMoveForward( selectedGoIndex, dx * 0.5f * signX * acc, false, false, false );
        teTransformSetLocalPosition( sceneView.translateGizmoGo.index, teTransformGetLocalPosition( selectedGoIndex ) );
    }
}

bool SelectGizmo( unsigned x, unsigned y )
{
    sceneView.gizmoAxisSelected = -1;
    teMaterialSetTint( sceneView.greenMaterial, { 1, 1, 1, 1 } );
    teMaterialSetTint( sceneView.redMaterial, { 1, 1, 1, 1 } );
    teMaterialSetTint( sceneView.blueMaterial, { 1, 1, 1, 1 } );

    unsigned closestSubMesh = 666;
    int closestSceneGo = -1;

    GetColliders( x, y, false, closestSceneGo, closestSubMesh );

    if (closestSceneGo == (int)sceneView.translateGizmoGo.index)
    {
        sceneView.gizmoAxisSelected = closestSubMesh;
    }

    return sceneView.gizmoAxisSelected != -1;
}

void DeleteSelectedObject()
{
    if (selectedGoIndex != EditorCameraGoIndex)
    {
        teSceneRemove( sceneView.scene, selectedGoIndex );
        sceneView.entityTypes[ selectedGoIndex ] = 0;
        sceneView.entityNames[ selectedGoIndex ][ 0 ] = 0;
    }
    
    selectedGoIndex = EditorCameraGoIndex;
    sceneView.selectedGos[ 0 ].index = selectedGoIndex;
    teMeshRendererSetEnabled( sceneView.translateGizmoGo.index, false );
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
            assert( sceneView.materialCount < MaxMaterials );

            sceneView.materials[ sceneView.materialCount ] = teCreateMaterial( sceneView.standardShader );
            teMaterialSetTexture2D( sceneView.materials[ sceneView.materialCount ], sceneView.gliderTex, 0 );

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
                               line[ nameCursor + offset ] != 0)
                        {
                            name[ nameCursor ] = line[ nameCursor + offset ];
                            ++nameCursor;
                        }

                        if (nameCursor >= sizeof( sceneView.materials[ sceneView.materialCount ].name ))
                        {
                            nameCursor = sizeof( sceneView.materials[ sceneView.materialCount ].name ) - 1;
                        }

                        strncpy( sceneView.materials[ sceneView.materialCount ].name, name, sizeof( sceneView.materials[ sceneView.materialCount ].name ) );
                        sceneView.materials[ sceneView.materialCount ].name[ nameCursor ] = 0;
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
                            assert( sceneView.textureCount < MaxTextures );
                            sceneView.textures[ sceneView.textureCount ] = teLoadTexture( texFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
                            teMaterialSetTexture2D( sceneView.materials[ sceneView.materialCount ], sceneView.textures[ sceneView.textureCount ], 0 );
                            ++sceneView.textureCount;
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
                            assert( sceneView.textureCount < MaxTextures );
                            sceneView.textures[ sceneView.textureCount ] = teLoadTexture( texFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
                            teMaterialSetTexture2D( sceneView.materials[ sceneView.materialCount ], sceneView.textures[ sceneView.textureCount ], 1 );
                            ++sceneView.textureCount;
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
                            assert( sceneView.textureCount < MaxTextures );
                            sceneView.textures[ sceneView.textureCount ] = teLoadTexture( texFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
                            teMaterialSetTexture2D( sceneView.materials[ sceneView.materialCount ], sceneView.textures[ sceneView.textureCount ], 2 );
                            ++sceneView.textureCount;
                            free( texFile.data );
                        }
                    }
                }

                ++cursor;
            }

            free( matFile.data );
            
            ++sceneView.materialCount;
        }
    }

    teCloseDirectory( handle );
}

void InitSceneView( unsigned width, unsigned height, int uiScale, bool flipSprites )
{
    teCreateRenderer( 1, width, height );
    
    sceneView.width = width;
    sceneView.height = height;

    teFile unlitVsFile = teLoadFile( "shaders/unlit_vs.spv" );
    teFile unlitPsFile = teLoadFile( "shaders/unlit_ps.spv" );
    sceneView.unlitShader = teCreateShader( unlitVsFile, unlitPsFile, "unlitVS", "unlitPS" );

    teFile standardVsFile = teLoadFile( "shaders/standard_vs.spv" );
    teFile standardPsFile = teLoadFile( "shaders/standard_ps.spv" );
    sceneView.standardShader = teCreateShader( standardVsFile, standardPsFile, "standardVS", "standardPS" );

    teFile depthNormalsVsFile = teLoadFile( "shaders/depthnormals_vs.spv" );
    teFile depthNormalsPsFile = teLoadFile( "shaders/depthnormals_ps.spv" );
    sceneView.depthNormalsShader = teCreateShader( depthNormalsVsFile, depthNormalsPsFile, "depthNormalsVS", "depthNormalsPS" );

    teFile lightCullFile = teLoadFile( "shaders/lightculler.spv" );
    sceneView.lightCullShader = teCreateComputeShader( lightCullFile, "cullLights", 16, 16 );

    teFile fullscreenVsFile = teLoadFile( "shaders/fullscreen_vs.spv" );
    teFile fullscreenPsFile = teLoadFile( "shaders/fullscreen_ps.spv" );
    teFile fullscreenAdditivePsFile = teLoadFile( "shaders/fullscreen_additive_ps.spv" );
    sceneView.fullscreenShader = teCreateShader( fullscreenVsFile, fullscreenPsFile, "fullscreenVS", "fullscreenPS" );
    sceneView.fullscreenAdditiveShader = teCreateShader( fullscreenVsFile, fullscreenAdditivePsFile, "fullscreenVS", "fullscreenAdditivePS" );

    teFile skyboxVsFile = teLoadFile( "shaders/skybox_vs.spv" );
    teFile skyboxPsFile = teLoadFile( "shaders/skybox_ps.spv" );
    sceneView.skyboxShader = teCreateShader( skyboxVsFile, skyboxPsFile, "skyboxVS", "skyboxPS" );

    teFile uiVsFile = teLoadFile( "shaders/ui_vs.spv" );
    teFile uiPsFile = teLoadFile( "shaders/ui_ps.spv" );
    sceneView.uiShader = teCreateShader( uiVsFile, uiPsFile, "uiVS", "uiPS" );

    teFile momentsVsFile = teLoadFile( "shaders/moments_vs.spv" );
    teFile momentsPsFile = teLoadFile( "shaders/moments_ps.spv" );
    sceneView.momentsShader = teCreateShader( momentsVsFile, momentsPsFile, "momentsVS", "momentsPS" );
    
    teFile backFile = teLoadFile( "assets/textures/skybox/back.dds" );
    teFile frontFile = teLoadFile( "assets/textures/skybox/front.dds" );
    teFile leftFile = teLoadFile( "assets/textures/skybox/left.dds" );
    teFile rightFile = teLoadFile( "assets/textures/skybox/right.dds" );
    teFile topFile = teLoadFile( "assets/textures/skybox/top.dds" );
    teFile bottomFile = teLoadFile( "assets/textures/skybox/bottom.dds" );

    sceneView.skyTex = teLoadTexture( rightFile, leftFile, topFile, bottomFile, backFile, frontFile, 0 );

    sceneView.camera3d = teCreateGameObject( "camera3d", teComponent::Transform | teComponent::Camera );
    Vec3 cameraPos = { 0, 0, 10 };
    Vec4 clearColor = { 1, 0, 0, 1 };
    teClearFlag clearFlag = teClearFlag::DepthAndColor;
    teTransformSetLocalPosition( sceneView.camera3d.index, cameraPos );
    teCameraSetProjection( sceneView.camera3d.index, 45, width / (float)height, 0.1f, 800.0f );
    teCameraSetClear( sceneView.camera3d.index, clearFlag, clearColor );
    teCameraGetColorTexture( sceneView.camera3d.index ) = teCreateTexture2D( width, height, teTextureFlags::RenderTexture, teTextureFormat::R16G16B16A16F, "camera3d color" );
    teCameraGetDepthTexture( sceneView.camera3d.index ) = teCreateTexture2D( width, height, teTextureFlags::RenderTexture, teTextureFormat::Depth32F, "camera3d depth" );
    teCameraGetDepthNormalsTexture( sceneView.camera3d.index ) = teCreateTexture2D( width, height, teTextureFlags::RenderTexture, teTextureFormat::R32G32B32A32F, "camera3d depthNormals" );

    teFile defaultNormalFile = teLoadFile( "assets/textures/default_n.dds" );
    sceneView.defaultNormalTex = teLoadTexture( defaultNormalFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );

    teFile gliderFile = teLoadFile( "assets/textures/glider_color.tga" );
    sceneView.gliderTex = teLoadTexture( gliderFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
    sceneView.material = teCreateMaterial( sceneView.unlitShader );
    teMaterialSetTexture2D( sceneView.material, sceneView.gliderTex, 0 );

    sceneView.standardMaterial = teCreateMaterial( sceneView.standardShader );
    teMaterialSetTexture2D( sceneView.standardMaterial, sceneView.gliderTex, 0 );
    teMaterialSetTexture2D( sceneView.standardMaterial, sceneView.defaultNormalTex, 1 );

    sceneView.materials[ 0 ] = teCreateMaterial( sceneView.standardShader );
    teMaterialSetTexture2D( sceneView.materials[ 0 ], sceneView.gliderTex, 0 );
    teMaterialSetTexture2D( sceneView.materials[ 0 ], sceneView.defaultNormalTex, 1 );
    strncpy( sceneView.materials[ 0 ].name, "default", strlen( "default" ) );
    ++sceneView.materialCount;

    ReadMaterials();
    ReadMeshes();
    
    teFile redFile = teLoadFile( "assets/textures/red.tga" );
    teFile greenFile = teLoadFile( "assets/textures/green.tga" );
    teFile blueFile = teLoadFile( "assets/textures/blue.tga" );
    teFile lightFile = teLoadFile( "assets/textures/light.tga" );

    sceneView.redTex = teLoadTexture( redFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
    sceneView.greenTex = teLoadTexture( greenFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
    sceneView.blueTex = teLoadTexture( blueFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );
    sceneView.lightTex = teLoadTexture( lightFile, teTextureFlags::GenerateMips, nullptr, 0, 0, teTextureFormat::Invalid );

    sceneView.redMaterial = teCreateMaterial( sceneView.unlitShader );
    teMaterialSetTexture2D( sceneView.redMaterial, sceneView.redTex, 0 );
    sceneView.greenMaterial = teCreateMaterial( sceneView.unlitShader );
    teMaterialSetTexture2D( sceneView.greenMaterial, sceneView.greenTex, 0 );
    sceneView.blueMaterial = teCreateMaterial( sceneView.unlitShader );
    teMaterialSetTexture2D( sceneView.blueMaterial, sceneView.blueTex, 0 );

    teFile cubeFile = teLoadFile( "assets/meshes/cube.t3d" );
    sceneView.cubeMesh = teLoadMesh( cubeFile );
    //sceneView.cubeMesh = teCreateCubeMesh();
    sceneView.cubeGo = teCreateGameObject( "cube", teComponent::Transform | teComponent::MeshRenderer );
    teTransformSetLocalPosition( sceneView.cubeGo.index, Vec3( 0, 0, 0 ) );
    //teTransformSetLocalScale( cubeGo2.index, 2 );
    teMeshRendererSetMesh( sceneView.cubeGo.index, &sceneView.cubeMesh );
    teMeshRendererSetMaterial( sceneView.cubeGo.index, sceneView.standardMaterial, 0 );

    teFile gizmoFile = teLoadFile( "assets/meshes/translation_gizmo.t3d" );
    sceneView.translateGizmoMesh = teLoadMesh( gizmoFile );
    sceneView.translateGizmoGo = teCreateGameObject( "translationGizmo", teComponent::Transform | teComponent::MeshRenderer );
    teTransformSetLocalPosition( sceneView.translateGizmoGo.index, Vec3( 2, 0, 0 ) );
    teTransformSetLocalScale( sceneView.translateGizmoGo.index, 0.25f );
    teMeshRendererSetMesh( sceneView.translateGizmoGo.index, &sceneView.translateGizmoMesh );
    teMeshRendererSetMaterial( sceneView.translateGizmoGo.index, sceneView.greenMaterial, 0 );
    teMeshRendererSetMaterial( sceneView.translateGizmoGo.index, sceneView.blueMaterial, 1 );
    teMeshRendererSetMaterial( sceneView.translateGizmoGo.index, sceneView.redMaterial, 2 );

    sceneView.scene = teCreateScene( 2048 );
    teFinalizeMeshBuffers();

    teSceneAdd( sceneView.scene, sceneView.camera3d.index );
    teSceneAdd( sceneView.scene, sceneView.translateGizmoGo.index );
    teSceneAdd( sceneView.scene, sceneView.cubeGo.index );
    teSceneSetupDirectionalLight( sceneView.scene, Vec3( 1, 1, 1 ), Vec3( sceneView.lightDir[ 0 ], sceneView.lightDir[ 1 ], sceneView.lightDir[ 2 ] ).Normalized() );

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize.x = (float)width * uiScale;
    io.DisplaySize.y = (float)height * uiScale;
    //io.DisplayFramebufferScale = ImVec2( 2, 2 );

    IMGUI_CHECKVERSION();
    
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.FontScaleDpi = 2.0f;
    style.ScaleAllSizes( 2 );

    sceneView.fontTex = sceneView.gliderTex;
    sceneView.flipSprites = flipSprites;

    io.BackendRendererUserData = &imguiImpl;
    io.BackendRendererName = "imgui_impl";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;

    for (unsigned i = 0; i < MaxSceneGameObjects; ++i)
    {
        sceneView.entityNames[ i ] = (char*)calloc( 100, sizeof( char ) );
        sceneView.entityTargets[ i ] = (char*)calloc( 25, sizeof( char ) );
    }

    if (unlitVsFile.data) free( unlitVsFile.data );
    if (unlitPsFile.data) free( unlitPsFile.data );
    if (standardVsFile.data) free( standardVsFile.data );
    if (standardPsFile.data) free( standardPsFile.data );
    if (depthNormalsVsFile.data) free( depthNormalsVsFile.data );
    if (depthNormalsPsFile.data) free( depthNormalsPsFile.data );
    if (lightCullFile.data) free( lightCullFile.data );
}

unsigned SceneViewGetCameraIndex()
{
    return sceneView.camera3d.index;
}

void AddGridLines( float gridStep )
{
    for (int l = 0; l < 100; ++l)
    {
        sceneView.lineBuffer[ l ] = Vec3( 0, 0, 0 );
    }

    unsigned i = 0;

    for (int x = 0; x < 21; ++x)
    {
        sceneView.lineBuffer[ i * 2 + 0 ] = Vec3( x * gridStep - gridStep * 10, 0, 0 );
        sceneView.lineBuffer[ i * 2 + 1 ] = Vec3( x * gridStep - gridStep * 10, 0, 20 * gridStep );
        ++i;
    }

    for (int z = 0; z < 21; ++z)
    {
        sceneView.lineBuffer[ i * 2 + 0 ] = Vec3( 0 - gridStep * 10, 0, z * gridStep );
        sceneView.lineBuffer[ i * 2 + 1 ] = Vec3( 20 * gridStep - gridStep * 10, 0, z * gridStep );
        ++i;
    }
}

void RenderSceneView( float gridStep )
{
    if (sceneView.gridStep != gridStep)
    {
        sceneView.gridStep = gridStep;
        AddGridLines( gridStep );
        teRendererUpdateLineBuffer( sceneView.unlitShader, sceneView.lineBuffer, 100 );
    }
    
    teBeginFrame();
    ImGui::NewFrame();

    Vec3 dirLightShadowCasterPosition( 0, 45, 0 );
    teSceneRender( sceneView.scene, &sceneView.skyboxShader, &sceneView.skyTex, &sceneView.cubeMesh, sceneView.momentsShader, dirLightShadowCasterPosition, sceneView.depthNormalsShader, sceneView.lightCullShader );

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

    teDrawQuad( sceneView.fullscreenShader, teCameraGetColorTexture( sceneView.camera3d.index ), shaderParams, teBlendMode::Off );

    for (unsigned i = 0; i < MaxSceneGameObjects; ++i)
    {
        unsigned goIndex = teSceneGetGameObjectIndex( sceneView.scene, i );

        if (goIndex != 0 && goIndex != sceneView.translateGizmoGo.index && goIndex != sceneView.camera3d.index && ((teGameObjectGetComponents( goIndex ) & teComponent::PointLight) ||
                                                                                                                   (teGameObjectGetComponents( goIndex ) & teComponent::SpotLight)))
        {
            Vec3 screenPoint;
            bool isFront = teCameraGetScreenPoint( sceneView.camera3d.index, teTransformGetLocalPosition( goIndex ), (float)sceneView.width, (float)sceneView.height, screenPoint );

            if (isFront)
            {
                float* color = nullptr;

                if (teGameObjectGetComponents( goIndex ) & teComponent::PointLight)
                {
                    color = tePointLightAccessColor( goIndex );
                }
                
                if (teGameObjectGetComponents( goIndex ) & teComponent::SpotLight)
                {
                    color = teSpotLightAccessColor( goIndex );
                }

                const float distance = (teTransformGetLocalPosition( sceneView.camera3d.index ) - teTransformGetLocalPosition( goIndex ) ).Length();
                const float lerpDistance = 10;
                float opacity = 1;
                
                if (distance < lerpDistance)
                {
                    opacity = distance / lerpDistance;
                }

                float x = screenPoint.x;
                float y = sceneView.height - screenPoint.y;
                shaderParams.tilesXY[ 0 ] = 0.1f; // 2 is full screen
                shaderParams.tilesXY[ 1 ] = sceneView.flipSprites ? -0.2f : 0.2f;
                shaderParams.tilesXY[ 2 ] = (x / sceneView.width) * 2 - 1; // -1 is left
                shaderParams.tilesXY[ 3 ] = (y / sceneView.height) * 2 - 1;
                shaderParams.tint[ 0 ] = color[ 0 ];
                shaderParams.tint[ 1 ] = color[ 1 ];
                shaderParams.tint[ 2 ] = color[ 2 ];
                shaderParams.tint[ 3 ] = opacity;
                teDrawQuad( sceneView.fullscreenShader, sceneView.lightTex, shaderParams, teBlendMode::Alpha );
            }
        }
    }

    shaderParams.tilesXY[ 0 ] = 4.0f;
    shaderParams.tilesXY[ 1 ] = 4.0f;
    shaderParams.tint[ 0 ] = 1.0f;
    shaderParams.tint[ 1 ] = 1.0f;
    shaderParams.tint[ 2 ] = 1.0f;
    shaderParams.tint[ 3 ] = 1.0f;
    //teDrawQuad( fullscreenAdditiveShader, bloomTarget, shaderParams, teBlendMode::Additive );

    if (ImGui::BeginMainMenuBar())
    {
        if (ImGui::BeginMenu( "File" ))
        {
            if (ImGui::MenuItem( "Load Scene", nullptr, nullptr ))
            {
                sceneView.openFilePath[ 0 ] = 0;
                GetOpenPath( sceneView.openFilePath, "usda" );
                if (sceneView.openFilePath[ 0 ] != 0)
                {
                    LoadUsdScene( sceneView.scene, sceneView.openFilePath, sceneView.entityTypes, sceneView.entityNames, sceneView.entityTargets );
                    teFinalizeMeshBuffers();
                }
            }

            if (ImGui::MenuItem( "Save Scene", nullptr, nullptr ))
            {
                sceneView.openFilePath[ 0 ] = 0;
                GetSavePath( sceneView.openFilePath, "usda" );
                if (sceneView.openFilePath[ 0 ] != 0)
                {
                    SaveUsdScene( sceneView.scene, sceneView.openFilePath, sceneView.entityTypes, sceneView.entityNames, sceneView.entityTargets );
                }
            }

            if (ImGui::MenuItem( "Export Scene", nullptr, nullptr ))
            {
                sceneView.openFilePath[ 0 ] = 0;
                GetSavePath( sceneView.openFilePath, "tscene" );
                if (sceneView.openFilePath[ 0 ] != 0)
                {
                    ExportGameScene( sceneView.openFilePath );
                }
            }
            ImGui::EndMenu();
        }

        ImGui::EndMainMenuBar();
    }

    if (ImGui::Begin( "Hierarchy" ))
    {
        if (ImGui::Button( "Add Game object" ))
        {
            teGameObject go = teCreateGameObject( "gameobject", teComponent::Transform );

            teSceneAdd( sceneView.scene, go.index );
        }

        ImGui::Text( "Game objects:" );

        unsigned goCount = MaxSceneGameObjects;

        for (unsigned i = 0; i < goCount; ++i)
        {
            unsigned goIndex = teSceneGetGameObjectIndex( sceneView.scene, i );
            
            if (goIndex != 0 && goIndex != sceneView.translateGizmoGo.index && goIndex != sceneView.camera3d.index)
            {
                ImGui::PushID( i );

                if (ImGui::Selectable( teGameObjectGetName( goIndex ), selectedGoIndex == goIndex ))
                {
                    selectedGoIndex = goIndex;
                    teMeshRendererSetEnabled( sceneView.translateGizmoGo.index, true );
                    teTransformSetLocalPosition( sceneView.translateGizmoGo.index, teTransformGetLocalPosition( selectedGoIndex ) );
                }

                ImGui::PopID();
            }
        }
    }

    ImGui::End();

    if (ImGui::Begin( "Inspector" ))
    {
        // FIXME selectedMaterialIndex is never set.
        if (sceneView.selectedMaterialIndex != -1 && selectedGoIndex == EditorCameraGoIndex)
        {
            ImGui::Text( "Material %d", sceneView.selectedMaterialIndex );
            ImGui::Separator();
            float f = 0.0f;
            ImGui::SliderFloat( "specular", &f, 0.0f, 1.0f, "%.3f" );
            float r = 0.0f;
            ImGui::SliderFloat( "roughness", &r, 0.0f, 1.0f, "%.3f" );
            ImGui::Text( "albedo map" );
            ImGui::Image( 0, ImVec2( 128, 128 ) );
            ImGui::Text( "normal map" );
            ImGui::Image( 0, ImVec2( 128, 128 ) );
        }
        else if (selectedGoIndex != sceneView.translateGizmoGo.index && selectedGoIndex != sceneView.camera3d.index)
        {
            ImGui::InputText( "name", teGameObjectGetName( selectedGoIndex ), 100 );
         
            if (ImGui::CollapsingHeader( "Transform" ))
            {
                const bool positionChanged = ImGui::InputFloat3( "position", (float*)teTransformAccessLocalPosition( selectedGoIndex ), "%.3f" );
                if (positionChanged)
                {
                    teTransformSetLocalPosition( sceneView.translateGizmoGo.index, teTransformGetLocalPosition( selectedGoIndex ) );
                }
                
                ImGui::InputFloat( "scale", teTransformAccessLocalScale( selectedGoIndex ), 0, 0, "%.3f", ImGuiInputTextFlags_CharsScientific );
            }

            if (teGameObjectGetComponents( selectedGoIndex ) & teComponent::MeshRenderer)
            {
                if (ImGui::CollapsingHeader( "Mesh Renderer" ))
                {
                    ImGui::Text( "path" ); // TODO: tooltip shows full path, without tooltip shows only file name.
                    ImGui::SameLine();
                    
                    if (ImGui::Button( "Load" ))
                    {
                        sceneView.openFilePath[ 0 ] = 0;
                        char absolutePath[ 280 ] = {};
                        GetOpenPath( absolutePath, "t3d" );
                        char* pos = strstr( absolutePath, "assets" );
                        if (pos)
                        {
                            strcpy( sceneView.openFilePath, pos );
                            for (unsigned i = 0; i < strlen( sceneView.openFilePath ); ++i)
                            {
                                if (sceneView.openFilePath[ i ] == '\\')
                                {
                                    sceneView.openFilePath[ i ] = '/';
                                }
                            }
                        }
                        else if (sceneView.openFilePath[ 0 ] != 0)
                        {
                            printf( "Opened file must be inside build/assets!\n" );
                        }

                        if (sceneView.openFilePath[ 0 ] != 0)
                        {
                            teFile meshFile = teLoadFile( sceneView.openFilePath );

                            teMesh* mesh = new teMesh; // TODO: better place to store the created meshes than the heap.
                            *mesh = teLoadMesh( meshFile );
                            teFinalizeMeshBuffers();
                            teMeshRendererSetMesh( selectedGoIndex, mesh );
                            
                            for (unsigned i = 0; i < teMeshGetSubMeshCount( mesh ); ++i)
                            {
                                teMeshRendererSetMaterial( selectedGoIndex, sceneView.standardMaterial, i );
                            }
                        }
                    }
                    
                    teMesh* mesh = teMeshRendererGetMesh( selectedGoIndex );
                    
                    for (unsigned i = 0; i < teMeshGetSubMeshCount( mesh ); ++i)
                    {
                        ImGui::Text( "%s", teMeshGetSubMeshName( *mesh, i ) );
                        ImGui::SameLine();
                        ImGui::Text( "|" );
                        ImGui::SameLine();

                        static unsigned itemSelectedIdx = 0;
                        ImGui::PushID( i );
                        const teMaterial& mat = teMeshRendererGetMaterial( selectedGoIndex, i );

                        if (ImGui::BeginCombo( "material", mat.name, 0 ))
                        {
                            for (unsigned n = 0; n < sceneView.materialCount; ++n)
                            {
                                const bool isSelected = (itemSelectedIdx == n);

                                if (ImGui::Selectable( sceneView.materials[ n ].name, itemSelectedIdx == n ))
                                {
                                    itemSelectedIdx = n;
                                    teMeshRendererSetMaterial( selectedGoIndex, sceneView.materials[ n ], i );
                                }

                                if (isSelected)
                                {
                                    ImGui::SetItemDefaultFocus();
                                }
                            }
                            ImGui::EndCombo();
                        }

                        ImGui::PopID();
                    }
                }
            }

            if (teGameObjectGetComponents( selectedGoIndex ) & teComponent::PointLight)
            {
                if (ImGui::CollapsingHeader( "Point Light" ))
                {
                    ImGui::InputFloat( "radius", tePointLightAccessRadius( selectedGoIndex ), 0, 0, "%.3f", ImGuiInputTextFlags_CharsScientific );

                    ImGui::Text( "color" );
                    ImGui::ColorEdit3("Color", tePointLightAccessColor( selectedGoIndex ) );

                    ImGui::InputFloat( "intensity", tePointLightAccessIntensity( selectedGoIndex ), 0, 0, "%.3f", ImGuiInputTextFlags_CharsScientific );
                    float intensity = *tePointLightAccessIntensity( selectedGoIndex );

                    tePointLightSetParams( selectedGoIndex, *tePointLightAccessRadius( selectedGoIndex ), Vec3( tePointLightAccessColor( selectedGoIndex )[ 0 ], tePointLightAccessColor( selectedGoIndex )[ 1 ], tePointLightAccessColor( selectedGoIndex )[ 2 ] ), intensity );
                }
            }

            if (teGameObjectGetComponents( selectedGoIndex ) & teComponent::SpotLight)
            {
                if (ImGui::CollapsingHeader( "Spot Light" ))
                {
                    ImGui::InputFloat( "radius", teSpotLightAccessRadius( selectedGoIndex ), 0, 0, "%.3f", ImGuiInputTextFlags_CharsScientific );

                    ImGui::Text( "color" );
                    ImGui::ColorEdit3( "Color", teSpotLightAccessColor( selectedGoIndex ) );

                    ImGui::InputFloat( "cone angle", teSpotLightAccessConeAngle( selectedGoIndex ), 0, 0, "%.3f", ImGuiInputTextFlags_CharsScientific );

                    Vec3 color = Vec3( teSpotLightAccessColor( selectedGoIndex )[ 0 ], teSpotLightAccessColor( selectedGoIndex )[ 1 ], teSpotLightAccessColor( selectedGoIndex )[ 2 ] );
                    Vec3 dir = { 0, 0, 1 };
                    Vec3 pos = teTransformGetLocalPosition( selectedGoIndex );
                    teSpotLightSetParams( selectedGoIndex, pos, color, *teSpotLightAccessConeAngle( selectedGoIndex ), dir, 2.0f );
                }
            }

            const char* pointLight = "PointLight";
            const char* none = "None";
            const char* meshRenderer = "MeshRenderer";
            const char* spotLight = "SpotLight";
            const char* items[ 4 ];
            items[ 0 ] = none;
            bool mr = (teGameObjectGetComponents( selectedGoIndex ) & teComponent::MeshRenderer);
            bool pl = (teGameObjectGetComponents( selectedGoIndex ) & teComponent::PointLight);
            bool sl = (teGameObjectGetComponents( selectedGoIndex ) & teComponent::SpotLight);
            int itemIndex = 1;
            if (!mr)
            {
                items[ itemIndex++ ] = meshRenderer;
            }
            if (!pl)
            {
                items[ itemIndex++ ] = pointLight;
            }
            if (!sl)
            {
                items[ itemIndex++ ] = spotLight;
            }

            ImGui::Separator();
            static int selectedItem = 0;
            bool check = ImGui::Combo( "Add Component", &selectedItem, items, itemIndex );
            if (check)
            {
                if (items[ selectedItem ] == meshRenderer)
                {
                    teGameObjectAddComponent( selectedGoIndex, teComponent::MeshRenderer );
                }
                else if (items[ selectedItem ] == pointLight)
                {
                    teGameObjectAddComponent( selectedGoIndex, teComponent::PointLight );
                    tePointLightSetParams( selectedGoIndex, 2, Vec3( 1, 1, 1 ), 1.0f );
                }
                else if (items[ selectedItem ] == spotLight)
                {
                    teGameObjectAddComponent( selectedGoIndex, teComponent::SpotLight );
                    Vec3 pos = teTransformGetLocalPosition( selectedGoIndex );
                    Vec3 dir = { 0, 0, 1 };
                    teSpotLightSetParams( selectedGoIndex, pos, Vec3( 1, 1, 1 ), 45.0f, dir, 2.0f );
                }

                selectedItem = 0;
            }

            ImGui::SeparatorText( "Entity" );
            ImGui::PushID( selectedGoIndex );
            ImGui::InputText( "name", sceneView.entityNames[ selectedGoIndex ], 100 );
            ImGui::PopID();
            int& type = sceneView.entityTypes[ selectedGoIndex ];
            const char* types[ 4 ] = { "None", "Door", "Button", "Player Start" };
            /*bool check2 =*/ ImGui::Combo("Type", &type, types, 4);

            //if (check2)
            {
                if (type == EntityButton)
                {
                    ImGui::InputText( "target", sceneView.entityTargets[ selectedGoIndex ], 25 );
                }
            }
        }
        else
        {
            ImGui::Text( "Sunlight direction" );
            const bool dirChanged = ImGui::InputFloat3( "##dir", sceneView.lightDir, "%.3f" );

            if (dirChanged)
            {
                teSceneSetupDirectionalLight( sceneView.scene, Vec3( sceneView.lightColor[ 0 ], sceneView.lightColor[ 1 ], sceneView.lightColor[ 2 ] ), Vec3( sceneView.lightDir[ 0 ], sceneView.lightDir[ 1 ], sceneView.lightDir[ 2 ] ).Normalized() );
            }

            ImGui::Text( "Sunlight color" );
            const bool colorChanged = ImGui::ColorEdit3( "Color", sceneView.lightColor );

            if (colorChanged)
            {
                teSceneSetupDirectionalLight( sceneView.scene, Vec3( sceneView.lightColor[ 0 ], sceneView.lightColor[ 1 ], sceneView.lightColor[ 2 ] ), Vec3( sceneView.lightDir[ 0 ], sceneView.lightDir[ 1 ], sceneView.lightDir[ 2 ] ).Normalized() );
            }

            ImGui::Text( "Grid: %d", (int)gridStep );
        }
    }

    ImGui::End();

    if (ImGui::Begin( "Assets" ))
    {
        static bool meshList = true;
        static bool materialList = false;
        
        ImGui::BeginGroup();
        ImGui::Text( "Materials" );
        ImGui::Text( "Meshes" );
        ImGui::Text( "Textures" );
        ImGui::EndGroup();
        ImGui::SameLine();

        if (meshList)
        {
            ImGuiWindowFlags window_flags = ImGuiWindowFlags_None;
            ImGui::PushStyleVar( ImGuiStyleVar_ChildRounding, 5.0f );
            ImGui::BeginChild( "ChildR", ImVec2( 0, 160 ), ImGuiChildFlags_Borders, window_flags );

            if (ImGui::BeginTable( "split", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_NoSavedSettings))
            {
                for (unsigned i = 0; i < gLoadedMeshCount; ++i)
                {
                    ImGui::TableNextColumn();

                    if (ImGui::Button( gLoadedMeshes[ i ].file.path, ImVec2( -FLT_MIN, 0.0f ) ))
                    {
                        teGameObject go = teCreateGameObject( "gameobject", teComponent::Transform );
                        teGameObjectAddComponent( go.index, teComponent::MeshRenderer );
                        teMeshRendererSetMesh( go.index, &gLoadedMeshes[ i ].mesh );

                        Vec3 cameraPos = teTransformGetLocalPosition( EditorCameraGoIndex );
                        Vec3 cameraDir = teTransformGetViewDirection( EditorCameraGoIndex ) * -4;

                        teTransformSetLocalPosition( go.index, cameraPos + cameraDir );
                        
                        teSceneAdd( sceneView.scene, go.index );
                    }
                }

                ImGui::EndTable();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }

        {
            
            if (materialList)
            {
                ImGuiWindowFlags window_flags = ImGuiWindowFlags_None;
                ImGui::PushStyleVar( ImGuiStyleVar_ChildRounding, 5.0f );
                ImGui::BeginChild( "ChildR", ImVec2( 0, 160 ), ImGuiChildFlags_Borders, window_flags );

                if (ImGui::BeginTable( "split", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_NoSavedSettings))
                {
                    for (unsigned i = 0; i < sceneView.materialCount; ++i)
                    {
                        ImGui::TableNextColumn();

                        if (ImGui::Button( sceneView.materials[ i ].name, ImVec2( -FLT_MIN, 0.0f ) ))
                        {
                            // FIXME: allow enabling the following line
                            //sceneView.selectedMaterialIndex = i;
                            selectedGoIndex = EditorCameraGoIndex;
                        }
                    }

                    ImGui::EndTable();
                }
                ImGui::EndChild();
                ImGui::PopStyleVar();
            }
            
            if (ImGui::Button( "Shader Reload" ))
            {
                teHotReload();
            }

            ImGui::SameLine();
            ImGui::Text( "draw calls: %d, frame GPU time: %.2f ms", (int)teRendererGetStat( teStat::DrawCalls ), teRendererGetStat( teStat::FrameGpuTimeMs ) );
        }
    }

    ImGui::End();

    //ImGui::ShowDemoWindow();

    ImGui::Render();

    RenderImGUIDrawData( sceneView.uiShader, sceneView.fontTex );
    teEndSwapchainRendering();

    if (imguiImpl.fontTexUpdate.index != -1)
    {
        teFile nullFile2;
        memcpy( nullFile2.path, "tempFontTex", strlen( "tempFontTex" ) );
        sceneView.fontTex = teLoadTexture( nullFile2, 0, imguiImpl.fontTexUpdate.pixels, imguiImpl.fontTexUpdate.width, imguiImpl.fontTexUpdate.height, teTextureFormat::RGBA_sRGB );
        free( imguiImpl.fontTexUpdate.pixels );
        imguiImpl.fontTexUpdate.pixels = nullptr;
        imguiImpl.fontTexUpdate.index = -1;
    }

    teEndFrame();
}

void RotateEditorCamera( float x, float y )
{
    teTransformOffsetRotate( sceneView.camera3d.index, Vec3( 0, 1, 0 ), -x / 20 );
    teTransformOffsetRotate( sceneView.camera3d.index, Vec3( 1, 0, 0 ), -y / 20 );
}

void MoveEditorCamera( float right, float up, float forward )
{
    teTransformMoveForward( sceneView.camera3d.index, forward, false, false, false );
    teTransformMoveUp( sceneView.camera3d.index, up );
    teTransformMoveRight( sceneView.camera3d.index, right );
}
