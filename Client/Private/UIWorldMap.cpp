#include "UIWorldMap.h"
#include "LevelVillage.h"
#include "SceneAudio.h"

NS_BEGIN(Client)

static WINDOW_RECT Board_Rect(f32_t x, f32_t y, f32_t w, f32_t h)
{
	constexpr f32_t sx = 1280.f / 1070.f;
	constexpr f32_t sy = 720.f / 600.f;

	return {x * sx, y * sy, w * sx, h * sy};
}

static string Board_Image(int iFrame)
{
	return "Paradox/Board/main/" + to_string(iFrame) + ".png";
}

CUIWorldMap::CUIWorldMap(CLevelWorld& Field, const string& strWindow) : CParadoxEntrance(Field)
{
	if (strWindow == "harbor-boarding")
	{
		Open_Boarding();
	}
	else if (strWindow == "channel")
	{
		Command_Entrance(WINDOW_ACTION::CHANNEL, 0);
	}
	else if (strWindow == "paradox-channel")
	{
		Command_Entrance(WINDOW_ACTION::PARADOX_OPEN, 0);
	}
}

void CUIWorldMap::Draw_Content()
{
	if (m_iGate)
	{
		// 관문을 고르는 동안에도 몰락의 다리에 머문다.
		CSceneAudio::Get().On_Bridge();
		Draw_Paradox();
		return;
	}

	if (!Draw_Entrance())
	{
		Draw_WorldMap();
	}

	if (m_Travel)
	{
		Draw_TravelPrompt();
	}
}

void CUIWorldMap::Draw_WorldMap()
{
	// 벨 마이어 북부 원본에는 지역명, 열 칸의 삽화와 보상 표기, 하단 조작 안내까지 들어 있다.
	// 타이틀 바를 제외한 같은 사각형에서 그림과 버튼을 매핑한다. DPI는 뷰포트가 적용한다.
	constexpr WINDOW_RECT Panel{100, 64, 1080, 592};
	constexpr WINDOW_RECT Title{Panel.x + 1, Panel.y + 1, Panel.w - 2, 19};
	constexpr WINDOW_RECT Map{Panel.x + 2, Title.y + Title.h, Panel.w - 4, Panel.h - Title.h - 3};
	Fill(Panel, 0x090A0F);
	Frame(Panel, 0x565142);
	Draw_MapPart(Title, {62, 61, 240, 18});
	Fill(Title, 0x586987, .65f);
	Fill({Title.x, Title.y, Title.w, 1}, 0x788CA9, .8f);
	Draw_Outlined(L"월드맵(N)", Title, 12, 0xE2ECFF);

	constexpr WINDOW_RECT Close{Title.x + Title.w - 22, Title.y, 22, Title.h};
	Draw_MapPart({Close.x + 4, Close.y + 2, 14, 14}, {963, 62, 14, 14});
	if (!m_Travel && Close.Contains(m_Mouse))
	{
		Frame(Close, 0xD3A858);
	}
	m_Buttons.push_back({Close, WINDOW_ACTION::CLOSE_PANEL});

	Sprite("UI/Venus/WorldMap.png", Map);
	if (m_Travel)
	{
		return;
	}

	const auto Favorite = [&](f32_t y, WINDOW_ACTION eAction, const wchar_t* pHint)
	{
		constexpr f32_t sx = Map.w / 1619.f;
		constexpr f32_t sy = Map.h / 958.f;
		const WINDOW_RECT Row{Map.x + 18 * sx, Map.y + y * sy, 259 * sx, 69 * sy};
		const bool_t bHover = Row.Contains(m_Mouse);
		m_Buttons.push_back({Row, eAction});

		if (eAction == WINDOW_ACTION::VENUS_RETURN)
		{
			Fill(Row, 0x0A090A, .89f);
			Draw_Outlined(pHint, Row, 13, bHover ? 0xFFDF71 : 0xF6DCAA);
		}
		else if (bHover)
		{
			const WINDOW_RECT Tip{Row.x + Row.w + 9, Row.y + 8, 166, 26};
			Fill(Tip, 0x090808, .94f);
			Frame(Tip, 0x78613C);
			Text(pHint, Tip, 12, 0xF6DCAA, TEXT_ALIGN::CENTER);
		}

		if (bHover)
		{
			Frame(Row, 0xFFCB42, 2);
		}
	};

	// 기존 두 번째 칸은 항구, 세 번째 칸은 베누스다. 나머지 원본 슬롯에는 이동 명령이 없다.
	if (State().venus.lobby || State().venus.harborLobby)
	{
		Favorite(282, WINDOW_ACTION::VENUS_RETURN, L"중천 복귀 [Enter]");
	}
	else
	{
		Favorite(203, WINDOW_ACTION::HARBOR_TRAVEL, L"항구 · 디레지에 [H]");
		Favorite(282, WINDOW_ACTION::VENUS_TRAVEL, L"미의 여신 베누스 [Enter]");
	}
}

