#include "UIChannel.h"

NS_BEGIN(Client)

static constexpr auto Center = TEXT_ALIGN::CENTER;

static string Channel_Image(const string& strName, int iFrame)
{
	return "Paradox/Entrance/channel/" + strName + to_string(iFrame) + ".png";
}

void CUIChannel::Draw_MapPart(WINDOW_RECT Rect, WINDOW_RECT Source)
{
	// 제목의 금속 띠와 지도 표식만 가져온다. 글자와 버튼 상태, 경로는 매 프레임 따로 구성한다.
	Sprite("UI/Venus/CheongyeonMarks.png", Rect, 1.f, Engine::VTXTEX_PASS::POINT_SPRITE,
		{Source.x / 1001, Source.y / 659, Source.w / 1001, Source.h / 659});
}

void CUIChannel::Draw_Outlined(const wstring& strText, WINDOW_RECT Rect, int iSize, uint32_t iColor,
							   Engine::TEXT_ALIGN eAlign)
{
	// 글자 자체는 게임의 보통 굵기다. 밝은 지형과 슬롯 위에서 읽히도록 한 픽셀 외곽을 먼저 그린다.
	for (const float2_t vOffset : {float2_t{-1, 0}, {1, 0}, {0, -1}, {0, 1}})
	{
		Text(strText, {Rect.x + vOffset.x, Rect.y + vOffset.y, Rect.w, Rect.h}, iSize, 0x050401, eAlign);
	}

	Text(strText, Rect, iSize, iColor, eAlign);
}

void CUIChannel::Draw_MapTitle(WINDOW_RECT Rect, const wchar_t* pTitle, WINDOW_ACTION eClose, int iIndex)
{
	Draw_MapPart(Rect, {62, 61, 240, 18});
	Draw_Outlined(pTitle, Rect, 13, 0xD8B36A);
	const WINDOW_RECT Close{Rect.x + Rect.w - 22, Rect.y, 22, Rect.h};
	Draw_MapPart({Close.x + 4, Close.y + (Close.h - 14) * .5f, 14, 14}, {963, 62, 14, 14});
	if (Close.Contains(m_Mouse))
	{
		Frame(Close, 0xD3A858);
	}
	m_Buttons.push_back({Close, eClose, iIndex});
}

void CUIChannel::Draw_MapButton(WINDOW_RECT Rect, const wchar_t* pText, WINDOW_ACTION eAction, int iIndex, bool_t bEnabled)
{
	const bool_t bActive = bEnabled && Rect.Contains(m_Mouse);
	Fill(Rect, 0x050608);
	Frame(Rect, bActive ? 0xFAD379 : 0x846333);
	// 확인 버튼의 양옆은 글자가 없는 동일한 세로 그라데이션이다.
	Draw_MapPart({Rect.x + 2, Rect.y + 2, Rect.w - 4, Rect.h - 4},
		bEnabled ? WINDOW_RECT{438, 406, 7, 18} : WINDOW_RECT{499, 406, 7, 18});
	Draw_Outlined(pText, Rect, 13, bActive ? 0xFFF4B0 : bEnabled ? 0xF2E4C5 : 0xA09076);
	if (bEnabled)
	{
		m_Buttons.push_back({Rect, eAction, iIndex});
	}
}

void CUIChannel::Draw_Prompt(const wstring& strQuestion, const wchar_t* pAccept,
							  WINDOW_ACTION eAccept, WINDOW_ACTION eCancel)
{
	m_Buttons.clear();
	constexpr WINDOW_RECT Box{482, 264, 316, 192};
	Fill(Box, 0x080707, .85f);
	Frame(Box, 0x574730);
	Frame({483, 265, 314, 190}, 0x030305);
	Draw_MapTitle({484, 266, 312, 22}, L"알림", eCancel, 2);
	Fill({488, 290, 304, 124}, 0x060508, .83f);
	Frame({488, 290, 304, 124}, 0x382C1D);
	Draw_Outlined(strQuestion, {490, 333, 300, 35}, 13, 0xF6DB96);
	Draw_MapButton({567, 420, 71, 26}, pAccept, eAccept, 1, true);
	Draw_MapButton({643, 420, 71, 26}, eCancel == WINDOW_ACTION::CLOSE_PANEL ? L"닫기" : L"취소", eCancel, 1, true);
}

