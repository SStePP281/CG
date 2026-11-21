#pragma once

#include "GUIPanel.h"

class TestPanel : public GUIPanel
{
public:
	TestPanel() : GUIPanel("TESt"){}
	void Draw() override;
};