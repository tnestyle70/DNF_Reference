#include "UITrade.h"
#include "TradeFee.h"
#include "GameInstance.h"

NS_BEGIN(Client)

static constexpr WINDOW_RECT g_TradeSlots{423, 247, 199, 78};

void CUITrade::Select_Player(const string& strID, float2_t vCursor)
{
	m_strPlayerID = strID;
	m_PlayerMenu = {clamp(vCursor.x + 5.f, 4.f, 1072.f), clamp(vCursor.y, 5.f, 585.f), 204, 126};
}

bool_t CUITrade::Dim_Field() const
{
	return m_strPlayerID.empty() || m_bAskInvite;
}

bool_t CUITrade::Pointer()
{
	if (!m_strPlayerID.empty() && !m_bAskInvite && !m_PlayerMenu.Contains(m_Mouse) &&
		CGameInstance::Get().Is_MouseDown(MOUSE_BUTTON::LB))
	{
		Switch({});
		return true;
	}

	return CUIMarket::Pointer();
}

void CUITrade::Draw_PlayerMenu()
{
	const auto& World = State();
	const auto It = find_if(World.players.begin(), World.players.end(), [&](const auto& Actor)
	{
		return Actor.id == m_strPlayerID && Actor.id != World.me && Actor.name && !Actor.name->empty();
	});

	if (World.phase != "town" || It == World.players.end())
	{
		CUIInputRouter::Get().Cancel_Pointer();
		Switch({});
		return;
	}

	m_Partners = {*It->name};
	const auto strName = To_Wide(m_Partners.front());
	if (m_bAskInvite)
	{
		Draw_Card({405, 252, 470, 202});
		Text(L"아이템 교환 신청", {420, 272, 440, 30}, 20, 0xffd78b, TEXT_ALIGN::CENTER);
		Text(strName + L" 님에게 교환을 신청하시겠습니까?", {412, 321, 456, 26}, 16, 0xf2e6cc, TEXT_ALIGN::CENTER);
		Draw_Control({507, 386, 122, 36}, L"신청", WINDOW_ACTION::TRADE_INVITE, 0, !Pending_Buy());
		Draw_Control({649, 386, 122, 36}, L"취소", WINDOW_ACTION::CLOSE_PANEL);
		return;
	}

	const auto& Rect = m_PlayerMenu;
	Draw_Card(Rect);
	Text(strName, {Rect.x, Rect.y + 6, Rect.w, 30}, 16, 0x91defe, TEXT_ALIGN::CENTER);
	Draw_Control({Rect.x + 9, Rect.y + 40, Rect.w - 18, 35}, L"아이템 교환", WINDOW_ACTION::TRADE_MENU);
	Draw_Control({Rect.x + 9, Rect.y + 81, Rect.w - 18, 35}, L"닫기", WINDOW_ACTION::CLOSE_PANEL);
}

bool_t CUITrade::Allows_Chat() const
{
	return !m_bEditingGold;
}

void CUITrade::Draw_Content()
{
	const auto& current = IGameSession::Get().Get_Replication().Get_Trade();

	if (current)
	{
		// Update_Priority가 그리기를 예약하고 Update가 클릭을 소비한다. 누름과 뗌 사이에 조건이 바뀌면
		// 좌표가 같아도 새 가격에 동의한 것이 아니므로, 새로 눌러야 확인할 수 있게 한다.
		if (m_Displayed.revision != current->revision || m_Displayed.state != current->state)
		{
			Cancel_Drag();
			CUIInputRouter::Get().Cancel_Pointer();
		}

		if (current->state == Shared::TRADE_STATE::CLOSED && m_Displayed.state != Shared::TRADE_STATE::CLOSED)
		{
			Clear_Selection();
			m_strItem2.clear();
			Show_Notice(To_Wide(current->message));
		}

		if (current->state != Shared::TRADE_STATE::CLOSED)
		{
			m_strPlayerID.clear();
			m_bAskInvite = false;
		}
		m_Displayed = *current;
	}

	switch (m_Displayed.state)
	{
	case Shared::TRADE_STATE::CLOSED:
		if (m_strPlayerID.empty())
		{
			Draw_Partners();
		}
		else
		{
			Draw_PlayerMenu();
		}
		break;
	case Shared::TRADE_STATE::INCOMING:
	case Shared::TRADE_STATE::OUTGOING:
		Draw_Invitation();
		break;
	case Shared::TRADE_STATE::OPEN:
		Draw_Exchange();
		break;
	}
}

