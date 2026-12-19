#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

// 파티 명단은 서버 상태를 사용한다. 창은 후보를 고를 수 있는 버튼만 생성한다.
class CUIParty final : public CUIWindow
{
public:
	using CUIWindow::CUIWindow;

private:
	void Draw_Content() override;
	void Command(WINDOW_ACTION action, int index) override;

private:
	void Draw_Members();
	void Draw_Invite();
	void Draw_Actions();
	void Button(WINDOW_RECT rect, const wstring& label, WINDOW_ACTION action, int index = 0);
	// 초대할 때는 버튼 순번을 서버의 캐릭터 ID로 바꿔 보낸다.
	void Send(Shared::VENUS_ACTION action, string target = {});
	wstring Name(const string& id) const;
};

NS_END
