#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

class CUIRaidInfo final : public CUIWindow
{
public:
	using CUIWindow::CUIWindow;

private:
	void Draw_Content() override;
	void Draw_WeaponRewards();
	void Command(WINDOW_ACTION action, int index) override;
private:
	// 현재 선택한 안내 페이지의 번호만 유지한다.
	int m_iRaidPage{};
};

NS_END