void CUIWorldMap::Draw_TravelPrompt()
{
	const auto eConfirm = *m_Travel == WINDOW_ACTION::HARBOR_TRAVEL ?
		WINDOW_ACTION::HARBOR_TRAVEL : WINDOW_ACTION::VENUS_TRAVEL;
	Draw_Prompt(L"선택한 지역으로 이동하시겠습니까?", L"이동", eConfirm, WINDOW_ACTION::CLOSE_PANEL);
}

void CUIWorldMap::Draw_Paradox()
{
	// 첫 진행도 응답이 도착하기 전에 이미 다른 구역을 골랐다면 선택을 덮지 않는다.
	if (m_bAwaitingProgress && Has_Progress())
	{
		m_iGate = Find_NextGate(Progress_Page());
		m_bAwaitingProgress = false;
	}

	// 입력 좌표도 원본 캔버스에서 한 번만 변환한다. 전환이 끝나기 전에는 뒤의 버튼을 등록하지 않는다.
	const auto& Board = Paradox_Board();

	if (m_iPendingGate)
	{
		const auto iElapsedMs = GetTickCount64() - m_iMistStartMs;

		if (iElapsedMs >= Board.EndMs[Board.iSwitch - 1])
		{
			m_iGate = m_iPendingGate;
		}

		if (iElapsedMs >= Board.EndMs.back())
		{
			m_iPendingGate = 0;
		}
	}

	const auto iPage = Shared::Paradox_Page(m_iGate);
	const auto& Page = Board.Layout(iPage);

	if (Has_Progress())
	{
		CSceneAudio::Get().On_Board(State().paradox->cleared);
	}

	// 실제 관문 ID·배경 양피지·클릭 위치는 따로 조회한다. 새 구역은 기존 두 번째 배치를 함께 쓴다.
	const auto iBackground = Board.Background(iPage);
	const WINDOW_RECT Map = iBackground == 2 ? WINDOW_RECT{-84, 0, 1448, 720} : WINDOW_RECT{0, 0, 1280, 720};

	Sprite("Paradox/map" + to_string(iBackground) + ".png", Map);
	Draw_Routes(Page, iPage);

	for (uint8_t iFloor = 1; iFloor <= Shared::PARADOX_FLOOR_COUNT; ++iFloor)
	{
		Draw_Gate(Shared::Paradox_Id(iPage, iFloor));
	}

	constexpr auto Center = Engine::TEXT_ALIGN::CENTER;

	Sprite(Board_Image(0), Board_Rect(0, 0, 1070, 54));
	Sprite(Board_Image(19), Board_Rect(2, -5, 76, 76));
	Text(L"현황보기", Board_Rect(0, 55, 81, 22), 16, 0xF9CB70, Center);
	Text(L"역설의 미궁 : 제 " + to_wstring(iPage) + L"구역", Board_Rect(81, 1, 480, 38), 27, 0xE8CF99);
	Sprite(Board_Image(81), Board_Rect(770, 9, 22, 22));
	Sprite(Board_Image(10), Board_Rect(802, 0, 60, 55));
	Sprite(Board_Image(11), Board_Rect(870, 0, 60, 55));
	Sprite(Board_Image(15), Board_Rect(937, 0, 60, 55));

	const auto Close = Board_Rect(1006, 0, 60, 54);

	Sprite(Board_Image(!m_bDetail && Close.Contains(m_Mouse) ? 4 : 3), Close);
	m_Buttons.push_back({Close, WINDOW_ACTION::PARADOX_BACK});

	// 모든 층에서 같은 상자와 포션을 준다. 입장권 잔액은 서버에서 받은 수량이 없어 비워 둔다.
	Sprite(Board_Image(26), Board_Rect(0, 545, 348, 70));
	Text(L"층별", Board_Rect(0, 552, 38, 18), 14, 0xDAC58A, Center);
	Text(L"보상", Board_Rect(0, 570, 38, 18), 14, 0xDAC58A, Center);
	Draw_ClearRewards(Board_Rect(40, 548, 44, 44), 27);

	for (int i = 0; i < 3; ++i)
	{
		const f32_t x = 860 + 69.f * i;
		constexpr int Tickets[] = {25, 23, 24};

		Sprite(Board_Image(Tickets[i]), Board_Rect(x, 557, 62, 32));
		Text(L"—", Board_Rect(x + 26, 558, 32, 29), 14, 0xCBB98B, Center);
	}

	for (int i = 0; i < 2; ++i)
	{
		const auto Hit = Board_Rect(1014, 274 + 26.f * i, 50, 26);
		const bool_t bAvailable = i == 0 ? iPage > 1 : iPage < Shared::PARADOX_PAGE_COUNT;

		// 바탕체에 없는 세로쓰기 괄호 대신 같은 글꼴에 있는 위아래 기호를 쓴다.
		Text(i == 0 ? L"∧" : L"∨", Hit, 26, bAvailable ? 0xF0CA61 : 0x686360, Center);

		if (bAvailable)
		{
			m_Buttons.push_back({Hit, WINDOW_ACTION::PARADOX_PAGE, i});

			if (!m_bDetail && Hit.Contains(m_Mouse))
			{
				Fill({1094, Hit.y, 114, 28}, 0x070608);
				Text(i ? L"다음 구역" : L"이전 구역", {1094, Hit.y, 114, 28}, 15, 0xFAF9EB, Center);
			}
		}
	}

	if (m_bDetail)
	{
		m_Buttons.clear();
		Draw_GateDetail();
	}

	if (m_iPendingGate)
	{
		m_Buttons.clear();
		Draw_Mist();
	}
}