void CUIChannel::Draw_Channels(int iParadoxChannel)
{
	const bool_t bParadox = iParadoxChannel != 0;

	if (!m_iSelected)
	{
		m_iSelected = State().channel;
	}

	if (m_iRequested && State().channel == m_iRequested)
	{
		Switch({});
		return;
	}

	if (m_iRequested && GetTickCount64() >= m_iDeadline)
	{
		m_iRequested = 0;
		Show_Notice(L"이동을 확인하지 못했습니다. 현재 채널을 확인해 주세요.");
	}

	Fill({220, 63, 834, 572}, 0x0C1016, .98f);
	Frame({220, 63, 834, 572}, 0x575E64);
	Draw_MapTitle({221, 64, 832, 20}, L"채널선택", WINDOW_ACTION::CLOSE_PANEL);
	Fill({226, 86, 821, 23}, 0x080909);
	Fill({230, 87, 68, 21}, 0x43311D);
	Text(L"채널", {230, 86, 68, 23}, 13, 0xF0DCB6, Center);
	Text(L"레기온       레이드       결투장", {320, 86, 260, 23}, 13, 0x80796E);
	Sprite(Channel_Image("base", 0), {228, 117, 660, 480});
	Sprite(Channel_Image("base", 1), {894, 117, 150, 480});
	Draw_ChannelSlots(bParadox);

	Text(bParadox ? L"역설의 미궁" : State().venus.harborLobby ? L"항구" : State().venus.lobby ? L"미의 여신 베누스" : L"중천", {895, 117, 148, 34}, 13, 0xCBAF7B, Center);

	const int iFirst = bParadox ? FirstChannel : 1;
	const int iLast = bParadox ? LastChannel : Shared::CHANNEL_COUNT;
	const int iSelected = bParadox ? iParadoxChannel : m_iSelected;

	for (int i = iFirst; i <= iLast; ++i)
	{
		const WINDOW_RECT Row{900, 159 + (i - iFirst) * 19.2f, 115, 18};
		const bool_t bHover = !m_iRequested && Row.Contains(m_Mouse);

		if (i == iSelected || bHover)
		{
			Sprite(Channel_Image("base", i == iSelected ? 5 : 4), Row);
		}

		Text(L"CH. " + to_wstring(i), {905, Row.y, 67, 18}, 12, 0xEBD9B8);

		if (!bParadox && (i == State().channel || i == m_iRequested || bHover))
		{
			const bool_t bHere = i == State().channel;

			Text(bHere ? L"현재" : i == m_iRequested ? L"이동 중" : L"선택",
				 {963, Row.y, 49, 18}, 12, bHere ? 0x46DF51 : 0xE5BC59, Center);
		}

		if (!m_iRequested)
		{
			m_Buttons.push_back({Row, WINDOW_ACTION::CHOOSE_CHANNEL, i});
		}
	}

	Draw_MapButton({603, 603, 76, 25}, L"채널변경", bParadox ? WINDOW_ACTION::PARADOX_ENTER : WINDOW_ACTION::ENTER,
		0, !m_iRequested && (bParadox || iSelected != State().channel));
}

void CUIChannel::Command_TownChannel(WINDOW_ACTION eAction, int iIndex)
{
	if (eAction == WINDOW_ACTION::CLOSE_PANEL)
	{
		Switch({});
	}
	else if (m_iRequested)
	{
		return;
	}
	else if (eAction == WINDOW_ACTION::PARADOX_OPEN && Can_OpenParadox())
	{
		Switch("paradox-channel");
	}
	else if (eAction == WINDOW_ACTION::CHOOSE_CHANNEL && iIndex >= 1 && iIndex <= Shared::CHANNEL_COUNT)
	{
		const uint64_t iNow = GetTickCount64();

		if (iIndex == m_iSelected && m_iLastSelection && iNow - m_iLastSelection <= GetDoubleClickTime())
		{
			Request_Channel(iIndex);
		}
		else
		{
			m_iSelected = iIndex;
			m_iLastSelection = iNow;
		}
	}
	else if (eAction == WINDOW_ACTION::ENTER)
	{
		Request_Channel(m_iSelected);
	}
	else if (eAction == WINDOW_ACTION::CHANNEL)
	{
		m_iSelected = State().channel;
		m_iLastSelection = 0;
	}
	else
	{
		CUIWindow::Command(eAction, iIndex);
	}
}

void CUIChannel::Key_TownChannel(int iKey)
{
	m_iLastSelection = 0;

	if (iKey == VK_ESCAPE || iKey == VK_BACK)
	{
		Switch({});
	}
	else if (!m_iRequested && (iKey == VK_UP || iKey == VK_DOWN))
	{
		m_iSelected = clamp(m_iSelected + (iKey == VK_UP ? -1 : 1), 1, int(Shared::CHANNEL_COUNT));
	}
	else if (iKey == 'P' || iKey == 'N')
	{
		Command_TownChannel(iKey == 'P' ? WINDOW_ACTION::PARADOX_OPEN : WINDOW_ACTION::WORLD_MAP, 0);
	}
	else if (iKey == VK_RETURN || iKey == VK_SPACE)
	{
		Request_Channel(m_iSelected);
	}
}

