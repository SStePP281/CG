#ifndef GUI_PANEL_MANAGER
#define GUI_PANEL_MANAGER

#include <memory>
#include <vector>

#include "GUIPanel.h"

class GUIPanelManager
{
public:
    GUIPanelManager() = default;
    ~GUIPanelManager() = default;

    template<typename T, typename ...Args>
    T* AddPanel(Args && ...args)
    {
        auto panel = std::make_unique<T>(
            std::forward<Args>(args)...
        );

        T* result = panel.get();

        result->Initialize();
        _panels.push_back(std::move(panel));

        return result;
    }

    void Draw();
    void DrawMenuBar();

    void Shutdown();

private:
    std::vector<std::unique_ptr<GUIPanel>> _panels;
};
#endif // !GUI_PANEL_MANAGER
