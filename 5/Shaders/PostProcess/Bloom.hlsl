#include "PPSUtil.hlsl"

Texture2D gBloom : register(t1);

cbuffer BloomConstants : register(b0)
{
    float2 gTexel;
    float  gRadius;
    uint   gKarisAverage;

    float  gIntensity;
    float3 _pad;
};

static const float3 LUMA = float3(0.2126f, 0.7152f, 0.0722f);

float3 Tap(float2 uv)
{
    return gLastStep.Sample(gsamLinearClamp, uv).rgb;
}

float KarisWeight(float3 c)
{
    return 1.0f / (1.0f + dot(c, LUMA));
}

float4 PSDownsample(VSOut pin) : SV_Target
{
    float2 uv = pin.TexC;
    float x = gTexel.x;
    float y = gTexel.y;

    float3 a = Tap(uv + float2(-2 * x,  2 * y));
    float3 b = Tap(uv + float2( 0,      2 * y));
    float3 c = Tap(uv + float2( 2 * x,  2 * y));
    float3 d = Tap(uv + float2(-2 * x,  0));
    float3 e = Tap(uv);
    float3 f = Tap(uv + float2( 2 * x,  0));
    float3 g = Tap(uv + float2(-2 * x, -2 * y));
    float3 h = Tap(uv + float2( 0,     -2 * y));
    float3 i = Tap(uv + float2( 2 * x, -2 * y));
    float3 j = Tap(uv + float2(-x,  y));
    float3 k = Tap(uv + float2( x,  y));
    float3 l = Tap(uv + float2(-x, -y));
    float3 m = Tap(uv + float2( x, -y));

    float3 result;
    if (gKarisAverage != 0)
    {
        float3 g0 = (a + b + d + e) * 0.25f;
        float3 g1 = (b + c + e + f) * 0.25f;
        float3 g2 = (d + e + g + h) * 0.25f;
        float3 g3 = (e + f + h + i) * 0.25f;
        float3 g4 = (j + k + l + m) * 0.25f;

        float w0 = KarisWeight(g0) * 0.125f;
        float w1 = KarisWeight(g1) * 0.125f;
        float w2 = KarisWeight(g2) * 0.125f;
        float w3 = KarisWeight(g3) * 0.125f;
        float w4 = KarisWeight(g4) * 0.5f;

        result = (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / (w0 + w1 + w2 + w3 + w4);
    }
    else
    {
        result = e * 0.125f + (a + c + g + i) * 0.03125f + (b + d + f + h) * 0.0625f + (j + k + l + m) * 0.125f;
    }

    return float4(max(result, 0.0f), 1.0f);
}

float4 PSUpsample(VSOut pin) : SV_Target
{
    float2 uv = pin.TexC;
    float x = gTexel.x * gRadius;
    float y = gTexel.y * gRadius;

    float3 result = Tap(uv) * 4.0f;
    result += (Tap(uv + float2(-x, 0)) + Tap(uv + float2(x, 0)) + Tap(uv + float2(0, -y)) + Tap(uv + float2(0, y))) * 2.0f;
    result += Tap(uv + float2(-x, -y)) + Tap(uv + float2(x, -y)) + Tap(uv + float2(-x, y)) + Tap(uv + float2(x, y));

    return float4(result / 16.0f, 1.0f);
}

float4 PSComposite(VSOut pin) : SV_Target
{
    float3 scene = Tap(pin.TexC);
    float3 bloom = gBloom.Sample(gsamLinearClamp, pin.TexC).rgb;

    return float4(lerp(scene, bloom, gIntensity), 1.0f);
}
