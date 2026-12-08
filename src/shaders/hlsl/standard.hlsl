#include "ubo.h"

#define TILE_RES 16
#define LIGHT_INDEX_BUFFER_SENTINEL 0x7fffffff

struct VSOutput
{
    float4 pos         : SV_Position;
    float2 uv          : TEXCOORD0;
    float4 projCoord   : TEXCOORD1;
    float3 normalVS    : NORMAL;
    float3 tangentVS   : TANGENT;
    float3 bitangentVS : BINORMAL;
    float3 positionVS  : POSITION;
    float3 positionWS  : POSITION1;
};

uint GetTileIndex( float2 screenPos )
{
    const float tileRes = (float) TILE_RES;
    uint numCellsX = (uniforms.tilesXY.x + TILE_RES - 1) / TILE_RES; // tilesXY.x is screen width in pixels
    uint tileIdx = floor( screenPos.x / tileRes ) + floor( screenPos.y / tileRes ) * numCellsX;
    return tileIdx;
}

VSOutput standardVS( uint vertexId : SV_VertexID )
{
    VSOutput vsOut;
    float2 uv = vk::RawBufferLoad < float2 > (pushConstants.uvBuf + 8 * vertexId);
    vsOut.uv = uv;
    float3 pos = vk::RawBufferLoad < float3 > (pushConstants.posBuf + 12 * vertexId);
    vsOut.pos = mul( uniforms.localToClip, float4( pos, 1 ) );
    float3 normal = vk::RawBufferLoad< float3 > (pushConstants.normalBuf + 12 * vertexId);
    vsOut.normalVS = mul( uniforms.localToView, float4( normal, 0 ) ).xyz;
    float4 tangent = vk::RawBufferLoad< float4 > (pushConstants.tangentBuf + 16 * vertexId);
    vsOut.tangentVS = mul( uniforms.localToView, float4( tangent.xyz, 0 ) ).xyz;
    vsOut.projCoord = mul( uniforms.localToShadowClip, float4( pos, 1 ) );
    vsOut.positionVS = mul( uniforms.localToView, float4( pos, 1 ) ).xyz;
    vsOut.positionWS = mul( uniforms.localToWorld, float4( pos, 1 ) ).xyz;
    
    float3 ct = cross( normal, tangent.xyz ) * tangent.w;
    vsOut.bitangentVS = mul( uniforms.localToView, float4( ct, 0 ) ).xyz;

    return vsOut;
}

float linstep( float low, float high, float v )
{
    return saturate( (v - low) / (high - low) );
}

