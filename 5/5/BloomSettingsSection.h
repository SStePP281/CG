#ifndef BLOOM_SETTINGS_SECTION_HPP
#define BLOOM_SETTINGS_SECTION_HPP

#include "ProjectSettingsPanel.h"

class BloomSettingsSection : public ISettingsSection
{
public:
	explicit BloomSettingsSection(BloomSettings& s) : _s(s) {}
	const char* Name() const override { return "Bloom"; }

	void Draw() override
	{
		ImGui::Checkbox("Enabled", &_s.Enabled);
		ImGui::SliderFloat("Intensity", &_s.Intensity, 0.0f, 0.3f, "%.3f");
		ImGui::SliderFloat("Radius", &_s.Radius, 0.5f, 3.0f, "%.2f");

		if (ImGui::Button("Reset")) { _s = BloomSettings{}; }
	}

private:
	BloomSettings& _s;
};

#endif // !BLOOM_SETTINGS_SECTION_HPP