void CUIWorldMap::Draw_Routes(const PARADOX_PAGE& Page, uint8_t iPage)
{
	const auto DotLine = [&](f32_t x, f32_t y, f32_t u, f32_t v, uint32_t iColor)
	{
		const auto iCount = max(1, static_cast<int>(hypotf(u - x, v - y) / 7.f));

		for (int i = 1; i < iCount; ++i)
		{
			const f32_t t = static_cast<f32_t>(i) / iCount;

			Ellipse(Board_Rect(x + (u - x) * t - 1.5f, y + (v - y) * t - 1.5f, 3, 3), iColor, .94f);
		}
	};

	for (const auto& Link : Page.Links)
	{
		const auto& A = Page.Rows[Link[0]];
		const auto& B = Page.Rows[Link[2]];

		DotLine(A.X[Link[1]], A.y, B.X[Link[3]], B.y, 0x54DEDE);
	}

	for (size_t i = 0; i < Page.Rows.size(); ++i)
	{
		const auto& Row = Page.Rows[i];
		const auto x = Row.X[Row.iMain];
		const bool_t bClear = Is_Cleared(Shared::Paradox_Id(iPage, static_cast<uint8_t>(i + 1)));
		const uint32_t Color = bClear ? 0xFADB61 : 0xC8C1B1;

		DotLine(Row.X.front(), Row.y, Row.X.back(), Row.y, Color);

		if (i + 1 < Page.Rows.size())
		{
			const auto& Next = Page.Rows[i + 1];

			DotLine(x, Row.y, Next.X[Next.iMain], Next.y, Color);
		}
		else if (iPage < Shared::PARADOX_PAGE_COUNT)
		{
			DotLine(x, Row.y, x, 600, Color);
		}
	}

	// 중앙 다섯 문은 Draw_Gate가 담당한다. 외곽 자물쇠에는 입장 ID를 부여하지 않는다.
	for (size_t i = 0; i < Page.Rows.size(); ++i)
	{
		const auto& Row = Page.Rows[i];

		for (size_t j = 0; j < Row.X.size(); ++j)
		{
			if (Row.iMain == j)
			{
				continue;
			}

			// 멈춘 광장 양옆은 흐릿한 경계를 돌파한 화면에서 금색 자물쇠로 바뀐다.
			const bool_t bPlazaSide = iPage >= 2 && i == 1 && Is_RecommendedGate(Shared::Paradox_Id(iPage, 2)) &&
				(j + 1 == Row.iMain || j == Row.iMain + 1);
			const bool_t bGold = bPlazaSide || find(Row.Gold.begin(), Row.Gold.end(), j) != Row.Gold.end();
			const auto Rect = Board_Rect(Row.X[j] - 56, Row.y - 50, 112, 100);

			Sprite(Board_Image(bGold ? 52 : 54), Rect);
		}
	}
}

