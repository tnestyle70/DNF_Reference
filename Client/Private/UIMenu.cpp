#include "UIMenu.h"
#include "GameInstance.h"
#include "PlayerController.h"

NS_BEGIN(Client)

static constexpr MENU_SLOT g_MenuSlots[]{{0, L"내정보  [M]", 18, WINDOW_ACTION::CHARACTER_INFO},
										 {1, L"인벤토리", 21, WINDOW_ACTION::INVENTORY},
										 {2, L"스킬", 24, WINDOW_ACTION::TREE},
										 {3, L"퀘스트", 27},
										 {4, L"전문직업", 32},
										 {5, L"세라샵", 33, WINDOW_ACTION::SHOP},
										 {6, L"스킨창고", 39},
										 {7, L"장비발동옵션", 168},
										 {8, L"모험가 스토리", 192},
										 {11, L"모험단정보", 45},
										 {12, L"모험단상점", 57},
										 {13, L"콘텐츠 현황", 60},
										 {14, L"안개 서약", 189},
										 {22, L"모험 길라잡이", 174},
										 {23, L"모험도감", 153},
										 {24, L"업적", 48},
										 {25, L"백과사전", 69},
										 {26, L"서약 결정 도감", 75},
										 {27, L"무기고", 177, WINDOW_ACTION::ARMORY},
										 {28, L"던파크로니클", 129},
										 {29, L"인물사전", 78},
										 {30, L"던파가이드", 84},
										 {31, L"이벤트", 87},
										 {32, L"월드맵  [N]", 180, WINDOW_ACTION::WORLD_MAP},
										 {33, L"커뮤니티", 93},
										 {34, L"길드", 96},
										 {35, L"파티찾기", 102, WINDOW_ACTION::VENUS_PARTY},
										 {44, L"결투장  [P]", 107, WINDOW_ACTION::DUEL},
										 {45, L"경매장", 108, WINDOW_ACTION::AUCTION},
										 {46, L"아바타마켓", 111},
										 {47, L"우편함", 114},
										 {48, L"개인교환", 117, WINDOW_ACTION::TRADE},
										 {49, L"화면잠금", 120},
										 {50, L"동영상캡쳐", 123},
										 {51, L"리플레이존", 138},
										 {52, L"고블린패드", 126},
										 {53, L"PC방혜택", 92},
										 {54, L"던전앤 라이프", 167},
										 {55, L"게임설정", 0, WINDOW_ACTION::SETTINGS},
										 {56, L"보안", 171},
										 {57, L"레이드채널", 3},
										 {58, L"캐릭터선택", 6, WINDOW_ACTION::RETURN_SLOTS},
										 {59, L"채널선택", 9, WINDOW_ACTION::CHANNEL},
										 {60, L"마을로가기", 13},
										 {61, L"게임종료", 15, WINDOW_ACTION::EXIT_GAME}};

static const MENU_SLOT* Find_MenuSlot(int id)
{
	for (const auto& slot : g_MenuSlots)
	{
		if (slot.id == id)
		{
			return &slot;
		}
	}

	return nullptr;
}

// 첨부 캡처의 메뉴 중심 X=911, 게임 높이 1125를 기준으로 도트와 입력을 등비 변환한다.
static WINDOW_RECT Menu_Rect(f32_t x, f32_t y, f32_t w, f32_t h)
{
	constexpr f32_t scale = 720.f / 1125.f;

	return {640.f + (x - 911.f) * scale, y * scale, w * scale, h * scale};
}

static WINDOW_RECT Menu_SlotRect(int id, int scroll)
{
	if (id >= 55)
	{
		return Menu_Rect(499.f + (id - 55) * 118.f, 830, 112, 92);
	}

	return Menu_Rect(408.f + (id / 11) * 203.f, 226.f + (id % 11 - scroll) * 53.5f, 196, 51);
}

static bool_t Can_OpenMenu(const MENU_SLOT& slot, const Shared::S2C_STATE& state)
{
	switch (slot.command)
	{
	case WINDOW_ACTION::MENU_PICK:
		return false;
	case WINDOW_ACTION::TREE:
		return !state.skills.empty();
	case WINDOW_ACTION::DUEL:
	case WINDOW_ACTION::AUCTION:
	case WINDOW_ACTION::TRADE:
	case WINDOW_ACTION::SHOP:
	case WINDOW_ACTION::CHANNEL:
	case WINDOW_ACTION::WORLD_MAP:
	case WINDOW_ACTION::VENUS_PARTY:
		return !state.trial && state.phase == "town";
	default:
		return true;
	}
}

