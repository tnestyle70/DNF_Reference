#pragma once

#include "LevelWorld.h"
#include "UIInputRouter.h"

NS_BEGIN(Client)

struct WINDOW_RECT
{
	f32_t x{}, y{}, w{}, h{};
	bool_t Contains(POINT p) const;
};

enum class WINDOW_ACTION
{
	CLOSE_PANEL,
	CHARACTER_INFO,
	INFO_DETAILS,
	INFO_SCROLL,
	INFO_SCORE,
	INVENTORY,
	SHOP,
	ARMORY,
	TREE,
	SETTINGS,
	RAID_INFO,
	MENU_PICK,
	RETURN_SLOTS,
	EXIT_GAME,
	BAG_DOMAIN,
	SELECT_EPIC,
	TOGGLE_EPIC,
	CHANNEL,
	CHOOSE_CHANNEL,
	WORLD_MAP,
	VENUS_PARTY,
	VENUS_TRAVEL,
	VENUS_RETURN,
	VENUS_CREATE,
	VENUS_INVITE,
	VENUS_ACCEPT,
	VENUS_DECLINE,
	VENUS_LEAVE,
	VENUS_PORTAL,
	VENUS_START,
	BAG_TAB,
	EQUIP,
	SELECT_WEAPON,
	ENHANCE,
	BUY,
	ENTER,
	RAID_PAGE,
	SELECT_NODE,
	APPLY_NODE,
	TOWN,
	BIND,
	RESET,
	TOGGLE,
	HAIR_PREVIEW,
	SHOP_PAGE,
	SHOP_SEARCH,
	SHOP_SORT,
	SHOP_CART,
	SHOP_ADD_CART,
	WINDOW_SIZE,
	HAIR_BUY_OPEN,
	HAIR_BUY_BACK,
	GIFT_OPEN,
	GIFT_TARGET,
	GIFT_SEND,
	GIFT_BACK,
	NPC_CATEGORY,
	AUCTION,
	TRADE,
	MARKET_ITEM,
	MARKET_CLEAR,
	MARKET_AMOUNT,
	AUCTION_FILTER,
	AUCTION_SEARCH,
	AUCTION_REFRESH,
	AUCTION_PAGE,
	AUCTION_ROW,
	AUCTION_SUBMIT,
	AUCTION_ACCEPT,
	AUCTION_BACK,
	AUCTION_REGISTER,
	TRADE_MENU,
	TRADE_REMOVE,
	TRADE_INVITE,
	TRADE_ACCEPT,
	TRADE_SET,
	TRADE_CONFIRM,
	DUEL,
	DUEL_ENTER,
	DUEL_CANCEL,
	DUEL_FORFEIT,
	PARADOX_OPEN,
	PARADOX_PAGE,
	PARADOX_SELECT,
	PARADOX_ENTER,
	PARADOX_BACK,
	HARBOR_TRAVEL,
	HARBOR_ENTER
};

struct WINDOW_BUTTON
{
	WINDOW_RECT rect;
	WINDOW_ACTION action;
	int index{};
};

// 창 수명은 현재 필드가 소유한다. 입력 처리 중 다른 창을 선택하면 호출이 끝난 뒤 필드가 교체한다.
class CUIWindow
{
public:
	explicit CUIWindow(CLevelWorld& field);
	virtual ~CUIWindow() = default;

	// 그림을 구성할 때 기록한 버튼을 입력 처리에서 다시 검사한다.
	void Compose();
	void Handle_Input();
	// 기본적으로 이 창이 Enter를 사용한다. 입력을 함께 써도 되는 화면만 별도로 허용한다.
	virtual bool_t Allows_Chat() const;
	const optional<string>& Next_Window() const;

protected:
	virtual bool_t Dim_Field() const;
	virtual void Draw_Content() = 0;
	virtual void Command(WINDOW_ACTION action, int index);
	virtual bool_t Key(int key);
	virtual bool_t Pointer();
	virtual void Wheel(int)
	{
	}

