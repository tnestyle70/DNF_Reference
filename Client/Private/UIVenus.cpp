#include "UIVenus.h"
#include "SceneAudio.h"

NS_BEGIN(Client)

void CUIVenus::Draw_Content()
{
	const auto& state = State();
	const auto now = GetTickCount64();
	const bool_t bSolo = state.venus.leader.empty();

	if (!state.venus.lobby || !state.venus.inviteFrom.empty() || now >= m_iUntil)
	{
		Switch({});
		return;
	}

	if (m_iSoloDeadline)
	{
		// 결성 응답을 받기 전에 시작하지 않는다. 창을 닫거나 요청이 만료되면 뒤늦은 응답으로 출발하지 않는다.
		if (now >= m_iSoloDeadline || (!bSolo && state.venus.leader != state.me))
		{
			m_iSoloDeadline = 0;
			m_bPending = false;
		}
		else if (state.venus.leader == state.me && state.venus.members.size() == 1)
		{
			m_iSoloDeadline = 0;
			m_bPending = false;
			Start(m_iDifficulty);
			return;
		}
	}

	constexpr auto center = Engine::TEXT_ALIGN::CENTER;
	const bool_t leader = bSolo || state.venus.leader == state.me;

	Sprite("UI/Venus/Difficulty.png", {0, 58, 1280, 605});

	// 캡처에 찍힌 제목과 남은 시간을 한 번 덮고, 현재 파티의 선택 시간을 표시한다.
	Fill({550, 69, 180, 25}, 0x130E2B);
	Text(L"난이도를 선택해주세요", {550, 69, 180, 25}, 16, 0xF9D285, center);
	Fill({605, 94, 71, 37}, 0x130E2B);
	Text(to_wstring((m_iUntil - now + 999) / 1000), {605, 94, 71, 37}, 26, 0xFFF3B1, center);
	Text(L"미의 여신 베누스   ·   " + to_wstring(bSolo ? 1 : state.venus.members.size()) + L"인 파티",
		 {0, 18, 1280, 32}, 18, 0xF5DDAC, center);

	const WINDOW_RECT close{1222, 18, 32, 29};

	Fill(close, 0x190E26, .98f);
	Frame(close, 0xAE8957, 1);
	Text(L"×", close, 19, 0xFFE2A2, center);
	m_Buttons.push_back({close, WINDOW_ACTION::CLOSE_PANEL, 0});

	for (int i = 1; i <= 3; ++i)
	{
		Draw_CardSlot(i);
	}

	Text(bSolo ? L"난이도 카드를 누르면 1인 파티를 결성하고 입장합니다. 함께 가려면 닫고 파티 + 를 선택하세요." :
		 leader ? L"추천 명성은 참고용입니다.  원하는 카드를 선택해 세 관문에 도전하세요."
				: L"파티장이 난이도를 선택하면 함께 입장합니다.",
		 {0, 668, 1280, 34}, 15, 0xEBD9BE, center);
}

void CUIVenus::Command(WINDOW_ACTION action, int index)
{
	if (action == WINDOW_ACTION::VENUS_START)
	{
		Start(index);
		return;
	}

	CUIWindow::Command(action, index);
}

bool_t CUIVenus::Key(int key)
{
	if (!m_bPending && (key == VK_LEFT || key == VK_RIGHT))
	{
		m_iDifficulty = (m_iDifficulty + (key == VK_LEFT ? 1 : 3)) % 3 + 1;
		return true;
	}

	if (key == VK_RETURN)
	{
		Start(m_iDifficulty);
		return true;
	}

	return CUIWindow::Key(key);
}

