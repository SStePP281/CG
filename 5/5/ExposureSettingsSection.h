#ifndef EXPOSURE_SETTINGS_SECTION_HPP
#define EXPOSURE_SETTINGS_SECTION_HPP

#include "ProjectSettingsPanel.h"

class ExposureSettingsSection : public ISettingsSection
{
public:
	explicit ExposureSettingsSection(ExposureSettings& s) : _s(s) {}
	const char* Name() const override { return "Exposure"; }

	void Draw() override
	{
		ImGui::Checkbox("Auto Exposure", &_s.Auto);

		if (!_s.Auto)
		{
			ImGui::SliderFloat("EV100", &_s.ManualEV100, -2.0f, 20.0f, "%.2f");
		}
		else
		{
			ImGui::SliderFloat("Min EV100", &_s.MinEV100, -2.0f, 20.0f, "%.1f");
			ImGui::SliderFloat("Max EV100", &_s.MaxEV100, -2.0f, 20.0f, "%.1f");
			if (_s.MaxEV100 < _s.MinEV100) { _s.MaxEV100 = _s.MinEV100; }

			ImGui::SliderFloat("Speed Up", &_s.SpeedUp, 0.1f, 10.0f, "%.1f");
			ImGui::SliderFloat("Speed Down", &_s.SpeedDown, 0.1f, 10.0f, "%.1f");
		}

		ImGui::SliderFloat("Compensation", &_s.Compensation, -5.0f, 5.0f, "%.2f EV");

		if (ImGui::Button("Reset"))
		{
			bool autoMode = _s.Auto;
			_s = ExposureSettings{};
			_s.Auto = autoMode;
		}
	}

private:
	ExposureSettings& _s;
};

#endif // !EXPOSURE_SETTINGS_SECTION_HPP