void CUITrade::Command(WINDOW_ACTION eAction, int iIndex)
{
	using enum Shared::TRADE_ACTION;
	Finish_Amount();

	switch (eAction)
	{
	case WINDOW_ACTION::TRADE_MENU:
		m_bAskInvite = true;
		break;
	case WINDOW_ACTION::MARKET_ITEM:
		Add_Item(iIndex, -1);
		break;
	case WINDOW_ACTION::TRADE_REMOVE:
		(iIndex == 0 ? m_strItem : m_strItem2).clear();
		break;
	case WINDOW_ACTION::MARKET_CLEAR:
		Clear_Selection();
		m_strItem2.clear();
		break;
	case WINDOW_ACTION::TRADE_INVITE:
		Send_Trade(INVITE, m_Partners.at(iIndex));
		break;
	case WINDOW_ACTION::TRADE_ACCEPT:
		Send_Trade(ACCEPT);
		break;
	case WINDOW_ACTION::TRADE_SET:
		Send_Trade(OFFER);
		break;
	case WINDOW_ACTION::TRADE_CONFIRM:
		Send_Trade(CONFIRM);
		break;
	case WINDOW_ACTION::CLOSE_PANEL:
		if (m_Displayed.state == Shared::TRADE_STATE::CLOSED)
		{
			Switch({});
		}
		else
		{
			Send_Trade(CANCEL);
		}
		break;
	default:
		CUIMarket::Command(eAction, iIndex);
		break;
	}
}

bool_t CUITrade::Key(int iKey)
{
	if (iKey == VK_ESCAPE && !m_bEditingGold)
	{
		Command(WINDOW_ACTION::CLOSE_PANEL, 0);
		return true;
	}

	return CUIMarket::Key(iKey);
}

void CUITrade::Wheel(int iDelta)
{
	if (!iDelta || m_Displayed.state != Shared::TRADE_STATE::CLOSED)
	{
		return;
	}

	const int iLast = max(0, static_cast<int>(m_Partners.size()) - VISIBLE_PARTNERS);

	m_iFirstPartner = clamp(m_iFirstPartner + (iDelta > 0 ? -1 : 1), 0, iLast);

	// 화면상 같은 줄이 다른 캐릭터로 바뀌면 누르는 중이던 요청도 버린다.
	CUIInputRouter::Get().Cancel_Pointer();
}

