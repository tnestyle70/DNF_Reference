#include "SettingsPanel.h"
#include "UIText.h"

NS_BEGIN(Client)

static constexpr uint32_t Gold = 0xD9BC83;
static constexpr uint32_t Active = 0xFFDE81;
static constexpr uint32_t Muted = 0x887F70;

// 사용자 화면의 712×673 창 내부 좌표다. 테두리까지 같은 원점으로 옮긴 뒤 피킹과 렌더링에 함께 쓴다.
static UI_RECT Canvas(UI_RECT Rect)
{
	Rect.x += 284.f;
	Rect.y += 24.f;

	return Rect;
}

static float4_t UV(UI_RECT Rect)
{
	return {Rect.x / 712.f, Rect.y / 673.f, Rect.w / 712.f, Rect.h / 673.f};
}

static float4_t Color(uint32_t iRGB)
{
	return {f32_t(iRGB >> 16) / 255.f, f32_t((iRGB >> 8) & 255) / 255.f, f32_t(iRGB & 255) / 255.f, 1.f};
}

static wstring Label(int32_t iPreset)
{
	if (iPreset < 0)
	{
		return L"창모드 사용자지정";
	}

	const auto& Preset = g_WindowPresets[iPreset];

	return Preset.label;
}

void CSettingsPanel::Open()
{
	m_bOpen = true;
	m_bList = m_bKeys = false;
	m_iOriginal = m_iPreset = CClientSettings::Current_WindowSize();
	m_strStatus.clear();
	Refresh_List();
	Update(nullopt);
}

void CSettingsPanel::Close()
{
	CClientSettings::Get().Cancel_Bind();
	m_bOpen = m_bList = m_bKeys = false;

	for (auto& Part : m_Parts)
	{
		Part.pView->visible = false;
	}
}

void CSettingsPanel::Update(optional<UI_COMMAND> Hover)
{
	if (!m_bOpen)
	{
		return;
	}

	for (auto& Part : m_Parts)
	{
		Part.pView->visible = Part.ePage == PAGE::COMMON || Part.ePage == (m_bKeys ? PAGE::KEYS : PAGE::DISPLAY);
	}

	m_pHighlight->visible = false;

	for (const auto& Entry : m_Buttons)
	{
		if (Entry.Command == Hover && Is_Active(Entry) && Entry.ePage != PAGE::LIST)
		{
			m_pHighlight->rect = Entry.Rect;
			m_pHighlight->visible = true;
			break;
		}
	}

	m_pStatusBar->visible = m_pStatus->visible = !m_strStatus.empty();
	m_pStatus->text = m_strStatus;

	if (m_bKeys)
	{
		Refresh_Keys();
		return;
	}

	m_pValue->text = Label(m_iPreset);
	m_pCurrent->text = Label(m_iOriginal);
	m_pSave->visible = m_pSaveFace->visible = m_pSaveLabel->visible = m_iPreset >= 0 && m_iPreset != m_iOriginal;

	if (m_bList)
	{
		for (auto& Row : m_Choices)
		{
			Row.pBackground->visible = Row.pLabel->visible = true;

			const bool_t bHover = Hover == m_Buttons[Row.iButton].Command;
			const bool_t bSelected = Row.iPreset == m_iPreset;
			Row.pBackground->color = Color(bHover && Row.bAvailable ? 0x21446A : bSelected ? 0x392910 : 0x101013);
			Row.pLabel->color = Color(!Row.bAvailable ? Muted : bSelected || bHover ? Active : Gold);
		}
	}
}

