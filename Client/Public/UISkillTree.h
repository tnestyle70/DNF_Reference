#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

class CUISkillTree final : public CUIWindow
{
public:
	using CUIWindow::CUIWindow;

private:
	void Draw_Content() override;
	void Draw_JobSkills();
	bool_t Key(int key) override;
	void Command(WINDOW_ACTION action, int index) override;

public:
	// 현재 미리 보는 분기다. 실제 장착 기술은 서버에서 받은 skills 배열을 읽는다.
	int node{};
};

NS_END
