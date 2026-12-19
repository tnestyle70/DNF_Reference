#include "UIAuction.h"

NS_BEGIN(Client)

CUIAuction::CUIAuction(CLevelWorld& field) : CUIMarket(field)
{
	m_iRevision = IGameSession::Get().Get_Replication().Get_AuctionRevision();
	Search(0);
}

bool_t CUIAuction::Allows_Chat() const
{
	return !m_bEditingGold && !m_bEditingSearch && !m_bConfirm;
}

void CUIAuction::Draw_Content()
{
	const auto& replication = IGameSession::Get().Get_Replication();

	if (m_iRevision != replication.Get_AuctionRevision() && replication.Get_Auction())
	{
		m_iRevision = replication.Get_AuctionRevision();

		// 그리기 직전에 새 목록을 받았다면 이전 행에서 시작한 클릭을 새 매물에 적용하지 않는다.
		Cancel_Drag();
		CUIInputRouter::Get().Cancel_Pointer();
		m_Page = *replication.Get_Auction();
		m_bWaiting = false;
		m_Selected.reset();
		m_bConfirm = false;
	}

	Fill({246, 94, 791, 536}, 0x0d0906, .84f);
	Frame({246, 94, 791, 536}, 0x544731, 1.f);
	// 제목 왼쪽의 푸른 음영만 사용한다. 캡처에 들어 있는 글자는 확대해도 섞이지 않는다.
	Draw_Piece({246, 94, 791, 24}, {4, 4, 374, 24});
	Text(L"경매장(B)", {246, 94, 791, 24}, 14, 0xffda86, TEXT_ALIGN::CENTER);
	Fill({246, 144, 791, 26}, 0x140f08, .74f);
	Fill({387, 171, 528, 427}, 0x070607, .62f);
	Frame({387, 171, 528, 427}, 0x483924, 1.f);
	Draw_Search();
	Draw_Page();
	Draw_Listing();

	if (m_bShowBag)
	{
		Draw_Register();
	}

	if (m_bConfirm)
	{
		Draw_Confirmation();
	}
}

void CUIAuction::Command(WINDOW_ACTION eAction, int iIndex)
{
	Finish_Search();
	Finish_Amount();

	switch (eAction)
	{
	case WINDOW_ACTION::AUCTION_SEARCH:
		CUIInputRouter::Get().Edit_Text(m_strSearch);
		m_bEditingSearch = true;
		break;
	case WINDOW_ACTION::AUCTION_REGISTER:
		Cancel_Drag();
		m_bShowBag = !m_bShowBag;
		break;
	case WINDOW_ACTION::AUCTION_REFRESH:
		if (iIndex == 1)
		{
			m_eFilter = Shared::AUCTION_FILTER::ALL;
			m_strSearch.clear();
		}
		Search(0);
		break;
	case WINDOW_ACTION::AUCTION_FILTER:
		m_eFilter = static_cast<Shared::AUCTION_FILTER>(iIndex);
		Search(0);
		break;
	case WINDOW_ACTION::AUCTION_PAGE:
		Search(iIndex < 0 ? m_Page.page - 1 : m_Page.page + 1);
		break;
	case WINDOW_ACTION::AUCTION_ROW:
		m_Selected = m_Page.rows.at(iIndex);
		break;
	case WINDOW_ACTION::AUCTION_SUBMIT:
		m_bRegister = iIndex == 1;
		if (m_bRegister)
		{
			if (!Read_Amount(m_iPrice) || !m_iPrice || m_iPrice > m_Data.at("market").at("maxPrice").get<uint32_t>())
			{
				Show_Notice(L"판매 가격을 다시 확인하세요.");
				break;
			}
		}
		else
		{
			m_iPrice = m_Selected->price;
		}
		m_bConfirm = true;
		break;
	case WINDOW_ACTION::AUCTION_ACCEPT:
		Submit_Order();
		break;
	case WINDOW_ACTION::AUCTION_BACK:
		m_bConfirm = false;
		break;
	default:
		CUIMarket::Command(eAction, iIndex);
		break;
	}
}

