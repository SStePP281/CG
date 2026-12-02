#include "Common.hlsli"

RaytracingAccelerationStructure gScene : register(t0);
Texture2D<float> gDepth : register(t1);
RWTexture2D<float> gShadow : register(u0);

cbuffer cbRtShadow : register(b1)
{
    float3 gToLight;
    float gLightDist;
    
    float gConeTan;
    uint gFrameIndex;
    float gTMin;
    uint ppPad;
};

struct ShadowPayload
{
    float visible;
};

uint Hash(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float Rand(inout uint state)
{
    state = Hash(state);
    return (state & 0xFFFFFFu) / 16777216.0;
}

[shader("raygeneration")]
void ShadowRayGen()
{        
    uint2 px = DispatchRaysIndex().xy;
    uint2 dim = DispatchRaysDimensions().xy;
    
    float depth = gDepth[px];
    if (depth >= 1.0)
    {
        gShadow[px] = 1.0;
        return;
    }

    float2 uv = (float2(px) + 0.5) / float2(dim);
    float3 worldPos = ReconstructPosition(uv, depth);

    float3 toPix = worldPos - gEyePosW;
    float dist = length(toPix);
    
    float3 dir = normalize(gToLight);
    if (gConeTan > 0.0)
    {
        uint seed = Hash(px.x ^ Hash(px.y ^ Hash(gFrameIndex)));

        float3 up = (abs(dir.y) < 0.99) ? float3(0, 1, 0) : float3(1, 0, 0);
        float3 t = normalize(cross(up, dir));
        float3 b = cross(dir, t);

        float r = sqrt(Rand(seed));
        float phi = 6.2831853 * Rand(seed);
        dir = normalize(dir + gConeTan * (r * cos(phi) * t + r * sin(phi) * b));
    }
    
    RayDesc ray;
    ray.Origin = worldPos;
    ray.Direction = dir;
    ray.TMin = gTMin;
    ray.TMax = gLightDist;

    ShadowPayload p;
    p.visible = 0.0;

    TraceRay(gScene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER, 0xFF, 0, 1, 0, ray, p);

    gShadow[px] = p.visible;
}

[shader("miss")]
void ShadowMiss(inout ShadowPayload p)
{
    p.visible = 1.0;
}