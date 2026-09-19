#ifndef SIRIUS_DDGI_COMMON
#define SIRIUS_DDGI_COMMON

const int   DDGI_IRR_TILE               = 8;
const int   DDGI_DIST_TILE              = 16;
const float DDGI_WEIGHT_CRUSH_THRESHOLD = 0.02;

vec2 DdgiOctEncode( vec3 direction ) {
    direction /= max( abs( direction.x ) + abs( direction.y ) + abs( direction.z ), 1e-8 );
    vec2 encoded = direction.xy;
    if ( direction.z < 0.0 ) {
        encoded = ( 1.0 - abs( encoded.yx ) ) * mix( vec2( -1 ), vec2( 1 ), greaterThanEqual( encoded, vec2( 0 ) ) );
    }
    return encoded * 0.5 + 0.5;
}

vec3 DdgiOctDecode( vec2 uv ) {
    const vec2 encoded   = uv * 2.0 - 1.0;
    vec3       direction = vec3( encoded, 1.0 - abs( encoded.x ) - abs( encoded.y ) );
    if ( direction.z < 0.0 ) {
        direction.xy = ( 1.0 - abs( direction.yx ) ) * mix( vec2( -1 ), vec2( 1 ), greaterThanEqual( direction.xy, vec2( 0 ) ) );
    }
    return normalize( direction );
}

// Octahedral edges wrap with reversed coordinates. Copy their matching interior
// texels into the one-texel gutter so bilinear filtering cannot read another probe.
ivec2 DdgiBorderSource( ivec2 pixel, int tile ) {
    const int  last    = tile - 1;
    const bool borderX = pixel.x == 0 || pixel.x == last;
    const bool borderY = pixel.y == 0 || pixel.y == last;
    if ( borderX && borderY ) {
        return ivec2( pixel.x == 0 ? last - 1 : 1, pixel.y == 0 ? last - 1 : 1 );
    }
    if ( pixel.x == 0 )
        return ivec2( 1, last - pixel.y );
    if ( pixel.x == last )
        return ivec2( last - 1, last - pixel.y );
    if ( pixel.y == 0 )
        return ivec2( last - pixel.x, 1 );
    if ( pixel.y == last )
        return ivec2( last - pixel.x, last - 1 );
    return pixel;
}

vec2 DdgiAtlasUv( uint index, vec3 direction, int tile, ivec2 atlasSize ) {
    const uint columns = uint( atlasSize.x / tile );
    const vec2 origin  = vec2( index % columns, index / columns ) * float( tile );
    return ( origin + vec2( 1 ) + DdgiOctEncode( direction ) * float( tile - 2 ) ) / vec2( atlasSize );
}

float DdgiProbeVisibility( vec2 moments, float normalizedDistance ) {
    if ( normalizedDistance <= moments.x ) {
        return 1.0;
    }
    // Chebyshev's bound, sharpened to suppress irradiance leaking through walls.
    // Both distances and moments use the same volume-diagonal normalization.
    const float variance   = max( moments.y - moments.x * moments.x, 1e-8 );
    const float difference = normalizedDistance - moments.x;
    const float visibility = clamp( variance / ( variance + difference * difference ), 0.0, 1.0 );
    return visibility * visibility * visibility;
}

