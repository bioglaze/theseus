#include "gameobject.h"
#include "material.h"
#include "mesh.h"
#include "light.h"
#include "quaternion.h"
#include "scene.h"
#include "transform.h"
#include "vec3.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "game.h"

unsigned GetTranslateGizmoGoIndex();
teMaterial& GetMaterial( const char* name );

teMesh* GetLoadedMesh( const char* path );

void ReadSceneArraySizes( FILE* file, unsigned& outGoCount, unsigned& outMeshCount )
{
    outGoCount = 0;
    outMeshCount = 0;

    char line[ 512 ];
    
    while (fgets( line, sizeof( line ), file ))
    {
        char input[ 255 ];
        sscanf( line, "%254s", input );
        //printf("input: %s\n", input);
        
        if (strstr( line, "def Xform" ))
        {
            ++outGoCount;
        }
        else if (strstr( line, "def SphereLight" ))
        {
        }
        else if (strstr( line, "#usda 1.0" ))
        {
        }
        else if (strstr( line, "string mesh" ))
        {
            ++outMeshCount;
        }
    }

    // Prevent malloc'ing 0 bytes
    if (outGoCount == 0)
    {
        outGoCount = 1;
    }
    if (outMeshCount == 0)
    {
        outMeshCount = 1;
    }
}

