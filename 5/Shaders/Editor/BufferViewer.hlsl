#include "../Common.hlsli"
#include "../Shadow.hlsli"

#define VIEW_BASE_COLOR 1
#define VIEW_NORMAL     2
#define VIEW_METALLIC   3
#define VIEW_ROUGHNESS  4
#define VIEW_AO         5
#define VIEW_DEPTH      6
#define VIEW_VELOCITY   7
#define VIEW_SHADOW     8

Texture2D gAlbedo : register(t0);
Texture2D gNormal : register(t1);
Texture2D gMatData : register(t2);
Texture2D gDepth : register(t3);
Texture2D<uint2> gStencil : register(t4);

Texture2D gVelocity : register(t5);

SamplerState gsamPointClamp : register(s1);

cbuffer cbView : register(b1)
{
    uint gBufferIndex;
    uint gShadowMode;
};

static const float3 SKY_COLOR = float3(0.0f, 0.0f, 0.0f);

float VisualizeDepth(float viewZ)
{
    return sqrt(saturate((viewZ - gNearZ) / (gFarZ - gNearZ)));
}

FullscreenVSOut VS(uint vid : SV_VertexID)
{
    return FullscreenTriangle(vid);
}

float4 PS(FullscreenVSOut pin) : SV_Target
{
    float2 uv = pin.TexC;

    if (gBufferIndex == VIEW_VELOCITY)
    {
        float2 v = gVelocity.Sample(gsamPointClamp, uv).xy;
        return float4(abs(v) * 100.0f, 0.0f, 1.0f);
    }

    float depth = gDepth.Sample(gsamPointClamp, uv).r;
    if (depth >= 1.0f) { return float4(SKY_COLOR, 1.0f); }

    float3 posW = ReconstructPosition(uv, depth);
    float viewZ = mul(float4(posW, 1.0f), gView).z;

    float3 albedo = gAlbedo.Sample(gsamPointClamp, uv).rgb;
    float3 N = normalize(gNormal.Sample(gsamPointClamp, uv).xyz);
    float4 matData = gMatData.Sample(gsamPointClamp, uv);

    switch (gBufferIndex)
    {
        case VIEW_BASE_COLOR:
            return float4(albedo, 1.0f);
        case VIEW_NORMAL:
            return float4(N * 0.5f + 0.5f, 1.0f);
        case VIEW_METALLIC:
            return float4(matData.rrr, 1.0f);
        case VIEW_ROUGHNESS:
            return float4(matData.ggg, 1.0f);
        case VIEW_AO:
            return float4(matData.bbb, 1.0f);
        case VIEW_DEPTH:
            return float4(VisualizeDepth(viewZ).xxx, 1.0f);
        case VIEW_SHADOW:
{
                float shadow = 1.0f;

                switch (gShadowMode)
                {
                    case SHADOW_MODE_CASCADE:
                        shadow = CalcCascadedShadow(posW, viewZ);
                        break;

                    case SHADOW_MODE_RAYTRACING:
                        shadow = CalcRayTracedShadow(uint2(pin.PosH.xy));
                        break;

                    default:
                        break;
                }

                return float4(shadow.xxx, 1.0f);
            }
    }

    return float4(1.0f, 0.0f, 1.0f, 1.0f);
}
