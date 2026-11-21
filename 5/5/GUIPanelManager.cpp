#include "GUIPanelManager.h"
#include "imgui.h"

void GUIPanelManager::Draw()
{
    for (auto& panel : _panels)
    {
        if (panel->IsOpen())
        {
            panel->Draw();
        }
    }
}

void GUIPanelManager::DrawMenuBar()
{
    if (ImGui::BeginMenu("Panels"))
    {
        for (auto& panel : _panels)
        {
            bool isOpen = panel->IsOpen();

            if (ImGui::MenuItem(panel->GetName().c_str(), nullptr, &isOpen))
            {
                panel->SetOpen(isOpen);
            }
        }

        ImGui::EndMenu();
    }
}

void GUIPanelManager::Shutdown()
{
    for (auto& panel : _panels)
    {
        panel->Shutdown();
    }

    _panels.clear();
}