// 해상도 변경은 저장 한 번에, 기존 단축키는 한 키씩 프로필에 반영한다.
bool_t CSettingsPanel::Command(UI_COMMAND Input)
{
	auto& Settings = CClientSettings::Get();

	if (Input.action == UI_ACTION::SETTINGS_BIND && m_bKeys)
	{
		Settings.Start_Bind(Input.index);
		Show_Status(L"새 키를 누르세요. Esc로 지정을 취소합니다.");
		return true;
	}

	if (Input.action == UI_ACTION::SETTINGS_WINDOW_SIZE && m_bList)
	{
		if (!CClientSettings::Can_ApplyWindowSize(Input.index))
		{
			Show_Status(L"현재 모니터의 작업 영역보다 큽니다. 더 작은 크기를 선택하세요.");
			return true;
		}

		m_iPreset = Input.index;
		m_bList = false;
		Show_Status(m_iPreset == m_iOriginal ? L"" : L"저장을 누르면 선택한 해상도가 적용됩니다.");
		return true;
	}

	if (Input.action != UI_ACTION::SETTINGS_OPTION)
	{
		return false;
	}

	m_strStatus.clear();

	switch (Input.index)
	{
	case CANCEL:
		Close();
		break;
	case SHORTCUTS:
		Settings.Cancel_Bind();
		m_bKeys = !m_bKeys;
		m_bList = false;
		break;
	case RESET:
		Settings.Cancel_Bind();
		Show_Status(CPlayerController::Get().Reset_Bindings() ? L"기본 키를 복원했습니다." : L"키를 저장하지 못했습니다.");
		break;
	case BACKGROUND:
		Settings.Toggle_BC7();
		break;
	case EXPAND:
		m_bList = !m_bList;
		Refresh_List();
		break;
	case DISMISS:
		m_bList = false;
		break;
	case RESTORE:
		Open();
		break;
	case SAVE:
		if (m_iPreset >= 0 && m_iPreset != m_iOriginal && Settings.Try_ApplyWindowSize(m_iPreset, m_strStatus))
		{
			m_iOriginal = m_iPreset;
			m_bList = false;
			CUIInputRouter::Get().Cancel_Pointer();
		}
		break;
	default:
		return false;
	}

	return true;
}

bool_t CSettingsPanel::Key(int32_t iKey)
{
	auto& Settings = CClientSettings::Get();

	if (Settings.Get_Binding() >= 0)
	{
		Settings.Apply_Key(iKey);
		Show_Status(Settings.Get_Binding() >= 0 ? L"예약된 키이거나 저장하지 못했습니다." : L"");
		return true;
	}

	if (iKey == VK_ESCAPE)
	{
		if (m_bList)
		{
			m_bList = false;
			m_strStatus.clear();
		}
		else if (m_bKeys)
		{
			m_bKeys = false;
			m_strStatus.clear();
		}
		else
		{
			Close();
		}

		return true;
	}

	return false;
}

bool_t CSettingsPanel::Is_Active(const BUTTON& Button) const
{
	if (!m_bOpen)
	{
		return false;
	}

	if (Button.ePage == PAGE::LIST)
	{
		return m_bList;
	}

	if (Button.ePage == PAGE::COMMON)
	{
		return true;
	}

	if (Button.Command == UI_COMMAND{UI_ACTION::SETTINGS_OPTION, SAVE})
	{
		return !m_bKeys && !m_bList && m_iPreset >= 0 && m_iPreset != m_iOriginal;
	}

	return Button.ePage == (m_bKeys ? PAGE::KEYS : PAGE::DISPLAY);
}

bool_t CSettingsPanel::Is_Open() const
{
	return m_bOpen;
}

const vector<CSettingsPanel::PART>& CSettingsPanel::Get_Parts() const
{
	return m_Parts;
}

const vector<CSettingsPanel::BUTTON>& CSettingsPanel::Get_Buttons() const
{
	return m_Buttons;
}

void CSettingsPanel::Set_SkillLabel(size_t iSlot, const wstring& strName)
{
	if (iSlot < m_Labels.size())
	{
		m_Labels[iSlot]->text = strName;
	}
}

void CSettingsPanel::Refresh_List()
{
	f32_t y = 244.f;

	for (auto& Row : m_Choices)
	{
		Row.bAvailable = CClientSettings::Can_ApplyWindowSize(Row.iPreset);

		const UI_RECT Rect = Canvas({432, y, 241, 27});

		m_Buttons[Row.iButton].Rect = Row.pBackground->rect = Rect;
		Row.pLabel->rect = {Rect.x, Rect.y + 5, Rect.w, 18};
		y += 27.f;
	}
}

void CSettingsPanel::Refresh_Keys()
{
	const auto& Settings = CClientSettings::Get();

	const auto& Keys = CPlayerController::Get().Get_Bindings();

	for (size_t i = 0; i < m_Keys.size(); ++i)
	{
		m_Keys[i]->text = Settings.Get_Binding() == static_cast<int32_t>(i) ? L"입력 대기" : Keys.Get_KeyName(static_cast<int32_t>(i));
	}

	m_pBackground->text = Settings.Uses_BC7() ? L"배경   BC7 우선" : L"배경   PNG";
}

