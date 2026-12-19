#include "CharacterSelectScreen.h"
#include "GameSession.h"
#include "GameInstance.h"
#include "LevelLoading.h"
#include "LevelCharacterSelect.h"
#include "SceneAudio.h"
#include "SpriteAsset.h"
#include "UIText.h"

NS_BEGIN(Client)

// 전직 탭의 왼쪽부터 순서. 1·2는 서버 직업, 3~5는 이 화면에서만 쓰는 일러스트 번호다.
static constexpr int32_t SlayerTabs[]{1, 3, 4, 5, 2};

// 고정된 클래스명과 서버가 확정한 이름 모두 유효한 UTF-8만 표시한다.
static wstring Wide(const string& s)
{
	if (s.empty())
	{
		return {};
	}

	const int length = static_cast<int>(s.size());
	const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), length, nullptr, 0);

	if (n <= 0)
	{
		return {};
	}

	wstring text(static_cast<size_t>(n), wchar_t{});

	MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), length, text.data(), n);

	return text;
}

void CCharacterSelectScreen::Update(f32_t elapsed)
{
	auto& net = IGameSession::Get();

	auto& ui = CUIInputRouter::Get();

	auto& engine = Engine::CGameInstance::Get();

	if (m_Replacing && FAILED(engine.Get_LastLevelChangeResult()))
	{
		m_Replacing = false;
		m_Notice->text = L"화면을 준비하지 못했습니다. 다시 시도하세요.";
	}

	if (m_Replacing)
	{
		return;
	}

	const auto& rep = net.Get_Replication();

	if (m_Profiles.empty() && !m_Requested && net.Get_Status() == IGameSession::STATUS::ONLINE)
	{
		auto& c = CCharacterSelection::Get();

		m_Requested = net.Send(Shared::C2S_SLOT_LIST{c.account, c.server});
	}

	if (m_Profiles.empty() && rep.Get_Slots() && rep.Get_Slots()->server == CCharacterSelection::Get().server)
	{
		if (FAILED(Ready_Slots(*rep.Get_Slots())))
		{
			m_Notice->text = L"캐릭터 슬롯 데이터를 준비할 수 없습니다.";
			return;
		}

		Change_Page(m_Page);
	}

	if (!net.Get_Error().empty())
	{
		auto& selected = CCharacterSelection::Get();
		selected.bReselectJob = false;
		selected.lobbyNotice = net.Get_Error();
		selected.returnToSlots = false;
		selected.createAfterTrial = false;
		m_Waiting = false;
		m_Replacing = SUCCEEDED(engine.Request_ChangeLevel(Engine::To_Index(LEVEL::LOADING),
														   CLevelLoading::Create(m_Device, m_Context, LEVEL::LOBBY)));

		if (!m_Replacing)
		{
			m_Notice->text = selected.lobbyNotice;
		}

		return;
	}
	else if (!rep.Get_Notice().empty())
	{
		m_Notice->text = Wide(rep.Get_Notice());

		if (m_Waiting && net.Get_Status() == IGameSession::STATUS::ONLINE)
		{
			// 다른 창에서 먼저 생성한 슬롯도 서버 원본으로 다시 채운다.
			auto& selected = CCharacterSelection::Get();
			selected.createAfterTrial = false;
			m_Waiting = false;
			m_RefreshAfter = rep.Get_SlotRevision();
			m_Refreshing = net.Send(Shared::C2S_SLOT_LIST{selected.account, selected.server});
		}
	}

	auto& Selection = CCharacterSelection::Get();

	if (Selection.bReselectJob && !m_Profiles.empty())
	{
		// 재접속 도중 다른 창이 이 칸에 캐릭터를 만들었으면 슬롯 목록에서 다시 고른다.
		Selection.bReselectJob = false;

		const auto Slot = find_if(m_Profiles.begin(), m_Profiles.end(), [&](const auto& Profile)
		{
			return Profile.slotIndex == Selection.slot;
		});

		if (Slot != m_Profiles.end() && !Slot->created)
		{
			m_Tier = 2;
			Change_Page(PAGE::ADVANCEMENT);
		}
	}

	if (m_Refreshing)
	{
		if (rep.Get_SlotRevision() != m_RefreshAfter)
		{
			m_Replacing = SUCCEEDED(engine.Request_ChangeLevel(Engine::To_Index(LEVEL::CHARACTER_SELECT),
															   CLevelCharacterSelect::Create(m_Device, m_Context)));
			m_Refreshing = false;
		}
		else if (!net.Is_WaitingForLogin())
		{
			m_Refreshing = false;
		}

		return;
	}

	if (m_Page == PAGE::CLASSES || m_Page == PAGE::ADVANCEMENT || m_Page == PAGE::TRIAL)
	{
		CSceneAudio::Get().On_CharacterCreation();
	}

	if (m_bPreviewZoom)
	{
		// 확대 화면을 닫은 입력이 뒤의 체험이나 생성으로 이어지지 않는다.
		const auto Click = ui.Pop_Click();

		if ((Click && Click->action == UI_ACTION::PREVIEW_DISMISS) || engine.Is_KeyDown(0x01))
		{
			Set_PreviewZoom(false);
		}

		Update_Preview();
		return;
	}

	if (!m_Slide.empty() || m_Waiting)
	{
		// 클릭을 누른 화면과 뗀 화면이 다르면 다음 버튼으로 이어지지 않는다.
		ui.Cancel_Pointer();

		if (!m_Slide.empty())
		{
			Update_Advancement(elapsed);
			Update_Preview();
		}

		return;
	}

	auto click = ui.Pop_Click();

	if (m_Settings.Update(m_Page == PAGE::SLOTS && !m_Waiting, click))
	{
		return;
	}

	if (click)
	{
		Apply_Command(*click);
	}
	else if (engine.Is_KeyDown(0x01))
	{
		Back();
	}
	else if (!m_Waiting && (engine.Is_KeyDown(0x1c) || engine.Is_KeyDown(0x39)) && m_Page == PAGE::CLASSES)
	{
		Apply_Command({UI_ACTION::ADVANCEMENT, -1});
	}
	else if ((m_Page == PAGE::SLOTS || m_Page == PAGE::ADVANCEMENT) &&
			 (engine.Is_KeyDown(0x1c) || engine.Is_KeyDown(0x39)))
	{
		Apply_Command({UI_ACTION::ENTER, 0});
	}

	if (m_Page == PAGE::ADVANCEMENT && !m_Waiting)
	{
		Update_Preview();
	}

	if (!m_Slide.empty() || m_Waiting || m_bPreviewZoom)
	{
		return;
	}

	if (m_Page == PAGE::TRIAL && ui.Accepts_Text())
	{
		m_TrialName->text = ui.Get_Text() + ui.Get_Composition();

		if (ui.Take_Submit())
		{
			Submit_Name();
		}
	}

	for (const auto& item : m_Items)
	{
		if (item.view->visible && item.command.action != UI_ACTION::NONE)
		{
			ui.Register(item.command, item.view->rect, item.layer);
		}
	}

	if (m_Page == PAGE::SLOTS)
	{
		Layout_Slots(elapsed);
	}
	else if (m_Page == PAGE::CLASSES)
	{
		for (int32_t i = 0; i < 2; ++i)
		{
			const int32_t iCurrent = CCharacterSelection::Get().job == 0 ? 0 : 1;

			m_ClassHover[i]->visible = iCurrent != i && ui.Is_Hovered({UI_ACTION::SELECT_JOB, i});
		}
	}
	else if (m_Page == PAGE::ADVANCEMENT)
	{
		for (int32_t i = 0; i < int32_t(size(SlayerTabs)); ++i)
		{
			// 브레이커의 세 각성 초상은 다섯 칸 중 가운데 세 칸에 놓인다.
			m_AdvanceHover[i]->visible =
				m_iPreviewJob == 0 ? i >= 1 && i <= 3 && m_Tier != i - 1 && ui.Is_Hovered({UI_ACTION::ADVANCEMENT, i - 1})
								   : m_iPreviewJob != SlayerTabs[i] && ui.Is_Hovered({UI_ACTION::SELECT_JOB, SlayerTabs[i]});
		}
	}
}

