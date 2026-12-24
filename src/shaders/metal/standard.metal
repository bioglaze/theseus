#include <metal_stdlib>
#include <simd/simd.h>
#include "ubo.h"

#define TILE_RES 16
#define LIGHT_INDEX_BUFFER_SENTINEL 0x7fffffff

using namespace metal;

struct ColorInOut
{
    float4 position [[position]];
    float2 uv;
    float3 normalVS;
    float4 projCoord;
    float3 positionVS;
    float3 positionWS;
    float3 tangentVS;
    float3 bitangentVS;
};

uint GetTileIndex( float2 screenPos, float2 screenDim )
{
    const float tileRes = (float) TILE_RES;
    uint numCellsX = (screenDim.x + TILE_RES - 1) / TILE_RES; // screenDim.x is screen width in pixels
    uint tileIdx = floor( screenPos.x / tileRes ) + floor( screenPos.y / tileRes ) * numCellsX;
    return tileIdx;
}

float linstep( float low, float high, float v )
{
    return saturate( (v - low) / (high - low) );
}

float VSM( float depth, float4 projCoord, texture2d<float, access::sample> shadowMap [[texture(2)]],
           constant Uniforms& uniforms [[ buffer(0) ]] )
{
    constexpr sampler sampler0( coord::normalized, address::clamp_to_zero, filter::linear );
    
    // NOTE: This is needed on Metal, but not on Vulkan.
    projCoord.y = -projCoord.y;

    if (uniforms.shadowDim == 0)
    {
        return 1;
    }

    if (projCoord.w <= 0)
    {
        return 1;
    }

    float2 uv = (projCoord.xy / projCoord.w) * 0.5f + 0.5f;

    if (uv.x < 0 || uv.y < 0 || uv.x > 1 || uv.y > 1)
    {
        return 1;
    }

    float2 moments = shadowMap.sample( sampler0, uv ).rg;

    float variance = max( moments.y - moments.x * moments.x, 1e-5f );

    float delta = depth - moments.x;
    float p = smoothstep( depth - 0.02f, depth, moments.x );
    float lightBleedingReductionThreshold = 0.2f;
    float pMax = linstep( lightBleedingReductionThreshold, 1.0f, variance / (variance + delta * delta) );

    return saturate( max( p, pMax ) );
}

vertex ColorInOut standardVS( uint vid [[ vertex_id ]],
                              constant Uniforms& uniforms [[ buffer(0) ]],
                              const device packed_float3* positions [[ buffer(1) ]],
                              const device packed_float2* uvs [[ buffer(2) ]],
                              const device packed_float3* normals [[ buffer(3) ]],
                              const device packed_float4* tangents [[ buffer(4) ]])
{
    ColorInOut out;

    out.position = uniforms.localToClip * float4( positions[ vid ], 1 );
    out.uv = float2( uvs[ vid ] );
    out.normalVS = (uniforms.localToView * float4( normals[ vid ], 0 )).xyz;
    out.projCoord = uniforms.localToShadowClip * float4( positions[ vid ], 1 );
    out.positionVS = (uniforms.localToView * float4( positions[ vid ], 1 )).xyz;
    out.positionWS = (uniforms.localToWorld * float4( positions[ vid ], 1 )).xyz;
    out.tangentVS = (uniforms.localToView * float4( tangents[ vid ].xyz, 0 )).xyz;
    float3 ct = cross( normals[ vid ], tangents[ vid ].xyz ) * tangents[ vid ].w;
    out.bitangentVS = (uniforms.localToView * float4( ct, 0 ) ).xyz;

    return out;
}

float3 tangentSpaceTransform( float3 tangent, float3 bitangent, float3 normal, float3 v )
{
    return normalize( v.x * tangent + v.y * bitangent + v.z * normal );
}

float smoothDistanceAtt( float squaredDistance, float invSqrAttRadius )
{
    float factor = squaredDistance * invSqrAttRadius;
    float smoothFactor = saturate( 1.0f - factor * factor );
    return smoothFactor * smoothFactor;
}

