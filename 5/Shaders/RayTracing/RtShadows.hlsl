#include "Common.hlsli"

#define STOCHASTIC_METHOD 0
#define FILTERED_METHOD 1

static const float NO_HIT = 65000.0;

RaytracingAccelerationStructure gScene : register(t0);
Texture2D<float> gDepth : register(t1);
RWTexture2DArray<float2> gShadow : register(u0);

cbuffer cbRtShadow : register(b1)
{
    float3 gLightVec;
    float gLightSize;

    float gTMin;
    uint gFrameIndex;
    uint gRaysPerPixel;
    float gMaxDist;

    uint gMethod;
    float gMaxFilterRadius;
    float2 ppPad;
};

struct ShadowPayload
{
    float visible;
    float hitT;
};

uint Hash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float Rand(inout uint s)
{
    s = Hash(s);
    return (s & 0xFFFFFFu) / 16777216.0;
}

void Basis(float3 n, out float3 t, out float3 b)
{
    float3 up = (abs(n.y) < 0.99) ? float3(0, 1, 0) : float3(1, 0, 0);
    t = normalize(cross(up, n));
    b = cross(n, t);
}

float2 SampleDisk(float2 u)
{
    float r = sqrt(u.x);
    float phi = 6.2831853 * u.y;
    return r * float2(cos(phi), sin(phi));
}

[shader("raygeneration")]
void ShadowRayGen()
{
    uint2 px = DispatchRaysIndex().xy;
    uint2 dim = DispatchRaysDimensions().xy;

    float depth = gDepth[px];
    if (depth >= 1.0)
    {
        gShadow[uint3(px, 0)] = float2(1.0, NO_HIT);
        return;
    }

    float2 uv = (float2(px) + 0.5) / float2(dim);
    float3 pos = ReconstructPosition(uv, depth);
    float3 center = normalize(gLightVec);

    float tmin = gTMin * max(1.0, length(pos - gEyePosW) * 0.01);

    switch (gMethod)
    {
        case STOCHASTIC_METHOD:
        {
                float3 up = (abs(center.y) < 0.99) ? float3(0, 1, 0) : float3(1, 0, 0);
                float3 t = normalize(cross(up, center));
                float3 b = cross(center, t);

                uint seed = Hash(px.x ^ Hash(px.y ^ Hash(gFrameIndex)));
                uint n = max(gRaysPerPixel, 1u);
                float vis = 0;

                for (uint i = 0; i < n; ++i)
                {
                    float r = sqrt(Rand(seed));
                    float phi = 6.2831853 * Rand(seed);
                    float3 dir = normalize(center + gLightSize * r * (cos(phi) * t + sin(phi) * b));

                    RayDesc ray = { pos, tmin, dir, gMaxDist };
                    ShadowPayload p;
                    p.visible = 0;
                    p.hitT = NO_HIT;
                    TraceRay(gScene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER, 0xFF, 0, 1, 0, ray, p);
                    vis += p.visible;
                }
                gShadow[uint3(px, 0)] = float2(vis / n, NO_HIT);
                break;
            }
        
        case FILTERED_METHOD:
        {
                RayDesc ray = { pos, tmin, center, gMaxDist };
                ShadowPayload p;
                p.visible = 0;
                p.hitT = NO_HIT;
                TraceRay(gScene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, 0xFF, 0, 1, 0, ray, p);
                gShadow[uint3(px, 0)] = float2(p.visible, min(p.hitT, NO_HIT));
                break;
            }
    }
}

[shader("miss")]
void ShadowMiss(inout ShadowPayload p)
{
    p.visible = 1.0;
}

[shader("closesthit")]
void ShadowHit(inout ShadowPayload p, BuiltInTriangleIntersectionAttributes a)
{
    p.hitT = RayTCurrent();
}