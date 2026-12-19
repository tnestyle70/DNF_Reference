#pragma once

#include "ChatPanel.h"
#include "LobbyMessages.h"

NS_BEGIN(Chat)
struct LINK;
NS_END

NS_BEGIN(Client)

class CReplication;

// Run_Frames가 한 번 만들고 메시지 루프가 끝날 때 해제한다. 레벨과 F1 창은 이 HWND를 소유하지 않는다.
class CChatWindow final
{
public:
	CChatWindow() = default;
	~CChatWindow();
	CChatWindow(const CChatWindow&) = delete;
	CChatWindow& operator=(const CChatWindow&) = delete;

public:
	void Update();
	bool_t Handle_Message(const MSG& Message);
	bool_t Owns_Companion(DWORD iProcessID) const;

private:
	// Win32 메시지는 해당 창의 Dispatch로 돌려보낸다.
	static LRESULT CALLBACK Window_Proc(HWND hWnd, UINT iMessage, WPARAM wParam, LPARAM lParam);
	LRESULT Dispatch(UINT iMessage, WPARAM wParam, LPARAM lParam);
	void Arrange_Window();
	void Arrange_Input();
	void Set_Visible(bool_t bVisible);

	// 입력창이 포커스를 가진 동안 Enter는 채팅 전송에 사용한다.
	bool_t Begin_Edit();
	void Return_ToGame();
	void Submit();
	bool_t Send_Text(const wstring& Text, Shared::CHAT_SCOPE eScope = Shared::CHAT_SCOPE::ROOM);
	void On_Click(POINT Point);
	void Scroll(int iDelta);
	void Refresh_Messages(const CReplication& Replication);
	void Update_Status(string_view strNotice);

private:
	bool_t Start_Companion();
	bool_t Has_Companion();
	void Request_Edit();
	void Update_Companion(bool_t bChanged);
	void Close_Companion();

	// 대화 상대가 바뀔 때마다 세대를 올려 직전 방의 미전송 문장을 거절한다.
	HANDLE m_hChatProcess{};
	Chat::LINK* m_pLink{};
	DWORD m_iChatPid{};
	unsigned m_iGeneration{1}, m_iOpenId{}, m_iPendingReply{};
	uint64_t m_iPublishedRevision{}, m_iPublishedNotices{};
	wstring m_strPublishedStatus;
	bool_t m_bAccepted{}, m_bPublishedEnabled{}, m_bDirty{true};

private:
	HWND m_hOwner{}, m_hWindow{}, m_hEdit{};
	HFONT m_hFont{};
	filesystem::path m_FontPath;
	HBRUSH m_hBrush{};
	CChatPanel m_Panel;
	CHAT_SETTINGS m_Settings;
	CHAT_VIEW m_View;
	CHAT_LAYOUT m_Layout;
	RECT m_Fold{};
	optional<Shared::TOKEN> m_Token;
	string m_strCharacter, m_strMap;
	uint8_t m_iChannel{};
	bool_t m_bVenus{};
	bool_t m_bHarbor{};
	wstring m_strError;
	// 대화 갱신 번호와 오류 표시 종료 시각을 따로 비교한다.
	uint64_t m_iRevision{}, m_iNoticeRevision{}, m_iErrorUntil{};
	WPARAM m_iReturnKey{};
	bool_t m_bVisible{}, m_bManualPosition{}, m_bInField{}, m_bPractice{};
	// Chat.exe가 없을 때에도 게임 크기를 유지하고 양옆 공간에 맞춰 접거나 펼친다.
	bool_t m_bOverGame{}, m_bOverlayOpen{}, m_bCollapsed{}, m_bUnread{};

public:
	HRESULT Initialize(HWND hOwner);
};

NS_END