bool_t CUIAuction::Key(int iKey)
{
	if (m_bConfirm && iKey == VK_ESCAPE)
	{
		m_bConfirm = false;
		return true;
	}

	if (m_bEditingSearch && (iKey == VK_RETURN || iKey == VK_ESCAPE))
	{
		Finish_Search();

		if (iKey == VK_RETURN && !Pending_Buy())
		{
			Search(0);
		}

		return true;
	}

	if (m_bShowBag && !m_bEditingGold && iKey == VK_ESCAPE)
	{
		Cancel_Drag();
		m_bShowBag = false;
		return true;
	}

	return CUIMarket::Key(iKey);
}

void CUIAuction::Draw_Piece(WINDOW_RECT Rect, WINDOW_RECT Source, f32_t fAlpha)
{
	Sprite("UI/Market/AuctionPanel.png", Rect, fAlpha, VTXTEX_PASS::POINT_SPRITE,
		   {Source.x / 795.f, Source.y / 540.f, Source.w / 795.f, Source.h / 540.f});
}

void CUIAuction::Draw_Action(WINDOW_RECT Rect, WINDOW_RECT Source, WINDOW_ACTION eAction, int32_t iIndex, bool_t bEnabled)
{
	const f32_t fAlpha = bEnabled ? 1.f : .46f;

	if (eAction == WINDOW_ACTION::AUCTION_PAGE)
	{
		Draw_Piece(Rect, Source, fAlpha);
	}
	else
	{
		// 버튼의 양쪽 테두리와 글자 없는 세로 한 줄을 분리해 원래의 푸른 그라데이션을 유지한다.
		Draw_Piece({Rect.x, Rect.y, 3, Rect.h}, {Source.x, Source.y, 3, Source.h}, fAlpha);
		Draw_Piece({Rect.x + 3, Rect.y, Rect.w - 6, Rect.h}, {Source.x + 3, Source.y, 1, Source.h}, fAlpha);
		Draw_Piece({Rect.x + Rect.w - 3, Rect.y, 3, Rect.h}, {Source.x + Source.w - 3, Source.y, 3, Source.h}, fAlpha);

		const wchar_t* pLabel = eAction == WINDOW_ACTION::AUCTION_REFRESH ? L"검색"
							  : eAction == WINDOW_ACTION::AUCTION_REGISTER ? L"경매물품등록"
							  : eAction == WINDOW_ACTION::AUCTION_SUBMIT ? L"구매" : L"닫기";
		Text(pLabel, Rect, 13, !bEnabled ? 0x958b7e : Rect.Contains(m_Mouse) ? 0xffe1a4 : 0xf2cd83, TEXT_ALIGN::CENTER);
	}

	if (!bEnabled)
	{
		return;
	}

	if (Rect.Contains(m_Mouse))
	{
		Frame(Rect, 0xf6d17b, 1.f);
	}

	m_Buttons.push_back({Rect, eAction, iIndex});
}

