#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

// 마을과 미궁에서 같은 지역 목록을 사용한다. 마을 이동만 서버에 채널 변경을 요청한다.
class CUIChannel : public CUIWindow
{
public:
	using CUIWindow::CUIWindow;

protected:
	static constexpr int FirstChannel = 73;
	static constexpr int LastChannel = 88;
	// 지도와 채널창은 같은 제목 표시줄과 확인 버튼을 쓴다. 그림 영역은 제공된 1001×659 화면의 픽셀이다.
	void Draw_MapPart(WINDOW_RECT Rect, WINDOW_RECT Source);
	void Draw_MapTitle(WINDOW_RECT Rect, const wchar_t* pTitle, WINDOW_ACTION eClose, int iIndex = 0);
	void Draw_MapButton(WINDOW_RECT Rect, const wchar_t* pText, WINDOW_ACTION eAction, int iIndex, bool_t bEnabled);
	void Draw_Outlined(const wstring& strText, WINDOW_RECT Rect, int iSize, uint32_t iColor,
					   Engine::TEXT_ALIGN eAlign = Engine::TEXT_ALIGN::CENTER);
	void Draw_Prompt(const wstring& strQuestion, const wchar_t* pAccept, WINDOW_ACTION eAccept, WINDOW_ACTION eCancel);
	void Draw_Channels(int iParadoxChannel = 0);
	void Command_TownChannel(WINDOW_ACTION eAction, int iIndex);
	void Key_TownChannel(int iKey);

	// 채널 목록과 이동 요청
private:
	void Draw_ChannelSlots(bool_t bParadox);
	bool_t Can_OpenParadox() const;
	void Request_Channel(int iChannel);

private:
	int m_iSelected{};
	uint64_t m_iLastSelection{};
	int m_iRequested{};
	// 요청이 지연되면 대기 표시만 해제한다. 현재 채널 표시는 다음 서버 상태를 따른다.
	uint64_t m_iDeadline{};
};

NS_END
