#ifndef TONE_MAP_EFFECT_HPP
#define TONE_MAP_EFFECT_HPP

#include <cmath>
#include <algorithm>

#include "PostProcessEffect.h"
#include "RenderSettings.h"
#include "PathManager.h"

struct ToneMapParams
{
	uint32_t Operator;
	float WhitePoint;
	float FilmWhiteClip;
	float _pad;

	DirectX::XMFLOAT4 Film;
	DirectX::XMFLOAT4 WhiteBalance;
	DirectX::XMFLOAT4 Saturation;
	DirectX::XMFLOAT4 Contrast;
	DirectX::XMFLOAT4 Gamma;
	DirectX::XMFLOAT4 Gain;
	DirectX::XMFLOAT4 Offset;

	DirectX::XMFLOAT4 Lens;
};

class ToneMapEffect final : public TypedPostProcessEffect<ToneMapParams>
{
public:
	ToneMapEffect() : TypedPostProcessEffect("ToneMapping", LOCAL_PATH + "Shaders/" + POST_PROCESS_FOLDER + "ToneMapping.hlsl", PostProcessSlot::ReplacingTonemapper) {}

	void SetSettings(const ToneMapSettings& toneMap, const ColorGradingSettings& grading, const LensSettings& lens)
	{
		_toneMap = toneMap;
		_grading = grading;
		_lens = lens;
	}

protected:
	ToneMapParams BuildParams() const override
	{
		ToneMapParams p = {};
		p.Operator = (uint32_t)_toneMap.Operator;
		p.WhitePoint = _toneMap.WhitePoint;
		p.FilmWhiteClip = _toneMap.FilmWhiteClip;
		p.Film = { _toneMap.FilmSlope, _toneMap.FilmToe, _toneMap.FilmShoulder, _toneMap.FilmBlackClip };

		p.WhiteBalance = WhiteBalance(_grading.Temperature, _grading.Tint);
		p.Saturation = _grading.Saturation;
		p.Contrast = _grading.Contrast;
		p.Gamma = _grading.Gamma;
		p.Gain = _grading.Gain;
		p.Offset = _grading.Offset;

		p.Lens = { _lens.ChromaticAberration, _lens.Vignette, _lens.LetterboxAspect, 0.0f };
		return p;
	}

private:
	static DirectX::XMFLOAT3 KelvinToLinearRGB(float kelvin)
	{
		float t = std::clamp(kelvin, 1000.0f, 40000.0f) / 100.0f;

		float r = (t <= 66.0f) ? 255.0f : 329.698727446f * powf(t - 60.0f, -0.1332047592f);
		float g = (t <= 66.0f) ? 99.4708025861f * logf(t) - 161.1195681661f : 288.1221695283f * powf(t - 60.0f, -0.0755148492f);
		float b = (t >= 66.0f) ? 255.0f : (t <= 19.0f ? 0.0f : 138.5177312231f * logf(t - 10.0f) - 305.0447927307f);

		auto toLinear = [](float c) { return powf(std::clamp(c, 1.0f, 255.0f) / 255.0f, 2.2f); };
		return { toLinear(r), toLinear(g), toLinear(b) };
	}

	static DirectX::XMFLOAT4 WhiteBalance(float temperature, float tint)
	{
		DirectX::XMFLOAT3 neutral = KelvinToLinearRGB(6500.0f);
		DirectX::XMFLOAT3 source = KelvinToLinearRGB(temperature);

		DirectX::XMFLOAT3 wb = { neutral.x / source.x, neutral.y / source.y, neutral.z / source.z };
		wb.y *= 1.0f - 0.5f * tint;

		float luma = 0.2126f * wb.x + 0.7152f * wb.y + 0.0722f * wb.z;
		return { wb.x / luma, wb.y / luma, wb.z / luma, 0.0f };
	}

private:
	ToneMapSettings _toneMap;
	ColorGradingSettings _grading;
	LensSettings _lens;
};

#endif // !TONE_MAP_EFFECT_HPP
