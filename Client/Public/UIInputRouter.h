#pragma once

#include "Client_Defines.h"

NS_BEGIN(Client)

enum class UI_ACTION
{
	WINDOW_BUTTON = 128,
	OPEN_SETTINGS,
	SETTINGS_BIND,
	SETTINGS_OPTION,
	SETTINGS_WINDOW_SIZE,
	NONE = 0,
	COMBAT_HUD,
	SERVER_ROW,
	CONNECT,
	SLOT,
	CREATE,
	SELECT_JOB,
	ENTER,
	BACK,
	PROFILE,
	SUBMIT_NAME,
	ADVANCEMENT,
	OPEN_ORIGINAL_MOVIE,
	SKIP_MOVIE,
	NEXT_PAGE,
	PREVIOUS_PAGE,
	TOWN_SERVICE,
	TOWN_CHANNEL,
	TOWN_PARTY,
	VENUS_PORTAL,
	VENUS_REWARDS,
	TOWN_MINIMAP,
	TOWN_SURFACE,
	TOWN_ITEM,
	TOWN_BUY,
	TOWN_CLOSE,
	TOWN_CATEGORY,
	TOWN_RAID,
	ROOM_CHAT,
	PREVIEW_ZOOM,
	PREVIEW_DISMISS
};
struct UI_COMMAND
{
	UI_ACTION action{UI_ACTION::NONE};
	int index{};
	bool_t operator==(const UI_COMMAND&) const = default;
};
struct UI_RECT
{
	f32_t x{}, y{}, w{}, h{};
	bool_t Contains(Engine::float2_t p) const;
};
class CUIInputRouter final
{
public:
	static CUIInputRouter& Get();

	// 이전 화면에서 가장 위에 있는 버튼을 찾고 누른 곳과 뗀 곳이 같을 때만 클릭을 만든다.
	void Begin_Frame();
	void Begin_Frame(Engine::float2_t position, bool_t inside, bool_t down, bool_t up);
	void Register(UI_COMMAND command, UI_RECT rect, int sortLayer);
	void End_Frame();
	optional<UI_COMMAND> Pop_Click();
	optional<UI_COMMAND> Peek_Click() const;
	bool_t Is_Hovered(UI_COMMAND cmd) const;
	bool_t Has_PointerOwner() const;

	// 같은 버튼 위치의 상대나 가격이 바뀌면 진행 중인 클릭만 취소하고 한글 입력은 보존한다.
	void Cancel_Pointer();
	void Lost_Focus();

	// 필드가 메뉴와 결과 창의 Enter 사용 여부를 먼저 결정한다. 채팅창은 다음 메시지 처리 때만 읽는다.
	void Allow_Chat(bool_t bAllowed);
	bool_t Can_OpenChat() const;
	// 게임 화면의 입력란을 누르면 필드 갱신 뒤 채팅창이 한 번만 포커스를 가져간다.
	void Request_Chat();
	bool_t Take_ChatRequest();
	void Show_ChatPreview(bool_t bShow);
	bool_t Shows_ChatPreview() const;
	void Focus_Chat(bool_t bFocused);
	bool_t Is_ChatFocused() const;

	void Edit_Text(const wstring& text);
	void Enable_Text(bool_t enabled);
	bool_t Accepts_Text() const;
	bool_t On_Char(wchar_t codeUnit);
	bool_t On_Ime(HWND window, UINT message, LPARAM flags);
	const wstring& Get_Composition() const;
	const wstring& Get_Text() const;
	bool_t Take_Submit();

private:
	struct HIT
	{
		UI_COMMAND command;
		UI_RECT rect;
		int layer;
	};

private:
	// 보였던 버튼은 m_Last에서 판정하고 이번 화면은 m_Next에 등록한다. End_Frame에서 두 목록을 교체한다.
	vector<HIT> m_Last, m_Next;
	optional<UI_COMMAND> m_Hover, m_Pressed, m_Click;
	size_t m_TextLimit{10};
	wstring m_Text, m_Composition;
	bool_t m_bAllowChat{}, m_bChatFocused{}, m_bChatRequested{};
	bool_t m_bChatPreview{true};
	bool_t m_TextEnabled{}, m_Submit{};
public:
	void Reset();
};

NS_END
