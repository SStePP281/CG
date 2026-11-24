#ifndef COLOR_GRADING_SETTINGS_SECTION_HPP
#define COLOR_GRADING_SETTINGS_SECTION_HPP

#include "ProjectSettingsPanel.h"

class ColorGradingSettingsSection : public ISettingsSection
{
public:
	explicit ColorGradingSettingsSection(ColorGradingSettings& s) : _s(s) {}
	const char* Name() const override { return "Color Grading"; }

	void Draw() override
	{
		ImGui::SliderFloat("Temperature", &_s.Temperature, 1500.0f, 15000.0f, "%.0f K");
		ImGui::SliderFloat("Tint", &_s.Tint, -1.0f, 1.0f, "%.2f");

		ImGui::SeparatorText("Global");
		DrawParam("Saturation", _s.Saturation, 0.0f, 3.0f, false);
		DrawParam("Contrast", _s.Contrast, 0.0f, 3.0f, false);
		DrawParam("Gamma", _s.Gamma, 0.1f, 3.0f, false);
		DrawParam("Gain", _s.Gain, 0.0f, 3.0f, false);
		DrawParam("Offset", _s.Offset, -0.5f, 0.5f, true);

		ImGui::Spacing();
		if (ImGui::Button("Reset")) { _s = ColorGradingSettings{}; }
	}

private:
	static void DrawParam(const char* label, DirectX::XMFLOAT4& v, float min, float max, bool additive)
	{
		ImGui::PushID(label);

		ImGui::SliderFloat(label, &v.w, min, max, "%.2f");

		float effective[3];
		for (int i = 0; i < 3; i++) { effective[i] = additive ? (&v.x)[i] + v.w : (&v.x)[i] * v.w; }

		if (ImGui::DragFloat3("RGB", effective, 0.01f, min, max, "%.2f"))
		{
			if (!additive && v.w == 0.0f) { v.w = 1.0f; }
			for (int i = 0; i < 3; i++) { (&v.x)[i] = additive ? effective[i] - v.w : effective[i] / v.w; }
		}

		ImGui::PopID();
	}

private:
	ColorGradingSettings& _s;
};

#endif // !COLOR_GRADING_SETTINGS_SECTION_HPP