// rgb = interpolated irradiance, a = initialized volume coverage. Coverage is
// independent of visibility: a valid, occluded black probe must not reintroduce
// unoccluded global IBL. Uninitialized probes and volume edges blend to fallback.
vec4 DdgiGatherWithCoverage( sampler2D irradianceAtlas, sampler2D distanceAtlas, vec3 position, vec3 normal, uvec3 dimensions, vec3 minimum, vec3 maximum,
                             float rayDistance ) {
    const vec3 extent = maximum - minimum;
    if ( any( lessThanEqual( extent, vec3( 1e-5 ) ) ) ) {
        return vec4( 0 );
    }
    const vec3 local = ( position - minimum ) / extent;
    if ( any( lessThan( local, vec3( 0 ) ) ) || any( greaterThan( local, vec3( 1 ) ) ) ) {
        return vec4( 0 );
    }

    const vec3  spacing        = extent / vec3( max( dimensions - uvec3( 1 ), uvec3( 1 ) ) );
    const float normalBias     = max( 0.005, min( spacing.x, min( spacing.y, spacing.z ) ) * 0.05 );
    const vec3  biasedPosition = position + normal * normalBias;
    const vec3  gridPosition   = clamp( ( biasedPosition - minimum ) / extent, 0.0, 1.0 ) * vec3( dimensions - uvec3( 1 ) );
    const ivec3 base           = ivec3( floor( gridPosition ) );
    const vec3  fraction       = fract( gridPosition );

    vec3  weightedIrradiance  = vec3( 0 );
    float totalWeight         = 0.0;
    float initializedCoverage = 0.0;

    for ( int cornerIndex = 0; cornerIndex < 8; ++cornerIndex ) {
        const ivec3 corner        = ivec3( cornerIndex & 1, ( cornerIndex >> 1 ) & 1, cornerIndex >> 2 );
        const uvec3 coordinate    = uvec3( clamp( base + corner, ivec3( 0 ), ivec3( dimensions ) - 1 ) );
        const uint  probeIndex    = coordinate.x + coordinate.y * dimensions.x + coordinate.z * dimensions.x * dimensions.y;
        const vec3  probePosition = minimum + vec3( coordinate ) * spacing;
        const vec3  offset        = biasedPosition - probePosition;
        const float distance      = length( offset );
        const vec3  direction     = distance > 1e-6 ? offset / distance : normal;

        const vec2 irradianceUv = DdgiAtlasUv( probeIndex, normal, DDGI_IRR_TILE, textureSize( irradianceAtlas, 0 ) );
        const vec4 irradiance   = textureLod( irradianceAtlas, irradianceUv, 0 );
        if ( irradiance.a < 0.5 ) {
            continue;
        }

        const vec3  axisWeight      = mix( vec3( 1 ) - fraction, fraction, vec3( corner ) );
        const float trilinearWeight = axisWeight.x * axisWeight.y * axisWeight.z;
        initializedCoverage += trilinearWeight;

        const vec2  distanceUv = DdgiAtlasUv( probeIndex, direction, DDGI_DIST_TILE, textureSize( distanceAtlas, 0 ) );
        const vec2  moments    = textureLod( distanceAtlas, distanceUv, 0 ).rg;
        const float visibility = DdgiProbeVisibility( moments, distance / max( rayDistance, 1e-4 ) );
        const float facing     = pow( max( 0.0, dot( normal, -direction ) * 0.5 + 0.5 ), 2.0 ) + 0.02;
        float       weight     = trilinearWeight * facing * visibility;

        // Crush low-confidence weights BEFORE normalization; otherwise a lone
        // nearly occluded probe can dominate the whole interpolated result.
        if ( weight < DDGI_WEIGHT_CRUSH_THRESHOLD ) {
            weight *= weight * weight / ( DDGI_WEIGHT_CRUSH_THRESHOLD * DDGI_WEIGHT_CRUSH_THRESHOLD );
        }
        weightedIrradiance += irradiance.rgb * weight;
        totalWeight += weight;
    }

    const vec3  edgeFade   = smoothstep( vec3( 0 ), vec3( 0.04 ), local ) * smoothstep( vec3( 0 ), vec3( 0.04 ), vec3( 1 ) - local );
    const float coverage   = clamp( initializedCoverage, 0.0, 1.0 ) * edgeFade.x * edgeFade.y * edgeFade.z;
    const vec3  irradiance = totalWeight > 1e-5 ? weightedIrradiance / totalWeight : vec3( 0 );
    return vec4( irradiance, coverage );
}

vec3 DdgiGather( sampler2D irradianceAtlas, sampler2D distanceAtlas, vec3 position, vec3 normal, uvec3 dimensions, vec3 minimum, vec3 maximum, float rayDistance ) {
    const vec4 probeSample = DdgiGatherWithCoverage( irradianceAtlas, distanceAtlas, position, normal, dimensions, minimum, maximum, rayDistance );
    return probeSample.rgb * probeSample.a;
}

#endif
