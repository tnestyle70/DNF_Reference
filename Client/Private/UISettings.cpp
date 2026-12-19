#include "UISettings.h"

NS_BEGIN(Client)

CUISettings::CUISettings(CLevelWorld& Field) : CUIWindow(Field)
{
	m_Panel.Initialize();
	m_Panel.Open();

	for (size_t i = 0; i < State().skills.size(); ++i)
	{
		m_Panel.Set_SkillLabel(CKeyBindings::g_iMovementKeys + i, To_Wide(State().skills[i].name));
	}
}

CUISettings::~CUISettings()
{
	m_Panel.Close();
}

void CUISettings::Draw_Content()
{
	optional<UI_COMMAND> Hover;
	bool_t bKeys = false;

	m_Buttons.push_back({{0, 0, 1280, 720}, WINDOW_ACTION::SETTINGS, CSettingsPanel::DISMISS});

	for (const auto& Entry : m_Panel.Get_Buttons())
	{
		if (!m_Panel.Is_Active(Entry))
		{
			continue;
		}

		bKeys = bKeys || Entry.ePage == CSettingsPanel::PAGE::KEYS;

		const auto& r = Entry.Rect;
		const WINDOW_RECT Rect{r.x, r.y, r.w, r.h};
		const auto Cmd = Entry.Command;
		const auto Action = Cmd.action == UI_ACTION::SETTINGS_WINDOW_SIZE ? WINDOW_ACTION::WINDOW_SIZE :
							Cmd.action == UI_ACTION::SETTINGS_BIND ? WINDOW_ACTION::BIND : WINDOW_ACTION::SETTINGS;

		m_Buttons.push_back({Rect, Action, Cmd.index});

		if (Rect.Contains(m_Mouse))
		{
			Hover = Cmd;
		}
	}

	m_Panel.Update(Hover);

	for (const auto& Part : m_Panel.Get_Parts())
	{
		const auto& View = *Part.pView;

		if (!View.visible)
		{
			continue;
		}

		const auto& r = View.rect;
		const WINDOW_RECT Rect{r.x, r.y, r.w, r.h};
		const auto& v = View.color;
		const uint32_t iColor = (uint32_t(v.x * 255.f) << 16) | (uint32_t(v.y * 255.f) << 8) | uint32_t(v.z * 255.f);

		switch (Part.eKind)
		{
		case CSettingsPanel::KIND::IMAGE:
			Sprite("UI/Menu/Settings.png", Rect, v.w, VTXTEX_PASS::ALPHA_BLEND, View.uv);
			break;
		case CSettingsPanel::KIND::FILL:
			Fill(Rect, iColor, v.w);
			break;
		case CSettingsPanel::KIND::TEXT:
			Text(View.text, {r.x, r.y, r.w, 17}, 13, iColor, TEXT_ALIGN::CENTER);
			break;
		}
	}

	if (bKeys)
	{
		Draw_FieldControls();
	}
}

void CUISettings::Draw_FieldControls()
{
	// 필드에서만 쓰는 네 버튼은 공통 패널의 기본 키 복원과 상태 표시줄 사이에 둔다.
	const auto& Settings = CClientSettings::Get();

	const bool_t bEnabled = Settings.Get_Binding() < 0;
	const auto Button = [&](int32_t iColumn, const wchar_t* pLabel, WINDOW_ACTION Action, int32_t iKey = 0)
	{
		const WINDOW_RECT Rect{312.f + 165.f * iColumn, 594, 161, 22};
		const bool_t bHover = bEnabled && Rect.Contains(m_Mouse);

		Fill(Rect, bHover ? 0x21446A : 0x152D4B);
		Text(pLabel, Rect, 13, !bEnabled ? 0x887F70 : bHover ? 0xFFDE81 : 0xD9BC83, TEXT_ALIGN::CENTER);

		if (bEnabled)
		{
			m_Buttons.push_back({Rect, Action, iKey});
		}
	};

	Button(0, Settings.Shows_Grid() ? L"F2  격자 켜짐" : L"F2  격자 꺼짐", WINDOW_ACTION::TOGGLE, VK_F2);
	Button(1, Settings.Shows_PartyHealth() ? L"F3  파티 HP 켜짐" : L"F3  파티 HP 꺼짐", WINDOW_ACTION::TOGGLE, VK_F3);
	Button(2, Settings.Camera_Zoom() > 1.f ? L"F4  카메라 150%" : L"F4  카메라 100%", WINDOW_ACTION::TOGGLE, VK_F4);

	const auto& World = State();

	if (World.phase == "town" || (World.phase == "battle" && World.trial))
	{
		// 체험 캐릭터는 서버에서 마을 이동을 허용하지 않아 생성 전의 슬롯으로 돌아간다.
		Button(3, L"캐릭터 선택", WINDOW_ACTION::RETURN_SLOTS);
	}
	else if (World.phase == "battle")
	{
		Button(3, L"마을로", WINDOW_ACTION::TOWN);
	}
}

bool_t CUISettings::Key(int key)
{
	const bool_t bHandled = m_Panel.Key(key);

	if (!m_Panel.Is_Open())
	{
		Switch({});
	}

	// 재지정 중에는 예약 키도 공통 패널이 먼저 소비한다. 필드와 설정 창이 중복 처리하지 않는다.
	return bHandled || Toggle_FieldOption(key);
}

void CUISettings::Command(WINDOW_ACTION action, int index)
{
	if (action == WINDOW_ACTION::TOGGLE)
	{
		Toggle_FieldOption(index);
		return;
	}

	if (action == WINDOW_ACTION::RETURN_SLOTS || action == WINDOW_ACTION::TOWN)
	{
		CUIWindow::Command(action, index);
		return;
	}

	const auto Type = action == WINDOW_ACTION::WINDOW_SIZE ? UI_ACTION::SETTINGS_WINDOW_SIZE :
					  action == WINDOW_ACTION::BIND ? UI_ACTION::SETTINGS_BIND : UI_ACTION::SETTINGS_OPTION;

	m_Panel.Command({Type, index});

	if (!m_Panel.Is_Open())
	{
		Switch({});
	}
}

bool_t CUISettings::Toggle_FieldOption(int32_t iKey)
{
	auto& Settings = CClientSettings::Get();

	switch (iKey)
	{
	case VK_F2:
		Settings.Toggle_Grid();
		break;
	case VK_F3:
		Settings.Toggle_PartyHealth();
		break;
	case VK_F4:
		Settings.Toggle_CameraZoom();
		break;
	case VK_F8:
		Settings.Toggle_BC7();
		break;
	default:
		return false;
	}

	return true;
}

NS_END