void CUIChannel::Draw_ChannelSlots(bool_t bParadox)
{
	struct SLOT
	{
		int iFrame;
		const wchar_t* pName;
		const wchar_t* pLevel{};
	};
	const SLOT Regions[]{
		{50, L"벨 마이어 공국", L"Lv.01~53"}, {54, L"지벤 황국", L"Lv.54~80"}, {57, L"마계", L"Lv.81~109"},
		{68, L"백해", L"Lv.110~110"}, {72, State().venus.harborLobby ? L"항구" : State().venus.lobby ? L"미의 여신 베누스" : L"중천", State().venus.lobby || State().venus.harborLobby ? nullptr : L"Lv.111~114"}, {88, L"천해천", L"Lv.115~115"}};
	constexpr SLOT Dungeons[]{
		{90, L"최후의 과업"}, {91, L"배교자의 성"}, {92, L"별거북 대서고"}, {81, L"해방된 흉몽"}, {77, L"죽음의 여신전"},
		{81, L"각인된 악몽"}, {91, L"잔광의 황전"}, {87, L"역설의 미궁"}, {83, L"월드보스 : 감염지"},
		{80, L"피 흘리는 철광"}, {78, L"위업의 기억"}};
	constexpr SLOT Special[]{{79, L"옥션 하우스"}, {46, L"아바타마켓"}, {21, L"거래 - 경매장"}};
	const auto Draw_Slot = [&](const SLOT& Slot, f32_t x, f32_t y)
	{
		const WINDOW_RECT Rect{x, y, 190, 33};

		Sprite(Channel_Image("slot", Slot.iFrame), Rect);
		Text(Slot.pName, {x + 63, y, 126, 17}, 12, 0xE0CDA2);

		if (Slot.pLevel)
		{
			Text(Slot.pLevel, {x + 63, y + 15, 125, 16}, 11, 0xB29A71);
		}

		if (Slot.iFrame == 88)
		{
			Sprite(Channel_Image("base", 29), {x + 158, y + 14, 28, 16});
		}

		// 배치와 그림을 보존하고 채널 전환이 지원되는 두 칸만 입력을 받는다.
		const bool_t bDungeon = Slot.iFrame == 87;

		if ((Slot.iFrame == 72 || (bDungeon && Can_OpenParadox())) && !m_iRequested)
		{
			const bool_t bSelected = bDungeon == bParadox;

			if (bSelected || Rect.Contains(m_Mouse))
			{
				// 원본 선택 그림 2·3은 안쪽이 불투명해 슬롯의 그림과 이름을 가린다.
				Frame({x + 1, y + 1, 188, 31}, Rect.Contains(m_Mouse) ? 0x71C8FF : 0xF6C247, 2);
			}

			m_Buttons.push_back({Rect, bDungeon ? WINDOW_ACTION::PARADOX_OPEN : WINDOW_ACTION::CHANNEL});
		}
	};

	Text(L"지역채널", {228, 117, 660, 20}, 12, 0xC1A475, Center);

	for (int i = 0; i < ssize(Regions); ++i)
	{
		Draw_Slot(Regions[i], 243 + (i % 3) * 220.f, 142 + (i / 3) * 39.f);
	}

	Text(L"콘텐츠채널", {228, 218, 660, 20}, 12, 0xC1A475, Center);
	Text(L"상급 던전 (주간)", {228, 239, 220, 26}, 13, 0xC1A475, Center);
	Text(L"특수 던전", {448, 239, 220, 26}, 13, 0xE7CC8D, Center);
	Text(L"월간 던전", {668, 239, 220, 26}, 13, 0xC1A475, Center);

	for (int i = 0; i < ssize(Dungeons); ++i)
	{
		const f32_t x = 243 + (i / 5) * 220.f;
		const f32_t y = 268 + (i % 5) * 39.f;

		Draw_Slot(Dungeons[i], x, y);

		if (i < 3)
		{
			Sprite(Channel_Image("base", 16), {x, y, 190, 33});
		}
		else if (i < 5)
		{
			Sprite(Channel_Image("base", 29), {x + 158, y + 14, 28, 16});
		}
	}

	Text(L"특수채널", {228, 492, 660, 20}, 12, 0xC1A475, Center);

	for (int i = 0; i < ssize(Special); ++i)
	{
		Draw_Slot(Special[i], 243 + i * 220.f, 519);
	}
}

bool_t CUIChannel::Can_OpenParadox() const
{
	return !m_iRequested && State().phase == "town" && !State().trial && !State().venus.lobby && !State().venus.harborLobby;
}

void CUIChannel::Request_Channel(int iChannel)
{
	if (m_iRequested || iChannel < 1 || iChannel > Shared::CHANNEL_COUNT || State().channel == iChannel)
	{
		return;
	}

	auto& network = IGameSession::Get();

	const auto& trade = network.Get_Replication().Get_Trade();

	if (State().phase != "town" || State().trial || (trade && trade->state == Shared::TRADE_STATE::OPEN))
	{
		Show_Notice(L"일반 마을에서 거래를 마친 뒤 이동할 수 있습니다.");
		return;
	}

	if (!network.Send(Shared::C2S_CHANGE_CHANNEL{static_cast<uint8_t>(iChannel)}))
	{
		Show_Notice(L"채널 이동 요청을 보내지 못했습니다.");
		return;
	}

	m_iRequested = iChannel;
	m_iDeadline = GetTickCount64() + 5000;
}

NS_END
