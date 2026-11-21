#ifndef GUI_PANEL
#define GUI_PANEL

#include "imgui.h"
#include "backends/imgui_impl_dx12.h"

#include <string>

class GUIPanel
{
public:
	explicit GUIPanel(std::string name) : _name(name) {}

	virtual ~GUIPanel() = default;

	virtual void Initialize() {}
	virtual void Draw() = 0;
	virtual void Shutdown() {}

	const std::string GetName() const { return _name; }

	bool IsOpen() const { return _isOpen; }
	void SetOpen(bool value) { _isOpen = value; }

protected:
	std::string _name;
	bool _isOpen = true;
};

#endif // !GUI_PANEL