void CUIMenu::Draw_Content()
{
	Text(L"메뉴 선택", Menu_Rect(843, 102, 135, 39), 19, 0xE7C374, Engine::TEXT_ALIGN::CENTER);
	Sprite("menu.line", Menu_Rect(329, 149, 1165, 16));
	Text(L"≡  편집", Menu_Rect(1274, 117, 64, 34), 13, 0x9C8763, Engine::TEXT_ALIGN::CENTER);

	const WINDOW_RECT close = Menu_Rect(1356, 116, 69, 35);

	// 원본 33px 중 왼쪽 11px가 닫기 아이콘이다. 클릭 영역은 아이콘과 글자를 합친 기존 영역을 쓴다.
	Sprite("menu.close", Menu_Rect(1358, 125, 18, 20), 1.f, Engine::VTXTEX_PASS::POINT_SPRITE,
		   {0.f, 0.f, 11.f / 33.f, 1.f});
	Text(L"닫기", Menu_Rect(1378, 118, 44, 34), 12, 0xE7C374, Engine::TEXT_ALIGN::CENTER);
	m_Buttons.push_back({close, WINDOW_ACTION::MENU_PICK, -1});

	const wchar_t* headings[]{L"캐릭터", L"모험단", L"정보", L"커뮤니티", L"기타"};
	const uint32_t colors[]{0x334251, 0x594331, 0x2D514F, 0x49394D, 0x514F36};

	for (int col = 0; col < 5; ++col)
	{
		const WINDOW_RECT rect = Menu_Rect(408.f + col * 203, 178, 196, 44);

		Fill(rect, colors[col], .56f);
		Sprite("menu.header", rect);
		Text(headings[col], rect, 18, 0xE9CA86, Engine::TEXT_ALIGN::CENTER);
	}

	const WINDOW_RECT list = Menu_Rect(407, 224, 1011, 590);

	Push_Clip(list);

	for (const auto& slot : g_MenuSlots)
	{
		if (slot.id >= 55)
		{
			break;
		}

		const WINDOW_RECT rect = Menu_SlotRect(slot.id, m_iMenuScroll);
		const bool_t hover = rect.Contains(m_Mouse) && list.Contains(m_Mouse);

		Sprite("menu.row", rect);

		if (slot.id == m_iMenuFocus || hover)
		{
			Sprite("menu.focus", {rect.x - 1, rect.y - 1, rect.w + 2, rect.h + 2}, .90f);
		}

		const bool_t enabled = Can_OpenMenu(slot, State());

		Sprite("menu.i" + to_string(slot.frame), {rect.x + 4, rect.y + 2, 28, 28}, enabled ? 1.f : .80f);

		const bool_t gray = slot.frame == 32 || slot.frame == 92 || slot.frame == 167;
		const WINDOW_RECT label{rect.x + 35, rect.y, rect.w - 36, rect.h};
		int iHalfCells = 0;

		// 바탕체의 공백과 영문 단축키는 한글 반 칸이다. 한 줄 폭을 넘는 항목만 한 단계 줄인다.
		for (const auto ch : wstring_view(slot.label))
		{
			iHalfCells += ch < 128 ? 1 : 2;
		}

		Text(slot.label, label, iHalfCells * 6.5f > label.w ? 12 : 13,
			 gray      ? 0x787771
			 : enabled ? 0xF9D68C
					   : 0xCEB886);

		// 잘린 영역은 포커스가 있더라도 마우스를 소비하지 않는다.
		const f32_t y = max(rect.y, list.y), bottom = min(rect.y + rect.h, list.y + list.h);

		if (bottom > y)
		{
			m_Buttons.push_back({{rect.x, y, rect.w, bottom - y}, WINDOW_ACTION::MENU_PICK, slot.id});
		}
	}

	Pop_Clip();

	const WINDOW_RECT track = Menu_Rect(1421, 168, 16, 645);

	Fill(track, 0x0B1119);
	Frame(track, 0x705A39);
	Fill(Menu_Rect(1423, 190.f + 48 * m_iMenuScroll, 12, 552), 0x302E2B, .93f);
	Text(L"▲", Menu_Rect(1420, 168, 17, 21), 10, 0xAC8E57, Engine::TEXT_ALIGN::CENTER);
	Text(L"▼", Menu_Rect(1420, 792, 17, 21), 10, 0xAC8E57, Engine::TEXT_ALIGN::CENTER);
	m_Buttons.push_back({{track.x, track.y, track.w, track.h * .5f}, WINDOW_ACTION::MENU_PICK, -2});
	m_Buttons.push_back({{track.x, track.y + track.h * .5f, track.w, track.h * .5f}, WINDOW_ACTION::MENU_PICK, -3});
	Sprite("menu.thin", Menu_Rect(369, 815, 1076, 5));
	Sprite("menu.footer", Menu_Rect(230, 790, 1360, 142));

	for (const auto& slot : g_MenuSlots)
	{
		if (slot.id < 55)
		{
			continue;
		}

		const WINDOW_RECT rect = Menu_SlotRect(slot.id, 0);
		const string ground = slot.id == 60 ? "ground-gray" : slot.id == 61 ? "ground-red" : "ground";

		Sprite("menu." + ground, {rect.x + 7, rect.y + 25, rect.w - 14, 10});

		if (slot.id == m_iMenuFocus || rect.Contains(m_Mouse))
		{
			Frame(rect, 0x3D83FF, 2);
		}

		Sprite("menu.i" + to_string(slot.frame), {rect.x + (rect.w - 31) * .5f, rect.y + 4, 31, 31});
		Text(slot.label, {rect.x - 2, rect.y + 34, rect.w + 4, 22}, 13, slot.id == 60 ? 0x757475 : 0xE6C788,
			 Engine::TEXT_ALIGN::CENTER);
		m_Buttons.push_back({rect, WINDOW_ACTION::MENU_PICK, slot.id});
	}

	// 두 키 그림의 왼쪽 1~3열은 글자 없이 금색 바탕과 아래쪽 그림자만 남아 있다.
	const auto Keycap = [&](const char* pId, const wchar_t* pName, WINDOW_RECT Rect, f32_t fImageWidth)
	{
		Sprite(pId, Rect, 1.f, Engine::VTXTEX_PASS::POINT_SPRITE,
			   {1.f / fImageWidth, 0.f, 3.f / fImageWidth, 1.f});
		Rect.h -= 2.f;
		Text(pName, Rect, 11, 0x352209, Engine::TEXT_ALIGN::CENTER);
	};

	Sprite("menu.arrows", Menu_Rect(725, 969, 32, 22));
	Text(L"슬롯 이동", Menu_Rect(762, 962, 88, 36), 12, 0xD8AD69);
	Keycap("menu.space", L"Space", Menu_Rect(853, 968, 55, 26), 27.f);
	Text(L"슬롯 선택", Menu_Rect(914, 962, 87, 36), 12, 0xD8AD69);
	Keycap("menu.tab", L"Tab", Menu_Rect(1006, 968, 40, 26), 21.f);
	Text(L"탭 전환", Menu_Rect(1051, 962, 85, 36), 12, 0xD8AD69);
}

