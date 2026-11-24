#ifndef TONE_MAP_SETTINGS_SECTION_HPP
#define TONE_MAP_SETTINGS_SECTION_HPP

#include "ProjectSettingsPanel.h"

class ToneMapSettingsSection : public ISettingsSection
{
public:
	explicit ToneMapSettingsSection(ToneMapSettings& s) : _s(s) {}
	const char* Name() const override { return "Tone Mapping"; }

	void Draw() override
	{
		if (ImGui::BeginCombo("Operator", ToString(_s.Operator)))
		{
			for (uint32_t i = 0; i < (uint32_t)ToneMapOperator::Count; i++)
			{
				ToneMapOperator op = (ToneMapOperator)i;
				bool selected = (op == _s.Operator);
				if (ImGui::Selectable(ToString(op), selected) && !selected) { _s = DefaultsFor(op); }
				if (selected) { ImGui::SetItemDefaultFocus(); }
			}
			ImGui::EndCombo();
		}

		if (UsesWhitePoint(_s.Operator))
		{
			ImGui::SliderFloat("White Point", &_s.WhitePoint, 1.0f, 20.0f, "%.2f");
		}

		if (_s.Operator == ToneMapOperator::UEFilmic)
		{
			ImGui::SeparatorText("Film");
			ImGui::SliderFloat("Slope", &_s.FilmSlope, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("Toe", &_s.FilmToe, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("Shoulder", &_s.FilmShoulder, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("Black Clip", &_s.FilmBlackClip, 0.0f, 1.0f, "%.2f");
			ImGui::SliderFloat("White Clip", &_s.FilmWhiteClip, 0.0f, 1.0f, "%.2f");
		}

		if (ImGui::Button("Reset")) { _s = DefaultsFor(_s.Operator); }
	}

private:
	static bool UsesWhitePoint(ToneMapOperator op)
	{
		return op == ToneMapOperator::ReinhardExtended || op == ToneMapOperator::Hable;
	}

	static ToneMapSettings DefaultsFor(ToneMapOperator op)
	{
		ToneMapSettings s;
		s.Operator = op;
		s.WhitePoint = (op == ToneMapOperator::Hable) ? 11.2f : 4.0f;
		return s;
	}

	ToneMapSettings& _s;
};

#endif // !TONE_MAP_SETTINGS_SECTION_HPP
