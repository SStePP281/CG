#ifndef SHADOW_SETTINGS_SECTION_HPP
#define SHADOW_SETTINGS_SECTION_HPP

#include "ProjectSettingsPanel.h"

class ShadowSettingsSection : public ISettingsSection
{
public:
	explicit ShadowSettingsSection(ShadowSettings& s) : _s(s) {}
	const char* Name() const override { return "Shadows"; }

	void Draw() override
	{
		DrawMode();

		switch (_s.Mode)
		{
		case ShadowMode::CascadedShadowMap: DrawClassic(); break;
		case ShadowMode::RayTraced:         DrawMeshShader(); break;
		default: break;
		}
	}

private:
	ShadowSettings& _s;

private:
	void DrawMode()
	{
		static const char* modes[] = { "Off", "Cascaded Shadow Map", "Ray Traced" };

		int mode = (int)_s.Mode;
		const int count = _s.RtAvailable ? 3 : 2;

		if (ImGui::Combo("Mode", &mode, modes, count))
		{
			_s.Mode = (ShadowMode)mode;
		}

		if (!_s.RtAvailable) { ImGui::TextDisabled("Ray tracing: not supported on this device"); }
	}

	void DrawClassic()
	{
		ImGui::Checkbox("Terrain Shadows", &_s.EnableTerrainShadow);

		static const UINT sizes[] = { 1024, 2048, 4096, 8192 };
		static const char* names[] = { "1024", "2048", "4096", "8192" };
		int cur = 0;
		for (int i = 0; i < 4; i++) { if (sizes[i] == _s.ShadowTextureSize) { cur = i; } }
		if (ImGui::Combo("Shadow Map Size", &cur, names, 4)) { _s.ShadowTextureSize = sizes[cur]; }

		if (ImGui::DragFloat3("Cascade Far", _s.CascadeSplits, 1.0f, 1.0f, 5000.0f))
		{
			_s.CascadeSplits[1] = std::max(_s.CascadeSplits[1], _s.CascadeSplits[0] + 1.0f);
			_s.CascadeSplits[2] = std::max(_s.CascadeSplits[2], _s.CascadeSplits[1] + 1.0f);
		}

		ImGui::SliderFloat("Depth Bias", &_s.DepthBias, 0.0f, 0.01f, "%.4f");
	}

	void DrawMeshShader()
	{
		static const char* methods[] = { "Stochastic (TAA / DLSS)", "Filtered (screen-space blur)" };
		int method = (int)_s.RtMethod;
		if (ImGui::Combo("Denoise", &method, methods, 2)) { _s.RtMethod = (ShadowSettings::RtShadowMethod)method; }

		if (_s.RtMethod == ShadowSettings::RtShadowMethod::Stochastic)
		{
			int rays = (int)_s.RtRaysPerPixel;
			if (ImGui::SliderInt("Rays per pixel", &rays, 1, 8)) { _s.RtRaysPerPixel = (UINT)rays; }
			ImGui::TextDisabled("Noise is resolved by TAA or DLSS, keep AA enabled");
		}
		else
		{
			ImGui::SliderFloat("Max blur radius (px)", &_s.RtMaxFilterRadius, 1.0f, 64.0f, "%.0f");
		}

		if (ImGui::TreeNode("Advanced"))
		{
			if (_s.RtMethod == ShadowSettings::RtShadowMethod::Filtered)
			{
				ImGui::SliderFloat("Depth tolerance", &_s.RtDepthTolerance, 0.001f, 0.1f, "%.3f");
				ImGui::SliderInt("Dilate radius", &_s.RtDilateRadius, 1, 32);
			}
			ImGui::SliderFloat("Ray TMin", &_s.RtTMin, 1e-4f, 1e-1f, "%.4f", ImGuiSliderFlags_Logarithmic);
			ImGui::TreePop();
		}
	}
};

#endif // !SHADOW_SETTINGS_SECTION_HPP