float getDistanceAttenuation( float3 unnormalizedLightVector, float invSqrAttRadius )
{
    float sqrDist = dot( unnormalizedLightVector, unnormalizedLightVector );
    float attenuation = 1.0f / max( sqrDist, 1e-4f ); // 1 cm min distance
    attenuation *= smoothDistanceAtt( sqrDist, invSqrAttRadius );
    return attenuation;
}

float D_GGX( float dotNH, float a )
{
    float a2 = a * a;
    float f = (dotNH * a2 - dotNH) * dotNH + 1.0f;
    return a2 / (3.14159265f * f * f);
}

float3 F_Schlick( float dotVH, float3 f0 )
{
    return f0 + (float3( 1, 1, 1 ) - f0) * pow( 1.0f - dotVH, 5.0f );
}

float V_SmithGGXCorrelated( float dotNV, float dotNL, float a )
{
    float a2 = a * a;
    float GGXL = dotNV * sqrt( (-dotNL * a2 + dotNL) * dotNL + a2 );
    float GGXV = dotNL * sqrt( (-dotNV * a2 + dotNV) * dotNV + a2 );
    return 0.5f / (GGXV + GGXL);
}

float Fd_Lambert()
{
    return 1.0f / 3.14159265f;
}

fragment float4 standardPS( ColorInOut in [[stage_in]], texture2d<float, access::sample> textureMap [[texture(0)]],
                            constant Uniforms& uniforms [[ buffer(0) ]],
                            texture2d<float, access::sample> normalMap [[texture(1)]],
                            texture2d<float, access::sample> shadowMap [[texture(2)]],
                            texture2d<float, access::sample> roughnessMap [[texture(3)]],
                            const device uint* lightIndexBuf [[ buffer(1) ]],
                            const device float4* pointLightBufferCenterAndRadius [[ buffer(2) ]],
                            const device float4* pointLightBufferColors [[ buffer(3) ]],
                            const device float4* spotLightBufferCenterAndRadius [[ buffer(4) ]],
                            const device float4* spotLightBufferColors [[ buffer(5) ]],
                            const device float4* spotLightBufferParams [[ buffer(6) ]],
                            sampler sampler0 [[sampler(0)]] )
{
    float surfaceDistToLight = length( uniforms.lightPosition.xyz - in.positionWS );
    float shadow = VSM( surfaceDistToLight, in.projCoord, shadowMap, uniforms );

    float2 normalTex = normalMap.sample( sampler0, in.uv ).xy * 2 - 1;
    float3 normalTS = float3( normalTex.x, normalTex.y, sqrt( saturate( 1 - normalTex.x * normalTex.x - normalTex.y * normalTex.y ) ) );
    float3 normalVS = tangentSpaceTransform( normalize( in.tangentVS ), normalize( in.bitangentVS ), normalize( in.normalVS ), normalTS.xyz );
    
    float roughness = max( roughnessMap.sample( sampler0, in.uv ).r, 0.045f );

    const float3 Fd = Fd_Lambert();

    const float3 f0 = float3( 0.04f );
    const float a = roughness * roughness;

    const float3 N = normalize( normalVS );
    const float3 V = -normalize( in.positionVS );
    const float3 L = -uniforms.lightDir.xyz;
    const float3 H = normalize( L + V );

    const float dotNL = saturate( dot( N, L ) );
    const float dotNV = abs( dot( N, V ) ) + 1e-5f;
    const float dotVH = saturate( dot( V, H ) );
    const float dotNH = saturate( dot( N, H ) );

    float D = D_GGX( dotNH, a );
    float3 F = F_Schlick( dotVH, f0 );
    float v = V_SmithGGXCorrelated( dotNV, dotNL, a );
    float3 Fr = (D * v) * F;

    float3 accumDiffuse  = Fd * dotNL * uniforms.lightColor.rgb * (1.0f - F);
    float3 accumSpecular = Fr * dotNL * uniforms.lightColor.rgb;
    
    accumDiffuse *= shadow;
    accumSpecular *= shadow;
    
    float4 albedo = textureMap.sample( sampler0, in.uv );

    const uint tileIndex = GetTileIndex( in.position.xy, uniforms.tilesXY.xy );
    uint index = uniforms.maxLightsPerTile * tileIndex;
    uint nextLightIndex = lightIndexBuf[ index ];

    // Point lights
    while (nextLightIndex != LIGHT_INDEX_BUFFER_SENTINEL)
    {
        const uint lightIndex = nextLightIndex;
        index++;
        nextLightIndex = lightIndexBuf[ index ];

        const float4 center = pointLightBufferCenterAndRadius[ lightIndex ];
        const float radius = center.w;
        const float3 vecToLightWS = center.xyz - in.positionWS.xyz;
        const float lightDistance = length( vecToLightWS );
        
        if (lightDistance < radius)
        {
            const float3 vecToLightVS = (uniforms.worldToView * float4( vecToLightWS, 0 )).xyz;
            const float3 L = normalize( vecToLightVS );
            const float3 H = normalize( L + V );
            
            const float dotNL = saturate( dot( N, L ) );
            const float dotVH = saturate( dot( V, H ) );
            const float dotNH = saturate( dot( N, H ) );

            const float D = D_GGX( dotNH, a );
            const float3 F = F_Schlick( dotVH, f0 );
            const float v = V_SmithGGXCorrelated( dotNV, dotNL, a );
            const float3 Fr = (D * v) * F;

            const float attenuation = getDistanceAttenuation( -vecToLightWS, 1.0f / (radius * radius) );

            accumDiffuse  += Fd * dotNL * pointLightBufferColors[ lightIndex ].rgb * attenuation * (1.0f - F);
            accumSpecular += Fr * dotNL * pointLightBufferColors[ lightIndex ].rgb * attenuation;
        }
    }

    // Moves past the first sentinel to get to the spot lights.
    ++index;
    nextLightIndex = lightIndexBuf[ index ];
    
    while (nextLightIndex != LIGHT_INDEX_BUFFER_SENTINEL)
    {
        const uint lightIndex = nextLightIndex;
        ++index;
        nextLightIndex = lightIndexBuf[ index ];

        float4 spotParams = spotLightBufferParams[ lightIndex ];
        float3 spotLightDir = spotParams.xyz;
        float4 spotLightColorAndIntensity = spotLightBufferColors[ lightIndex ];
        float4 spotLightCenterAndRadius = spotLightBufferCenterAndRadius[ lightIndex ];

        const float3 vecToLight = normalize( spotLightCenterAndRadius.xyz - in.positionWS.xyz );

        const float3 vecToLightWS = spotLightCenterAndRadius.xyz - in.positionWS.xyz;
        const float lightDistance = length( vecToLightWS );        

        if (lightDistance < spotLightCenterAndRadius.w)
        {
            const float3 vecToLightVS = (uniforms.worldToView * float4( vecToLightWS, 0 )).xyz;
            const float3 L = normalize( vecToLightVS );

            const float dotNL = saturate( dot( N, L ) );

            const float spotAngle = dot( -spotParams.xyz, vecToLight );
            const float cosineOfConeAngle = abs( spotParams.w );

            float cutOff = cosineOfConeAngle;
            float outerCutOff = cutOff - 0.1f;

            float theta     = spotAngle;
            float epsilon   = cutOff - outerCutOff;
            float attenuation = saturate( (theta - outerCutOff) / epsilon);

            accumDiffuse.rgb += dotNL * spotLightColorAndIntensity.rgb * attenuation * spotLightColorAndIntensity.w;
        }
    }

    float3 ambient = float3( 0.2, 0.2, 0.2 );
    accumDiffuse += ambient;

    return albedo * float4( accumDiffuse, 1 ) + float4( accumSpecular, 0 );
}
