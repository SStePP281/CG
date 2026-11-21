#include "TestPanel.h"

void TestPanel::Draw()
{
    ImGui::Begin("Graphics Debugger");

    ImGui::Text("DirectX 12 Renderer");

    ImGui::Separator();

    ImGui::Text("FPS: %.1f", 1000.0f / ImGui::GetTime());

    ImGui::End();
}