void CUIWorldMap::Draw_Gate(uint8_t iGate)
{
	const auto& Look = Paradox_Look(iGate);
	const auto& Page = Paradox_Board().Layout(Shared::Paradox_Page(iGate));
	const auto& Row = Page.Rows.at(Shared::Paradox_Floor(iGate) - 1);
	const auto [x, y] = pair{Row.X.at(Row.iMain), Row.y};
	const bool_t bClear = Is_Cleared(iGate);
	const auto Hit = Board_Rect(x - 46, y - 45, 92, 90);
	const bool_t bHover = !m_bDetail && Hit.Contains(m_Mouse);

	// 선행 관문은 기본 선택만 정한다. 진행도를 받은 뒤에는 모든 중앙 문에서 입장 비용을 확인할 수 있다.
	if (Has_Progress())
	{
		const int iFrame = Look.iIcon + (bClear ? 3 : bHover || m_iGate == iGate ? 1 : 0);

		Sprite("Paradox/Board/door/" + to_string(iFrame) + ".png", Board_Rect(x - 47, y - 42, 94, 84),
			1.f, !bClear && iFrame != Look.iIcon ? VTXTEX_PASS::SPRITE_BLOOM : VTXTEX_PASS::POINT_SPRITE);

		if (bClear)
		{
			Sprite(Board_Image(79), Board_Rect(x - 50, y - 50, 100, 100));
		}
	}
	else
	{
		Sprite(Board_Image(51), Board_Rect(x - 56, y - 50, 112, 100));
	}

	m_Buttons.push_back({Hit, WINDOW_ACTION::PARADOX_SELECT, iGate});

	if (bHover)
	{
		const auto Tip = Board_Rect(x + 55, y - 32, 210, 69);

		Fill(Tip, 0x080708, .96f);
		Frame(Tip, 0x806849);
		Text(Look.strTitle, {Tip.x + 10, Tip.y + 9, Tip.w - 18, 26}, 18, 0xFFD15D);
		Text(!Has_Progress() ? L"진행도 조회 중" : bClear ? L"돌파 완료 · 무료 재입장" :
			L"입장 가능 · 골드 x" + to_wstring(Shared::Paradox_EntryCost(iGate, State().paradox->cleared)),
			{Tip.x + 10, Tip.y + 40, Tip.w - 18, 24}, 14, 0xE9D69F);
	}
}

void CUIWorldMap::Draw_GateDetail()
{
	const auto& Look = Paradox_Look(m_iGate);
	const bool_t bOpen = Has_Progress();

	// 원본 mainui 37번은 여백을 포함한 322×420이다. 버튼은 보이는 프레임 안의 실제 영역만 등록한다.
	Fill({0, 0, 1280, 720}, 0, .52f);
	Sprite(Board_Image(37), {467, 158, 362, 425});
	Text(Look.strTitle, {482, 168, 332, 38}, 20, 0x85F1EA, TEXT_ALIGN::CENTER);
	Draw_EntryConditions(Look);
	Draw_DungeonInfo(Look);

	constexpr WINDOW_RECT Enter{577, 538, 69, 24};
	constexpr WINDOW_RECT Cancel{652, 538, 69, 24};
	const auto Skin = [&](WINDOW_RECT Rect)
	{
		return Rect.Contains(m_Mouse) ? "market/trade-button-hover" : "market/trade-button";
	};

	Draw_Button(Enter, L"진입", WINDOW_ACTION::PARADOX_ENTER, 0, false, bOpen,
		bOpen ? Skin(Enter) : "market/trade-button-off");
	Draw_Button(Cancel, L"취소", WINDOW_ACTION::PARADOX_BACK, 0, false, true, Skin(Cancel));

	if (m_bConfirmEntry)
	{
		if (!bOpen || Is_Cleared(m_iGate))
		{
			m_bConfirmEntry = false;
			return;
		}

		const auto iCost = Shared::Paradox_EntryCost(m_iGate, State().paradox->cleared);
		Draw_Prompt(L"골드 x" + to_wstring(iCost) + L"을 소모해서 입장하시겠습니까?", L"확인",
			WINDOW_ACTION::PARADOX_ENTER, WINDOW_ACTION::PARADOX_BACK);
	}
}