void CUIVenus::Draw_CardSlot(int iDifficulty)
{
	const f32_t x = 350.f + (iDifficulty - 1) * 290.f;
	const WINDOW_RECT rect{x - 125, 296, 250, 357};
	const WINDOW_RECT button{x - 63, 608, 126, 38};
	const bool_t leader = State().venus.leader.empty() || State().venus.leader == State().me;

	// 1846×872 캡처에서 각 카드의 빈 부분만 가져와 기존 문자를 덮는다.
	// 장식, 유물, 광원과 버튼 테두리는 남기고 입력은 카드 전체가 계속 받는다.
	const auto Paper = [&](WINDOW_RECT Target, WINDOW_RECT Source)
	{
		Sprite("UI/Venus/Difficulty.png", Target, 1.f, VTXTEX_PASS::POINT_SPRITE,
			   {Source.x / 1846.f, Source.y / 872.f, Source.w / 1846.f, Source.h / 872.f});
	};
	constexpr auto center = Engine::TEXT_ALIGN::CENTER;
	constexpr const wchar_t* Names[]{L"우아한 황금의 목걸이", L"기품있는 황금의 펜던트", L"강림"};
	constexpr const wchar_t* Fame[]{L"추천 명성 41,929", L"추천 명성 51,527", L"추천 명성 54,580"};
	constexpr uint32_t Colors[]{0x90DFFF, 0xFFACF2, 0xFFE28C};
	const auto iColor = Colors[iDifficulty - 1];
	const f32_t fSourceX = 505.f + 418.f * (iDifficulty - 1);

	Paper({x - 14, 326, 28, 19}, {fSourceX + 22, 389, 10, 22});
	Text(wstring(iDifficulty, L'I'), {x - 14, 326, 28, 19}, 15, iColor, center);
	Paper({x - 85, 435, 170, iDifficulty == 3 ? 116.f : 69.f}, {fSourceX - 122, 715, 244, 34});
	Text(Names[iDifficulty - 1], {x - 85, 435, 170, 21}, 14, 0xFFF4DB, center);
	Text(Fame[iDifficulty - 1], {x - 85, 456, 170, 16}, 12, iColor, center);

	if (iDifficulty == 3)
	{
		constexpr const wchar_t* Lines[]{L"베누스가 강림합니다.", L"모든 유물의 효과가 변경됩니다.", L"모든 속도 5% 증가",
										 L"강림한 베누스 공격 시", L"공격력 20% 증가"};
		for (int i = 0; i < 5; ++i)
		{
			Text(Lines[i], {x - 85, 472.f + i * 15.f, 170, 15}, 12, iColor, center);
		}
	}
	else
	{
		Text(L"유물 획득 시", {x - 85, 472, 170, 15}, 12, iColor, center);
		Text(iDifficulty == 1 ? L"공격력 20% 추가 증가" : L"공격력 10% 추가 증가",
			 {x - 85, 487, 170, 15}, 12, iColor, center);
		if (iDifficulty == 1)
		{
			Paper({x + 6, 520, 14, 18}, {536, 666, 18, 26});
			Text(L"2", {x + 6, 520, 14, 18}, 12, 0xEFD08C, center);
		}
	}

	if (leader && !m_bPending && rect.Contains(m_Mouse))
	{
		m_iDifficulty = iDifficulty;
	}

	if (leader && !m_bPending)
	{
		Paper({x - 39, 613, 78, 29}, {fSourceX - 76, 800, 18, 42});

		if (m_iDifficulty == iDifficulty)
		{
			Frame(button, 0xFFE79F, 2);
			Fill(button, 0xFFE4AF, .1f);
		}

		Text(L"던전 입장", button, 16, 0xFFE7FF, center);
		m_Buttons.push_back({rect, WINDOW_ACTION::VENUS_START, iDifficulty});
	}
	else
	{
		Fill(button, 0x1D1428);
		Text(m_bPending ? L"입장 중" : L"파티장 대기", button, 14, 0xD0BAC9, Engine::TEXT_ALIGN::CENTER);
	}
}

void CUIVenus::Start(int iDifficulty)
{
	if (m_bPending || iDifficulty < 1 || iDifficulty > 3 || !State().venus.lobby ||
		!State().venus.inviteFrom.empty())
	{
		return;
	}

	if (State().venus.leader.empty())
	{
		if (IGameSession::Get().Send(Shared::C2S_VENUS{Shared::VENUS_ACTION::CREATE}))
		{
			m_iDifficulty = iDifficulty;
			m_iSoloDeadline = GetTickCount64() + 5000;
			m_bPending = true;
		}

		return;
	}

	if (State().venus.leader != State().me)
	{
		return;
	}

	if (IGameSession::Get().Send(Shared::C2S_VENUS{Shared::VENUS_ACTION::START, {}, uint8_t(iDifficulty)}))
	{
		m_bPending = true;
		CSceneAudio::Get().Play(L"Venus", .24f);
		Switch({});
	}
}

NS_END