void CSettingsPanel::Show_Status(const wstring& strText)
{
	m_strStatus = strText;
}

HRESULT CSettingsPanel::Initialize(CUIWidgetBuilder* pBuilder)
{
	if (pBuilder)
	{
		const auto hr = CUIText::Add_Font(L"SettingsLabel", 13.f);

		if (FAILED(hr) ||
			FAILED(pBuilder->Register_Image("settings.panel", L"Resource/UI/Menu/Settings.png")))
		{
			return E_FAIL;
		}
	}

	m_pBuilder = pBuilder;
	Ready_Display();
	Ready_Keys();
	m_pStatusBar = Add(KIND::FILL, PAGE::COMMON, {168, 594, 518, 26}, 0x101010);
	m_pStatus = Add(KIND::TEXT, PAGE::COMMON, {168, 598, 518, 20}, Active);
	m_pHighlight = Add(KIND::FILL, PAGE::COMMON, {0, 0, 1, 1}, 0xFFE4AD);
	m_pHighlight->color.w = .14f;

	// 비율 선택 단계를 두지 않고 세 가지 실제 픽셀 크기를 바로 고른다.
	for (const int32_t i : g_DisplayChoices)
	{
		auto pBlock = Add(KIND::FILL, PAGE::LIST, {0, 0, 241, 27});
		auto pText = Add(KIND::TEXT, PAGE::LIST, {0, 0, 241, 18}, Gold, Label(i));

		m_Choices.push_back({i, pBlock, pText, m_Buttons.size()});
		Button(PAGE::LIST, {}, i, UI_ACTION::SETTINGS_WINDOW_SIZE);
	}

	m_pBuilder = nullptr;
	Close();

	return m_hrReady;
}

CSettingsPanel::VIEW CSettingsPanel::Add(KIND eKind, PAGE ePage, UI_RECT Rect, uint32_t iColor, const wstring& strText)
{
	VIEW pView;
	Rect = Canvas(Rect);

	if (m_pBuilder && SUCCEEDED(m_hrReady))
	{
		const int32_t iLayer = 202 + static_cast<int32_t>(m_Parts.size());

		m_hrReady = eKind == KIND::TEXT ? m_pBuilder->Text(strText, Rect, iLayer, pView, L"SettingsLabel")
			: m_pBuilder->Sprite(eKind == KIND::IMAGE ? "settings.panel" : "", Rect, iLayer, pView);
	}

	if (!pView)
	{
		pView = make_shared<UI_WIDGET_STATE>();
		pView->rect = Rect;
		pView->text = strText;
	}

	pView->color = Color(iColor);
	m_Parts.push_back({eKind, ePage, pView});

	return pView;
}

CSettingsPanel::VIEW CSettingsPanel::Image(PAGE ePage, UI_RECT Rect, UI_RECT Source)
{
	auto pView = Add(KIND::IMAGE, ePage, Rect);
	pView->uv = UV(Source);

	return pView;
}

void CSettingsPanel::Button(PAGE ePage, UI_RECT Rect, int32_t iIndex, UI_ACTION eAction)
{
	m_Buttons.push_back({Canvas(Rect), {eAction, iIndex}, ePage});
}

