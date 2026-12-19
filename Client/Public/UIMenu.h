#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

// 그룹당 11행을 예약해 스크롤·마우스·방향키가 같은 칸 번호를 사용한다. 하단은 55번부터다.
struct MENU_SLOT final
{
	int32_t id{};
	const wchar_t* label{};
	int32_t frame{};
	WINDOW_ACTION command = WINDOW_ACTION::MENU_PICK;
	int32_t argument{};
};

class CUIMenu final : public CUIWindow
{
public:
	using CUIWindow::CUIWindow;

private:
	void Draw_Content() override;
	void Command(WINDOW_ACTION action, int index) override;
	bool_t Key(int key) override;
	void Wheel(int delta) override;
	void Pick_Menu(int id);
private:
	// 포커스는 메뉴 번호로 유지하고 스크롤로 보이는 첫 행만 바꾼다.
	int m_iMenuFocus{55}, m_iMenuScroll{};
};

NS_END
