#include "LobbyScreen.h"

#include "CharacterSelection.h"
#include "GameSession.h"
#include "PlayerController.h"
#include "GameInstance.h"
#include "UIText.h"

NS_BEGIN(Client)

static constexpr f32_t g_fLobbyScale = static_cast<f32_t>(g_iCanvasSizeX) / 1920.f;

// 저작 좌표(1920×1080)를 제품 캔버스(1280×720)로 한 번만 바꾼다. 피킹과 이미지가 같은 사각형을 쓴다.
static UI_RECT Read_Rect(const json& array)
{
	if (!array.is_array() || array.size() != 4)
	{
		throw invalid_argument("로비 사각형에는 위치와 크기 네 값이 필요합니다.");
	}

	UI_RECT r{array.at(0).get<f32_t>(), array.at(1).get<f32_t>(), array.at(2).get<f32_t>(), array.at(3).get<f32_t>()};

	if (!isfinite(r.x) || !isfinite(r.y) || !isfinite(r.w) || !isfinite(r.h) || r.w <= 0 || r.h <= 0)
	{
		throw invalid_argument("로비 사각형의 좌표와 크기를 확인하세요.");
	}

	return {r.x * g_fLobbyScale, r.y * g_fLobbyScale, r.w * g_fLobbyScale, r.h * g_fLobbyScale};
}
static UI_RECT Child(UI_RECT parent, UI_RECT local)
{
	local.x += parent.x;
	local.y += parent.y;

	return local;
}
static wstring To_Text(const string& utf8)
{
	if (utf8.empty())
	{
		return {};
	}

	const int n =
		MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);

	if (n <= 0)
	{
		return {};
	}

	wstring value(n, L'\0');

	MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), value.data(), n);

	return value;
}

void CLobbyScreen::Update(f32_t elapsed)
{
	auto& ui = CUIInputRouter::Get();

	auto& net = IGameSession::Get();

	auto click = ui.Pop_Click();
	auto& engine = Engine::CGameInstance::Get();

	if (m_Settings.Update(!net.Is_WaitingForLogin(), click))
	{
		return;
	}

	if (!click && (engine.Is_KeyDown(0x1c) || engine.Is_KeyDown(0x39)))
	{
		click = UI_COMMAND{UI_ACTION::CONNECT, 0};
	}

	const string account = "p" + to_string(m_Profile);

	if (click && click->action == UI_ACTION::SERVER_ROW && static_cast<size_t>(click->index) < m_Rows.size())
	{
		m_Selected = click->index;
	}

	if (net.Get_Status() == IGameSession::STATUS::ONLINE && !m_Requested)
	{
		m_Requested = net.Send(Shared::C2S_SERVER_LIST{account});
	}

	auto& selection = CCharacterSelection::Get();

	if ((selection.returnToSlots || m_OpenSlotsWhenOnline) && net.Get_Status() == IGameSession::STATUS::ONLINE)
	{
		for (size_t i = 0; i < m_Rows.size(); ++i)
		{
			if (m_Rows[i].id == selection.server)
			{
				m_Selected = static_cast<int>(i);

				if (net.Send(Shared::C2S_SLOT_LIST{account, selection.server}))
				{
					selection.returnToSlots = false;
					m_OpenSlotsWhenOnline = false;
					m_Notice->text = L"캐릭터 목록을 불러오는 중입니다.";
				}

				break;
			}
		}
	}

	if (click && click->action == UI_ACTION::CONNECT)
	{
		if (net.Get_Status() != IGameSession::STATUS::ONLINE)
		{
			selection.server = Get_SelectedServer();
			m_OpenSlotsWhenOnline = true;

			if (net.Get_Status() != IGameSession::STATUS::CONNECTING &&
				net.Get_Status() != IGameSession::STATUS::HELLO)
			{
				m_Requested = false;
				net.Connect_Default();
			}
		}
		else if (net.Send(Shared::C2S_SLOT_LIST{account, Get_SelectedServer()}))
		{
			m_Notice->text = L"캐릭터 목록을 불러오는 중입니다.";
		}
	}

	const auto& state = net.Get_Replication();

	if (state.Get_ServerRevision() != m_ServerRevision)
	{
		m_ServerRevision = state.Get_ServerRevision();

		for (auto& row : m_Rows)
		{
			row.count->text = L"—";

			for (const auto& server : state.Get_Servers())
			{
				if (server.id == row.id)
				{
					row.count->text = to_wstring(server.count);
				}
			}
		}
	}

	if (!net.Get_Error().empty())
	{
		m_Notice->text = net.Get_Error() + L"  연결 버튼으로 다시 시도하세요.";
	}
	else if (!state.Get_Notice().empty())
	{
		m_Notice->text = To_Text(state.Get_Notice());
	}
	else if (state.Get_Slots() && state.Get_Slots()->server == Get_SelectedServer())
	{
		m_Notice->text = L"캐릭터 슬롯 " + to_wstring(state.Get_Slots()->slots.size()) + L"개";
	}

	for (size_t index = 0; index < m_Rows.size(); ++index)
	{
		auto& row = m_Rows[index];
		const UI_COMMAND command{UI_ACTION::SERVER_ROW, static_cast<int>(index)};
		ui.Register(command, row.rect, 6);
		row.selected->visible = row.spark->visible = index == static_cast<size_t>(m_Selected);

		const bool_t hover = ui.Is_Hovered(command);
		row.hover->color.w = clamp(row.hover->color.w + (hover ? elapsed / m_FadeIn : -elapsed / m_FadeOut), 0.f, 1.f);
		row.count->color =
			row.selected->visible ? Engine::float4_t{1, .85f, .47f, 1} : Engine::float4_t{.78f, .67f, .45f, 1};
	}

	ui.Register({UI_ACTION::CONNECT, 0}, m_Connect, 8);
}

