#include "light.h"
#include "buffer.h"
#include "matrix.h"
#include "shader.h"
#include "vec3.h"

void WaitPreviousFence();

unsigned gCurrentPointTilerIndex = 0;
unsigned gCurrentSpotTilerIndex = 0;

struct LightTiler
{
    static constexpr int TileRes = 16;
    static constexpr unsigned MaxLightsPerTile = 544; // If this is changed, update lightculler shader.
    static constexpr unsigned MaxLights = 2048;

    teBuffer lightIndexBuffer;
    teBuffer pointLightCenterAndRadiusBuffer;
    teBuffer pointLightColorBuffer;
    teBuffer pointLightCenterAndRadiusStagingBuffer;
    teBuffer pointLightColorStagingBuffer;

    teBuffer spotLightCenterAndRadiusBuffer;
    teBuffer spotLightColorBuffer;
    teBuffer spotLightCenterAndRadiusStagingBuffer;
    teBuffer spotLightColorStagingBuffer;
    teBuffer spotLightParamBuffer;
    teBuffer spotLightParamStagingBuffer;

    Vec4 pointLightCenterAndRadius[ MaxLights ];
    Vec4 pointLightColors[ MaxLights ]; // .w is intensity
    unsigned pointLightOwners[ LightTiler::MaxLights ];
    unsigned spotLightOwners[ LightTiler::MaxLights ];
    Vec4 spotLightCenterAndRadius[ MaxLights ];
    Vec4 spotLightColors[ MaxLights ]; // .w is intensity
    Vec4 spotLightParams[ MaxLights ]; // direction, cosine of cone angle.
} gLightTiler;

struct LightImpl
{
    unsigned tilerIndex = LightTiler::MaxLights;
    float coneAngleDegrees = 45.0f;
};

LightImpl pointLights[ 10000 ]; // 10000 is MaxGameObjects
LightImpl spotLights[ 10000 ]; // 10000 is MaxGameObjects

teBuffer GetPointLightCenterAndRadiusBuffer()
{
    return gLightTiler.pointLightCenterAndRadiusBuffer;
}

teBuffer GetPointLightColorBuffer()
{
    return gLightTiler.pointLightColorBuffer;
}

teBuffer GetSpotLightCenterAndRadiusBuffer()
{
    return gLightTiler.spotLightCenterAndRadiusBuffer;
}

teBuffer GetSpotLightParamBuffer()
{
    return gLightTiler.spotLightParamBuffer;
}

teBuffer GetSpotLightColorBuffer()
{
    return gLightTiler.spotLightColorBuffer;
}

teBuffer GetLightIndexBuffer()
{
    return gLightTiler.lightIndexBuffer;
}

void AddPointLight( unsigned index )
{
    if (gCurrentPointTilerIndex < LightTiler::MaxLights)
    {
        pointLights[ index ].tilerIndex = gCurrentPointTilerIndex;
        gLightTiler.pointLightOwners[ gCurrentPointTilerIndex ] = index;
        ++gCurrentPointTilerIndex;
    }
    else
    {
        tePrint( "AddPointLight: too many point lights, capped to %u!\n", LightTiler::MaxLights );
    }
}

void RemovePointLight( unsigned index )
{
    const unsigned removedSlot = pointLights[ index ].tilerIndex;

    if (removedSlot >= gCurrentPointTilerIndex)
    {
        return;
    }

    const unsigned lastSlot = --gCurrentPointTilerIndex;
    gLightTiler.pointLightCenterAndRadius[ removedSlot ] = gLightTiler.pointLightCenterAndRadius[ lastSlot ];
    gLightTiler.pointLightColors[ removedSlot ] = gLightTiler.pointLightColors[ lastSlot ];

    const unsigned movedGO = gLightTiler.pointLightOwners[ lastSlot ];
    pointLights[ movedGO ].tilerIndex = removedSlot;
    gLightTiler.pointLightOwners[ removedSlot ] = movedGO;

    pointLights[ index ].tilerIndex = LightTiler::MaxLights;
}