void CUIWorldMap::Draw_EntryConditions(const PARADOX_LOOK& Look)
{
	const auto Format_Number = [](auto iValue)
	{
		auto strNumber = to_wstring(iValue);

		for (int i = static_cast<int>(strNumber.size()) - 3; i > 0; i -= 3)
		{
			strNumber.insert(i, L",");
		}

		return strNumber;
	};

	// 명성은 권장치다. 입장료와 보유 골드는 서버에서 받은 최신 캐릭터 상태로 안내한다.
	if (Look.iRecommendedFame)
	{
		const int32_t iFame = State().stats[Shared::STAT::FAME];

		Sprite("Paradox/Rewards/0.png", {493, 213, 16, 16});
		Text(L"권장 명성 " + Format_Number(Look.iRecommendedFame), {516, 211, 103, 20}, 13, 0xD9C28E);
		Text(L"(" + Format_Number(iFame) + L")", {620, 211, 173, 20}, 13,
			iFame >= Look.iRecommendedFame ? 0x73DB92 : 0xE9AA6B);
	}
	else
	{
		Text(Look.strCategory, {516, 211, 279, 20}, 13, 0xD9C28E);
	}

	Sprite("Paradox/Rewards/8.png", {492, 230, 18, 18});
	if (!Has_Progress())
	{
		Text(L"진행도 조회 중", {516, 230, 279, 19}, 13, 0xF2BA76);
		return;
	}

	const uint64_t iCost = Shared::Paradox_EntryCost(m_iGate, State().paradox->cleared);
	const auto iGold = State().profile.gold;
	const auto* pStatus = !iCost ? L"돌파 완료 · 무료 재입장" : iGold < iCost ? L"골드가 부족합니다." : L"던전 입장 가능";

	Text(pStatus, {516, 230, 279, 19}, 13, iGold < iCost ? 0xFF8270 : 0x87D691);
	// 인벤토리의 골드 아이콘과 같은 영역을 쓴다.
	Sprite("UI/Inventory/BagPanel.png", {492, 254, 18, 16}, 1.f, VTXTEX_PASS::POINT_SPRITE,
		{241.f / 514, 729.f / 805, 31.f / 514, 26.f / 805});
	Text(iCost ? L"입장 비용   골드 x" + to_wstring(iCost) : L"입장 비용   무료", {516, 252, 279, 20}, 13, 0xFFD575);
	Text(L"보유 골드   " + Format_Number(iGold), {516, 273, 279, 20}, 13, 0xD9C28E);
}

void CUIWorldMap::Draw_DungeonInfo(const PARADOX_LOOK& Look)
{
	constexpr auto Center = TEXT_ALIGN::CENTER;

	Text(L"던전 정보", {484, 337, 163, 29}, 16, 0xE1D1A6, Center);
	Text(L"기대 보상", {650, 337, 163, 29}, 16, 0xE1D1A6, Center);

	for (int i = 0; i < 3; ++i)
	{
		Sprite(Board_Image(41), {516 + 34.f * i, 376, 30, 28});
	}

	if (!Look.strStatusIcon.empty())
	{
		Sprite(Look.strStatusIcon, {519, 378, 24, 24});
	}

	Draw_ClearRewards({683, 370, 36, 36}, 42);

	if (!Look.RecordedPortraits.empty())
	{
		for (size_t i = 0; i < Look.RecordedPortraits.size(); ++i)
		{
			Sprite(Look.RecordedPortraits[i], {491 + 20.f * i, 407, 18, 18});
		}

		Text(Look.strRecordedNames, {536, 405, 272, 22}, 12, 0xCABA93);
	}

	// 현재 입장 요청에는 유물 목록이 없으므로 빈 칸에 클릭 동작을 등록하지 않는다.
	Text(L"사용할 유물 선택", {482, 440, 332, 25}, 16, 0xE1D1A6, Center);

	for (int i = 0; i < 3; ++i)
	{
		Sprite(Board_Image(42), {586 + 45.f * i, 480, 38, 36});
	}
}

