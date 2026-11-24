#include "PPSUtil.hlsl"

#define TONEMAP_NONE              0
#define TONEMAP_REINHARD          1
#define TONEMAP_REINHARD_EXTENDED 2
#define TONEMAP_HABLE             3
#define TONEMAP_ACES              4
#define TONEMAP_ACES_FITTED       5
#define TONEMAP_AGX               6
#define TONEMAP_PBR_NEUTRAL       7
#define TONEMAP_UCHIMURA          8
#define TONEMAP_UE_FILMIC         9

cbuffer ToneMapParams : register(b0)
{
    uint gOperator;
    float gWhitePoint;
    float gFilmWhiteClip;
    float _pad;

    float4 gFilm; // Slope, Toe, Shoulder, BlackClip
    float4 gWhiteBalance;
    float4 gSaturation;
    float4 gContrast;
    float4 gGamma;
    float4 gGain;
    float4 gOffset;

    float4 gLens;
}

static const float3 LUMA = float3(0.2126f, 0.7152f, 0.0722f);
static const float MIDDLE_GREY = 0.18f;

float3 SampleScene(float2 uv)
{
    float2 offset = (uv - 0.5f) * gLens.x * 0.01f;
    float r = gLastStep.Sample(gsamLinearClamp, uv + offset).r;
    float g = gLastStep.Sample(gsamLinearClamp, uv).g;
    float b = gLastStep.Sample(gsamLinearClamp, uv - offset).b;
    return float3(r, g, b);
}

float VignetteMask(float2 uv, float aspect)
{
    float2 d = (uv - 0.5f) * float2(aspect, 1.0f) * 2.0f / sqrt(aspect * aspect + 1.0f);
    float r2 = dot(d, d);
    float falloff = 1.0f / ((1.0f + r2) * (1.0f + r2));
    return lerp(1.0f, falloff, gLens.y);
}

bool InLetterbox(float2 uv, float aspect)
{
    float target = gLens.z;
    float bar = (target > 0.0f && aspect < target) ? 0.5f * (1.0f - aspect / target) : 0.0f;
    return uv.y < bar || uv.y > 1.0f - bar;
}

float3 ColorGrade(float3 c)
{
    c *= gWhiteBalance.rgb;

    float luma = dot(c, LUMA);
    c = max(lerp(luma.xxx, c, gSaturation.rgb * gSaturation.a), 0.0f);

    c = pow(c / MIDDLE_GREY, gContrast.rgb * gContrast.a) * MIDDLE_GREY;
    c = pow(c, 1.0f / max(gGamma.rgb * gGamma.a, 1e-3f));

    c = c * (gGain.rgb * gGain.a) + (gOffset.rgb + gOffset.a);

    return max(c, 0.0f);
}

float3 ToneMapReinhard(float3 x)
{
    return x / (x + 1.0f);
}

float3 ToneMapReinhardExtended(float3 x, float white)
{
    return x * (1.0f + x / (white * white)) / (1.0f + x);
}

float3 HableCurve(float3 x)
{
    const float A = 0.15f, B = 0.50f, C = 0.10f, D = 0.20f, E = 0.02f, F = 0.30f;
    return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / F;
}

float3 ToneMapHable(float3 x, float white)
{
    return HableCurve(x) / HableCurve(white.xxx);
}

