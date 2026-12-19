#pragma once

#include "../../Core/Public/Core_Macro.h"

#include <Windows.h>
#include <algorithm>

NS_BEGIN(Chat)

inline constexpr int WINDOW_WIDTH = 312;
inline constexpr unsigned LINK_VERSION = 0x43485403;

// 두 채팅창의 배치만 공유한다. 창 테두리와 클라이언트 영역은 모두 화면 픽셀 좌표다.
struct DOCK_LAYOUT
{
	RECT Area{};
	bool bOverlay{}, bCollapsed{};
};

inline DOCK_LAYOUT Get_DockLayout(
	const MONITORINFO& Monitor, const RECT& Frame, const RECT& Client, LONG w, LONG h, bool bExpand)
{
	const RECT& Work = EqualRect(&Client, &Monitor.rcMonitor) ? Monitor.rcMonitor : Monitor.rcWork;
	w = (std::min)(w, Work.right - Work.left);
	h = (std::min)(h, Work.bottom - Work.top);

	LONG x = Frame.right;
	LONG y = Client.top;
	const bool bRight = x >= Work.left && x + w <= Work.right;
	const bool bLeft = Frame.left <= Work.right && Frame.left - w >= Work.left;
	const bool bOverlay = !bRight && !bLeft;

	if (bOverlay)
	{
		// 16:10 전체 화면의 위쪽 여백을 활용한다. 여백이 없으면 채널·미니맵의 왼쪽에 둔다.
		const LONG iWidth = Client.right - Client.left;
		const LONG iHeight = Client.bottom - Client.top;
		const LONG iTopMargin = (iHeight - iWidth * 9 / 16) / 2;

		if (!bExpand)
		{
			w = (std::min)(w, 112L);
			h = (std::min)(h, 28L);
			x = Client.right - w - (iTopMargin >= h + 8 ? 8 : iWidth / 5);
			y += 4;
		}
		else
		{
			h = (std::min)(h, std::clamp(iHeight * 2 / 3, 311L, 600L));
			x = Client.right - w - 8;
			y += (iHeight - h) / 2;
		}
	}
	else if (!bRight)
	{
		x = Frame.left - w;
	}

	x = std::clamp(x, Work.left, Work.right - w);
	y = std::clamp(y, Work.top, Work.bottom - h);

	return {{x, y, x + w, y + h}, bOverlay, bOverlay && !bExpand};
}

// 내 대화는 표시 필터다. 실제 전송 범위는 게임이 확인한 다음 서버에 전달한다.
enum class SCOPE : unsigned
{
	ROOM,
	CHANNEL,
	RECRUIT,
	MEGAPHONE
};

struct LINE
{
	wchar_t text[384]{};
	bool mine{};
	ULONGLONG sequence{};
	SCOPE scope{};
};

// 클라이언트 한 개와 그 클라이언트가 띄운 창 한 개만 상속 핸들로 이 페이지를 공유한다.
// lock을 보유한 동안에는 창 메시지를 보내거나 소켓을 호출하지 않는다.
struct LINK
{
	unsigned version{LINK_VERSION};
	unsigned bytes{};
	HWND owner{};
	DWORD ownerPid{};
	volatile LONG lock{}, ready{}, focused{}, closing{};
	unsigned generation{}, revision{}, openId{}, sendId{}, ackId{}, sendGeneration{};
	SCOPE sendScope{};
	bool accepted{}, enabled{};
	int count{}, maxChars{};
	wchar_t character[64]{}, status[256]{}, error[128]{}, draft[256]{};
	int noticeCount{};
	wchar_t notices[50][256]{};
	LINE lines[200]{};
};

NS_END