void CUIMenu::Command(WINDOW_ACTION action, int i)
{
	if (action == WINDOW_ACTION::MENU_PICK)
	{
		Pick_Menu(i);
	}
	else
	{
		CUIWindow::Command(action, i);
	}
}

bool_t CUIMenu::Key(int key)
{
	if (key == VK_ESCAPE)
	{
		Pick_Menu(-1);
	}
	else if (key == 'M')
	{
		Pick_Menu(0);
	}
	else if (key == VK_SPACE || key == VK_RETURN)
	{
		Pick_Menu(m_iMenuFocus);
	}
	else if (key == VK_TAB)
	{
		m_iMenuFocus = m_iMenuFocus >= 55 ? 1 : 55;
		m_iMenuScroll = 0;
	}
	else if (key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN)
	{
		const int step = key == VK_LEFT || key == VK_UP ? -1 : 1;
		const bool_t horizontal = key == VK_LEFT || key == VK_RIGHT;

		if (m_iMenuFocus >= 55)
		{
			if (horizontal)
			{
				m_iMenuFocus = 55 + (m_iMenuFocus - 55 + step + 7) % 7;
			}
			else
			{
				const int col = clamp((m_iMenuFocus - 55) * 5 / 7, 0, 4);
				int row = key == VK_UP ? 10 : 0;

				while (row > 0 && !Find_MenuSlot(col * 11 + row))
				{
					--row;
				}

				m_iMenuFocus = col * 11 + row;
			}
		}
		else
		{
			int col = m_iMenuFocus / 11, row = m_iMenuFocus % 11;

			if (horizontal)
			{
				col = (col + step + 5) % 5;

				while (row > 0 && !Find_MenuSlot(col * 11 + row))
				{
					--row;
				}

				m_iMenuFocus = col * 11 + row;
			}
			else
			{
				row += step;
				m_iMenuFocus =
					row < 0 || row >= 11 || !Find_MenuSlot(col * 11 + row) ? 55 + col * 6 / 4 : col * 11 + row;
			}
		}

		if (m_iMenuFocus < 55 && m_iMenuFocus % 11 == 0)
		{
			m_iMenuScroll = 0;
		}
	}

	return true;
}

void CUIMenu::Wheel(int delta)
{
	if (!delta)
	{
		return;
	}

	m_iMenuScroll = delta < 0 ? 1 : 0;

	if (m_iMenuFocus < 55 && m_iMenuFocus % 11 < m_iMenuScroll)
	{
		++m_iMenuFocus;
	}
}

void CUIMenu::Pick_Menu(int id)
{
	if (id == -1)
	{
		Switch({});
		return;
	}

	if (id == -2 || id == -3)
	{
		Wheel(id == -2 ? WHEEL_DELTA : -WHEEL_DELTA);
		return;
	}

	const auto* slot = Find_MenuSlot(id);

	if (!slot)
	{
		return;
	}

	m_iMenuFocus = id;

	// 실제 화면만 기존 명령으로 보낸다. 참고 항목은 포커스와 이름만 유지한다.
	if (!Can_OpenMenu(*slot, State()))
	{
		return;
	}

	Command(slot->command, slot->argument);
}

NS_END