void AddSpotLight( unsigned index )
{
    if (gCurrentSpotTilerIndex < LightTiler::MaxLights)
    {
        spotLights[ index ].tilerIndex = gCurrentSpotTilerIndex;
        gLightTiler.spotLightOwners[ gCurrentSpotTilerIndex ] = index;
        ++gCurrentSpotTilerIndex;

        *teSpotLightAccessIntensity( index ) = 1.0f;
    }
    else
    {
        tePrint( "AddSpotLight: too many spot lights, capped to %u!\n", LightTiler::MaxLights );
    }
}

void RemoveSpotLight( unsigned index )
{
    const unsigned removedSlot = spotLights[ index ].tilerIndex;

    if (removedSlot >= gCurrentSpotTilerIndex)
    {
        return;
    }

    const unsigned lastSlot = --gCurrentSpotTilerIndex;
    gLightTiler.spotLightCenterAndRadius[ removedSlot ] = gLightTiler.spotLightCenterAndRadius[ lastSlot ];
    gLightTiler.spotLightColors[ removedSlot ] = gLightTiler.spotLightColors[ lastSlot ];
    gLightTiler.spotLightParams[ removedSlot ] = gLightTiler.spotLightParams[ lastSlot ];

    const unsigned movedGO = gLightTiler.spotLightOwners[ lastSlot ];
    spotLights[ movedGO ].tilerIndex = removedSlot;
    gLightTiler.spotLightOwners[ removedSlot ] = movedGO;
    *teSpotLightAccessIntensity( movedGO ) = *teSpotLightAccessIntensity( index );

    spotLights[ index ].tilerIndex = LightTiler::MaxLights;
}

unsigned GetPointLightCount()
{
    return gCurrentPointTilerIndex;
}

unsigned GetSpotLightCount()
{
    return gCurrentSpotTilerIndex;
}

void tePointLightSetParams( unsigned goIndex, float radius, const Vec3& color, float intensity )
{
    unsigned tilerIndex = pointLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return;
    }
    
    gLightTiler.pointLightCenterAndRadius[ tilerIndex ].w = radius;
    gLightTiler.pointLightColors[ tilerIndex ] = Vec4( color.x, color.y, color.z, intensity );
}

void teSpotLightSetParams( unsigned goIndex, Vec3& position, const Vec3& color, float coneAngleDegrees, const Vec3& direction, float falloffRadius )
{
    unsigned tilerIndex = spotLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return;
    }

    spotLights[ goIndex ].coneAngleDegrees = coneAngleDegrees;
    float intensity = gLightTiler.spotLightColors[ tilerIndex ].w;
    
    gLightTiler.spotLightCenterAndRadius[ tilerIndex ] = Vec4( position.x, position.y, position.z, falloffRadius );
    gLightTiler.spotLightColors[ tilerIndex ] = Vec4( color.x, color.y, color.z, intensity );
    gLightTiler.spotLightParams[ tilerIndex ] = Vec4( direction.x, direction.y, direction.z, (float)cos( coneAngleDegrees * 3.14159265f / 180.0f ) );
}

void SetPointLightPosition( unsigned goIndex, const Vec3& positionWS )
{
    unsigned tilerIndex = pointLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return;
    }
    
    gLightTiler.pointLightCenterAndRadius[ tilerIndex ].x = positionWS.x;
    gLightTiler.pointLightCenterAndRadius[ tilerIndex ].y = positionWS.y;
    gLightTiler.pointLightCenterAndRadius[ tilerIndex ].z = positionWS.z;
}

void SetSpotLightPosition( unsigned goIndex, const Vec3& positionWS )
{
    unsigned tilerIndex = spotLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return;
    }

    gLightTiler.spotLightCenterAndRadius[ tilerIndex ].x = positionWS.x;
    gLightTiler.spotLightCenterAndRadius[ tilerIndex ].y = positionWS.y;
    gLightTiler.spotLightCenterAndRadius[ tilerIndex ].z = positionWS.z;
}