void CUIWorldMap::Draw_ClearRewards(WINDOW_RECT First, int iFrame)
{
	// 구역판과 입장창은 같은 보상을 서로 다른 크기로 보여 준다. 수량은 가방 누적량과 구별한다.
	const auto Draw_Item = [&](const string& strID, int32_t iCount)
	{
		Sprite(Board_Image(iFrame), First);
		Sprite(strID, {First.x + 3, First.y + 3, First.w - 6, First.h - 6});

		const WINDOW_RECT Count{First.x + First.w - 21, First.y + First.h - 15, 21, 15};

		Fill(Count, 0x090909, .88f);
		Text(L"×" + to_wstring(iCount), Count, 12, 0xFFF4D2, TEXT_ALIGN::CENTER);
		First.x += First.w + 8;
	};

	Draw_Item(Shared::PARADOX_BOX, 1);
	Draw_Item("potion", Shared::PARADOX_POTIONS);
}

void CUIWorldMap::Draw_Mist()
{
	const auto& Board = Paradox_Board();
	const auto iElapsedMs = GetTickCount64() - m_iMistStartMs;
	const auto End = upper_bound(Board.EndMs.begin(), Board.EndMs.end(), iElapsedMs);

	if (End == Board.EndMs.end())
	{
		m_iPendingGate = 0;
		return;
	}

	const auto iIndex = static_cast<size_t>(End - Board.EndMs.begin());

	Sprite("Paradox/Board/mist/" + to_string(Board.Frames[iIndex]) + ".png", {0, 0, 1280, 720});
}

void CUIWorldMap::Command(WINDOW_ACTION action, int index)
{
	if (m_Travel)
	{
		const auto confirm = *m_Travel == WINDOW_ACTION::HARBOR_TRAVEL ?
			WINDOW_ACTION::HARBOR_TRAVEL : WINDOW_ACTION::VENUS_TRAVEL;
		if (action == confirm && index == 1)
		{
			Confirm_Travel();
		}
		else if (action == WINDOW_ACTION::CLOSE_PANEL)
		{
			m_Travel.reset();
			CSceneAudio::Get().Play(L"Back", .22f);
		}

		return;
	}

	if (!m_iGate && Command_Entrance(action, index))
	{
		return;
	}

	if (m_iGate)
	{
		if (m_iPendingGate)
		{
			return;
		}

		if (m_bConfirmEntry)
		{
			// 상세창의 진입 버튼과 확인창의 확인 버튼이 같은 프레임에 처리되지 않도록 구별한다.
			if (action == WINDOW_ACTION::PARADOX_ENTER && index == 1)
			{
				Enter_Gate(true);
			}
			else if (action == WINDOW_ACTION::PARADOX_BACK && index > 0)
			{
				m_bConfirmEntry = false;
				CSceneAudio::Get().Play(L"Back", .22f);
			}

			return;
		}

		if (action == WINDOW_ACTION::PARADOX_BACK)
		{
			if (!m_bDetail)
			{
				CSceneAudio::Get().Play(L"BoardBack");
				m_iGate = 0;
			}

			m_bDetail = false;
		}
		else if (action == WINDOW_ACTION::PARADOX_ENTER && index == 0 && m_bDetail)
		{
			Enter_Gate();
		}
		else if (!m_bDetail && action == WINDOW_ACTION::PARADOX_PAGE)
		{
			Change_Area(index == 0 ? -1 : 1);
		}
		else if (!m_bDetail && action == WINDOW_ACTION::PARADOX_SELECT &&
			index >= 1 && index <= Shared::PARADOX_GATE_COUNT &&
			Shared::Paradox_Page(static_cast<uint8_t>(index)) == Shared::Paradox_Page(m_iGate))
		{
			m_bAwaitingProgress = false;
			m_iGate = static_cast<uint8_t>(index);
			m_bDetail = true;
			CSceneAudio::Get().Play(L"GateDetail");
		}

		return;
	}

	if (action == WINDOW_ACTION::VENUS_TRAVEL || action == WINDOW_ACTION::VENUS_RETURN || action == WINDOW_ACTION::HARBOR_TRAVEL)
	{
		Ask_Travel(action);
	}
	else
	{
		CUIWindow::Command(action, index);
	}
}