void CUIAuction::Draw_Search()
{
	const bool_t bReady = !m_bWaiting && !Pending_Buy();
	const bool_t bMine = m_eFilter == Shared::AUCTION_FILTER::MINE;
	const WINDOW_RECT Tabs[]{{258, 123, 58, 21}, {317, 123, 57, 21}, {375, 123, 61, 21}};
	constexpr const wchar_t* TabNames[]{L"물품검색", L"내 경매", L"이용내역"};

	for (int32_t i = 0; i < 3; ++i)
	{
		const auto& Rect = Tabs[i];
		const bool_t bActive = i == (bMine ? 1 : 0);

		Sprite(bActive ? "market/auction-tab-on" : "market/auction-tab", Rect, bActive ? 1.f : .78f);
		Text(TabNames[i], Rect, 12, bActive ? 0xffdf99 : i == 2 ? 0x928978 : 0xc0ae90, TEXT_ALIGN::CENTER);

		if (bActive)
		{
			Fill({Rect.x, Rect.y + 19, Rect.w, 2}, 0xe4bd68);
		}

		if (i < 2 && bReady)
		{
			m_Buttons.push_back({Rect, WINDOW_ACTION::AUCTION_FILTER, i == 0 ? 0 : int32_t(Shared::AUCTION_FILTER::MINE)});
		}
	}

	const WINDOW_RECT Field{269, 149, 222, 18};

	Sprite("market/auction-search", {254, 151, 14, 14});
	Sprite("market/auction-field", Field);
	auto& Input = CUIInputRouter::Get();

	auto strLabel = m_bEditingSearch ? Input.Get_Text() + Input.Get_Composition() + L"|" : m_strSearch;

	if (strLabel.size() > 16)
	{
		strLabel = L"…" + strLabel.substr(strLabel.size() - 16);
	}

	Text(strLabel.empty() ? L"아이템 이름 입력" : strLabel, {274, 149, 212, 18}, 12,
		 strLabel.empty() ? 0x948975 : 0xefcb75);
	m_Buttons.push_back({Field, WINDOW_ACTION::AUCTION_SEARCH});

	// 아직 조회할 수 없는 세부 조건은 어둡게 표시한다. 드롭다운 화살표는 원본 모양을 유지한다.
	const auto Draw_Range = [&](f32_t x)
	{
		Sprite("market/auction-field", {x, 149, 26, 18}, .72f);
		Text(L"~", {x + 26, 148, 10, 21}, 12, 0x9b8c6b, TEXT_ALIGN::CENTER);
		Sprite("market/auction-field", {x + 36, 149, 26, 18}, .72f);
	};
	const auto Draw_Option = [&](f32_t x, const wchar_t* pLabel)
	{
		Sprite("market/auction-field", {x, 149, 70, 18}, .72f);
		Text(pLabel, {x, 148, 52, 21}, 11, 0xa79572, TEXT_ALIGN::CENTER);
		Draw_Piece({x + 52, 149, 17, 18}, {400, 59, 17, 18}, .62f);
	};

	Text(L"레벨", {496, 148, 25, 21}, 11, 0xa79572);
	Draw_Range(521);
	Draw_Option(590, L"레어리티");
	Draw_Option(662, L"강화 타입");
	Draw_Range(735);
	Text(L"재련", {803, 148, 24, 21}, 11, 0xa79572);
	Draw_Range(827);
	Draw_Action({890, 146, 44, 23}, {648, 56, 44, 23}, WINDOW_ACTION::AUCTION_REFRESH, 0, bReady);

	// 원본 캡처 오른쪽 끝에서 잘린 초기화 단추는 같은 창의 빈 단추와 실제 레이블로 구성한다.
	const WINDOW_RECT Reset{941, 146, 65, 23};

	Sprite(bReady ? "market/trade-button" : "market/trade-button-off", Reset);
	Text(L"초기화", Reset, 12, bReady && Reset.Contains(m_Mouse) ? 0xffe1a4 : 0xc09e61, TEXT_ALIGN::CENTER);

	if (bReady)
	{
		m_Buttons.push_back({Reset, WINDOW_ACTION::AUCTION_REFRESH, 1});
	}

	// 원본의 분류 행에 대응하는 네 가지 조회만 전송한다. 내 경매는 상단 탭에서 조회한다.
	struct CATEGORY
	{
		const wchar_t* pName;
		int32_t iFilter = -1;
	};
	constexpr CATEGORY Filters[]{
		{L"전체", int32_t(Shared::AUCTION_FILTER::ALL)}, {L"무기", int32_t(Shared::AUCTION_FILTER::WEAPON)},
		{L"방어구"}, {L"액세서리", int32_t(Shared::AUCTION_FILTER::ACCESSORY)}, {L"특수장비"}, {L"칭호"},
		{L"무기형상"}, {L"레시피"}, {L"소모품", int32_t(Shared::AUCTION_FILTER::POTION)}, {L"아바타"},
		{L"클론 아바타"}, {L"엠블렘"}, {L"크리쳐"}, {L"전문직업"}, {L"마법부여"}};

	Fill({254, 171, 131, 427}, 0x080706, .83f);

	for (int32_t i = 0; i < int32_t(size(Filters)); ++i)
	{
		const auto [pName, iFilter] = Filters[i];
		const WINDOW_RECT Rect{256, 171.f + 22.f * i, 115, 22};
		const bool_t bSelected = iFilter == int32_t(m_eFilter);
		const f32_t fAlpha = iFilter < 0 ? .49f : 1.f;
		const f32_t fRow = 81.f + i * 22.f;

		// 왼쪽 펼침 아이콘과 오른쪽 빈 배경만 이어 붙인다. 활성화 여부는 서버가 받는 분류로 정한다.
		Draw_Piece({Rect.x, Rect.y, 16, 22}, {14, fRow, 16, 22}, fAlpha);
		Draw_Piece({Rect.x + 16, Rect.y, 99, 22}, {92, fRow, 37, 22}, fAlpha);
		Text(pName, {Rect.x + 19, Rect.y, 94, 22}, 12,
			 iFilter < 0 ? 0x9b9282 : bSelected ? 0xffe4a5 : 0xe2c591);

		if (!i && !bSelected)
		{
			Frame(Rect, 0x181817, 3);
		}

		if (iFilter >= 0 && bReady)
		{
			m_Buttons.push_back({Rect, WINDOW_ACTION::AUCTION_FILTER, iFilter});

			if (Rect.Contains(m_Mouse) || bSelected)
			{
				Frame(Rect, bSelected ? 0x49acdf : 0xba9d61, 1);
			}
		}
	}

	Draw_Piece({372, 171, 12, 402}, {130, 81, 12, 402});
	Draw_Piece({256, 575, 17, 22}, {14, 485, 17, 22}, .67f);
	Draw_Piece({273, 575, 84, 22}, {78, 485, 30, 22}, .67f);
	Draw_Piece({357, 575, 15, 22}, {115, 485, 15, 22}, .67f);
	Text(L"즐겨찾기", {275, 575, 81, 22}, 12, 0xbca781);
	Draw_Action({256, 605, 95, 22}, {14, 515, 95, 22}, WINDOW_ACTION::AUCTION_REGISTER, 0, bReady);
}

