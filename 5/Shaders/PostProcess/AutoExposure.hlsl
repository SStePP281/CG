#include "PPSUtil.hlsl"

Texture2D gPrevious : register(t1);

cbuffer ExposureConstants : register(b0)
{
    float gDeltaTime;
    float gSpeedUp;
    float gSpeedDown;
    float gMinEV100;

    float gMaxEV100;
    float gManualEV100;
    float gCompensation;
    uint  gFlags;
};

#define EXPOSURE_AUTO  1
#define EXPOSURE_RESET 2

static const float3 LUMA = float3(0.2126f, 0.7152f, 0.0722f);

float ExposureFromEV100(float ev100)
{
    return 1.0f / (1.2f * exp2(ev100));
}

float4 PSLogLuminance(VSOut pin) : SV_Target
{
    float lum = dot(gLastStep.Sample(gsamLinearClamp, pin.TexC).rgb, LUMA);
    return log2(max(lum, 1e-6f)).xxxx;
}

float4 PSDownsample(VSOut pin) : SV_Target
{
    return gLastStep.Sample(gsamLinearClamp, pin.TexC);
}

float4 PSAdapt(VSOut pin) : SV_Target
{
    float previousEV = gPrevious.Load(int3(0, 0, 0)).r;

    if ((gFlags & EXPOSURE_AUTO) == 0)
    {
        return (gManualEV100 - gCompensation).xxxx;
    }

    float avgLogExposed = gLastStep.Load(int3(0, 0, 0)).r;
    float avgLogLuminance = avgLogExposed - log2(ExposureFromEV100(previousEV));
    float sceneEV = clamp(avgLogLuminance + log2(100.0f / 12.5f), gMinEV100, gMaxEV100);
    float targetEV = sceneEV - gCompensation;

    if (gFlags & EXPOSURE_RESET) { return targetEV.xxxx; }

    float speed = (targetEV > previousEV) ? gSpeedUp : gSpeedDown;
    return lerp(previousEV, targetEV, 1.0f - exp(-gDeltaTime * speed)).xxxx;
}
