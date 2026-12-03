#ifndef RENDER_SETTINGS_HPP
#define RENDER_SETTINGS_HPP

#include <windows.h>
#include <DirectXMath.h>
#include <cstdint>

struct Resolution
{
	UINT Width = 0;
	UINT Height = 0;

	DirectX::XMFLOAT2 ToFloat2() const { return { (float)Width, (float)Height }; }
	DirectX::XMFLOAT2 InvFloat2() const { return { 1.0f / Width, 1.0f / Height }; }

	Resolution operator*(float s) const
	{
		return { (UINT)(Width * s), (UINT)(Height * s) };
	}

	bool operator==(const Resolution& other) const
	{
		return Width == other.Width && Height == other.Height;
	}

	bool operator!=(const Resolution& other) const
	{
		return !(*this == other);
	}
};

struct DisplaySettings
{
	Resolution WindowSize = { 1920, 1080 };
	bool Fullscreen = false;
	bool VSync = false;

	bool operator==(const DisplaySettings& other) const
	{
		return WindowSize == other.WindowSize && Fullscreen == other.Fullscreen && VSync == other.VSync;
	}

	bool operator!=(const DisplaySettings& other) const
	{
		return !(*this == other);
	}
};

struct ShadowSettings
{
	enum class ShadowMode { None, CascadedShadowMap, RayTraced };

	ShadowMode Mode = ShadowMode::CascadedShadowMap;

	//CascadedShadowMa
	bool EnableTerrainShadow = false;
	UINT ShadowTextureSize = 2048;

	bool operator==(const ShadowSettings& other) const
	{
		if (Mode == other.Mode)
		{
			switch (Mode)
			{
			case ShadowMode::None: return true;
			case ShadowMode::CascadedShadowMap: return ShadowTextureSize == other.ShadowTextureSize && EnableTerrainShadow == other.EnableTerrainShadow;
			case ShadowMode::RayTraced: return true;
			}
		}
		
		return false;
	}

	bool operator!=(const ShadowSettings& other) const
	{
		return !(*this == other);
	}
};

struct AASettings
{
	enum class AAMode { None, TAA, DLAA };

	enum class UpscalePreset { DLAA, Quality, Balanced, Performance, UltraPerformance, Custom };

	AAMode Mode = AAMode::TAA;
	UpscalePreset Preset = UpscalePreset::DLAA;
	float RenderScale = 1.0f;

	bool operator==(const AASettings& other) const
	{
		return Mode == other.Mode && Preset == other.Preset && RenderScale == other.RenderScale;
	}

	bool operator!=(const AASettings& other) const
	{
		return !(*this == other);
	}
};

enum class ToneMapOperator : uint32_t
{
	None,
	Reinhard,
	ReinhardExtended,
	Hable,
	ACES,
	ACESFitted,
	AgX,
	PBRNeutral,
	Uchimura,
	UEFilmic,
	Count
};

struct ToneMapSettings
{
	ToneMapOperator Operator = ToneMapOperator::UEFilmic;
	float WhitePoint = 4.0f;

	float FilmSlope = 0.7f;
	float FilmToe = 0.3f;
	float FilmShoulder = 0.26f;
	float FilmBlackClip = 0.0f;
	float FilmWhiteClip = 0.0f;
};

struct ColorGradingSettings
{
	float Temperature = 6500.0f;
	float Tint = 0.0f;

	DirectX::XMFLOAT4 Saturation = { 0.8f, 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 Contrast = { 1.0f, 1.0f, 1.0f, 1.4f };
	DirectX::XMFLOAT4 Gamma = { 1.0f, 1.0f, 1.0f, 0.91f };
	DirectX::XMFLOAT4 Gain = { 1.0f, 1.0f, 1.0f, 2.0f };
	DirectX::XMFLOAT4 Offset = { 0.0f, 0.0f, 0.0f, 0.0f };
};

struct ExposureSettings
{
	bool Auto = false;
	float ManualEV100 = 16.75f;
	float Compensation = 0.0f;
	float MinEV100 = 8.0f;
	float MaxEV100 = 18.0f;
	float SpeedUp = 3.0f;
	float SpeedDown = 1.0f;
};

struct BloomSettings
{
	bool Enabled = true;
	float Intensity = 0.04f;
	float Radius = 1.0f;
};

struct LensSettings
{
	float ChromaticAberration = 0.0f;
	float Vignette = 0.4f;
	float LetterboxAspect = 0.0f;
};

struct RenderSettings
{
	DisplaySettings Display;
	AASettings AA;

	ShadowSettings Shadow;
	ToneMapSettings ToneMap;
	ColorGradingSettings ColorGrading;
	ExposureSettings Exposure;
	BloomSettings Bloom;
	LensSettings Lens;

	bool operator==(const RenderSettings& other) const
	{
		return Shadow == other.Shadow && AA == other.AA;
	}

	bool operator!=(const RenderSettings& other) const
	{
		return !(*this == other);
	}
};

inline const wchar_t* ToString(AASettings::UpscalePreset p)
{
	switch (p)
	{
		case AASettings::UpscalePreset::DLAA:             return L"DLAA";
		case AASettings::UpscalePreset::Quality:          return L"Quality";
		case AASettings::UpscalePreset::Balanced:         return L"Balanced";
		case AASettings::UpscalePreset::Performance:      return L"Performance";
		case AASettings::UpscalePreset::UltraPerformance: return L"Ultra Perf";
		case AASettings::UpscalePreset::Custom:           return L"Custom";
		default:                              return L"?";
	}
}

inline const wchar_t* ToString(AASettings::AAMode m)
{
	switch (m)
	{
	case AASettings::AAMode::None: return L"None";
	case AASettings::AAMode::TAA:  return L"TAA";
	case AASettings::AAMode::DLAA: return L"DLSS";
	}
	return L"?";
}

inline const char* ToString(ToneMapOperator op)
{
	switch (op)
	{
	case ToneMapOperator::None:             return "None";
	case ToneMapOperator::Reinhard:         return "Reinhard";
	case ToneMapOperator::ReinhardExtended: return "Reinhard Extended";
	case ToneMapOperator::Hable:            return "Hable (Uncharted 2)";
	case ToneMapOperator::ACES:             return "ACES (Narkowicz)";
	case ToneMapOperator::ACESFitted:       return "ACES Fitted (Hill)";
	case ToneMapOperator::AgX:              return "AgX";
	case ToneMapOperator::PBRNeutral:       return "Khronos PBR Neutral";
	case ToneMapOperator::Uchimura:         return "Uchimura (GT)";
	case ToneMapOperator::UEFilmic:         return "UE Filmic";
	default:                                return "?";
	}
}

#endif // !RENDER_SETTINGS_HPP
