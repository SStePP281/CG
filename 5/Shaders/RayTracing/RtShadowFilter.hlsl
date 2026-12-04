#include "../Common.hlsli"

Texture2DArray<float2> gIn : register(t0);
Texture2D<float> gDepth : register(t1);
RWTexture2DArray<float2> gOut : register(u0);

cbuffer cbFilter : register(b1)
{
    float gLightSize;
    float gMaxRadius;
    float gDepthTol;
    int gDilate;

    uint2 gDim;
    uint2 pad;
};

static const float NO_HIT = 65000.0;

float ViewZ(int2 p)
{
    p = clamp(p, int2(0, 0), int2(gDim) - 1);
    float2 uv = (float2(p) + 0.5) / float2(gDim);
    float3 w = ReconstructPosition(uv, gDepth[p]);
    return mul(float4(w, 1.0), gView).z;
}

float2 Dilate(int2 c, int2 axis)
{
    float2 s = gIn[uint3(c, 0)];
    float zc = ViewZ(c);
    float h = s.y;
    for (int i = -gDilate; i <= gDilate; ++i)
    {
        int2 q = clamp(c + axis * i, int2(0, 0), int2(gDim) - 1);
        if (abs(ViewZ(q) - zc) < gDepthTol * zc)
            h = min(h, gIn[uint3(q, 0)].y);
    }
    return float2(s.x, h);
}

[numthreads(8, 8, 1)]
void DilateH(uint3 id : SV_DispatchThreadID)
{
    if (all(id.xy < gDim))
    {
        gOut[uint3(id.xy, 0)] = Dilate(int2(id.xy), int2(1, 0));
    }
}

[numthreads(8, 8, 1)]
void DilateV(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= gDim))
    {
        return;
    }
    
    float2 d = Dilate(int2(id.xy), int2(0, 1));

    float radiusPx = 0;
    if (d.y < NO_HIT)
    {
        float zc = ViewZ(int2(id.xy));
        float rWorld = d.y * gLightSize;
        float pxPerUnit = 0.5 * gDim.y * gProj[1][1] / max(zc, 1e-3);
        radiusPx = min(rWorld * pxPerUnit, gMaxRadius);
    }
    
    gOut[uint3(id.xy, 0)] = float2(d.x, radiusPx);
}

float2 Blur(int2 c, int2 axis)
{
    float2 s = gIn[uint3(c, 0)];
    float r = s.y;
    if (r < 0.5)
        return s;

    float zc = ViewZ(c);
    float zf = ViewZ(c + axis) - zc;
    float zb = zc - ViewZ(c - axis);
    float dz = (abs(zf) < abs(zb)) ? zf : zb;

    float sigma = max(r * 0.5, 0.5);
    int R = (int) ceil(r);
    float sum = 0, wsum = 0;

    for (int i = -R; i <= R; ++i)
    {
        int2 q = c + axis * i;
        if (any(q < 0) || any(q >= int2(gDim)))
            continue;

        float expectedZ = zc + dz * i;
        if (abs(ViewZ(q) - expectedZ) > gDepthTol * zc)
            continue;

        float w = exp(-0.5 * (i * i) / (sigma * sigma));
        sum += gIn[uint3(q, 0)].x * w;
        wsum += w;
    }
    return float2(sum / max(wsum, 1e-5), r);
}

[numthreads(8, 8, 1)]
void BlurH(uint3 id : SV_DispatchThreadID)
{
    if (all(id.xy < gDim))
    {
        gOut[uint3(id.xy, 0)] = Blur(int2(id.xy), int2(1, 0));
    }
}

[numthreads(8, 8, 1)]
void BlurV(uint3 id : SV_DispatchThreadID)
{
    if (all(id.xy < gDim))
    {
        gOut[uint3(id.xy, 0)] = Blur(int2(id.xy), int2(0, 1));
    }
}