void CUITrade::Draw_Partners()
{
	Draw_Card({389, 157, 502, 406});
	Text(L"개인 교환", {415, 179, 320, 31}, 22, 0xffd78b);
	Text(L"다른 서버 또는 매칭 대기 중인 캐릭터와는 교환할 수 없습니다.", {415, 221, 454, 24}, 14, 0xced6de);

	const auto previous = m_Partners;

	m_Partners.clear();

	for (const auto& actor : State().players)
	{
		if (actor.id == State().me || !actor.name || actor.name->empty())
		{
			continue;
		}

		m_Partners.push_back(*actor.name);
	}

	const int iCount = static_cast<int>(m_Partners.size());

	if (m_Partners != previous)
	{
		m_iFirstPartner = min(m_iFirstPartner, max(0, iCount - VISIBLE_PARTNERS));
		CUIInputRouter::Get().Cancel_Pointer();
	}

	const int iEnd = min(iCount, m_iFirstPartner + VISIBLE_PARTNERS);

	for (int i = m_iFirstPartner; i < iEnd; ++i)
	{
		const f32_t y = 263.f + (i - m_iFirstPartner) * 52.f;

		Fill({415, y, 450, 45}, 0x202026);
		Text(To_Wide(m_Partners[i]), {430, y, 290, 45}, 17, 0xf1e6d4);
		Draw_Control({746, y + 7, 111, 31}, L"교환 요청", WINDOW_ACTION::TRADE_INVITE, i, !Pending_Buy());
	}

	if (m_Partners.empty())
	{
		Text(L"같은 서버와 채널의 마을에서 상대를 만나세요.", {415, 312, 450, 48}, 17, 0xaba9a5, Engine::TEXT_ALIGN::CENTER);
	}
	else if (iCount > VISIBLE_PARTNERS)
	{
		Text(L"마우스 휠로 이동   " + to_wstring(m_iFirstPartner + 1) + L"–" + to_wstring(iEnd) +
			 L" / " + to_wstring(iCount), {415, 471, 450, 24}, 14, 0xaba9a5, Engine::TEXT_ALIGN::RIGHT);
	}

	Text(L"Enter로 대화   ·   /tr 캐릭터명", {415, 502, 330, 32}, 15, 0x99b9d2);
	Draw_Control({772, 502, 91, 32}, L"닫기", WINDOW_ACTION::CLOSE_PANEL);
}

void CUITrade::Draw_Invitation()
{
	const bool_t bIncoming = m_Displayed.state == Shared::TRADE_STATE::INCOMING;

	Draw_Card({399, 240, 482, 240});
	Text(L"개인 교환", {420, 258, 440, 34}, 21, 0xffce80, Engine::TEXT_ALIGN::CENTER);
	Text(To_Wide(m_Displayed.partner), {420, 304, 440, 28}, 19, 0x8ad9ff, Engine::TEXT_ALIGN::CENTER);
	Text(bIncoming ? L"상대방의 교환 요청을 수락하시겠습니까?" : L"상대방이 수락하기를 기다리는 중입니다.",
		 {420, 340, 440, 28}, 16, 0xe8e2d9, Engine::TEXT_ALIGN::CENTER);

	if (bIncoming)
	{
		Draw_Control({508, 407, 120, 36}, L"수락", WINDOW_ACTION::TRADE_ACCEPT, 0, !Pending_Buy());
	}

	Draw_Control({bIncoming ? 652.f : 580.f, 407, 120, 36}, bIncoming ? L"거절" : L"요청 취소",
				 WINDOW_ACTION::CLOSE_PANEL);
}

void CUITrade::Drop_Item(int iIndex)
{
	Add_Item(iIndex, m_Mouse.y < g_TradeSlots.y + g_TradeSlots.h / 2 ? 0 : 1);
}

// 클릭하면 빈 칸부터 채운다. 두 칸이 차면 교체할 행에 직접 놓거나 기존 행을 눌러 뺀다.
void CUITrade::Add_Item(int iIndex, int iSlot)
{
	const auto& Item = m_Data.at("items").at(iIndex);
	if (!Can_Select(Item))
	{
		return;
	}

	const auto& strID = Item.at("id").get_ref<const string&>();
	if (iSlot < 0)
	{
		if (!m_strItem.empty() && !m_strItem2.empty())
		{
			Show_Notice(L"교환할 물품은 두 개까지 올릴 수 있습니다.");
			return;
		}
		iSlot = m_strItem.empty() ? 0 : 1;
	}

	if ((iSlot == 0 ? m_strItem2 : m_strItem) == strID && Owned(State().profile, strID) < 2)
	{
		Show_Notice(L"같은 물품을 두 칸에 넣으려면 두 개가 필요합니다.");
		return;
	}

	(iSlot == 0 ? m_strItem : m_strItem2) = strID;
}