const string& CLobbyScreen::Get_SelectedServer() const
{
	return m_Rows.at(m_Selected).id;
}

int CLobbyScreen::Get_Profile() const
{
	return m_Profile;
}

HRESULT CLobbyScreen::Initialize(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext, uint32_t iLevel)
{
	// 판단 1. 이미지나 행 정의에 문제가 있으면 원형과 UI 객체를 만들기 전에 중단한다.
	LOBBY_DESC Layout{};

	if (FAILED(Load_Layout(Layout)))
	{
		return E_FAIL;
	}

	CUIInputRouter::Get().Reset();
	m_Builder.Initialize(pDevice, pContext, iLevel);
	m_Builder.Use_RegisteredImage("lobby.background", L"Prototype_Texture_Lobby");

	if (FAILED(Ready_Widgets(Layout)) || FAILED(Ready_ServerRows(Layout)))
	{
		return E_FAIL;
	}

	if (FAILED(m_Settings.Initialize(m_Builder)))
	{
		return E_FAIL;
	}

	m_Profile = CPlayerController::Get().Get_Profile();
	m_Requested = false;
	IGameSession::Get().Connect_Default();
	auto& selection = CCharacterSelection::Get();

	if (!selection.lobbyNotice.empty())
	{
		m_Notice->text = move(selection.lobbyNotice);
		selection.lobbyNotice.clear();
	}

	return S_OK;
}

HRESULT CLobbyScreen::Load_Layout(LOBBY_DESC& pOutLayout)
{
	try
	{
		ifstream Input("Data/lobby.json", ios::binary);
		const auto Document = json::parse(Input);

		if (Document.at("version") != 1 || Document.at("referenceSize") != json::array({1920, 1080}))
		{
			return E_FAIL;
		}

		// 판단 1. 배경과 로딩 화면은 로딩 레벨에서 준비했다. 나머지 그림은 로비 안의 상대 경로만 사용한다.
		for (const auto& [strId, Value] : Document.at("images").items())
		{
			if (strId == "lobby.background" || strId == "lobby.loading")
			{
				continue;
			}

			const auto strName = Value.get<string>();
			const filesystem::path Relative(u8string(strName.begin(), strName.end()));

			if (!strName.starts_with("UI/Lobby/") || Relative.lexically_normal() != Relative ||
				Relative.extension() != L".png")
			{
				return E_FAIL;
			}

			pOutLayout.Images.emplace(strId, Relative);
		}

		const auto& Layout = Document.at("layout");
		pOutLayout.Panel = Read_Rect(Layout.at("panel"));
		pOutLayout.Title = Read_Rect(Layout.at("title"));
		pOutLayout.Columns = Read_Rect(Layout.at("columns"));
		pOutLayout.Connect = Read_Rect(Layout.at("connect"));
		pOutLayout.Footnote = Read_Rect(Layout.at("footnote"));
		pOutLayout.FirstRow = Read_Rect(Layout.at("firstRow"));
		pOutLayout.fRowPitch = Layout.at("rowPitch").get<f32_t>() * g_fLobbyScale;
		pOutLayout.TypeCell = Read_Rect(Layout.at("typeCell"));
		pOutLayout.NameCell = Read_Rect(Layout.at("nameCell"));
		pOutLayout.CountCell = Read_Rect(Layout.at("countCell"));

		// Update에서 한 프레임의 경과 시간(초)을 이 값으로 나눠 밝기를 바꾼다.
		const auto& Timeline = Document.at("timeline");
		pOutLayout.fFadeIn = Timeline.at("fadeInMs").get<f32_t>() * .001f;
		pOutLayout.fFadeOut = Timeline.at("fadeOutMs").get<f32_t>() * .001f;

		if (!(pOutLayout.fRowPitch > 0.f) || !(pOutLayout.fFadeIn > 0.f) || !(pOutLayout.fFadeOut > 0.f))
		{
			return E_FAIL;
		}

		// 판단 2. 표시 순서는 파일에 따르되 접속할 서버는 고유 ID로 고른다. 누락되거나 중복된 행은 거절한다.
		const auto& Servers = Document.at("servers");

		if (!Servers.is_array() || Servers.size() != 8)
		{
			return E_FAIL;
		}

		set<string> Ids;

		for (const auto& Row : Servers)
		{
			SERVER_DESC Server{};
			Server.strId = Row.at("id").get<string>();
			Server.strNameImage = Row.at("nameImage").get<string>();

			if (Server.strId.empty() || !Ids.insert(Server.strId).second ||
				!pOutLayout.Images.contains(Server.strNameImage))
			{
				return E_FAIL;
			}

			pOutLayout.Servers.push_back(move(Server));
		}
	}
	catch (const exception& Error)
	{
		OutputDebugStringA(Error.what());
		return E_FAIL;
	}

	return S_OK;
}