float3 ToneMapACES(float3 x)
{
    const float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

static const float3x3 ACESInputMat =
{
    0.59719f, 0.35458f, 0.04823f,
    0.07600f, 0.90834f, 0.01566f,
    0.02840f, 0.13383f, 0.83777f
};

static const float3x3 ACESOutputMat =
{
     1.60475f, -0.53108f, -0.07367f,
    -0.10208f,  1.10813f, -0.00605f,
    -0.00327f, -0.07276f,  1.07602f
};

float3 RRTAndODTFit(float3 v)
{
    float3 a = v * (v + 0.0245786f) - 0.000090537f;
    float3 b = v * (0.983729f * v + 0.4329510f) + 0.238081f;
    return a / b;
}

float3 ToneMapACESFitted(float3 x)
{
    x = mul(ACESInputMat, x);
    x = RRTAndODTFit(x);
    x = mul(ACESOutputMat, x);
    return saturate(x);
}

static const float3x3 AgXInset =
{
    0.842479062253094f,  0.0423282422610123f, 0.0423756549057051f,
    0.0784335999999992f, 0.878468636469772f,  0.0784336f,
    0.0792237451477643f, 0.0791661274605434f, 0.879142973793104f
};

static const float3x3 AgXOutset =
{
     1.19687900512017f,  -0.0528968517574562f, -0.0529716355144438f,
    -0.0980208811401368f, 1.15190312990417f,   -0.0980434501171241f,
    -0.0990297440797205f, -0.0989611768448433f, 1.15107367264116f
};

float3 AgXContrast(float3 x)
{
    float3 x2 = x * x;
    float3 x4 = x2 * x2;
    return 15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x + 0.4298f * x2 + 0.1191f * x - 0.00232f;
}

float3 ToneMapAgX(float3 x)
{
    const float minEv = -12.47393f;
    const float maxEv = 4.026069f;

    x = mul(x, AgXInset);
    x = clamp(log2(max(x, 1e-10f)), minEv, maxEv);
    x = (x - minEv) / (maxEv - minEv);
    x = AgXContrast(x);
    x = mul(x, AgXOutset);

    return pow(saturate(x), 2.2f);
}

float3 ToneMapPBRNeutral(float3 color)
{
    const float startCompression = 0.8f - 0.04f;
    const float desaturation = 0.15f;

    float x = min(color.r, min(color.g, color.b));
    float offset = (x < 0.08f) ? x - 6.25f * x * x : 0.04f;
    color -= offset;

    float peak = max(color.r, max(color.g, color.b));

    const float d = 1.0f - startCompression;
    float newPeak = 1.0f - d * d / (peak + d - startCompression);
    float3 compressed = color * (newPeak / max(peak, 1e-6f));

    float g = 1.0f - 1.0f / (desaturation * (peak - newPeak) + 1.0f);
    compressed = lerp(compressed, newPeak.xxx, g);

    return (peak < startCompression) ? color : compressed;
}

float3 ToneMapUchimura(float3 x)
{
    const float P = 1.0f;  // max brightness
    const float a = 1.0f;  // contrast
    const float m = 0.22f; // linear section start
    const float l = 0.4f;  // linear section length
    const float c = 1.33f; // black tightness
    const float b = 0.0f;  // pedestal

    float l0 = ((P - m) * l) / a;
    float S0 = m + l0;
    float S1 = m + a * l0;
    float C2 = (a * P) / (P - S1);
    float CP = -C2 / P;

    float3 w0 = 1.0f - smoothstep(0.0f, m, x);
    float3 w2 = step(m + l0, x);
    float3 w1 = 1.0f - w0 - w2;

    float3 T = m * pow(max(x / m, 0.0f), c) + b;
    float3 S = P - (P - S1) * exp(CP * (x - S0));
    float3 L = m + a * (x - m);

    return T * w0 + L * w1 + S * w2;
}

static const float3x3 sRGB_2_AP1 =
{
    0.6131324224f, 0.3395380158f, 0.0474166960f,
    0.0701243808f, 0.9163940113f, 0.0134515240f,
    0.0205876575f, 0.1095745716f, 0.8697854040f
};

static const float3x3 AP1_2_sRGB =
{
     1.7048586763f, -0.6217160219f, -0.0832993717f,
    -0.1300768242f,  1.1407357748f, -0.0105598017f,
    -0.0239640729f, -0.1289755083f,  1.1530140189f
};

static const float3 AP1_RGB2Y = float3(0.2722287168f, 0.6740817658f, 0.0536895174f);

float3 ToneMapUEFilmic(float3 linearColor)
{
    const float slope = gFilm.x;
    const float toe = gFilm.y;
    const float shoulder = gFilm.z;
    const float blackClip = gFilm.w;
    const float whiteClip = gFilmWhiteClip;

    float3 colorAP1 = mul(sRGB_2_AP1, linearColor);

    const float toeScale = 1.0f + blackClip - toe;
    const float shoulderScale = 1.0f + whiteClip - shoulder;

    const float inMatch = 0.18f;
    const float outMatch = 0.18f;

    float toeMatch;
    if (toe > 0.8f)
    {
        toeMatch = (1.0f - toe - outMatch) / slope + log10(inMatch);
    }
    else
    {
        const float bt = (outMatch + blackClip) / toeScale - 1.0f;
        toeMatch = log10(inMatch) - 0.5f * log((1.0f + bt) / (1.0f - bt)) * (toeScale / slope);
    }

    float straightMatch = (1.0f - toe) / slope - toeMatch;
    float shoulderMatch = shoulder / slope - straightMatch;

    float3 logColor = log10(max(colorAP1, 1e-10f));
    float3 straightColor = slope * (logColor + straightMatch);

    float3 toeColor = (-blackClip) + (2.0f * toeScale) / (1.0f + exp((-2.0f * slope / toeScale) * (logColor - toeMatch)));
    float3 shoulderColor = (1.0f + whiteClip) - (2.0f * shoulderScale) / (1.0f + exp((2.0f * slope / shoulderScale) * (logColor - shoulderMatch)));

    toeColor = (logColor < toeMatch) ? toeColor : straightColor;
    shoulderColor = (logColor > shoulderMatch) ? shoulderColor : straightColor;

    float3 t = saturate((logColor - toeMatch) / (shoulderMatch - toeMatch));
    t = (shoulderMatch < toeMatch) ? 1.0f - t : t;
    t = (3.0f - 2.0f * t) * t * t;

    float3 toneColor = lerp(toeColor, shoulderColor, t);
    toneColor = lerp(dot(toneColor, AP1_RGB2Y).xxx, toneColor, 0.93f);

    return max(mul(AP1_2_sRGB, toneColor), 0.0f);
}

float4 PS(VSOut pin) : SV_Target
{
    float width, height;
    gLastStep.GetDimensions(width, height);
    float aspect = width / height;

    if (InLetterbox(pin.TexC, aspect)) { return float4(0.0f, 0.0f, 0.0f, 1.0f); }

    float3 hdr = max(SampleScene(pin.TexC), 0.0f);
    hdr *= VignetteMask(pin.TexC, aspect);
    hdr = ColorGrade(hdr);

    float3 ldr;
    [branch] switch (gOperator)
    {
        case TONEMAP_REINHARD:          ldr = ToneMapReinhard(hdr);                      break;
        case TONEMAP_REINHARD_EXTENDED: ldr = ToneMapReinhardExtended(hdr, gWhitePoint); break;
        case TONEMAP_HABLE:             ldr = ToneMapHable(hdr, gWhitePoint);            break;
        case TONEMAP_ACES:              ldr = ToneMapACES(hdr);                          break;
        case TONEMAP_ACES_FITTED:       ldr = ToneMapACESFitted(hdr);                    break;
        case TONEMAP_AGX:               ldr = ToneMapAgX(hdr);                           break;
        case TONEMAP_PBR_NEUTRAL:       ldr = ToneMapPBRNeutral(hdr);                    break;
        case TONEMAP_UCHIMURA:          ldr = ToneMapUchimura(hdr);                      break;
        case TONEMAP_UE_FILMIC:         ldr = ToneMapUEFilmic(hdr);                      break;
        case TONEMAP_NONE:
        default:                        ldr = hdr;                                       break;
    }

    return float4(LinearToSRGB(saturate(ldr)), 1.0f);
}