float* tePointLightAccessRadius( unsigned goIndex )
{
    unsigned tilerIndex = pointLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return nullptr;
    }

    return &gLightTiler.pointLightCenterAndRadius[ tilerIndex ].w;
}

float* tePointLightAccessIntensity( unsigned goIndex )
{
    unsigned tilerIndex = pointLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return nullptr;
    }

    return &gLightTiler.pointLightColors[ tilerIndex ].w;
}

float* teSpotLightAccessIntensity( unsigned goIndex )
{
    unsigned tilerIndex = spotLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return nullptr;
    }

    return &gLightTiler.spotLightColors[ tilerIndex ].w;
}

float* tePointLightAccessColor( unsigned goIndex )
{
    unsigned tilerIndex = pointLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return nullptr;
    }

    return &gLightTiler.pointLightColors[ tilerIndex ].x;
}

float* teSpotLightAccessRadius( unsigned goIndex )
{
    unsigned tilerIndex = spotLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return nullptr;
    }

    return &gLightTiler.spotLightCenterAndRadius[ tilerIndex ].w;
}

float* teSpotLightAccessColor( unsigned goIndex )
{
    unsigned tilerIndex = spotLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return nullptr;
    }

    return &gLightTiler.spotLightColors[ tilerIndex ].x;
}

float* teSpotLightAccessConeAngle( unsigned goIndex )
{
    return &spotLights[ goIndex ].coneAngleDegrees;
}

void tePointLightGetParams( unsigned goIndex, Vec3& outPosition, float& outRadius, Vec3& outColor, float& outIntensity )
{
    unsigned tilerIndex = pointLights[ goIndex ].tilerIndex;

    if (tilerIndex >= LightTiler::MaxLights)
    {
        return;
    }

    outPosition.x = gLightTiler.pointLightCenterAndRadius[ tilerIndex ].x;
    outPosition.y = gLightTiler.pointLightCenterAndRadius[ tilerIndex ].y;
    outPosition.z = gLightTiler.pointLightCenterAndRadius[ tilerIndex ].z;
    
    outRadius = gLightTiler.pointLightCenterAndRadius[ tilerIndex ].w;

    outColor.x = gLightTiler.pointLightColors[ tilerIndex ].x;
    outColor.y = gLightTiler.pointLightColors[ tilerIndex ].y;
    outColor.z = gLightTiler.pointLightColors[ tilerIndex ].z;

    outIntensity = gLightTiler.pointLightColors[ tilerIndex ].w;
}

unsigned GetMaxLightsPerTile( unsigned height )
{
    constexpr unsigned AdjustmentMultipier = 32; // FIXME: Should this be equal to tile size?

    // I haven't tested at greater than 1080p, so cap it
    const unsigned uHeight = (height > 1080) ? 1080 : height;

    // adjust max lights per tile down as height increases
    return (LightTiler::MaxLightsPerTile - (AdjustmentMultipier * (uHeight / 120)));
}

unsigned GetLightTileCount( unsigned renderTargetWidthOrHeight )
{
    return (unsigned)((renderTargetWidthOrHeight + LightTiler::TileRes - 1) / (float)LightTiler::TileRes);
}

