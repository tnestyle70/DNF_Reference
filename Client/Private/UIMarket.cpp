#include "UIMarket.h"
#include "GameInstance.h"

NS_BEGIN(Client)

void CUIMarket::Command(WINDOW_ACTION eAction, int iIndex)
{
	Finish_Amount();

	switch (eAction)
	{
	case WINDOW_ACTION::MARKET_ITEM:
	{
		const auto& Item = m_Data.at("items").at(iIndex);

		if (Can_Select(Item))
		{
			const auto& id = Item.at("id").get_ref<const string&>();

			m_strItem = m_strItem == id ? "" : id;
		}

		break;
	}
	case WINDOW_ACTION::MARKET_AMOUNT:
		m_bEditingGold = true;
		CUIInputRouter::Get().Edit_Text(m_strAmount);
		break;
	case WINDOW_ACTION::MARKET_CLEAR:
		Clear_Selection();
		break;
	default:
		CUIWindow::Command(eAction, iIndex);
		break;
	}
}

bool_t CUIMarket::Key(int iKey)
{
	if (m_bEditingGold && (iKey == VK_RETURN || iKey == VK_ESCAPE))
	{
		Finish_Amount();
		return true;
	}

	return CUIWindow::Key(iKey);
}

void CUIMarket::Cancel_Drag()
{
	m_iDragItem = -1;
}

bool_t CUIMarket::Pointer()
{
	const auto& Game = Engine::CGameInstance::Get();
	const auto& Router = CUIInputRouter::Get();
	const bool_t bDown = Game.Is_MouseDown(Engine::MOUSE_BUTTON::LB);
	const bool_t bUp = Game.Is_MouseUp(Engine::MOUSE_BUTTON::LB);

	if (bDown)
	{
		Cancel_Drag();
	}

	for (const auto& Button : m_Buttons)
	{
		if (Button.action != WINDOW_ACTION::MARKET_ITEM)
		{
			continue;
		}

		if (bDown && Button.rect.Contains(m_Mouse) && Router.Has_PointerOwner())
		{
			m_iDragItem = Button.index;
			return false;
		}

		if (Button.index != m_iDragItem)
		{
			continue;
		}

		if (bUp)
		{
			// 같은 칸에서 뗀 경우 기존 클릭 토글을 유지한다. 드롭은 초안만 바꾸고 전송하지 않는다.
			Cancel_Drag();
			if (!m_DropTarget.Contains(m_Mouse))
			{
				return false;
			}

			Finish_Amount();
			Drop_Item(Button.index);
			return true;
		}
		if (Game.Is_MousePressing(Engine::MOUSE_BUTTON::LB) && Router.Has_PointerOwner())
		{
			return false;
		}
	}

	// 포커스를 잃거나 도중에 아이템이 사라지고 확인창으로 전환된 경우도 포함한다.
	Cancel_Drag();
	return false;
}

void CUIMarket::Drop_Item(int iIndex)
{
	m_strItem = m_Data.at("items").at(iIndex).at("id").get<string>();
}

void CUIMarket::Draw_Draft(WINDOW_RECT Slot, WINDOW_RECT Target, const wchar_t* pHint)
{
	m_DropTarget = Target;
	const bool_t bOver = m_iDragItem >= 0 && Target.Contains(m_Mouse);
	Fill(Slot, 0x090e15, .96f);
	Frame(Slot, bOver ? 0xffdc94 : 0x635746);

	if (m_strItem.empty())
	{
		Text(pHint, Slot, 13, bOver ? 0xffdc94 : 0xbabfc6, Engine::TEXT_ALIGN::CENTER);
	}
	else
	{
		Sprite(m_strItem, {Slot.x + 5, Slot.y + 4, 30, 30});
		Text(Item_Label(m_strItem, Transfer_Level(m_strItem)), {Slot.x + 41, Slot.y, Slot.w - 45, Slot.h}, 13, 0xffdc94);
	}

	if (m_iDragItem >= 0 && m_Mouse.x >= 0 && m_Mouse.y >= 0)
	{
		const auto& Item = m_Data.at("items").at(m_iDragItem);
		Sprite(Item.at("id").get<string>(), {f32_t(m_Mouse.x) + 6, f32_t(m_Mouse.y) + 6, 32, 32}, .85f);
	}
}