struct LOBBY_FONT
{
	const wchar_t* pTag;
	f32_t fSize;
};

static constexpr LOBBY_FONT g_LobbyTitle{L"LobbyTitle", 28.f}, g_LobbyAction{L"LobbyAction", 20.f},
	g_LobbyCaption{L"LobbyCaption", 14.f}, g_LobbyCell{L"Font_Default", 16.f};

// CUIText는 위쪽 중앙에서 시작하므로 셀 높이 안에서 한 줄을 가운데 맞춘다.
static HRESULT Add_LobbyLabel(CUIWidgetBuilder& Builder, const wstring& strText, UI_RECT Rect, int iLayer,
							  LOBBY_FONT Font, Engine::float4_t vColor)
{
	Rect.y += (Rect.h - Font.fSize * 1.3f) * .5f;
	shared_ptr<UI_WIDGET_STATE> pLabel;

	if (FAILED(Builder.Text(strText, Rect, iLayer, pLabel, Font.pTag)))
	{
		return E_FAIL;
	}

	pLabel->color = vColor;
	pLabel->bFitTextToWidth = true;
	return S_OK;
}

HRESULT CLobbyScreen::Ready_Widgets(const LOBBY_DESC& Layout)
{
	for (const auto Font : {g_LobbyTitle, g_LobbyAction, g_LobbyCaption})
	{
		if (FAILED(CUIText::Add_Font(Font.pTag, Font.fSize)))
		{
			return E_FAIL;
		}
	}

	for (const char* pId : {"lobby.panel", "lobby.selected", "lobby.spark", "lobby.hover", "lobby.connect"})
	{
		const auto Image = Layout.Images.find(pId);

		if (Image == Layout.Images.end() ||
			FAILED(m_Builder.Register_Image(pId, filesystem::path(L"Resource") / Image->second)))
		{
			return E_FAIL;
		}
	}

	// 고정 그림은 Layer_UI가 소유한다. 접속 버튼의 입력 영역과 문구를 바꿀 안내창만 화면에 남긴다.
	shared_ptr<UI_WIDGET_STATE> pElement;
	constexpr Engine::float4_t TitleColor{1.f, .84f, .55f, 1.f}, Gold{.95f, .77f, .4f, 1.f};
	const auto& Title = Layout.Title;
	const auto Column = [&](UI_RECT Cell)
	{
		return UI_RECT{Layout.FirstRow.x + Cell.x, Layout.Columns.y, Cell.w, Layout.Columns.h};
	};

	if (FAILED(m_Builder.Sprite("lobby.background", {0, 0, 1280, 720}, 0, pElement)) ||
		FAILED(m_Builder.Sprite("lobby.panel", Layout.Panel, 1, pElement)) ||
		FAILED(Add_LobbyLabel(m_Builder, L"서버선택", {Title.x, Title.y, Title.w, Title.h * .6f},
							  2, g_LobbyTitle, TitleColor)) ||
		FAILED(Add_LobbyLabel(m_Builder, L"게임을 플레이할 서버를 선택해 주십시오.",
							  {Title.x, Title.y + Title.h * .6f, Title.w, Title.h * .4f}, 2, g_LobbyCaption, Gold)) ||
		FAILED(Add_LobbyLabel(m_Builder, L"구분", Column(Layout.TypeCell), 2, g_LobbyCaption, Gold)) ||
		FAILED(Add_LobbyLabel(m_Builder, L"서버명", Column(Layout.NameCell), 2, g_LobbyCaption, Gold)) ||
		FAILED(Add_LobbyLabel(m_Builder, L"캐릭터", Column(Layout.CountCell), 2, g_LobbyCaption, Gold)))
	{
		return E_FAIL;
	}

	// 340px 버튼의 양끝 85px에는 테두리, 85~102px에는 글자 없는 세로 그라데이션이 들어 있다.
	// 한 장의 스킨을 세 조각으로 그려도 입력 등록은 원래 버튼 전체에 한 번만 한다.
	m_Connect = Layout.Connect;
	const auto Skin = [&](f32_t x, f32_t w, f32_t u, f32_t fWidth)
	{
		const UI_RECT Part{m_Connect.x + m_Connect.w * x, m_Connect.y, m_Connect.w * w, m_Connect.h};

		if (FAILED(m_Builder.Sprite("lobby.connect", Part, 8, pElement)))
		{
			return E_FAIL;
		}

		pElement->uv = {u, 0.f, fWidth, 1.f};
		return S_OK;
	};

	const auto& Button = m_Connect;

	if (FAILED(Skin(0.f, .25f, 0.f, .25f)) || FAILED(Skin(.25f, .5f, .25f, .05f)) ||
		FAILED(Skin(.75f, .25f, .75f, .25f)) ||
		FAILED(Add_LobbyLabel(m_Builder, L"서버접속", {Button.x, Button.y + 4.f, Button.w, Button.h * .5f},
							  9, g_LobbyAction, TitleColor)) ||
		FAILED(Add_LobbyLabel(m_Builder, L"(Space)", {Button.x, Button.y + Button.h * .55f, Button.w, Button.h * .35f},
							  9, g_LobbyCaption, Gold)) ||
		FAILED(m_Builder.Text(L"서버 간 콘텐츠·파티 매칭에 제한이 없습니다.", Layout.Footnote, 8, m_Notice)))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CLobbyScreen::Ready_ServerRows(const LOBBY_DESC& Layout)
{
	m_FadeIn = Layout.fFadeIn;
	m_FadeOut = Layout.fFadeOut;

	// 첫 행 위치에서 행 간격만큼 내려간다. 각 셀은 행이 이동한 뒤 같은 기준점에서 한 번만 배치한다.
	for (const auto& Server : Layout.Servers)
	{
		ROW Row{};
		Row.id = Server.strId;
		Row.rect = Layout.FirstRow;
		Row.rect.y += static_cast<f32_t>(m_Rows.size()) * Layout.fRowPitch;

		const UI_RECT Type = Child(Row.rect, Layout.TypeCell);
		const UI_RECT Name = Child(Row.rect, Layout.NameCell);
		UI_RECT Count = Child(Row.rect, Layout.CountCell);
		Count.y += (Count.h - g_LobbyCell.fSize * 1.3f) * .5f;

		constexpr Engine::float4_t Gold{.91f, .74f, .41f, 1.f};

		if (FAILED(m_Builder.Sprite("lobby.selected", Row.rect, 2, Row.selected)) ||
			FAILED(m_Builder.Sprite("lobby.spark", Row.rect, 3, Row.spark)) ||
			FAILED(m_Builder.Sprite("lobby.hover", Row.rect, 4, Row.hover)) ||
			FAILED(Add_LobbyLabel(m_Builder, L"일반", Type, 5, g_LobbyCell, Gold)) ||
			FAILED(Add_LobbyLabel(m_Builder, CCharacterSelection::Get_ServerName(Row.id), Name, 5, g_LobbyCell, Gold)) ||
			FAILED(m_Builder.Text(L"—", Count, 6, Row.count)))
		{
			return E_FAIL;
		}

		Row.selected->visible = m_Rows.empty();
		Row.spark->visible = m_Rows.empty();
		Row.hover->color.w = 0.f;
		m_Rows.push_back(move(Row));
	}

	return S_OK;
}

NS_END
