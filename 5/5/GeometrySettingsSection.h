#ifndef GEOMETRY_SETTINGS_SECTION_HPP
#define GEOMETRY_SETTINGS_SECTION_HPP

#include "ProjectSettingsPanel.h"

class GeometrySettingsSection : public ISettingsSection
{
public:
	explicit GeometrySettingsSection(GeometrySettings& s) : _s(s) {}
	const char* Name() const override { return "Geometry"; }

	void Draw() override
	{
		DrawMode();
		DrawCommon();

		if (_s.Mode == GeometryMode::MeshShader) { DrawMeshShader(); }
	}

private:
	void DrawMode()
	{
		static const char* modes[] = { "Classic", "Mesh Shader" };

		if (!_s.MeshShaderAvailable && _s.Mode == GeometryMode::MeshShader)
		{
			_s.Mode = GeometryMode::Classic;
		}

		int mode = (int)_s.Mode;
		const int count = _s.MeshShaderAvailable ? 2 : 1;

		if (ImGui::Combo("Mode", &mode, modes, count))
		{
			_s.Mode = (GeometryMode)mode;
		}

		if (!_s.MeshShaderAvailable)
		{
			ImGui::TextDisabled("Mesh Shader pipeline: not supported on this device");
		}
	}

	void DrawCommon()
	{
		ImGui::Checkbox("Frustum Culling (objects)", &_s.FrustumCulling);
	}

	void DrawMeshShader()
	{
		ImGui::SeparatorText("Meshlets");

		ImGui::Checkbox("Meshlet Frustum Culling", &_s.MeshletFrustumCulling);
		ImGui::Checkbox("Meshlet Cone Culling", &_s.MeshletConeCulling);
		ImGui::Checkbox("Debug Meshlet Colors", &_s.DebugMeshletColors);
	}

private:
	GeometrySettings& _s;
};

#endif // !GEOMETRY_SETTINGS_SECTION_HPP