void CSettingsPanel::Ready_Display()
{
	// 제목·탭·항목을 나눠 읽어 촬영 당시의 프레임 제한 호버선과 오른쪽 돌출 탭을 제외한다.
	Image(PAGE::COMMON, {4, 0, 708, 30}, {4, 0, 708, 30});
	Image(PAGE::COMMON, {4, 632, 708, 41}, {4, 632, 708, 41});
	Add(KIND::FILL, PAGE::COMMON, {4, 30, 707, 602}, 0x081D22)->color.w = .92f;
	Image(PAGE::COMMON, {488, 31, 218, 26}, {488, 31, 218, 26});
	Button(PAGE::COMMON, {681, 0, 30, 29}, CANCEL);
	Button(PAGE::COMMON, {358, 638, 71, 29}, CANCEL);
	Button(PAGE::COMMON, {12, 637, 101, 30}, SHORTCUTS);
	Button(PAGE::DISPLAY, {591, 638, 29, 29}, RESTORE);

	constexpr UI_RECT Blocks[]{{9, 58, 678, 314}, {9, 372, 161, 260}, {170, 406, 517, 226},
							   {175, 378, 506, 22}, {687, 58, 19, 244}, {687, 406, 19, 226}};

	Add(KIND::FILL, PAGE::DISPLAY, {9, 58, 697, 574}, 0x000000);

	for (const auto& Rect : Blocks)
	{
		Image(PAGE::DISPLAY, Rect, Rect);
	}

	Image(PAGE::DISPLAY, {687, 302, 19, 104}, {687, 180, 19, 104});

	// 원본의 고정된 비율 표시 대신 저장하기 전까지 유지되는 현재 해상도를 보여 준다.
	Add(KIND::FILL, PAGE::DISPLAY, {170, 185, 515, 31}, 0x000000);
	Add(KIND::TEXT, PAGE::DISPLAY, {176, 193, 89, 17}, Gold, L"현재 해상도");
	m_pCurrent = Add(KIND::TEXT, PAGE::DISPLAY, {435, 193, 215, 17}, Gold);
	Add(KIND::FILL, PAGE::DISPLAY, {435, 223, 215, 17}, 0x040403);
	m_pValue = Add(KIND::TEXT, PAGE::DISPLAY, {435, 223, 215, 17}, Gold);
	Button(PAGE::DISPLAY, {430, 218, 245, 28}, EXPAND);
	m_pSave = Image(PAGE::DISPLAY, {285, 639, 70, 27}, {359, 639, 70, 27});
	m_pSaveFace = Add(KIND::FILL, PAGE::DISPLAY, {296, 643, 49, 19}, 0x102B4C);
	m_pSaveLabel = Add(KIND::TEXT, PAGE::DISPLAY, {286, 644, 68, 20}, Active, L"저장");
	Button(PAGE::DISPLAY, {285, 639, 70, 27}, SAVE);
}

void CSettingsPanel::Ready_Keys()
{
	Add(KIND::FILL, PAGE::KEYS, {10, 58, 695, 574}, 0x080807);
	Add(KIND::TEXT, PAGE::KEYS, {15, 72, 682, 23}, Active, L"단축키 설정     ·     변경할 항목을 누른 뒤 키를 입력하세요.");

	const auto iCount = static_cast<int32_t>(CPlayerController::Get().Get_Bindings().Get_Keys().size());

	for (int32_t i = 0; i < iCount; ++i)
	{
		const f32_t x = i < 10 ? 23.f : 361.f;
		const f32_t y = 111.f + 40.f * (i % 10);

		Add(KIND::FILL, PAGE::KEYS, {x, y, 327, 34}, 0x171719);
		m_Labels.push_back(Add(KIND::TEXT, PAGE::KEYS, {x, y + 8, 189, 20}, Gold, CClientSettings::Get_Label(i)));

		const UI_RECT Rect{x + 190, y + 3, 133, 28};

		Image(PAGE::KEYS, Rect, {361, 641, 12, 23});
		m_Keys.push_back(Add(KIND::TEXT, PAGE::KEYS, {Rect.x, y + 8, Rect.w, 20}, Active));
		Button(PAGE::KEYS, Rect, i, UI_ACTION::SETTINGS_BIND);
	}

	Add(KIND::FILL, PAGE::KEYS, {28, 530, 218, 37}, 0x152D4B);
	Add(KIND::TEXT, PAGE::KEYS, {28, 540, 218, 20}, Gold, L"기본 키 복원");
	Button(PAGE::KEYS, {28, 530, 218, 37}, RESET);
	Add(KIND::FILL, PAGE::KEYS, {250, 530, 211, 37}, 0x152D4B);
	m_pBackground = Add(KIND::TEXT, PAGE::KEYS, {250, 540, 211, 20}, Gold);
	Button(PAGE::KEYS, {250, 530, 211, 37}, BACKGROUND);
	Add(KIND::FILL, PAGE::KEYS, {465, 530, 219, 37}, 0x152D4B);
	Add(KIND::TEXT, PAGE::KEYS, {465, 540, 219, 20}, Gold, L"화면 설정으로");
	Button(PAGE::KEYS, {465, 530, 219, 37}, SHORTCUTS);
}

NS_END