void CUITrade::Draw_Inventory(bool_t bMine)
{
	const f32_t x = bMine ? 110.f : 896.f;
	Fill({x - 10, 157, 294, 365}, 0x090e15);
	Frame({x - 10, 157, 294, 365}, 0x514536);
	Text(bMine ? L"내 인벤토리" : L"상대 인벤토리", {x, 170, 274, 30}, 18, 0xffd788, TEXT_ALIGN::CENTER);
	Text(bMine ? L"클릭 또는 드래그로 선택" : L"거래 가능 물품 · 보기 전용", {x, 204, 274, 24},
		14, 0xb0c3d2, TEXT_ALIGN::CENTER);

	const auto& Items = m_Data.at("items");
	const auto& Bag = bMine ? State().profile.items : m_Displayed.partnerItems;
	int iCell{};
	wstring strHover;
	for (const auto& Entry : Bag)
	{
		const auto It = find_if(Items.begin(), Items.end(), [&](const auto& Row)
		{
			return Row.at("id") == Entry.item;
		});
		if (!Entry.quantity || It == Items.end() || (bMine && !Can_Select(*It)))
		{
			continue;
		}

		const WINDOW_RECT Rect{x + 46 * f32_t(iCell % 6), 243 + 45 * f32_t(iCell / 6), 40, 40};
		Sprite("market/auction-slot", Rect);
		Sprite(Entry.item, {Rect.x + 4, Rect.y + 4, 32, 32});
		if (Entry.quantity > 1)
		{
			Text(to_wstring(Entry.quantity), {Rect.x, Rect.y + 20, 37, 18}, 13, 0xffffff, TEXT_ALIGN::RIGHT);
		}

		const auto& Other = m_Displayed.theirs;
		const bool_t bSelected = bMine ? Entry.item == m_strItem || Entry.item == m_strItem2 :
			Entry.item == Other.item || Entry.item == Other.item2;
		if (bSelected || Rect.Contains(m_Mouse))
		{
			Frame(Rect, bSelected ? 0xffcc53 : 0x88bce7, 2);
		}
		if (Rect.Contains(m_Mouse))
		{
			strHover = Item_Label(Entry.item, Entry.enhancement);
		}
		if (bMine && !m_Displayed.mine.confirmed)
		{
			m_Buttons.push_back({Rect, WINDOW_ACTION::MARKET_ITEM, int(It - Items.begin())});
		}
		++iCell;
	}

	for (; iCell < 30; ++iCell)
	{
		Sprite("market/auction-slot", {x + 46 * f32_t(iCell % 6), 243 + 45 * f32_t(iCell / 6), 40, 40}, .45f);
	}
	Text(strHover, {x, 475, 274, 30}, 14, 0xffe0a4, TEXT_ALIGN::CENTER);
}