	// 각 창이 공유하는 버튼과 장비 슬롯, 도움말을 그린다.
	void Draw_Button(WINDOW_RECT rect, const wstring& label, WINDOW_ACTION action, int index = 0, bool_t selected = false,
					 bool_t enabled = true, const string& image = {});
	void Draw_Card(WINDOW_RECT rect);
	void Draw_EpicIcon(int index, WINDOW_RECT rect);
	void Draw_EpicSlot(WINDOW_RECT rect, int index, bool_t selected = false, bool_t bCatalog = false);
	void Draw_EpicTooltip(int index, POINT anchor);
	void Toggle_Epic(int index);
	void Draw_Bar(WINDOW_RECT rect, f32_t progress, uint32_t color);
	void Draw_Appearance(const string& job, WINDOW_RECT rect, const string& weapon, const string& hair);
	void Draw_PlayerWalk(const string& strJob, float2_t vFeet, f32_t fScale, bool_t bLeft, uint64_t iElapsedMs);

	// 캔버스에 놓은 사각형과 그림은 현재 잘림 영역을 함께 사용한다.
	void Fill(WINDOW_RECT rect, uint32_t color, f32_t alpha = 1.f);
	void Frame(WINDOW_RECT rect, uint32_t color, f32_t width = 1.f);
	void Ellipse(WINDOW_RECT rect, uint32_t color, f32_t alpha);
	void Text(const wstring& text, WINDOW_RECT rect, int size, uint32_t color,
			  Engine::TEXT_ALIGN align = Engine::TEXT_ALIGN::LEFT, f32_t alpha = 1.f);
	void Sprite(const string& id, WINDOW_RECT rect, f32_t alpha = 1.f,
				Engine::VTXTEX_PASS ePass = Engine::VTXTEX_PASS::POINT_SPRITE,
				Engine::float4_t vSource = {0, 0, 1, 1});
	const PARADOX_LOOK& Paradox_Look(uint8_t iGate) const;
	const PARADOX_BOARD& Paradox_Board() const;
	void Push_Clip(WINDOW_RECT rect);
	void Pop_Clip();

	// 필드와 서버 상태를 읽고 소비·구매 요청과 다음 창 선택을 전달한다.
	void Use_Potion();
	bool_t Unequip_Weapon();
	bool_t Request_Equipment(const string& strItem);
	void Show_Notice(wstring text);
	wstring Get_ItemName(const string& id) const;
	wstring Get_ItemOrigin(const string& strID) const;
	static wstring To_Wide(const string& text);
	static json Read_Json(const filesystem::path& path);
	const Shared::S2C_STATE& State() const;
	static uint8_t Enhancement(const Shared::PLAYER_PROFILE& profile, const string& item);
	static uint64_t Owned(const Shared::PLAYER_PROFILE& profile, const string& item);
	CPurchase& Orders();
	bool_t Pending_Buy() const;
	bool_t Uses_BC7() const;
	void Switch(string key);

private:
	bool_t Clip(WINDOW_RECT& rect, Engine::float4_t& uv) const;
	filesystem::path Asset_Path(const string& id) const;

protected:
	CLevelWorld& m_Field;
	const json& m_Data;
	POINT m_Mouse{};
	// 창을 다시 그릴 때 버튼 순서와 클릭 영역을 함께 교체한다.
	vector<WINDOW_BUTTON> m_Buttons;

private:
	optional<string> m_Next;
	optional<WINDOW_RECT> m_Clip;
	wstring m_Notice;
	uint64_t m_NoticeUntil{};
	int m_Layer{};

private:
	// uiImages.json에서 한 번 읽은 이미지 ID → Resource 상대 경로 표다.
	using IMAGE_PATHS = map<string, filesystem::path>;
	static IMAGE_PATHS Load_ImagePaths();

public:
	static unique_ptr<CUIWindow> Create(CLevelWorld& field, const string& key);
};

NS_END