void CCharacterSelectScreen::Show_Authenticated(const Shared::S2C_STATE& state)
{
	if (state.trial && state.phase == "battle" && m_Page != PAGE::TRIAL)
	{
		m_Waiting = false;
		Change_Page(PAGE::TRIAL);
		m_Notice->text.clear();
		auto& c = CCharacterSelection::Get();

		if (c.createAfterTrial)
		{
			CUIInputRouter::Get().Enable_Text(true);
			c.createAfterTrial = false;
		}
	}
	else if (state.profile.created && state.phase == "town" && m_Page != PAGE::TOWN)
	{
		m_Waiting = false;
		Change_Page(PAGE::TOWN);
		m_Notice->text = Wide(state.profile.name);
	}
}

void CCharacterSelectScreen::Change_Page(PAGE page)
{
	if (page == PAGE::ADVANCEMENT && m_Page != page)
	{
		m_iPreviewJob = CCharacterSelection::Get().job;
	}

	if (page != PAGE::ADVANCEMENT)
	{
		Set_PreviewZoom(false);
		m_Movie.Hide();

		if (m_Preview)
		{
			m_Preview->movieView.Reset();
		}
	}

	m_Page = page;

	const int32_t iJob = page == PAGE::ADVANCEMENT ? m_iPreviewJob : CCharacterSelection::Get().job;

	for (auto& item : m_Items)
	{
		item.view->visible =
			item.page == page && (item.job < 0 || item.job == iJob) && (item.tier < 0 || item.tier == m_Tier);
	}

	if (page != PAGE::SLOTS)
	{
		for (auto& card : m_Cards)
		{
			for (auto& p : card.parts)
			{
				p.view->visible = false;
			}
		}
	}

	if (page != PAGE::TRIAL)
	{
		CUIInputRouter::Get().Enable_Text(false);
	}
}

void CCharacterSelectScreen::Begin_Advancement()
{
	// 배경과 이전으로 버튼은 고정한다. 마우스 윤곽은 이동하는 카드에 붙이지 않는다.
	const auto Remember = [&](PAGE ePage, const auto& Hover)
	{
		for (const auto& Item : m_Items)
		{
			if (Item.page != ePage || !Item.view->visible || Item.layer == 0 || Item.command.action == UI_ACTION::BACK)
			{
				continue;
			}

			if (find(Hover.begin(), Hover.end(), Item.view) != Hover.end())
			{
				Item.view->visible = false;
				continue;
			}

			m_Slide.push_back({Item.view, ePage, Item.layer == 1, Item.view->rect.x, Item.view->color.w,
							   Item.view->textClip});
		}
	};

	Remember(PAGE::CLASSES, m_ClassHover);
	Change_Page(PAGE::ADVANCEMENT);
	Remember(PAGE::ADVANCEMENT, m_AdvanceHover);
	m_fSlideSeconds = 0.f;
	Update_Advancement(0.f);
}

void CCharacterSelectScreen::Update_Advancement(f32_t fElapsed)
{
	// 검귀·웨펀마스터 녹화 828~874번. 60fps 표본을 1280 캔버스에 환산했다.
	// 서버 틱과 관계없이 초 단위로 보간한다. 전직 그림이 멈추고 6프레임 뒤에 패널이 멈춘다.
	m_fSlideSeconds += max(0.f, fElapsed);

	const f32_t fFrame = m_fSlideSeconds * 60.f;
	const bool_t bDone = fFrame >= 46.f;
	const auto Ease = [](f32_t fRatio)
	{
		const f32_t t = clamp(fRatio, 0.f, 1.f);

		return t * t * (3.f - 2.f * t);
	};
	const f32_t fOldArt = -1280.f * (1.f - powf(1.f - min(fFrame / 36.f, 1.f), 1.75f));
	const f32_t fOldTiles = -660.f * (1.f - powf(1.f - min(fFrame / 22.f, 1.f), 2.5f));
	const f32_t fNewArt = 1740.f * max(0.f, 1.f - fFrame / 40.f);
	const f32_t fPanel = 780.f * (1.f - Ease((fFrame - 12.f) / 34.f));

	for (const auto& Part : m_Slide)
	{
		const bool_t bIncoming = Part.ePage == PAGE::ADVANCEMENT;
		const f32_t fOffset = bIncoming ? (Part.bPortrait ? fNewArt : fPanel) : (Part.bPortrait ? fOldArt : fOldTiles);
		const f32_t fAlpha = bIncoming ? (Part.bPortrait ? Ease(fFrame / 40.f) : Ease((fFrame - 19.f) / 27.f))
									  : 1.f - Ease(fFrame / 32.f);
		auto& View = *Part.pView;
		View.visible = bIncoming || !bDone;
		View.rect.x = Part.fX + (bDone ? 0.f : fOffset);
		View.color.w = Part.fAlpha * (bDone ? 1.f : fAlpha);

		if (Part.Clip)
		{
			View.textClip = Part.Clip;

			if (!bDone)
			{
				View.textClip->left += fOffset;
				View.textClip->right += fOffset;
			}
		}
	}

	if (bDone)
	{
		m_Slide.clear();
	}
}