void CUIAuction::Draw_Page()
{
	Sprite("market/auction-header", {389, 172, 524, 21});
	Text(L"강화", {398, 172, 47, 21}, 12, 0xdabb7e);
	Text(L"이름", {485, 172, 163, 21}, 12, 0xdabb7e, TEXT_ALIGN::CENTER);
	Text(L"판매자", {661, 172, 88, 21}, 12, 0xdabb7e);
	Text(L"가격(골드)", {756, 172, 146, 21}, 12, 0xdabb7e, TEXT_ALIGN::RIGHT);

	if (m_bWaiting || m_Page.rows.empty())
	{
		Text(m_bWaiting ? L"목록을 불러오는 중입니다." : L"검색 조건에 맞는 매물이 없습니다.",
			 {389, 350, 524, 32}, 13, 0xcebb93, TEXT_ALIGN::CENTER);
	}

	for (int32_t i = 0; !m_bWaiting && i < int32_t(m_Page.rows.size()); ++i)
	{
		const auto& Row = m_Page.rows[i];
		const WINDOW_RECT Rect{390, 193.f + 37.f * i, 521, 36};
		const bool_t bSelected = m_Selected && m_Selected->listing == Row.listing;
		const char* pRow = Rect.Contains(m_Mouse) ? "market/auction-hover" : "market/auction-row";

		Sprite(bSelected ? "market/auction-selected" : pRow, Rect);
		Sprite(Row.item, {393, Rect.y + 3, 30, 30});
		Text(L"+" + to_wstring(Row.enhancement), {428, Rect.y, 42, 36}, 12, 0x7ed5ed);
		Text(Get_ItemName(Row.item), {480, Rect.y, 175, 36}, 12, 0x52dfef);
		Text(Row.mine ? L"나" : To_Wide(Row.seller), {661, Rect.y, 122, 36}, 12, Row.mine ? 0x96dfad : 0xe1cb9e);
		Text(L"판매가", {789, Rect.y, 38, 18}, 12, 0xe77d62);
		Text(to_wstring(Row.price), {789, Rect.y + 16, 110, 18}, 12, 0x9bf497, TEXT_ALIGN::RIGHT);
		m_Buttons.push_back({Rect, WINDOW_ACTION::AUCTION_ROW, i});
	}

	const uint32_t iPages = m_Page.total ? 1 + (m_Page.total - 1) / Shared::AUCTION_PAGE_SIZE : 1;
	const bool_t bReady = !m_bWaiting && !Pending_Buy();

	Draw_Action({606, 570, 23, 22}, {365, 480, 23, 22}, WINDOW_ACTION::AUCTION_PAGE, -1, bReady && m_Page.page > 0);
	Draw_Action({672, 570, 23, 22}, {431, 480, 23, 22}, WINDOW_ACTION::AUCTION_PAGE, 1, bReady && m_Page.page + 1 < iPages);
	Text(to_wstring(m_Page.page + 1) + L"/" + to_wstring(iPages), {627, 570, 46, 22}, 12, 0xd9ae5e, TEXT_ALIGN::CENTER);
	Text(to_wstring(m_Page.total) + L"개 검색", {755, 565, 147, 22}, 12, 0xe1c484, TEXT_ALIGN::RIGHT);
}

