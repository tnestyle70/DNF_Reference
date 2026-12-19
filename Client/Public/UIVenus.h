#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

// 카드의 클릭 영역과 포커스를 동일한 논리 캔버스에 둔다.
class CUIVenus final : public CUIWindow
{
public:
	using CUIWindow::CUIWindow;

private:
	void Draw_Content() override;
	void Command(WINDOW_ACTION action, int index) override;
	bool_t Key(int key) override;

private:
	void Draw_CardSlot(int iDifficulty);
	void Start(int iDifficulty);

private:
	int m_iDifficulty{1};
	uint64_t m_iUntil{GetTickCount64() + 60000};
	// 입장 요청을 기다리는 동안 같은 카드를 다시 제출하지 않는다.
	bool_t m_bPending{};
	uint64_t m_iSoloDeadline{};
};

NS_END