bool_t CUIWorldMap::Key(int key)
{
	if (m_bConfirmEntry)
	{
		if (key == VK_RETURN || key == VK_SPACE)
		{
			Command(WINDOW_ACTION::PARADOX_ENTER, 1);
		}
		else if (key == VK_BACK || key == VK_ESCAPE)
		{
			Command(WINDOW_ACTION::PARADOX_BACK, 1);
		}

		return true;
	}

	if (m_Travel)
	{
		if (key == VK_RETURN || key == VK_SPACE)
		{
			Confirm_Travel();
		}
		else if (key == VK_ESCAPE || key == VK_BACK)
		{
			Command(WINDOW_ACTION::CLOSE_PANEL, 1);
		}

		return true;
	}

	if (!m_iGate)
	{
		if (Key_Entrance(key))
		{
			return true;
		}

		if (key == VK_RETURN || key == VK_SPACE)
		{
			Ask_Travel(State().venus.lobby || State().venus.harborLobby ? WINDOW_ACTION::VENUS_RETURN : WINDOW_ACTION::VENUS_TRAVEL);
			return true;
		}

		if (key == 'H' && !State().venus.lobby && !State().venus.harborLobby)
		{
			Ask_Travel(WINDOW_ACTION::HARBOR_TRAVEL);
			return true;
		}

		if (key == 'N')
		{
			Switch({});
			return true;
		}

		return CUIWindow::Key(key);
	}

	if (m_iPendingGate)
	{
		return true;
	}

	if (key == VK_BACK || key == VK_ESCAPE)
	{
		Command(WINDOW_ACTION::PARADOX_BACK, 0);
	}
	else if (key == VK_RETURN || key == VK_SPACE)
	{
		if (m_bDetail)
		{
			Enter_Gate();
		}
		else
		{
			Command(WINDOW_ACTION::PARADOX_SELECT, m_iGate);
		}
	}
	else if (!m_bDetail && (key == VK_PRIOR || key == VK_UP || key == VK_NEXT || key == VK_DOWN))
	{
		Change_Area(key == VK_PRIOR || key == VK_UP ? -1 : 1);
	}
	else if (!m_bDetail && (key == VK_HOME || key == VK_END))
	{
		const int iTarget = key == VK_HOME ? 1 : Shared::PARADOX_PAGE_COUNT;

		Change_Area(iTarget - Shared::Paradox_Page(m_iGate));
	}
	else if (!m_bDetail && key >= '1' && key <= '0' + Shared::PARADOX_FLOOR_COUNT)
	{
		const auto iGate = Shared::Paradox_Id(Shared::Paradox_Page(m_iGate), static_cast<uint8_t>(key - '0'));

		Command(WINDOW_ACTION::PARADOX_SELECT, iGate);
	}
	else if (key == 'N')
	{
		Switch({});
	}
	else
	{
		return false;
	}

	return true;
}

bool_t CUIWorldMap::Pointer()
{
	return !m_Travel && !m_iGate && CParadoxEntrance::Pointer();
}

void CUIWorldMap::Wheel(int iDelta)
{
	if (m_iGate && !m_bDetail && iDelta)
	{
		Change_Area(iDelta > 0 ? -1 : 1);
	}
}

void CUIWorldMap::Ask_Travel(WINDOW_ACTION eAction)
{
	const bool_t bReturn = eAction == WINDOW_ACTION::VENUS_RETURN;
	const auto& Current = State();

	if (Current.phase != "town" || Current.trial || (Current.venus.lobby || Current.venus.harborLobby) != bReturn)
	{
		Show_Notice(L"현재 마을을 확인한 뒤 다시 선택하세요.");
		return;
	}

	m_Travel = eAction;
	CSceneAudio::Get().Play(L"Open", .22f);
}

void CUIWorldMap::Confirm_Travel()
{
	if (!m_Travel)
	{
		return;
	}

	const auto& Current = State();

	const bool_t bReturn = *m_Travel == WINDOW_ACTION::VENUS_RETURN;
	if (Current.phase != "town" || Current.trial || (Current.venus.lobby || Current.venus.harborLobby) != bReturn)
	{
		m_Travel.reset();
		Show_Notice(L"현재 마을이 바뀌었습니다. 다시 선택하세요.");
		return;
	}

	using Action = Shared::VENUS_ACTION;
	const auto eAction = bReturn ? Action::RETURN :
		*m_Travel == WINDOW_ACTION::HARBOR_TRAVEL ? Action::HARBOR_TRAVEL : Action::TRAVEL;
	if (IGameSession::Get().Send(Shared::C2S_VENUS{eAction}))
	{
		m_Travel.reset();
		Switch({});
	}
	else
	{
		Show_Notice(L"지역 이동 요청을 보내지 못했습니다.");
	}
}