void LoadUsdScene( teScene& scene, const char* path, int outEntityTypes[], char* outEntityNames[], char* outEntityTargets[] )
{
    FILE* file = fopen( path, "rb" );
    if (!file)
    {
        printf( "Unable to open file %s for reading!\n", path );
        return;
    }
    
    unsigned sceneGoCount = 0;
    unsigned sceneMeshCount = 0;
    ReadSceneArraySizes( file, sceneGoCount, sceneMeshCount );
    teGameObject* sceneGos = (teGameObject*)malloc( sceneGoCount * sizeof( teGameObject ) );

    fseek( file, 0, 0 );

    char line[ 512 ];

    unsigned goIndex = 0;

    bool currentLightIsPointLight = false;
    bool currentLightIsSpotLight = false;

    float intensity = 1.0f;
    
    while (fgets( line, sizeof( line ), file ))
    {
        char input[ 255 ];
        sscanf( line, "%254s", input );

        if (strstr( line, "def Xform" ))
        {
            sceneGos[ goIndex ] = teCreateGameObject( "gameobject", teComponent::Transform );
            ++goIndex;

            currentLightIsPointLight = false;
            currentLightIsSpotLight = false;
        }
        else if (strstr( line, "def SphereLight" ))
        {
            assert( goIndex != 0 );

            teGameObjectAddComponent( sceneGos[ goIndex - 1 ].index, teComponent::PointLight );
            tePointLightSetParams( sceneGos[ goIndex - 1 ].index, 2, Vec3( 1, 1, 1 ), intensity );
            currentLightIsPointLight = true;
            currentLightIsSpotLight = false;
        }
        else if (strstr( line, "def SpotLight" ))
        {
            assert( goIndex != 0 );

            teGameObjectAddComponent( sceneGos[ goIndex - 1 ].index, teComponent::SpotLight );
            currentLightIsPointLight = false;
            currentLightIsSpotLight = true;
        }
        else if (strstr( line, "color3f" ))
        {
            assert( goIndex != 0 );

            Vec3 color = Vec3( 1, 1, 1 );
            char skip1[ 255 ] = {};
            char skip2[ 255 ] = {};
            char skip3[ 255 ] = {};
            sscanf( line, "%254s %254s %254s (%f, %f, %f)", skip1, skip2, skip3, &color.x, &color.y, &color.z );

            if (currentLightIsPointLight)
            {
                tePointLightSetParams( sceneGos[ goIndex - 1 ].index, 2, color, intensity );
            }

            if (currentLightIsSpotLight)
            {
                Vec3 pos = teTransformGetLocalPosition( sceneGos[ goIndex - 1 ].index );
                float coneAngle = 25.0f * 3.14159f / 180.0f;
                Vec3 direction;
                float falloff = 3.0f;
                teSpotLightSetParams( sceneGos[ goIndex - 1 ].index, pos, color, coneAngle, direction, falloff );
            }
        }
        else if (strstr( line, "float inputs:intensity =" ))
        {
            assert( goIndex != 0 );

            char skip1[ 255 ] = {};
            char skip2[ 255 ] = {};
            char skip3[ 255 ] = {};
            sscanf( line, "%254s %254s %254s %f)", skip1, skip2, skip3, &intensity );

            if (currentLightIsPointLight)
            {
                *tePointLightAccessIntensity( sceneGos[ goIndex - 1 ].index ) = intensity;
            }

            if (currentLightIsSpotLight)
            {
                *teSpotLightAccessIntensity( sceneGos[ goIndex - 1 ].index ) = intensity;
            }
        }
        else if (strstr( line, "float inputs:radius =" ))
        {
            assert( goIndex != 0 );

            float radius = 1.0f;
            char skip1[ 255 ] = {};
            char skip2[ 255 ] = {};
            char skip3[ 255 ] = {};
            sscanf( line, "%254s %254s %254s %f)", skip1, skip2, skip3, &radius );
            
            if (currentLightIsPointLight)
            {
                *tePointLightAccessRadius( sceneGos[ goIndex - 1 ].index ) = radius;
            }

            if (currentLightIsSpotLight)
            {
                *teSpotLightAccessRadius( sceneGos[ goIndex - 1 ].index ) = radius;
            }
        }
        else if (strstr( line, "float coneAngle =" ))
        {
            assert( goIndex != 0 );

            float coneAngle = 45.0f;
            char skip1[ 255 ] = {};
            char skip2[ 255 ] = {};
            char skip3[ 255 ] = {};
            sscanf( line, "%254s %254s %254s %f)", skip1, skip2, skip3, &coneAngle );

            if (currentLightIsSpotLight)
            {
                *teSpotLightAccessConeAngle( sceneGos[ goIndex - 1 ].index ) = coneAngle;
            }
        }
        else if (strstr( line, "#usda 1.0" ))
        {
        }
        else if (strstr( line, "string name" )) // for example: string name = "gameObject"
        {
            assert( goIndex != 0 );

            char a[ 256 ] = {};
            char b[ 256 ] = {};
            char c[ 256 ] = {};
            char name[ 256 ] = {};
            sscanf( line, "%254s %254s %254s \"%[^\"\t\n]", a, b, c, name );
            
            teGameObjectSetName( sceneGos[ goIndex - 1 ].index, name );
        }
        else if (strstr( line, "string entityName" ))
        {
            assert( goIndex != 0 );

            char a[ 256 ] = {};
            char b[ 256 ] = {};
            char c[ 256 ] = {};
            char entityName[ 256 ] = {};
            sscanf( line, "%254s %254s %254s \"%254s", a, b, c, entityName );
            size_t len = strlen( entityName );
            if (len == 0)
            {
                len = 1;
            }

            assert( len < 100 );
            entityName[ len - 1 ] = 0;
            strcpy( outEntityNames[ sceneGos[ goIndex - 1 ].index ], entityName );
        }
        else if (strstr( line, "string entityTarget" ))
        {
            assert( goIndex != 0 );

            char a[ 256 ] = {};
            char b[ 256 ] = {};
            char c[ 256 ] = {};
            char entityTarget[ 256 ] = {};
            sscanf( line, "%254s %254s %254s \"%254s", a, b, c, entityTarget );
            size_t len = strlen( entityTarget );
            if (len == 0)
            {
                len = 1;
            }

            assert( len <= 25 );
            entityTarget[ len - 1 ] = 0;
            strcpy( outEntityTargets[ sceneGos[ goIndex - 1 ].index ], entityTarget );
        }
        else if (strstr( line, "string entityType" ))
        {
            assert( goIndex != 0 );

            char a[ 256 ] = {};
            char b[ 256 ] = {};
            char c[ 256 ] = {};
            char entityType[ 256 ] = {};
            sscanf( line, "%254s %254s %254s \"%254s", a, b, c, entityType );
            size_t len = strlen( entityType );
            if (len == 0)
            {
                len = 1;
            }

            entityType[ len - 1 ] = 0;

            if (strcmp( entityType, "none" ) == 0)
            {
                outEntityTypes[ sceneGos[ goIndex - 1 ].index ] = EntityNone;
            }
            else if (strcmp( entityType, "door" ) == 0)
            {
                outEntityTypes[ sceneGos[ goIndex - 1 ].index ] = EntityDoor;
            }
            else if (strcmp( entityType, "button" ) == 0)
            {
                outEntityTypes[ sceneGos[ goIndex - 1 ].index ] = EntityButton;
            }
            else if (strcmp( entityType, "start" ) == 0)
            {
                outEntityTypes[ sceneGos[ goIndex - 1 ].index ] = EntityStart;
            }
            else
            {
                printf( "Unknown entity type %s\n", entityType );
            }
        }
        else if (strstr( line, "string mesh" ))
        {
            assert( goIndex != 0 );

            char a[ 256 ] = {};
            char b[ 256 ] = {};
            char c[ 256 ] = {};
            char meshPath[ 256 ] = {};
            sscanf( line, "%254s %254s %254s \"%254s", a, b, c, meshPath );
            size_t len = strlen( meshPath );
            if (len == 0)
            {
                len = 1;
            }

            meshPath[ len - 1 ] = 0;
            teGameObjectAddComponent( sceneGos[ goIndex - 1 ].index, teComponent::MeshRenderer );

            teMeshRendererSetMesh( sceneGos[ goIndex - 1 ].index, GetLoadedMesh( meshPath ) );
        }
        else if (strstr( line, "string material" ))
        {
            assert( goIndex != 0 );

            char a[ 256 ] = {};
            char b[ 256 ] = {};
            char c[ 256 ] = {};
            char name[ 256 ] = {};
            sscanf( line, "%254s %254s %254s \"%254s", a, b, c, name );
            const char* matEnd = strstr( line, "material" ) + strlen( "material" );
            int matIndex = 0;
            sscanf( matEnd, "%d", &matIndex );
            size_t len = strlen( name );
            if (len == 0)
            {
                len = 1;
            }

            name[ len - 1 ] = 0;
            if (matIndex < teMeshGetSubMeshCount( teMeshRendererGetMesh( sceneGos[ goIndex - 1 ].index ) ))
            {
                teMeshRendererSetMaterial( sceneGos[ goIndex - 1 ].index, GetMaterial( name ), matIndex );
            }
            else
            {
                printf( "Material index is larger than submesh count!\n" );
            }
        }
        else if (strstr( line, "xformOp:translate" ))
        {
            assert( goIndex != 0 );

            Vec3 pos;
            char skip1[ 255 ] = {};
            char skip2[ 255 ] = {};
            char skip3[ 255 ] = {};
            sscanf( line, "%254s %254s %254s (%f, %f, %f)", skip1, skip2, skip3, &pos.x, &pos.y, &pos.z );
            teTransformSetLocalPosition( sceneGos[ goIndex - 1 ].index, pos );
        }
        else if (strstr( line, "xformOp:scale" ))
        {
            assert( goIndex != 0 );

            Vec3 scale;
            char skip1[ 255 ] = {};
            char skip2[ 255 ] = {};
            char skip3[ 255 ] = {};
            sscanf( line, "%254s %254s %254s (%f, %f, %f)", skip1, skip2, skip3, &scale.x, &scale.y, &scale.z );
            teTransformSetLocalScale( sceneGos[ goIndex - 1 ].index, scale.x );
        }
        else if (strstr( line, "xformOp:rotateXYZ" ))
        {
            assert( goIndex != 0 );

            Vec3 euler;
            char skip1[ 255 ] = {};
            char skip2[ 255 ] = {};
            char skip3[ 255 ] = {};
            sscanf( line, "%254s %254s %254s (%f, %f, %f)", skip1, skip2, skip3, &euler.x, &euler.y, &euler.z );

            Quaternion rotation;
            rotation.FromEuler( euler );
            teTransformSetLocalRotation( sceneGos[ goIndex - 1 ].index, rotation );
        }
    }

    fclose( file );
    
    for (unsigned i = 0; i < sceneGoCount; ++i)
    {
        teSceneAdd( scene, sceneGos[ i ].index );
    }
}

