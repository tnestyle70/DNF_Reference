#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

// 입장·대기·기권 확인창의 수명은 현재 필드가 관리한다. 실제 입장과 결과는 서버의 phase로만 전환한다.
class CUIDuel final : public CUIWindow
{
public:
	using CUIWindow::CUIWindow;

private:
	void Draw_Content() override;
	void Command(WINDOW_ACTION Action, int iIndex) override;
	bool_t Key(int iKey) override;

	// 대기 중에는 취소를, 대전 중에는 기권 확인을 제공한다.
	void Draw_Entrance();
	void Draw_SkillTable();
	void Draw_Queue();
	void Draw_Forfeit();
	bool_t Can_Enter() const;
};

NS_END
