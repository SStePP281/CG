#ifndef LENS_SETTINGS_SECTION_HPP
#define LENS_SETTINGS_SECTION_HPP

#include "ProjectSettingsPanel.h"

class LensSettingsSection : public ISettingsSection
{
public:
	explicit LensSettingsSection(LensSettings& s) : _s(s) {}
	const char* Name() const override { return "Lens & Film"; }

	void Draw() override
	{
		ImGui::SliderFloat("Chromatic Aberration", &_s.ChromaticAberration, 0.0f, 5.0f, "%.2f");
		ImGui::SliderFloat("Vignette", &_s.Vignette, 0.0f, 1.0f, "%.2f");

		const float aspects[] = { 0.0f, 1.85f, 2.0f, 2.39f, 2.76f };
		const char* names[] = { "Off", "1.85 : 1", "2.00 : 1", "2.39 : 1", "2.76 : 1" };

		int current = 0;
		for (int i = 0; i < IM_ARRAYSIZE(aspects); i++) { if (aspects[i] == _s.LetterboxAspect) { current = i; } }
		if (ImGui::Combo("Letterbox", &current, names, IM_ARRAYSIZE(names))) { _s.LetterboxAspect = aspects[current]; }

		if (ImGui::Button("Reset")) { _s = LensSettings{}; }
	}

private:
	LensSettings& _s;
};

#endif // !LENS_SETTINGS_SECTION_HPP
