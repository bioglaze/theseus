#pragma once

void tePointLightSetParams( unsigned goIndex, float radius, const struct Vec3& color, float intensity );
void tePointLightGetParams( unsigned goIndex, Vec3& outPosition, float& outRadius, Vec3& outColor, float& outIntensity );
float* tePointLightAccessRadius( unsigned goIndex );
float* tePointLightAccessIntensity( unsigned goIndex );
float* tePointLightAccessColor( unsigned goIndex );
float* teSpotLightAccessRadius( unsigned goIndex );
float* teSpotLightAccessColor( unsigned goIndex );
float* teSpotLightAccessIntensity( unsigned goIndex );
void teSpotLightSetParams( unsigned goIndex, Vec3& position, const Vec3& color, float coneAngleDegrees, const Vec3& direction, float falloffRadius );
float* teSpotLightAccessConeAngle( unsigned goIndex );