void SaveUsdScene( const teScene& scene, const char* path, int entityTypes[], char* entityNames[], char* entityTargets[] )
{
    FILE* outFile = fopen( path, "wb" );
    if (!outFile)
    {
        printf( "Unable to open file %s for writing!\n", path );
        return;
    }

    fprintf( outFile, "#usda 1.0\n(\n    upAxis = \"Y\"\n    metersPerUnit = 1\n)\n\n" );

    for (unsigned go = 0; go < MaxSceneGameObjects; ++go)
    {
        unsigned sceneGo = teSceneGetGameObjectIndex( scene, go );

        if (sceneGo == 0 || sceneGo == 1 || sceneGo == GetTranslateGizmoGoIndex()) // 0 = unused, 1 = editor camera
        {
            continue;
        }

        fprintf( outFile, "def Xform \"transform%u\"\n{\n", sceneGo );

        Vec3 position = teTransformGetLocalPosition( sceneGo );
        fprintf( outFile, "    double3 xformOp:translate = (%f, %f, %f)\n", position.x, position.y, position.z );

        Quaternion rotation = teTransformGetLocalRotation( sceneGo );
        rotation.Normalize();
        Vec3 rotationEuler = rotation.GetEuler();
        fprintf( outFile, "    float3 xformOp:rotateXYZ = (%f, %f, %f)\n", rotationEuler.x, rotationEuler.y, rotationEuler.z );

        float* scale = teTransformAccessLocalScale( sceneGo );
        fprintf( outFile, "    float3 xformOp:scale = (%f, %f, %f)\n", *scale, *scale, *scale );
        fprintf( outFile, "    string name = \"%s\"\n", teGameObjectGetName( sceneGo ) );
        fprintf( outFile, "    string entityName = \"%s\"\n", entityNames[ sceneGo ] );
        fprintf( outFile, "    string entityType = \"%s\"\n", EntityTypeToString( entityTypes[ sceneGo ] ) );
        fprintf( outFile, "    string entityTarget = \"%s\"\n", entityTargets[ sceneGo ] );

        if ((teGameObjectGetComponents( sceneGo ) & teComponent::MeshRenderer) != 0 && teMeshRendererGetMesh( sceneGo ))
        {
            fprintf( outFile, "    string mesh = \"%s\"\n", teMeshRendererGetMesh( sceneGo )->path );

            for (unsigned m = 0; m < teMeshGetSubMeshCount( teMeshRendererGetMesh( sceneGo ) ); ++m)
            {
                fprintf( outFile, "    string material%u = \"%s\"\n", m, teMeshRendererGetMaterial( sceneGo, m ).name );
            }
        }

        if ((teGameObjectGetComponents( sceneGo ) & teComponent::PointLight) != 0)
        {
            Vec3 lposition, color;
            float radius, intensity;
            tePointLightGetParams( sceneGo, lposition, radius, color, intensity );
            fprintf( outFile, "\n    def SphereLight \"Light\"\n    {\n" );
            fprintf( outFile, "        float inputs:intensity = %f\n", intensity );
            fprintf( outFile, "        color3f inputs:color = (%f, %f, %f)\n", color.x, color.y, color.z );
            fprintf( outFile, "        float inputs:radius = %f\n    }\n", radius );
        }

        if ((teGameObjectGetComponents( sceneGo ) & teComponent::SpotLight) != 0)
        {
            float* color = teSpotLightAccessColor( sceneGo );
            float intensity = *teSpotLightAccessIntensity( sceneGo );
            float coneAngleDeg = 45;//*teSpotLightAccessConeAngle( sceneGo ); // TODO: convert to degrees
            float coneSoftness = 0.2f;
            float cullingRadius = *teSpotLightAccessRadius( sceneGo );
            fprintf( outFile, "\n    def SpotLight \"Light\"\n    {\n" );
            fprintf( outFile, "        float intensity = %f\n", intensity );
            fprintf( outFile, "        color3f color = (%f, %f, %f)\n", color[ 0 ], color[ 1 ], color[ 2 ] );
            fprintf( outFile, "        float cullingRadius = %f\n", cullingRadius );
            fprintf( outFile, "        float coneAngle = %f\n", coneAngleDeg );
            fprintf( outFile, "        float coneSoftness = %f\n    }\n", coneSoftness );
        }

        const char transformEnd[] = { "}\n\n" };
        fprintf( outFile, "%s", transformEnd);
    }

    fclose( outFile );
}