float VSM( float depth, float4 projCoord )
{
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

    float2 moments = texture2ds[ pushConstants.shadowTextureIndex ].SampleLevel( samplers[ S_LINEAR_CLAMP ], uv, 0 ).rg;

    float variance = max( moments.y - moments.x * moments.x, 1e-5f );

    float delta = depth - moments.x;
    float p = smoothstep( depth - 0.02f, depth, moments.x );
    float lightBleedingThreshold = 0.2f;
    float pMax = linstep( lightBleedingThreshold, 1.0f, variance / (variance + delta * delta) );

    return saturate( max( p, pMax ) );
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

float3 diffuseBRDF( float dotNL, float3 V, float3 albedo, float3 roughness )
{
    return Fd_Lambert() * dotNL;
}

float3 specularBRDF()
{
    return 0;
}

float4 standardPS( VSOutput vsOut ) : SV_Target
{
    float surfaceDistToLight = length( uniforms.lightPosition.xyz - vsOut.positionWS );
    float shadow = VSM( surfaceDistToLight, vsOut.projCoord );
    float2 normalTex = texture2ds[ pushConstants.normalMapIndex ].Sample( samplers[ S_LINEAR_REPEAT ], vsOut.uv ).xy * 2 - 1;
    float3 normalTS = float3( normalTex.x, normalTex.y, sqrt( saturate( 1 - normalTex.x * normalTex.x - normalTex.y * normalTex.y ) ) );

    float3 normalVS = tangentSpaceTransform( normalize( vsOut.tangentVS ), normalize( vsOut.bitangentVS ), normalize( vsOut.normalVS ), normalTS.xyz );

    float roughness = max( texture2ds[ pushConstants.roughnessMapIndex ].Sample( samplers[ S_LINEAR_REPEAT ], vsOut.uv ).r, 0.045f );
    float a = roughness * roughness;

    float3 Fd = Fd_Lambert();

    float f0 = 0.04f;        
    float3 f0v = float3( f0, f0, f0 );

    const float3 N = normalize( normalVS );
    const float3 V = -normalize( vsOut.positionVS );
    const float3 L = -uniforms.lightDirection.xyz;
    const float3 H = normalize( L + V );
    
    const float dotNL = saturate( dot( N, L ) );
    const float dotNH = saturate( dot( N, H ) );
    const float dotNV = abs( dot( N, V ) ) + 1e-5f;
    const float dotVH = saturate( dot( V, H ) );
    
    float D = D_GGX( dotNH, a );
    float3 F = F_Schlick( dotVH, f0v );
    float v = V_SmithGGXCorrelated( dotNV, dotNL, a );
    float3 Fr = (D * v) * F;

    float3 accumDiffuse  = Fd * dotNL * uniforms.lightColor.rgb * (1.0f - F);
    float3 accumSpecular = Fr * dotNL * uniforms.lightColor.rgb;
    
    accumDiffuse *= shadow;
    accumSpecular *= shadow;
    
    float4 albedo = texture2ds[ pushConstants.textureIndex ].Sample( samplers[ S_LINEAR_REPEAT ], vsOut.uv );
    
    const uint tileIndex = GetTileIndex( vsOut.pos.xy );
    uint index = uniforms.maxLightsPerTile * tileIndex;
    uint nextLightIndex = vk::RawBufferLoad< uint > (pushConstants.lightIndexBuf + 4 * index);
    
    // Point lights
    while (nextLightIndex != LIGHT_INDEX_BUFFER_SENTINEL)
    {
        uint lightIndex = nextLightIndex;
        ++index;
        nextLightIndex = vk::RawBufferLoad< uint > (pushConstants.lightIndexBuf + 4 * index);
        
        float4 centerAndRadius = vk::RawBufferLoad < float4 > (pushConstants.pointLightCenterAndRadiusBuf + 16 * lightIndex);
        const float radius = centerAndRadius.w;

        const float3 vecToLightWS = centerAndRadius.xyz - vsOut.positionWS.xyz;
        const float lightDistance = length( vecToLightWS );        
        
        if (lightDistance < radius)
        {
            const float3 vecToLightVS = (mul( uniforms.worldToView, float4( centerAndRadius.xyz, 1.0f ) )).xyz - vsOut.positionVS.xyz;
            const float3 iL = normalize( vecToLightVS );
            const float3 iH = normalize( iL + V );
            
            const float dotNL = saturate( dot( N, iL ) );            
            const float dotVH = saturate( dot( V, iH ) );
            const float dotNH = saturate( dot( N, iH ) );
        
            float D = D_GGX( dotNH, a );
            float3 F = F_Schlick( dotVH, f0v );
            float v = V_SmithGGXCorrelated( dotNV, dotNL, a );
            float3 Fr = (D * v) * F;

            float attenuation = getDistanceAttenuation( -vecToLightWS, 1.0f / (radius * radius) );
            float4 pointLightColor = vk::RawBufferLoad < float4 > (pushConstants.pointLightColorBuf + 16 * lightIndex);
            accumDiffuse  += Fd * dotNL * pointLightColor.rgb * attenuation * (1.0f - F);
            accumSpecular += Fr * dotNL * pointLightColor.rgb * attenuation;
        }
    }

    // move past the first sentinel to get to the spot lights
    ++index;
    nextLightIndex = vk::RawBufferLoad < uint > (pushConstants.lightIndexBuf + 4 * index);

    while (nextLightIndex != LIGHT_INDEX_BUFFER_SENTINEL)
    {
        uint lightIndex = nextLightIndex;
        ++index;
        nextLightIndex = vk::RawBufferLoad < uint > (pushConstants.lightIndexBuf + 4 * index);
    
        float4 centerAndRadius = vk::RawBufferLoad < float4 > (pushConstants.spotLightCenterAndRadiusBuf + 16 * lightIndex);
        float4 spotParams = vk::RawBufferLoad < float4 > (pushConstants.spotLightParamBuf + 16 * lightIndex);
        float3 spotLightDir = spotParams.xyz;
    
        const float3 vecToLight = normalize( centerAndRadius.xyz - vsOut.positionWS.xyz );

        const float3 vecToLightWS = centerAndRadius.xyz - vsOut.positionWS.xyz;
        const float lightDistance = length( vecToLightWS );        

        if (lightDistance < centerAndRadius.w)
        {
            const float spotAngle = dot( -spotParams.xyz, vecToLight );
            const float cosineOfConeAngle = abs( spotParams.w );

            float cutOff = cos( 12.0f * 3.14159 / 180.0f ); //cosineOfConeAngle;
            float outerCutOff = cos( 17.0f * 3.14159 / 180.0f ); //cutOff - 0.1f;

            float theta     = spotAngle;
            float epsilon   = cutOff - outerCutOff;
            float attenuation = saturate( (theta - outerCutOff) / epsilon);

            //const float3 vecToLightVS = (mul( uniforms.worldToView, float4( centerAndRadius.xyz, 1.0f ) )).xyz - vsOut.positionVS.xyz;
            //const float3 iL = normalize( vecToLightVS );
            //const float dotNL = saturate( dot( N, iL ) );            

            float4 spotLightColor = vk::RawBufferLoad < float4 > (pushConstants.spotLightColorBuf + 16 * lightIndex);
            accumDiffuse.rgb += /*dotNL */ spotLightColor.rgb * attenuation;
        }
    }

    float3 ambient = float3( 0.2, 0.2, 0.2 );
    accumDiffuse += ambient;

    return albedo * float4( accumDiffuse, 1 ) + float4( accumSpecular, 0.0f );
}