void CUIAuction::Draw_Listing()
{
	const auto& Profile = State().profile;

	Fill({916, 171, 119, 426}, 0x080707, .58f);
	Text(L"장착 아이템", {916, 172, 119, 24}, 12, 0xd3b575, TEXT_ALIGN::CENTER);

	for (int32_t i = 0; i < 6; ++i)
	{
		const WINDOW_RECT Slot{925.f + i % 3 * 36, 199.f + i / 3 * 36, 33, 33};

		Sprite("market/auction-slot", Slot);

		if (State().stats.epicMask & (1u << i))
		{
			Draw_EpicIcon(i, {Slot.x + 2, Slot.y + 2, 29, 29});
		}
	}

	const auto& Job = m_Data.at("classes").at(State().job);

	Ellipse({932, 411, 90, 19}, 0x109997, .76f);
	Draw_Appearance(Job.at("id").get<string>(), {914, 301, 125, 125}, Profile.weapon, Profile.hair);
	Text(L"등록 한도", {918, 503, 114, 22}, 12, 0xd5bc8a, TEXT_ALIGN::CENTER);
	Text(to_wstring(m_Data.at("market").at("listingLimit").get<int>()) + L"개",
		 {918, 525, 114, 22}, 12, 0xe4cd99, TEXT_ALIGN::CENTER);
	Text(L"소지 골드", {851, 604, 62, 22}, 12, 0xe1c484, TEXT_ALIGN::RIGHT);
	Sprite("market/auction-gold", {916, 604, 118, 23});
	Text(to_wstring(Profile.gold), {938, 604, 90, 23}, 12, 0xffdf80, TEXT_ALIGN::RIGHT);

	const bool_t bReady = m_Selected && !Pending_Buy() && !m_bWaiting;

	if (m_Selected)
	{
		const auto& Row = *m_Selected;

		Text(Item_Label(Row.item, Row.enhancement) + L"   " + to_wstring(Row.price) + L" 골드",
			 {397, 504, 488, 22}, 13, 0xffda98);
		Text(Get_ItemOrigin(Row.item), {397, 529, 488, 20}, 12, 0xb8bbc6);
	}

	if (m_Selected && m_Selected->mine)
	{
		Draw_Control({539, 604, 85, 23}, L"등록 취소", WINDOW_ACTION::AUCTION_SUBMIT, 0, bReady);
	}
	else
	{
		Draw_Action({570, 605, 54, 22}, {328, 515, 54, 22}, WINDOW_ACTION::AUCTION_SUBMIT, 0, bReady);
	}

	Draw_Action({628, 605, 54, 22}, {386, 515, 54, 22}, WINDOW_ACTION::CLOSE_PANEL, 0, true);
}

void CUIAuction::Draw_Register()
{
	m_Buttons.clear();
	Fill({246, 94, 791, 536}, 0x000000, .66f);
	Draw_Card({487, 107, 306, 552});
	Draw_Control({741, 118, 40, 25}, L"닫기", WINDOW_ACTION::AUCTION_REGISTER);
	Draw_Bag(504, 125, L"판매 가격");

	const auto& rules = m_Data.at("market");
	const uint32_t iRate = rules.at("feePercent").get<uint32_t>();
	const uint32_t iMax = rules.at("maxPrice").get<uint32_t>();
	uint32_t iPrice{};
	const bool_t bValid = Read_Amount(iPrice) && iPrice > 0 && iPrice <= iMax;

	// 서버의 정수 나눗셈과 같은 방식으로 수수료의 골드 미만을 버린다. 표시값은 주문에 포함하지 않는다.
	const auto iFee = uint64_t(iPrice) * iRate / 100;

	Text(L"수수료 " + to_wstring(iRate) + L"%    상한 " + to_wstring(iMax) + L" G", {504, 526, 280, 25}, 14, 0xb8bbc6);
	Text(bValid ? L"예상 수령액   " + to_wstring(iPrice - iFee) + L" G" : L"판매 가격을 입력하세요.",
		 {504, 557, 280, 25}, 16, 0xffdc87);
	Draw_Control({504, 599, 270, 37}, L"판매 등록", WINDOW_ACTION::AUCTION_SUBMIT, 1,
				 bValid && !m_strItem.empty() && !Pending_Buy() && !m_bWaiting);
	constexpr WINDOW_RECT Slot{504, 482, 270, 38};
	Draw_Draft(Slot, Slot, L"판매할 물품을 놓으세요");
}