void CUITrade::Draw_Exchange()
{
	// 승인한 조건은 상대가 바꾸거나 교환을 취소할 때까지 잠근다. 수락 직후에는 새 초안을 만들지 않는다.
	if (m_Displayed.mine.confirmed)
	{
		Finish_Amount();
		m_strItem = m_Displayed.mine.item;
		m_strItem2 = m_Displayed.mine.item2;
		m_strAmount = to_wstring(m_Displayed.mine.gold);
		Cancel_Drag();
	}
	if (m_bEditingGold)
	{
		m_strAmount = CUIInputRouter::Get().Get_Text();
	}

	const auto& Mine = m_Displayed.mine;
	const auto& Other = m_Displayed.theirs;
	uint32_t iGold{};
	const bool_t bAmount = Read_Amount(iGold);
	const bool_t bDraft = !bAmount || iGold != Mine.gold || Mine.item != m_strItem || Mine.item2 != m_strItem2;
	const bool_t bEmpty = Mine.Empty() && Other.Empty();

	Draw_Card({82, 85, 1116, 555});
	Text(L"아이템 교환", {107, 101, 194, 35}, 22, 0xffdb90);
	Text(L"제안을 바꾸면 두 사람 모두 다시 확인해야 합니다.", {385, 105, 510, 27}, 15, 0xcac3b8, TEXT_ALIGN::CENTER);
	Draw_Balance(986, 105);
	Draw_Inventory(true);
	Draw_Inventory(false);

	// 기존 교환 그림에서 이름, 금액과 첫 두 행만 사용한다.
	Fill({416, 159, 447, 168}, 0x0c1016);
	Sprite("market/trade-window", {416, 159, 447, 168}, 1.f, VTXTEX_PASS::POINT_SPRITE, {0, 0, 1, 168.f / 440.f});
	m_DropTarget = g_TradeSlots;
	Draw_Offer(Mine, 423, true, bDraft);
	Draw_Offer(Other, 657, false, false);
	Text(Mine.confirmed ? L"상대의 교환 수락을 기다리고 있습니다." : L"내 교환 칸을 클릭하면 해당 물품을 뺍니다.", {416, 333, 447, 24}, 14, 0xb0c3d2, TEXT_ALIGN::CENTER);

	const WINDOW_RECT Amount{504, 369, 179, 33};
	Text(L"보낼 골드", {415, 369, 89, 33}, 15, 0xe2ccab);
	Sprite("market/auction-field", Amount);
	const wstring strAmount = m_strAmount.size() > 10 ? L"입력 초과" : m_strAmount.empty() ? L"0" : m_strAmount;
	Text(strAmount + (m_bEditingGold ? L"| G" : L" G"), {506, 369, 168, 33}, 16, 0xffdb74, TEXT_ALIGN::RIGHT);
	if (!Mine.confirmed)
	{
		m_Buttons.push_back({Amount, WINDOW_ACTION::MARKET_AMOUNT});
	}
	Draw_Control({690, 369, 80, 33}, L"비우기", WINDOW_ACTION::MARKET_CLEAR, 0, !Mine.confirmed);
	Draw_Control({776, 369, 88, 33}, L"제안 적용", WINDOW_ACTION::TRADE_SET, 0, bDraft);

	const auto Kind = [&](const string& strID)
	{
		for (const auto& Item : m_Data.at("items"))
		{
			if (Item.at("id") == strID)
			{
				return Item.value("kind", "accessory");
			}
		}
		return string{};
	};
	const auto iFee = Shared::Trade_GoldFee(Other.gold, Kind(Mine.item), Kind(Mine.item2));
	Text(L"수령 수수료", {416, 427, 170, 24}, 14, 0xc5c5c5);
	Text(to_wstring(iFee) + L" G", {663, 427, 200, 24}, 15, 0xdcc9a1, TEXT_ALIGN::RIGHT);
	Text(L"내가 받는 골드", {416, 459, 180, 30}, 16, 0xffe6ae);
	Text(to_wstring(Other.gold - iFee) + L" G", {663, 459, 200, 30}, 18, 0xffda73, TEXT_ALIGN::RIGHT);

	Fill({100, 536, 1080, 1}, 0x4f4535);
	Text(bDraft ? L"선택한 물품과 골드를 상대에게 보여 주려면 제안 적용을 누르세요." :
		 To_Wide(m_Displayed.message), {104, 551, 1072, 26}, 15, 0xd5c8a3, TEXT_ALIGN::CENTER);
	Draw_Control({715, 587, 140, 35}, Mine.confirmed ? L"확인 완료" : L"교환 수락", WINDOW_ACTION::TRADE_CONFIRM,
		0, !bDraft && !bEmpty && !Mine.confirmed && !m_bEditingGold);
	Draw_Control({561, 587, 140, 35}, L"교환 취소", WINDOW_ACTION::CLOSE_PANEL);

	if (m_iDragItem >= 0)
	{
		Sprite(m_Data.at("items").at(m_iDragItem).at("id").get<string>(),
			{f32_t(m_Mouse.x) + 6, f32_t(m_Mouse.y) + 6, 32, 32}, .85f);
	}
}