void CCharacterSelectScreen::Update_Preview()
{
	// 제국기사는 선택한 각성 단계별로, 귀검사는 전직별로 녹화를 하나씩 재생한다.
	// 미지원 전직도 둘러볼 수 있지만 서버에 보낼 직업 번호는 바꾸지 않는다.
	using CLIP = CAdvancementMovie::CLIP;
	constexpr CLIP Knight[]{CLIP::BLACK_SHEEP, CLIP::SIREN, CLIP::NEO_BREAKER};
	constexpr CLIP Slayer[]{CLIP::WEAPON_MASTER, CLIP::GHOSTBLADE, CLIP::SOUL_BRINGER, CLIP::BERSERKER, CLIP::ASURA};

	m_Movie.Show(m_iPreviewJob == 0 ? Knight[m_Tier] : Slayer[m_iPreviewJob - 1]);
	m_Movie.Update(*m_Preview);
	m_Preview->visible = m_Preview->movieView != nullptr;
	m_ZoomFrame->visible = m_ZoomBacking->visible = m_ZoomIcon->visible = m_Preview->visible;
	m_PreviewNotice->visible = !m_Movie.Has_LocalSource();
	m_PreviewNotice->text = m_iPreviewJob == 0 ? L"원본 영상 열기" : L"영상 파일이 없습니다.";

	if (!m_Slide.empty())
	{
		return;
	}

	auto& Input = CUIInputRouter::Get();

	if (m_bPreviewZoom && !m_Preview->visible)
	{
		Set_PreviewZoom(false);
	}

	if (m_bPreviewZoom)
	{
		// 새 디코더를 만들지 않고 같은 프레임을 확대한다.
		m_ZoomMovie->movieView = m_Preview->movieView;
		Input.Register({UI_ACTION::PREVIEW_DISMISS, 0}, {0, 0, 1280, 720}, 35);
	}
	else if (m_Preview->visible)
	{
		Input.Register({UI_ACTION::PREVIEW_ZOOM, 0}, m_Preview->rect, 10);
		m_ZoomIcon->color = Input.Is_Hovered({UI_ACTION::PREVIEW_ZOOM, 0}) ? float4_t{1.3f, 1.2f, 1.f, 1.f}
																		  : float4_t{1.f, .91f, .75f, 1.f};
	}
	else if (m_PreviewNotice->visible && m_iPreviewJob == 0)
	{
		Input.Register({UI_ACTION::OPEN_ORIGINAL_MOVIE, 0}, m_Preview->rect, 10);
	}
}

void CCharacterSelectScreen::Set_PreviewZoom(bool_t bZoom)
{
	m_bPreviewZoom = bZoom;

	for (auto& Item : m_Items)
	{
		if (Item.page == PAGE::PREVIEW)
		{
			Item.view->visible = bZoom;
		}
	}

	if (!bZoom && m_ZoomMovie)
	{
		m_ZoomMovie->movieView.Reset();
	}
}

void CCharacterSelectScreen::Apply_Command(UI_COMMAND command)
{
	if (!m_Slide.empty() || m_Waiting)
	{
		return;
	}

	auto& c = CCharacterSelection::Get();

	if (command.action == UI_ACTION::PREVIEW_ZOOM && m_Page == PAGE::ADVANCEMENT && m_Preview->movieView)
	{
		Set_PreviewZoom(true);
		return;
	}

	if (command.action == UI_ACTION::OPEN_ORIGINAL_MOVIE)
	{
		m_Movie.Open_Original(g_hWnd);
		return;
	}

	if (command.action == UI_ACTION::BACK)
	{
		if (command.index == 2)
		{
			PostMessageW(g_hWnd, WM_CLOSE, 0, 0);
		}
		else
		{
			Back();
		}

		return;
	}

	if (m_Profiles.empty())
	{
		return;
	}

	auto it = m_Profiles.begin();

	while (it != m_Profiles.end() && it->slotIndex != c.slot)
	{
		++it;
	}

	if (it == m_Profiles.end())
	{
		return;
	}

	// 도감용 전직 탭에서는 Enter로도 직전에 고른 다른 캐릭터를 생성할 수 없다.
	if (m_Page == PAGE::ADVANCEMENT && m_iPreviewJob >= int32_t(m_Classes.size()) &&
		(command.action == UI_ACTION::ENTER || command.action == UI_ACTION::CREATE))
	{
		return;
	}

	switch (command.action)
	{
	case UI_ACTION::SLOT:
		if (command.index >= 0 && static_cast<size_t>(command.index) < m_Profiles.size())
		{
			const auto& row = m_Profiles[command.index];
			c.slot = row.slotIndex;

			if (!row.created)
			{
				Change_Page(PAGE::CLASSES);
			}
		}
		break;
	case UI_ACTION::ENTER:
		if (m_Page == PAGE::SLOTS && !it->created)
		{
			Change_Page(PAGE::CLASSES);
		}
		else
		{
			Connect(!it->created, false);
		}
		break;
	case UI_ACTION::SELECT_JOB:
		if (command.index < 0 || command.index >= 6)
		{
			return;
		}
		if (m_Page == PAGE::ADVANCEMENT)
		{
			m_iPreviewJob = command.index;
			m_Tier = 2;
		}
		if (command.index < int32_t(m_Classes.size()))
		{
			c.job = command.index;
		}
		Change_Page(m_Page);
		break;
	case UI_ACTION::ADVANCEMENT:
		if (command.index < -1 || command.index > 2)
		{
			return;
		}
		m_Tier = command.index < 0 ? 2 : command.index;
		if (m_Page == PAGE::CLASSES)
		{
			Begin_Advancement();
		}
		else
		{
			Change_Page(PAGE::ADVANCEMENT);
		}
		break;
	case UI_ACTION::CREATE:
		if (m_Page == PAGE::ADVANCEMENT)
		{
			Connect(true, true);
		}
		else
		{
			if (!it->created)
			{
				Change_Page(PAGE::CLASSES);
				break;
			}

			bool_t empty = false;

			for (const auto& p : m_Profiles)
			{
				if (!p.created)
				{
					c.slot = p.slotIndex;
					Change_Page(PAGE::CLASSES);
					empty = true;
					break;
				}
			}

			if (!empty)
			{
				m_Notice->text = L"이 서버의 모든 슬롯이 사용 중입니다.";
			}
		}
		break;
	case UI_ACTION::SUBMIT_NAME:
		if (CUIInputRouter::Get().Accepts_Text())
		{
			Submit_Name();
		}
		else
		{
			CUIInputRouter::Get().Enable_Text(true);
		}
		break;
	case UI_ACTION::NEXT_PAGE:
		m_Viewport.Go_ToRow(command.index, static_cast<int>(m_Profiles.size()));
		break;
	default:
		break;
	}
}