void CUIMarket::Draw_Bag(f32_t x, f32_t y, const wstring& strAmountLabel)
{
	if (m_bEditingGold)
	{
		m_strAmount = CUIInputRouter::Get().Get_Text();
	}

	Text(L"거래 가능 물품", {x, y, 260, 26}, 18, 0xffdc94);
	Text(L"클릭 또는 끌어놓기 · 기본 장비 1개부터", {x, y + 29, 286, 22}, 14, 0xa8b3bc);

	const auto& items = m_Data.at("items");
	const auto& profile = State().profile;
	int iSlot{};
	string strHover;

	for (int i = 0; i < static_cast<int>(items.size()); ++i)
	{
		const auto& Item = items.at(i);

		if (!Can_Select(Item))
		{
			continue;
		}

		const auto& strID = Item.at("id").get_ref<const string&>();
		const WINDOW_RECT Rect{x + 46 * f32_t(iSlot % 6), y + 62 + 45 * f32_t(iSlot / 6), 40, 40};

		Sprite("market/auction-slot", Rect);
		Sprite(strID, {Rect.x + 4, Rect.y + 4, 32, 32});

		if (Owned(profile, strID) > 1)
		{
			Text(to_wstring(Owned(profile, strID)), {Rect.x, Rect.y + 20, 37, 18}, 13, 0xffffff,
				 Engine::TEXT_ALIGN::RIGHT);
		}

		if (Rect.Contains(m_Mouse))
		{
			strHover = strID;
		}

		if (strID == m_strItem || Rect.Contains(m_Mouse))
		{
			Frame(Rect, strID == m_strItem ? 0xffcc53 : 0x88bce7, 2);
		}

		// i는 정적 카탈로그의 위치다. 수량에 따라 빈칸을 당겨 그린 iSlot을 서버에 보내지 않는다.
		m_Buttons.push_back({Rect, WINDOW_ACTION::MARKET_ITEM, i});
		++iSlot;
	}

	for (; iSlot < 24; ++iSlot)
	{
		Sprite("market/auction-slot", {x + 46 * f32_t(iSlot % 6), y + 62 + 45 * f32_t(iSlot / 6), 40, 40}, .45f);
	}

	const auto& strLabel = strHover.empty() ? m_strItem : strHover;
	const auto strName = strLabel.empty() ? L"선택한 아이템 없음" : Item_Label(strLabel, Transfer_Level(strLabel));

	Text(strName, {x, y + 246, 276, 22}, 15, strHover.empty() ? 0xffdc94 : 0xa5d7ff);

	if (const auto strOrigin = Get_ItemOrigin(strLabel); !strOrigin.empty())
	{
		Text(strOrigin, {x, y + 267, 276, 17}, 12, 0xb8bbc6);
	}

	Text(strAmountLabel, {x, y + 286, 93, 29}, 15, 0xc4d3df);

	const WINDOW_RECT input{x + 95, y + 286, 175, 29};

	Sprite("market/auction-field", input);

	const auto strPrice = m_strAmount.size() > 10 ? L"입력 초과" : m_strAmount.empty() ? L"0" : m_strAmount;

	Text(strPrice + wstring(m_bEditingGold ? L"| G" : L" G"), {input.x, input.y, 165, 29}, 16, 0xffdb74,
		 Engine::TEXT_ALIGN::RIGHT);
	m_Buttons.push_back({input, WINDOW_ACTION::MARKET_AMOUNT});
	Text(L"금액 칸을 눌러 숫자 입력", {x, y + 323, 187, 26}, 14, 0x99a8b9);
	Draw_Control({x + 192, y + 323, 78, 26}, L"비우기", WINDOW_ACTION::MARKET_CLEAR);
}

void CUIMarket::Draw_Control(WINDOW_RECT Rect, const wstring& strText, WINDOW_ACTION eAction, int iIndex, bool_t bEnabled)
{
	const bool_t bOver = Rect.Contains(m_Mouse);
	const char* pSkin = bOver ? "market/trade-button-hover" : "market/trade-button";

	Draw_Button(Rect, strText, eAction, iIndex, false, bEnabled, bEnabled ? pSkin : "market/trade-button-off");
}

void CUIMarket::Draw_Balance(f32_t x, f32_t y)
{
	Sprite("market/auction-gold", {x, y, 184, 26});
	Text(to_wstring(State().profile.gold) + L" G", {x + 25, y, 151, 26}, 16, 0xffd466, Engine::TEXT_ALIGN::RIGHT);
}

void CUIMarket::Finish_Amount()
{
	if (m_bEditingGold)
	{
		auto& input = CUIInputRouter::Get();

		m_strAmount = input.Get_Text();
		input.Enable_Text(false);
		m_bEditingGold = false;
	}
}

bool_t CUIMarket::Read_Amount(uint32_t& iGold) const
{
	// 빈칸은 물물교환 시 0골드다. 등록가는 경매창에서 별도로 1 이상인지 검사한다.
	uint64_t iValue{};

	for (wchar_t ch : m_strAmount)
	{
		if (ch < L'0' || ch > L'9')
		{
			return false;
		}

		iValue = iValue * 10 + (ch - L'0');

		if (iValue > UINT32_MAX)
		{
			return false;
		}
	}

	iGold = static_cast<uint32_t>(iValue);

	return true;
}

void CUIMarket::Clear_Selection()
{
	Cancel_Drag();
	Finish_Amount();
	m_strItem.clear();
	m_strAmount.clear();
}

uint8_t CUIMarket::Transfer_Level(const string& strItem) const
{
	// 서버도 한 품목의 마지막 한 개에만 강화 단계가 붙는 것으로 해석한다.
	const auto& profile = State().profile;

	return Owned(profile, strItem) == 1 ? Enhancement(profile, strItem) : 0;
}

wstring CUIMarket::Item_Label(const string& strItem, uint8_t iEnhancement) const
{
	if (iEnhancement > 0)
	{
		return L"+" + to_wstring(iEnhancement) + L" " + Get_ItemName(strItem);
	}

	return Get_ItemName(strItem);
}

bool_t CUIMarket::Can_Select(const json& Item) const
{
	// 장착은 개별 일련번호 대신 품목 ID를 가리킨다. 같은 종류가 여러 개여도 해제 후에만 내놓는다.
	const auto& strID = Item.at("id").get_ref<const string&>();
	const auto& profile = State().profile;

	const auto strKind = Item.value("kind", "accessory");
	return (strKind == "weapon" || strKind == "accessory" || strKind == "potion") &&
		   strID != profile.weapon && strID != profile.equipped &&
		   Owned(profile, strID) > 0;
}

NS_END