void CUIWorldMap::Open_Paradox()
{
	if (State().venus.lobby || State().venus.harborLobby || State().trial || State().phase != "town")
	{
		Show_Notice(L"일반 마을에서 미궁을 열 수 있습니다.");
		return;
	}

	if (IGameSession::Get().Send(Shared::Paradox_Enter(0)))
	{
		CSceneAudio::Get().Play(L"Gate");
		CSceneAudio::Get().Play(L"Board");
		m_iGate = 1;
		m_bAwaitingProgress = true;
		m_bDetail = false;
		return;
	}

	Show_Notice(L"미궁 진행도 조회를 보내지 못했습니다.");
}

bool_t CUIWorldMap::Has_Progress() const
{
	const auto& Current = State();

	return Current.phase == "town" && !Current.trial && !Current.venus.lobby && !Current.venus.harborLobby &&
		Current.paradox && !Current.paradox->gate;
}

bool_t CUIWorldMap::Is_RecommendedGate(uint8_t iGate) const
{
	return Has_Progress() && Shared::Can_EnterParadox(iGate, State().paradox->cleared);
}

bool_t CUIWorldMap::Is_Cleared(uint8_t iGate) const
{
	return Has_Progress() && Shared::Is_ParadoxCleared(iGate, State().paradox->cleared);
}

uint8_t CUIWorldMap::Find_NextGate(uint8_t iPage) const
{
	// ID 9·10은 기존 저장 순서를 보존한 1·2구역의 다섯 번째 문이다. ID를 더하지 않고 층을 순회한다.
	for (uint8_t iFloor = 1; iFloor <= Shared::PARADOX_FLOOR_COUNT; ++iFloor)
	{
		const auto iGate = Shared::Paradox_Id(iPage, iFloor);

		if (Is_RecommendedGate(iGate) && !Is_Cleared(iGate))
		{
			return iGate;
		}
	}

	return Shared::Paradox_Id(iPage, 1);
}

void CUIWorldMap::Change_Area(int iDelta)
{
	const int iPage = Shared::Paradox_Page(m_iGate) + iDelta;

	if (!iDelta || m_iPendingGate || iPage < 1 || iPage > Shared::PARADOX_PAGE_COUNT)
	{
		return;
	}

	m_bAwaitingProgress = false;
	m_iPendingGate = Find_NextGate(static_cast<uint8_t>(iPage));
	m_iMistStartMs = GetTickCount64();

	// 녹화 두 구간에서 두 음원의 시작 차이는 533ms, 512ms다. 51번 프레임 끝(517ms)에 맞춘다.
	const auto& Board = Paradox_Board();
	CSceneAudio::Get().On_AreaTransition(m_iMistStartMs + Board.EndMs[Board.iSwitch]);
}

void CUIWorldMap::Enter_Gate(bool_t bConfirmed)
{
	// 그린 뒤 응답이 바뀌었을 수 있으므로 마우스와 키보드 모두 전송 직전에 다시 확인한다.
	if (!m_bDetail || m_iPendingGate || !Has_Progress() || Next_Window())
	{
		m_bConfirmEntry = false;
		CSceneAudio::Get().Play(L"Locked");
		return;
	}

	const uint64_t iCost = Shared::Paradox_EntryCost(m_iGate, State().paradox->cleared);
	if (iCost && !bConfirmed)
	{
		m_bConfirmEntry = true;
		CSceneAudio::Get().Play(L"Open", .22f);
		return;
	}

	m_bConfirmEntry = false;
	if (State().profile.gold < iCost)
	{
		Show_Notice(L"골드가 부족합니다.");
		return;
	}

	// 입장료 차감은 서버에서만 한다. 송신에 실패하면 상세창에서 다시 확인을 받는다.
	if (IGameSession::Get().Send(Shared::Paradox_Enter(m_iGate)))
	{
		if (auto* pVillage = dynamic_cast<CLevelVillage*>(&m_Field))
		{
			pVillage->Remember_Bridge(Get_BridgeChannel());
		}
		Switch({});
		return;
	}

	Show_Notice(L"미궁 입장 요청을 보내지 못했습니다.");
}

NS_END