void CCharacterSelectScreen::Submit_Name()
{
	auto& ui = CUIInputRouter::Get();

	const auto& name = ui.Get_Text();

	if (name.size() < 2 || name.size() > 10)
	{
		m_Notice->text = L"이름은 두 글자부터 열 글자까지 입력하세요.";
		return;
	}

	const int length = static_cast<int>(name.size());
	const int count =
		WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.data(), length, nullptr, 0, nullptr, nullptr);

	if (count <= 0)
	{
		return;
	}

	string utf8(count, char{});

	WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.data(), length, utf8.data(), count, nullptr, nullptr);

	if (IGameSession::Get().Send(Shared::C2S_CREATE_CHARACTER{utf8}))
	{
		m_Notice->text = L"캐릭터 생성 요청을 보냈습니다.";
	}
}

void CCharacterSelectScreen::Connect(bool_t trial, bool_t create)
{
	if (m_Waiting)
	{
		return;
	}

	auto& c = CCharacterSelection::Get();

	auto& net = IGameSession::Get();

	if (trial)
	{
		m_Waiting =
			net.Send(Shared::C2S_TRIAL{c.account, c.server, static_cast<uint8_t>(c.slot), static_cast<uint8_t>(c.job)});
	}
	else
	{
		m_Waiting = net.Send(Shared::C2S_LOGIN{c.account, c.server, static_cast<uint8_t>(c.slot)});
	}

	// 요청이 거절된 뒤 다음 체험에서 이름 입력 창이 잘못 뜨지 않게 한다.
	c.createAfterTrial = m_Waiting && trial && create;
	m_Notice->text = m_Waiting ? L"" : L"접속 요청을 보내지 못했습니다. 다시 시도하세요.";
}

void CCharacterSelectScreen::Back()
{
	auto& engine = Engine::CGameInstance::Get();

	if (m_Page == PAGE::ADVANCEMENT)
	{
		Change_Page(PAGE::CLASSES);
	}
	else if (m_Page == PAGE::CLASSES)
	{
		Change_Page(PAGE::SLOTS);
	}
	else if (m_Page == PAGE::SLOTS)
	{
		m_Replacing = SUCCEEDED(engine.Request_ChangeLevel(Engine::To_Index(LEVEL::LOADING),
														   CLevelLoading::Create(m_Device, m_Context, LEVEL::LOBBY)));
	}
	else
	{
		auto& net = IGameSession::Get();
		net.Connect_Default();
		m_Waiting = false;
		m_Requested = false;
		m_Replacing = SUCCEEDED(engine.Request_ChangeLevel(Engine::To_Index(LEVEL::CHARACTER_SELECT),
														   CLevelCharacterSelect::Create(m_Device, m_Context)));
	}
}

HRESULT CCharacterSelectScreen::Initialize(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context)
{
	m_Device = device;
	m_Context = context;
	m_Builder.Initialize(device, context, Engine::To_Index(LEVEL::CHARACTER_SELECT));

	if (FAILED(Load_Classes()))
	{
		return E_FAIL;
	}

	if (FAILED(Ready_Art()) || FAILED(Ready_Pages()) || FAILED(m_Settings.Initialize(m_Builder)))
	{
		return E_FAIL;
	}

	const auto* slots = IGameSession::Get().Get_Replication().Get_Slots();

	if (slots && slots->server == CCharacterSelection::Get().server && FAILED(Ready_Slots(*slots)))
	{
		return E_FAIL;
	}

	CUIInputRouter::Get().Reset();
	Change_Page(PAGE::SLOTS);

	return S_OK;
}

HRESULT CCharacterSelectScreen::Load_Classes()
{
	ifstream Input("Data/runtime.json", ios::binary);
	const auto Document = json::parse(Input, nullptr, false);
	const auto Classes = Document.find("classes");

	// 예외 1. 선택 화면과 서버가 같은 직업 번호를 쓰므로 일부만 읽어 순서를 바꾸지 않는다.
	if (Classes == Document.end() || !Classes->is_array() || Classes->size() != m_Classes.size())
	{
		return E_FAIL;
	}

	decltype(m_Classes) Entries{};

	for (size_t i = 0; i < Entries.size(); ++i)
	{
		const auto& Job = Classes->at(i);

		for (const char* pKey : {"id", "name", "advancement"})
		{
			if (!Job.contains(pKey) || !Job.at(pKey).is_string())
			{
				return E_FAIL;
			}
		}

		// 카드의 그림을 찾는 ID와 화면에 표시할 문구만 남긴다. 스킬과 전투 수치는 이 화면에서 쓰지 않는다.
		Entries[i].strId = Job.at("id").get<string>();
		Entries[i].strName = Wide(Job.at("name").get_ref<const string&>());
		Entries[i].strAdvancement = Wide(Job.at("advancement").get_ref<const string&>());
	}

	m_Classes = move(Entries);

	return S_OK;
}