void CUITrade::Draw_Offer(const Shared::TRADE_OFFER& Offer, f32_t x, bool_t bMine, bool_t bDraft)
{
	Text(bMine ? To_Wide(State().profile.name) : To_Wide(m_Displayed.partner), {x, 163, 199, 28}, 16,
		bMine ? 0x88d4ff : 0xffd994, TEXT_ALIGN::CENTER);
	const auto strState = bDraft ? L"미적용" : Offer.confirmed ? L"확인 완료" : L"검토 중";
	Text(strState, {x + 3, 198, 88, 24}, 14, bDraft ? 0xffaf56 : Offer.confirmed ? 0x83e68e : 0xd4b279);
	Text(to_wstring(Offer.gold) + L" G", {x + 100, 198, 96, 24}, 14, 0xffda73, TEXT_ALIGN::RIGHT);

	const auto& First = bDraft ? m_strItem : Offer.item;
	const auto& Second = bDraft ? m_strItem2 : Offer.item2;
	// 같은 무기가 두 개일 때 마지막 한 개에만 강화 단계가 남는다.
	const bool_t bEditable = bMine && !Offer.confirmed;
	const auto iSecond = !bDraft ? Offer.enhancement2 :
		!Second.empty() && Second == First && Owned(State().profile, Second) == 2 ?
		Enhancement(State().profile, Second) : Transfer_Level(Second);
	Draw_Slot(First, bDraft ? Transfer_Level(First) : Offer.enhancement, {x, 247, 199, 35}, bEditable ? 0 : -1);
	Draw_Slot(Second, iSecond, {x, 286, 199, 35}, bEditable ? 1 : -1);
}

void CUITrade::Draw_Slot(const string& strID, uint8_t iLevel, WINDOW_RECT Rect, int iSlot)
{
	if (iSlot >= 0 && Rect.Contains(m_Mouse))
	{
		Frame(Rect, 0xffcc53);
	}
	if (strID.empty())
	{
		Text(L"빈 칸", Rect, 13, 0x858995, TEXT_ALIGN::CENTER);
		return;
	}

	Sprite("market/trade-slot", {Rect.x + 3, Rect.y + 3, 28, 28});
	Sprite(strID, {Rect.x + 3, Rect.y + 3, 28, 28});
	const auto strName = Item_Label(strID, iLevel);
	Text(strName, {Rect.x + 36, Rect.y, 160, 34}, strName.size() > 12 ? 11 : 13, 0xf7e6cd);
	if (iSlot >= 0)
	{
		m_Buttons.push_back({Rect, WINDOW_ACTION::TRADE_REMOVE, iSlot});
	}
}

bool_t CUITrade::Send_Trade(Shared::TRADE_ACTION eAction, const string& strTarget)
{
	Shared::C2S_TRADE Request;
	Request.action = eAction;
	Request.target = strTarget;

	if (eAction != Shared::TRADE_ACTION::INVITE)
	{
		// 판단 1. 수신 직후 화면 갱신 전이면 새 조건을 보지 못했다. 그렸던 번호만 보내고 서버가 차이를 거절한다.
		Request.revision = m_Displayed.revision;
	}

	if (eAction == Shared::TRADE_ACTION::OFFER)
	{
		// 판단 2. 금액 오류를 0으로 바꾸면 물품만 건네는 제안이 된다. 수정할 수 있게 초안을 유지한다.
		Request.item = m_strItem;
		Request.item2 = m_strItem2;

		if (!Read_Amount(Request.gold) || Request.gold > State().profile.gold ||
			Request.gold > m_Data.at("market").at("maxPrice").get<uint32_t>())
		{
			Show_Notice(L"잔액과 거래 상한 이내의 골드를 입력해 주세요.");
			return false;
		}
	}

	if (!IGameSession::Get().Send(Request))
	{
		Show_Notice(L"교환 요청을 보내지 못했습니다.");
		return false;
	}

	return true;
}

NS_END