void CUIAuction::Draw_Confirmation()
{
	// 확인 중에는 뒤쪽의 행, 필터, 가방이 클릭되지 않도록 이 창의 입력 영역만 다시 등록한다.
	m_Buttons.clear();
	Fill({246, 94, 791, 536}, 0x000000, .71f);
	Draw_Card({409, 232, 462, 254});

	const bool_t bCancel = !m_bRegister && m_Selected->mine;
	const auto& strItem = m_bRegister ? m_strItem : m_Selected->item;
	const auto iLevel = m_bRegister ? Transfer_Level(strItem) : m_Selected->enhancement;
	const auto strTitle = m_bRegister ? L"판매 등록" : bCancel ? L"등록 취소" : L"즉시 구매";

	Text(strTitle, {437, 253, 360, 30}, 21, 0xffda90);
	Sprite(strItem, {437, 302, 42, 42});
	Text(Item_Label(strItem, iLevel), {498, 302, 350, 42}, 18, 0xe7e3dd);
	Text(bCancel ? L"물품을 가방으로 회수합니다." : to_wstring(m_iPrice) + L" G  ·  1개", {437, 360, 402, 27}, 17,
		 0xffd689);
	Draw_Control({437, 419, 192, 37}, L"확인", WINDOW_ACTION::AUCTION_ACCEPT, 0, !Pending_Buy());
	Draw_Control({651, 419, 192, 37}, L"돌아가기", WINDOW_ACTION::AUCTION_BACK);
}

void CUIAuction::Search(uint32_t iPage)
{
	// 조회는 잔액을 바꾸지 않아 주문 파일이 필요 없다. 같은 창에서 응답을 기다리는 동안 조회를 겹치지 않는다.
	Shared::C2S_AUCTION Query;
	Query.page = iPage;
	Query.filter = m_eFilter;

	if (!m_strSearch.empty())
	{
		const int iBytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, m_strSearch.c_str(),
											   static_cast<int>(m_strSearch.size()), nullptr, 0, nullptr, nullptr);

		if (iBytes <= 0 || iBytes > static_cast<int>(Shared::MAX_MARKET_FIELD_BYTES))
		{
			Show_Notice(L"검색어를 확인하세요.");
			return;
		}

		Query.search.resize(iBytes);
		WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, m_strSearch.c_str(), static_cast<int>(m_strSearch.size()),
							Query.search.data(), iBytes, nullptr, nullptr);
	}

	m_bWaiting = IGameSession::Get().Send(Query);

	if (!m_bWaiting)
	{
		Show_Notice(L"목록을 요청하지 못했습니다.");
	}

	m_Selected.reset();
}

void CUIAuction::Finish_Search()
{
	if (m_bEditingSearch)
	{
		auto& input = CUIInputRouter::Get();

		m_strSearch = input.Get_Text();
		input.Enable_Text(false);
		m_bEditingSearch = false;
	}
}

void CUIAuction::Submit_Order()
{
	bool_t bSent{};

	if (m_bRegister)
	{
		bSent = Orders().Register(m_strItem, m_iPrice);
	}
	else if (m_Selected)
	{
		bSent =
			m_Selected->mine ? Orders().Cancel_Listing(m_Selected->listing) : Orders().Buy_Listing(m_Selected->listing);
	}

	m_bConfirm = false;

	if (!bSent)
	{
		Show_Notice(L"주문을 저장하지 못했습니다. 이전 주문과 저장 경로를 확인하세요.");
		return;
	}

	// 주문 결과와 함께 서버가 전체 목록 첫 페이지를 보낸다. 실패해도 사용자가 갱신할 수 있게 한다.
	m_eFilter = Shared::AUCTION_FILTER::ALL;
	m_strSearch.clear();
	m_bShowBag = false;
	m_Selected.reset();
	Clear_Selection();
}

NS_END