HRESULT CCharacterSelectScreen::Ready_Art()
{
	for (const char* s : {"forest", "card-hover", "card-selected", "banner", "member", "portal", "portal-bright",
						  "footer", "plus", "create-strip", "wheel-down", "row-idle", "row-active"})
	{
		if (FAILED(m_Builder.Register_Image(s, filesystem::path(L"Resource/UI/Selection") / (Wide(s) + L".png"))))
		{
			return E_FAIL;
		}
	}

	if (FAILED(CUIText::Add_Font(L"ClassName", 12.f)) || FAILED(CUIText::Add_Font(L"ClassTitle", 29.f)) ||
		FAILED(CUIText::Add_Font(L"ClassBody", 12.5f)) || FAILED(CUIText::Add_Font(L"ClassAction", 17.f)) ||
		FAILED(CUIText::Add_Font(L"AdvanceTitle", 20.f)) || FAILED(CUIText::Add_Font(L"AdvanceLevel", 18.f)))
	{
		return E_FAIL;
	}

	const auto Add = [&](const string& Key)
	{
		return m_Builder.Register_Image(Key, filesystem::path(L"Resource/UI/Classes") / (Wide(Key) + L".png"));
	};

	for (int32_t i = 0; i < 18; ++i)
	{
		if (FAILED(Add(string("tile-") + (i < 10 ? "0" : "") + to_string(i))))
		{
			return E_FAIL;
		}
	}

	for (const char* pKey : {"dim", "hover", "selected", "knight-mark", "sword-mark",
							 "sword-background", "arrow", "weapon", "ghost", "title-left", "title-right",
							 "movie-border", "choice", "choice-hover", "choice-selected", "badge-divider",
							 "katana", "shortsword", "lightsword", "greatsword", "magic", "shade"})
	{
		if (FAILED(Add(pKey)))
		{
			return E_FAIL;
		}
	}

	for (const char* pJob : {"weapon", "soul", "berserker", "asura", "ghost"})
	{
		for (const char* pStage : {"50", "75", "100"})
		{
			if (FAILED(Add(string(pJob) + pStage)))
			{
				return E_FAIL;
			}
		}
	}

	if (FAILED(m_Builder.Register_Image("class.action", L"Resource/UI/Market/trade-button.png")) ||
		FAILED(m_Builder.Register_Image("adv.zoom", L"Resource/UI/Market/auction-search.png")))
	{
		return E_FAIL;
	}

	for (const char* s : {"background", "panel", "black-sheep", "siren", "neo-breaker", "dealer", "physical", "star-on",
						  "star-off", "anchor"})
	{
		if (FAILED(m_Builder.Register_Image("adv." + string(s),
											filesystem::path(L"Resource/UI/Advancement") / (Wide(s) + L".png"))))
		{
			return E_FAIL;
		}
	}

	for (const char* s : {"base", "default", "pony_a", "pony_b", "pony_c", "pony_d", "layer_a", "layer_b", "layer_c",
						  "layer_d", "anchor", "odyssey", "winter"})
	{
		if (FAILED(m_Builder.Register_Image("appearance." + string(s),
											filesystem::path(L"Resource/Appearance") / (Wide(s) + L"0.png"))))
		{
			return E_FAIL;
		}
	}

	for (const char* s : {"diver", "diver_starter", "diver_legend", "diver_unarmed",
						  "keeper", "keeper_starter", "keeper_legend", "keeper_unarmed"})
	{
		if (FAILED(m_Builder.Register_Image(s, filesystem::path(L"Resource") / CSpriteAsset::Idle_Path(s))))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

CCharacterSelectScreen::STATE CCharacterSelectScreen::Sprite(PAGE page, const string& key, UI_RECT r, int layer,
															 int job, int tier)
{
	STATE view;

	if (FAILED(m_Builder.Sprite(key, r, layer, view)))
	{
		m_BuildResult = E_FAIL;
		view = make_shared<UI_WIDGET_STATE>();
	}

	m_Items.push_back({page, view, {}, layer, job, tier});

	return view;
}

CCharacterSelectScreen::STATE CCharacterSelectScreen::Text(PAGE page, const wstring& value, UI_RECT r, int layer,
														   int job, int tier, const wchar_t* pFont)
{
	STATE view;

	if (FAILED(m_Builder.Text(value, r, layer, view, pFont)))
	{
		m_BuildResult = E_FAIL;
		view = make_shared<UI_WIDGET_STATE>();
	}

	m_Items.push_back({page, view, {}, layer, job, tier});

	return view;
}

void CCharacterSelectScreen::Button(PAGE page, const wstring& value, UI_RECT r, UI_COMMAND command, int job)
{
	auto background = Sprite(page, "", r, 10, job);
	background->color = {.14f, .16f, .22f, 1};
	m_Items.back().command = command;
	r.y += max(0.f, (r.h - 21.f) * .5f);
	Text(page, value, r, 11, job)->color = {.94f, .85f, .68f, 1};
}

HRESULT CCharacterSelectScreen::Ready_Pages()
{
	Button(PAGE::SLOTS, L"설정 (Esc)", {1178, 8, 93, 26}, {UI_ACTION::OPEN_SETTINGS, 0});
	m_Forest = Sprite(PAGE::SLOTS, "forest", {0, 0, 1280, 720}, 0);
	m_Shelf = Sprite(PAGE::SLOTS, "", {0, 0, 1280, 1}, 1);
	m_Shelf->color = {.062f, .075f, .094f, 1};
	Sprite(PAGE::SLOTS, "footer", {0, 656, 1280, 64}, 8);
	Sprite(PAGE::SLOTS, "banner", {19.3f, 9.3f, 32.7f, 27.3f}, 8);
	Sprite(PAGE::SLOTS, "member", {25, 40.7f, 21.3f, 16.7f}, 8);
	Text(PAGE::SLOTS, L"01", {19, 10, 33, 20}, 9);
	Text(PAGE::SLOTS, L"모험가 " + Wide(CCharacterSelection::Get().account), {55, 10, 153, 22}, 9);
	m_Members = Text(PAGE::SLOTS, L"", {55, 40, 87, 20}, 9);
	m_Tips = Text(PAGE::SLOTS, L"마우스 휠을 내려 하단 캐릭터 보기", {0, 0, 453, 23}, 7);
	m_Wheel = Sprite(PAGE::SLOTS, "wheel-down", {0, 0, 29, 26}, 7);
	Button(PAGE::SLOTS, L"서버 변경", {21, 673, 100, 29}, {UI_ACTION::BACK, 0});
	Button(PAGE::SLOTS, L"게임시작 (Space)", {528, 661, 224, 54}, {UI_ACTION::ENTER, 0});
	Button(PAGE::SLOTS, L"+ 캐릭터생성", {941, 673, 101, 29}, {UI_ACTION::CREATE, 0});
	Button(PAGE::SLOTS, L"게임종료", {1159, 673, 101, 29}, {UI_ACTION::BACK, 2});
	Ready_Classes();
	Ready_Advancement();

	for (PAGE page : {PAGE::TRIAL, PAGE::TOWN})
	{
		Text(page, page == PAGE::TRIAL ? L"전직 체험" : L"마을 입장", {440, 200, 400, 48}, 5);
		Button(page, L"캐릭터 선택으로", {440, 480, 400, 48}, {UI_ACTION::BACK, 0});
	}

	m_TrialName = Text(PAGE::TRIAL, L"", {440, 326, 400, 45}, 5);
	Button(PAGE::TRIAL, L"캐릭터 생성", {440, 389, 400, 48}, {UI_ACTION::SUBMIT_NAME, 0});

	if (FAILED(m_Builder.Text(L"", {390, 610, 500, 36}, 20, m_Notice)))
	{
		return E_FAIL;
	}

	return m_BuildResult;
}

void CCharacterSelectScreen::Ready_Classes()
{
	constexpr PAGE Page = PAGE::CLASSES;
	constexpr float4_t Gold{1.f, .85f, .48f, 1.f};
	constexpr float4_t Bronze{.77f, .65f, .42f, 1.f};
	constexpr float4_t Shadow{.02f, .01f, .02f, 1.f};
	const wchar_t* Names[]{L"귀검사", L"귀검사", L"격투가", L"격투가", L"거너", L"거너", L"마법사", L"마법사",
						   L"프리스트", L"프리스트", L"도적", L"나이트", L"마창사", L"총검사", L"아처",
						   L"제국기사", L"다크나이트", L"크리에이터"};

	// 전체 일러스트의 가로세로 비율을 보존한다. 같은 남귀검사라도 전직에 따라 전신 그림은 다르다.
	for (int32_t iJob = 0; iJob < 3; ++iJob)
	{
		const bool_t bKnight = iJob == 0;
		const auto* pArt = bKnight ? "adv.siren" : iJob == 1 ? "weapon" : "ghost";
		const f32_t fWidth = 720.f * (bKnight ? 1067.f / 600.f : iJob == 1 ? 867.f / 895.f : 1029.f / 898.f);
		const UI_RECT Art{(bKnight ? 884.f : 870.f) - fWidth * .5f, 0, fWidth, 720};

		Sprite(Page, bKnight ? "adv.background" : "sword-background", {0, 0, 1280, 720}, 0, iJob);
		Sprite(Page, pArt, Art, 1, iJob);
		Sprite(Page, bKnight ? "knight-mark" : "sword-mark",
			   bKnight ? UI_RECT{101, 477, 56, 61} : UI_RECT{101, 483, 60, 50}, 6, iJob);

		const auto* pTitle = bKnight ? L"제국기사" : L"귀검사";

		Text(Page, pTitle, {167, 486, 125, 44}, 6, iJob, -1, L"ClassTitle")->color = Gold;

		const wstring strJob = L"전직   " + m_Classes[iJob].strName;

		Text(Page, strJob, {101, 553, 205, 24}, 6, iJob, -1, L"ClassBody")->color = Gold;
	}

	// 화면에서 본 4열 5행을 그대로 사용한다. 이름과 테두리는 입력을 가로채지 않는다.
	for (int32_t i = 0; i < 18; ++i)
	{
		const UI_RECT Tile{100.f + 93.f * (i % 4), 42.f + 86.f * (i / 4), 80, 80};
		const UI_RECT Edge{Tile.x - 7.75f, Tile.y - 7.75f, 95.5f, 95.5f};
		const auto Key = string("tile-") + (i < 10 ? "0" : "") + to_string(i);

		Sprite(Page, Key, Tile, 4);

		if (i == 0 || i == 15)
		{
			const int32_t iJob = i == 0 ? 1 : 0;

			m_Items.back().command = {UI_ACTION::SELECT_JOB, iJob};
			m_ClassHover[iJob] = Sprite(Page, "hover", Edge, 3);
		}
		else
		{
			Sprite(Page, "dim", Tile, 5);
		}

		if (i == 9 || i == 15)
		{
			// 추천 표시는 원래 크기와 초록 테두리를 유지하고 카드 이름과 같은 글꼴로 쓴다.
			constexpr float4_t Green{.15f, 1.f, .08f, 1.f}, Black{0, 0, 0, 1};
			const f32_t x = Tile.x + 55, y = Tile.y - 9;
			Sprite(Page, "", {x, y, 34, 23.5f}, 8)->color = Black;
			Sprite(Page, "", {x + 1, y + 1, 32, 21.5f}, 9)->color = Green;
			Sprite(Page, "", {x + 2, y + 2, 30, 19.5f}, 10)->color = Black;
			Text(Page, L"추천", {x, y + 4, 34, 16}, 11, -1, -1, L"ClassName")->color = Green;
		}

		const UI_RECT Label{Tile.x + 1, Tile.y + 59, Tile.w - 2, 19};

		Text(Page, Names[i], {Label.x + 1, Label.y + 1, Label.w, Label.h}, 6, -1, -1, L"ClassName")->color = Shadow;

		const auto Caption = [&](int32_t iJob, bool_t bActive)
		{
			auto pName = Text(Page, Names[i], Label, 7, iJob, -1, L"ClassName");
			pName->color = bActive ? Gold : Bronze;
			pName->textClip = Engine::TEXT_CLIP{Tile.x, Tile.y, Tile.x + Tile.w, Tile.y + Tile.h};
		};

		if (i != 0 && i != 15)
		{
			Caption(-1, false);
			continue;
		}

		for (int32_t iJob = 0; iJob < 3; ++iJob)
		{
			const bool_t bActive = (i == 15) == (iJob == 0);

			Sprite(Page, bActive ? "selected" : "dim", bActive ? Edge : Tile, bActive ? 3 : 5, iJob);
			Caption(iJob, bActive);
		}
	}

	const UI_RECT Action{178, 639, 210, 46};

	Sprite(Page, "class.action", Action, 10);
	m_Items.back().command = {UI_ACTION::ADVANCEMENT, -1};
	Text(Page, L"전직 선택하기", {182, 651, 184, 26}, 11, -1, -1, L"ClassAction")->color = Gold;
	Sprite(Page, "arrow", {354, 653, 11, 18}, 12);

	for (const auto Target : {Page, PAGE::ADVANCEMENT})
	{
		Text(Target, L"← 이전으로", {1160, 12, 112, 30}, 20, -1, -1, L"ClassBody")->color = Gold;
		m_Items.back().command = {UI_ACTION::BACK, 0};
	}
}

void CCharacterSelectScreen::Ready_Advancement()
{
	constexpr PAGE Page = PAGE::ADVANCEMENT;
	constexpr float4_t Gold{.93f, .75f, .31f, 1};
	constexpr float4_t Ivory{.95f, .89f, .69f, 1};
	constexpr float4_t Bronze{.66f, .57f, .39f, 1};
	constexpr float4_t SelectedText{.82f, .71f, .36f, 1};
	constexpr float4_t Black{0, 0, 0, 1};
	struct ADVANCEMENT_DESC
	{
		const wchar_t* pName;
		const wchar_t* pFirst;
		const wchar_t* pSecond;
		const char* pPortrait;
		const wchar_t* pSummary;
		const wchar_t* pDetail;
		const char* pIcon;
		const wchar_t* pWeapon;
		bool_t bMagic;
	};
	const ADVANCEMENT_DESC Jobs[] =
	{
		{L"브레이커", L"블랙 쉽", L"세이렌", "", L"앵커와 체인으로 격류지대를 지배하는 제국기사", L"", "adv.anchor", L"앵커", false},
		{L"웨펀마스터", L"검성", L"검신", "weapon", L"귀수에 깃든 귀신을 억누르며", L"검술 연마에 매진하는 귀검사", "lightsword", L"광검", false},
		{L"검귀", L"야차", L"악귀나찰", "ghost", L"원귀와 함께 싸우는 귀검사", L"", "katana", L"도", false},
		{L"소울브링어", L"소울테이커", L"다크로드", "soul", L"귀신의 힘을 다루는 귀검사", L"", "shortsword", L"소검", true},
		{L"버서커", L"헬벤터", L"블러드 이블", "berserker", L"혈기를 사용하는 귀검사", L"", "greatsword", L"대검", false},
		{L"아수라", L"대암흑천", L"인다라천", "asura", L"파동을 감지하는 귀검사", L"", "shortsword", L"소검", true}
	};
	constexpr const char* KnightArt[]{"adv.black-sheep", "adv.siren", "adv.neo-breaker"};

	// 큰 초상과 같은 원본을 사용한다. 좌표는 여백을 포함한 1067×600 그림의 얼굴 영역이다.
	constexpr UI_RECT KnightFaces[]{{421, 76, 118, 133}, {542, 82, 116, 131}, {471, 100, 119, 135}};
	constexpr UI_RECT SlayerFaces[]{{476, 92, 92, 104}, {479, 90, 106, 120}, {512, 106, 106, 120},
									{348, 219, 98, 111}, {480, 136, 112, 127}};
	constexpr const char* Levels[]{"50", "75", "100"};
	constexpr const wchar_t* Labels[]{L"Lv.50", L"Lv.75", L"Lv.100"};

	for (int32_t i = 0; i < int32_t(size(SlayerTabs)); ++i)
	{
		// 선택 테두리 그림의 불투명한 바깥 여백이 옆 초상까지 덮지 않도록 얼굴 뒤에 두 픽셀만 남긴다.
		m_AdvanceHover[i] = Sprite(Page, "", {704.f + i * 87.f, 50, 80, 90}, 7);
		m_AdvanceHover[i]->color = {.21f, .67f, 1.f, 1.f};
	}

	for (int32_t iJob = 0; iJob < int32_t(size(Jobs)); ++iJob)
	{
		const auto& Job = Jobs[iJob];
		const bool_t bKnight = iJob == 0;
		const bool_t bPlayable = iJob < int32_t(m_Classes.size());
		const wstring Names[]{Job.pFirst, Job.pSecond, wstring(L"眞 ") + Job.pName};

		// 원본 그림은 1067×600 캔버스의 투명 여백까지 포함한다. 우측 영상 왼쪽으로부터
		// 880 원본 픽셀을 되돌린 위치에 그리면 무기와 얼굴이 같은 비율로 확대된다.
		Sprite(Page, bKnight ? "adv.background" : "sword-background", {0, 0, 1280, 720}, 0, iJob);

		for (int32_t i = 0; i < 3; ++i)
		{
			const string Art = bKnight ? string(KnightArt[i]) : string(Job.pPortrait) + Levels[i];

			Sprite(Page, Art, {-282, 0, 1280, 720}, 1, iJob, i);
		}

		// 좌우 대칭인 원본 마스크의 앞 절반을 써서 안내 문구 뒤로 갈수록 어둡게 한다.
		auto shade = Sprite(Page, "shade", {500, 0, 780, 720}, 2, iJob);
		shade->uv = {0, 0, .5f, 1};
		shade->color = {0, 0, 0, .66f};
		Sprite(Page, "adv.panel", {685, 149, 478, 484}, 3, iJob);

		const auto AddChoice = [&](f32_t x, const string& Art, const UI_RECT& Face, const wstring& Name,
								   bool_t bSelected, UI_COMMAND Command, int32_t iTier)
		{
			Sprite(Page, "", {x, 50, 80, 90}, 5, iJob, iTier)->color = {.31f, .24f, .12f, 1};
			m_Items.back().command = Command;
			Sprite(Page, "choice", {x + 1, 51, 78, 88}, 6, iJob, iTier);

			if (bSelected)
			{
				Sprite(Page, "", {x, 50, 80, 90}, 7, iJob, iTier)->color = {1.f, .78f, .31f, 1.f};
			}

			auto Portrait = Sprite(Page, Art, {x + 2, 52, 76, 86}, 8, iJob, iTier);
			Portrait->uv = {Face.x / 1067.f, Face.y / 600.f, Face.w / 1067.f, Face.h / 600.f};

			if (!bSelected)
			{
				Portrait->color = {.63f, .61f, .64f, 1};
			}

			Sprite(Page, "", {x + 2, 114, 76, 24}, 9, iJob, iTier)->color = {0, 0, 0, .91f};
			Text(Page, Name, {x, 120, 80, 22}, 10, iJob, iTier, L"ClassBody")->color = bSelected ? SelectedText : Bronze;
		};

		if (bKnight)
		{
			for (int32_t iTier = 0; iTier < 3; ++iTier)
			{
				for (int32_t i = 0; i < 3; ++i)
				{
					AddChoice(791.f + i * 87.f, KnightArt[i], KnightFaces[i], Names[i], i == iTier,
							  {UI_ACTION::ADVANCEMENT, i}, iTier);
				}
			}
		}
		else
		{
			for (int32_t i = 0; i < int32_t(size(SlayerTabs)); ++i)
			{
				const int32_t iChoice = SlayerTabs[i];

				AddChoice(704.f + i * 87.f, string(Jobs[iChoice].pPortrait) + "100", SlayerFaces[iChoice - 1],
						  Jobs[iChoice].pName, iChoice == iJob, {UI_ACTION::SELECT_JOB, iChoice}, -1);
			}
		}

		const f32_t fNameOffset = iJob == 1 || iJob == 3 ? 60.f : iJob == 2 ? 31.f : 43.f;

		Sprite(Page, "title-left", {863.f - fNameOffset, 172, 61, 9}, 5, iJob);
		Sprite(Page, "title-right", {924.f + fNameOffset, 172, 61, 9}, 5, iJob);
		Text(Page, Job.pName, {700, 168, 448, 29}, 6, iJob, -1, L"AdvanceTitle")->color = Ivory;
		Text(Page, Job.pSummary, {701, 205, 446, 22}, 6, iJob, -1, L"ClassBody")->color = Bronze;
		Text(Page, Job.pDetail, {701, 225, 446, 22}, 6, iJob, -1, L"ClassBody")->color = Bronze;

		// 첫 영상 프레임이 오기 전에도 방금 선택한 전직과 각성 단계의 그림을 표시한다.
		Sprite(Page, "movie-border", {774, 251, 300, 151}, 4, iJob);
		Sprite(Page, "", {775, 252, 298, 149}, 5, iJob)->color = Black;

		for (int32_t i = 0; i < 3; ++i)
		{
			const string Art = bKnight ? string(KnightArt[i]) : string(Job.pPortrait) + Levels[i];
			auto Poster = Sprite(Page, Art, {775, 252, 298, 149}, 6, iJob, i);
			Poster->uv = {.2f, .11f, .6f, .5335f};
			Poster->color = {.6f, .6f, .6f, 1};
		}

		const UI_RECT Trial{774, 406, 300, 28};

		Sprite(Page, "", Trial, 6, iJob)->color = bPlayable ? float4_t{.40f, .28f, .12f, 1} : float4_t{.2f, .19f, .18f, 1};

		if (bPlayable)
		{
			m_Items.back().command = {UI_ACTION::ENTER, 0};
		}

		Sprite(Page, "", {775, 407, 298, 26}, 7, iJob)->color = bPlayable ? float4_t{.28f, .15f, .025f, 1} : float4_t{.08f, .08f, .08f, 1};
		Text(Page, bPlayable ? L"전직 체험하기" : L"전직 미리보기 전용", {774, 413, 300, 21}, 8, iJob, -1, L"ClassBody")->color = Bronze;

		for (int32_t i = 0; i < 3; ++i)
		{
			const f32_t x = 711.f + i * 149.f;
			const UI_RECT ButtonRect{x, 468, 128, 71};

			Sprite(Page, "", ButtonRect, 6, iJob)->color = {.04f, .03f, .03f, 1};
			m_Items.back().command = {UI_ACTION::ADVANCEMENT, i};
			Sprite(Page, "", {x + 2, 470, 124, 67}, 7, iJob)->color = {.095f, .084f, .074f, 1};
			Sprite(Page, "", ButtonRect, 8, iJob, i)->color = Gold;
			Sprite(Page, "", {x + 2, 470, 124, 67}, 9, iJob, i)->color = {.15f, .12f, .075f, 1};

			for (int32_t active = 0; active < 2; ++active)
			{
				const int32_t iFilter = active ? i : -1;
				const int32_t iLayer = active ? 11 : 7;
				const auto vTint = active ? Gold : Bronze;

				Text(Page, Labels[i], {x, 481, 128, 28}, iLayer, iJob, iFilter, L"AdvanceLevel")->color = vTint;
				Text(Page, Names[i], {x, 515, 128, 24}, iLayer, iJob, iFilter, L"ClassBody")->color = active ? SelectedText : Bronze;
			}
		}

		Text(Page, L"조작난이도", {831, 573, 95, 22}, 7, iJob, -1, L"ClassBody")->color = Bronze;

		for (int32_t i = 0; i < 4; ++i)
		{
			Sprite(Page, i == 0 ? "adv.star-on" : "adv.star-off", {934.f + i * 21, 568, 17, 15}, 7, iJob);
		}

		const char* Badges[]{"adv.dealer", Job.pIcon, Job.bMagic ? "magic" : "adv.physical"};
		const wchar_t* Roles[]{L"딜러", Job.pWeapon, Job.bMagic ? L"마법공격" : L"물리공격"};

		for (int32_t i = 0; i < 3; ++i)
		{
			const f32_t x = 799.f + i * 92.f;

			if (i)
			{
				Sprite(Page, "badge-divider", {x - 17, 605, 1, 18}, 7, iJob);
			}

			Sprite(Page, Badges[i], {x, 601, 26, 26}, 7, iJob);
			Text(Page, Roles[i], {x + 27, 612, i == 2 ? 63.f : 38.f, 24}, 8, iJob, -1, L"ClassBody")->color = Bronze;
		}

		if (bPlayable)
		{
			Sprite(Page, "class.action", {818, 646, 212, 46}, 10, iJob);
			m_Items.back().command = {UI_ACTION::CREATE, 1};
			Text(Page, L"캐릭터 생성하기", {818, 660, 212, 28}, 11, iJob, -1, L"AdvanceLevel")->color = Gold;
		}
	}

	m_Preview = Sprite(Page, "", {775, 252, 298, 149}, 7);
	m_PreviewNotice = Text(Page, L"", {775, 316, 298, 30}, 11, -1, -1, L"ClassBody");
	m_ZoomFrame = Sprite(Page, "", {1034, 365, 31, 28}, 8);
	m_ZoomFrame->color = Bronze;
	m_ZoomBacking = Sprite(Page, "", {1035, 366, 29, 26}, 9);
	m_ZoomBacking->color = {.12f, .09f, .07f, .96f};
	m_ZoomIcon = Sprite(Page, "adv.zoom", {1040, 370, 19, 19}, 10);

	Sprite(PAGE::PREVIEW, "", {0, 0, 1280, 720}, 30)->color = {0, 0, 0, .9f};
	Sprite(PAGE::PREVIEW, "", {126, 102, 1028, 516}, 31)->color = Bronze;
	m_ZoomMovie = Sprite(PAGE::PREVIEW, "", {128, 104, 1024, 512}, 32);
	Text(PAGE::PREVIEW, L"클릭 또는 Esc로 닫기", {128, 636, 1024, 28}, 33, -1, -1, L"ClassBody")->color = Ivory;
}

NS_END