void InitLightTiler( unsigned widthPixels, unsigned heightPixels )
{
    const unsigned tileCount = GetLightTileCount( widthPixels ) * GetLightTileCount( heightPixels );
    const unsigned maxLightsPerTile = GetMaxLightsPerTile( heightPixels );
    
    gLightTiler.lightIndexBuffer = CreateBuffer( maxLightsPerTile * tileCount * sizeof( unsigned ), "lightIndexBuffer" );
    gLightTiler.pointLightCenterAndRadiusBuffer = CreateBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "pointLightCenterAndRadiusBuffer" );
    gLightTiler.pointLightColorBuffer = CreateBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "pointLightColorBuffer" );
    gLightTiler.pointLightCenterAndRadiusStagingBuffer = CreateStagingBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "pointLightCenterAndRadiusStagingBuffer" );
    gLightTiler.pointLightColorStagingBuffer = CreateStagingBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "pointLightColorStagingBuffer" );
    gLightTiler.spotLightCenterAndRadiusBuffer = CreateBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "spotLightCenterAndRadiusBuffer" );
    gLightTiler.spotLightColorBuffer = CreateBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "spotLightColorBuffer" );
    gLightTiler.spotLightCenterAndRadiusStagingBuffer = CreateStagingBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "spotLightCenterAndRadiusStagingBuffer" );
    gLightTiler.spotLightColorStagingBuffer = CreateStagingBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "spotLightColorStagingBuffer" );
    gLightTiler.spotLightParamBuffer = CreateBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "spotLightParamBuffer" );
    gLightTiler.spotLightParamStagingBuffer = CreateStagingBuffer( LightTiler::MaxLights * 4 * sizeof( float ), "spotLightParamStagingBuffer" );
}

void CullLights( const teShader& shader, const Matrix& localToView, const Matrix& viewToClip, unsigned widthPixels, unsigned heightPixels, unsigned depthNormalsTextureIndex )
{
    WaitPreviousFence();

    UpdateStagingBuffer( gLightTiler.pointLightCenterAndRadiusStagingBuffer, gLightTiler.pointLightCenterAndRadius, LightTiler::MaxLights * 4 * sizeof( float ), 0 );
    UpdateStagingBuffer( gLightTiler.pointLightColorStagingBuffer, gLightTiler.pointLightColors, LightTiler::MaxLights * 4 * sizeof( float ), 0 );

    UpdateStagingBuffer( gLightTiler.spotLightCenterAndRadiusStagingBuffer, gLightTiler.spotLightCenterAndRadius, LightTiler::MaxLights * 4 * sizeof( float ), 0 );
    UpdateStagingBuffer( gLightTiler.spotLightColorStagingBuffer, gLightTiler.spotLightColors, LightTiler::MaxLights * 4 * sizeof( float ), 0 );
    UpdateStagingBuffer( gLightTiler.spotLightParamStagingBuffer, gLightTiler.spotLightParams, LightTiler::MaxLights * 4 * sizeof( float ), 0 );

    CopyBuffer( gLightTiler.pointLightCenterAndRadiusStagingBuffer, gLightTiler.pointLightCenterAndRadiusBuffer, false );
    CopyBuffer( gLightTiler.pointLightColorStagingBuffer, gLightTiler.pointLightColorBuffer, false );
    CopyBuffer( gLightTiler.spotLightCenterAndRadiusStagingBuffer, gLightTiler.spotLightCenterAndRadiusBuffer, false );
    CopyBuffer( gLightTiler.spotLightColorStagingBuffer, gLightTiler.spotLightColorBuffer, false );
    CopyBuffer( gLightTiler.spotLightParamStagingBuffer, gLightTiler.spotLightParamBuffer, true );

    ShaderParams params = {};

    Matrix clipToView;
    Matrix::Invert( viewToClip, clipToView );

    for (unsigned i = 0; i < 16; ++i)
    {
        params.clipToView[ i ] = clipToView.m[ i ];
        params.localToView[ i ] = localToView.m[ i ];
    }

    params.tilesXY[ 0 ] = (float)widthPixels;
    params.tilesXY[ 1 ] = (float)heightPixels;
    
    params.readTexture = depthNormalsTextureIndex;
    params.readBuffer = gLightTiler.pointLightCenterAndRadiusBuffer.index;
    params.readBuffer3 = gLightTiler.spotLightCenterAndRadiusBuffer.index;
    params.writeBuffer = gLightTiler.lightIndexBuffer.index;
    
    teShaderDispatch( shader, GetLightTileCount( widthPixels ), GetLightTileCount( heightPixels ), 1, params, "Cull Lights" );
}
