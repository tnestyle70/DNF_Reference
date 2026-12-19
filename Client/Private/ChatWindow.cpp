#include "ChatWindow.h"
#include "GameSession.h"
#include "UIInputRouter.h"
#include "UIFont.h"
#include "SpriteAsset.h"
#include "GameInstance.h"
#include "../../Chat/Public/ChatLink.h"

#include <windowsx.h>

NS_BEGIN(Client)

CChatWindow::~CChatWindow()
{
	Close_Companion();

	if (m_hWindow)
	{
		DestroyWindow(m_hWindow);
	}

	if (m_hFont)
	{
		DeleteObject(m_hFont);
	}

	if (!m_FontPath.empty())
	{
		RemoveFontResourceExW(m_FontPath.c_str(), FR_PRIVATE, nullptr);
	}

	if (m_hBrush)
	{
		DeleteObject(m_hBrush);
	}
}

bool_t CChatWindow::Owns_Companion(DWORD iProcessID) const
{
	return iProcessID && iProcessID == m_iChatPid && m_hChatProcess && WaitForSingleObject(m_hChatProcess, 0) == WAIT_TIMEOUT;
}

// 게임 창과의 배치를 맞추고 마지막으로 확인한 메시지 이후의 변화를 화면에 반영한다.
void CChatWindow::Update()
{
	auto& Input = CUIInputRouter::Get();

	const bool_t bOpen = Input.Take_ChatRequest();
	const bool_t bExternal = Has_Companion();

	if (!m_hWindow)
	{
		return;
	}

	const auto& Replication = IGameSession::Get().Get_Replication();

	const auto* pState = Replication.Get_State();
	const auto eLevel = static_cast<LEVEL>(Engine::CGameInstance::Get().Get_CurrentLevelIndex());

	const bool_t bField = eLevel == LEVEL::VILLAGE || eLevel == LEVEL::TRAINING || eLevel == LEVEL::DUNGEON ||
						eLevel == LEVEL::RAID || eLevel == LEVEL::DUEL;

	// 판단 1. 로그인과 입장이 끝나야 대화 상대가 확정된다. 체험·슬롯 선택에서는 이전 캐릭터의 초안을 남기지 않는다.
	if (!pState || !pState->profile.created || pState->trial || !bField)
	{
		const bool_t bLeft = m_bInField;

		if (m_bInField)
		{
			Set_Visible(false);
			m_View = {};
			m_Token.reset();
			m_strCharacter.clear();
			m_bInField = false;
		}

		if (bExternal)
		{
			m_View.strStatus = L"캐릭터 입장 후 같은 방에서 대화할 수 있습니다.";
			Update_Companion(bLeft);
		}

		return;
	}

	// 판단 2. 다른 방에서 작성하던 문장을 새 방에 잘못 보내지 않도록 변경 시점에만 초기화한다.
	// F1에서 다른 세션을 열 때 이름과 맵 ID는 같을 수 있다. 같은 세션에서도 수련장과 던전은 구별한다.
	const bool_t bChanged = !m_bInField || m_Token != Replication.Get_Token() || pState->profile.name != m_strCharacter ||
						  pState->map != m_strMap || m_bPractice != pState->practice || pState->channel != m_iChannel ||
						  pState->venus.lobby != m_bVenus || pState->venus.harborLobby != m_bHarbor;

	if (bChanged)
	{
		if (m_View.bEditing)
		{
			Return_ToGame();
		}

		m_Token = Replication.Get_Token();
		m_bPractice = pState->practice;
		m_strCharacter = pState->profile.name;
		m_strMap = pState->map;
		m_iChannel = pState->channel;
		m_bVenus = pState->venus.lobby;
		m_bHarbor = pState->venus.harborLobby;
		m_View = {};
		m_iErrorUntil = 0;
		SetWindowTextW(m_hEdit, L"");

		if (!m_bInField)
		{
			m_bInField = true;

			if (bExternal)
			{
				// 외부 창에서 이력을 보여 주는 동안 마을에 같은 창을 겹쳐 그리지 않는다.
				Input.Show_ChatPreview(false);
			}
			else
			{
				Set_Visible(m_Settings.bShowOnLogin);
			}
		}
	}

	if (!bExternal && m_bCollapsed && !bChanged &&
		(Replication.Get_ChatRevision() != m_iRevision || Replication.Get_NoticeRevision() != m_iNoticeRevision))
	{
		m_bUnread = true;
		InvalidateRect(m_hWindow, nullptr, FALSE);
	}

	m_iNoticeRevision = Replication.Get_NoticeRevision();

	if (bChanged || Replication.Get_ChatRevision() != m_iRevision)
	{
		Refresh_Messages(Replication);
	}

	if (bOpen)
	{
		Begin_Edit();
	}

	if (bExternal)
	{
		// 로컬 입력 오류는 입력란 아래에만 표시한다. 최근 영수증을 시스템 공지로 다시 넣지 않는다.
		if (bChanged)
		{
			m_View.strStatus = CSpriteAsset::To_Wide(m_strCharacter) + L"  ·  CH." + to_wstring(m_iChannel) +
							   (m_bHarbor ? L"  ·  항구" : m_bVenus ? L"  ·  베누스 대기실" : L"");
		}

		Update_Companion(bChanged);
		return;
	}

	if (m_View.bEditing && !Input.Can_OpenChat())
	{
		Return_ToGame();
	}

	if (m_bVisible && !IsIconic(m_hOwner))
	{
		Arrange_Window();
		Update_Status(Replication.Get_RecentNotice());
	}
}

LRESULT CALLBACK CChatWindow::Window_Proc(HWND hWnd, UINT iMessage, WPARAM wParam, LPARAM lParam)
{
	auto* pWindow = reinterpret_cast<CChatWindow*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));

	if (iMessage == WM_NCCREATE)
	{
		pWindow = static_cast<CChatWindow*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
		pWindow->m_hWindow = hWnd;
		SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pWindow));
	}

	if (!pWindow)
	{
		return DefWindowProcW(hWnd, iMessage, wParam, lParam);
	}

	return pWindow->Dispatch(iMessage, wParam, lParam);
}

LRESULT CChatWindow::Dispatch(UINT iMessage, WPARAM wParam, LPARAM lParam)
{
	switch (iMessage)
	{
	case WM_ACTIVATE:
		CUIInputRouter::Get().Focus_Chat(LOWORD(wParam) != WA_INACTIVE);
		if (LOWORD(wParam) == WA_INACTIVE)
		{
			m_iReturnKey = 0;
			m_View.bEditing = false;
			ShowWindow(m_hEdit, SW_HIDE);
			InvalidateRect(m_hWindow, nullptr, FALSE);
		}
		return 0;
	case WM_SIZE:
		if (m_hEdit && !m_bCollapsed)
		{
			Arrange_Input();
		}
		return 0;
	case WM_NCHITTEST:
	{
		POINT Point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};

		ScreenToClient(m_hWindow, &Point);

		if (!m_bCollapsed && Point.y < 37 && Point.x > m_Layout.Mine.right && Point.x < m_Layout.Close.left &&
			!(m_bOverGame && PtInRect(&m_Fold, Point)))
		{
			return HTCAPTION;
		}

		return HTCLIENT;
	}
	case WM_EXITSIZEMOVE:
		m_bManualPosition = true;
		m_bOverlayOpen = false;
		Arrange_Window();
		return 0;
	case WM_NCLBUTTONDBLCLK:
		m_bManualPosition = false;
		Arrange_Window();
		return 0;
	case WM_LBUTTONDOWN:
		On_Click({GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
		return 0;
	case WM_MOUSEWHEEL:
		if (!m_bCollapsed)
		{
			Scroll(GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? 1 : -1);
		}
		return 0;
	case WM_CTLCOLOREDIT:
		SetTextColor(reinterpret_cast<HDC>(wParam), RGB(248, 246, 224));
		SetBkColor(reinterpret_cast<HDC>(wParam), RGB(18, 17, 8));
		return reinterpret_cast<LRESULT>(m_hBrush);
	case WM_PAINT:
	{
		PAINTSTRUCT Paint{};
		HDC hDC = BeginPaint(m_hWindow, &Paint);
		RECT Area{};

		GetClientRect(m_hWindow, &Area);

		if (m_bCollapsed)
		{
			FillRect(hDC, &Area, m_hBrush);
			SetDCBrushColor(hDC, RGB(220, 184, 111));
			FrameRect(hDC, &Area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

			if (m_bUnread)
			{
				const RECT Dot{6, 6, 11, 11};

				SetDCBrushColor(hDC, RGB(255, 100, 59));
				FillRect(hDC, &Dot, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
			}
		}
		else if (Area.right > 0 && Area.bottom > 0)
		{
			m_Panel.Render(hDC, Area.right, Area.bottom, m_View);
		}

		if (m_bOverGame)
		{
			const auto hPrevious = SelectObject(hDC, m_hFont);

			SetBkMode(hDC, TRANSPARENT);
			SetTextColor(hDC, RGB(238, 208, 150));
			DrawTextW(hDC, m_bCollapsed ? L"채팅 · 공지" : L"접기", -1, m_bCollapsed ? &Area : &m_Fold,
					  DT_CENTER | DT_SINGLELINE | DT_VCENTER);
			SelectObject(hDC, hPrevious);
		}

		EndPaint(m_hWindow, &Paint);
		return 0;
	}
	case WM_CLOSE:
		Set_Visible(false);
		return 0;
	case WM_NCDESTROY:
	{
		HWND hWindow = m_hWindow;

		m_hWindow = m_hEdit = nullptr;
		SetWindowLongPtrW(hWindow, GWLP_USERDATA, 0);
		return DefWindowProcW(hWindow, iMessage, wParam, lParam);
	}
	}

	return DefWindowProcW(m_hWindow, iMessage, wParam, lParam);
}

void CChatWindow::Arrange_Window()
{
	RECT Owner{}, Client{}, Previous{};
	POINT Origin{};

	if (!GetWindowRect(m_hOwner, &Owner) || !GetClientRect(m_hOwner, &Client) ||
		!ClientToScreen(m_hOwner, &Origin) || !GetWindowRect(m_hWindow, &Previous) || Client.bottom <= 0)
	{
		return;
	}

	MONITORINFO Monitor{sizeof(Monitor)};
	const HWND hAnchor = m_bManualPosition ? m_hWindow : m_hOwner;

	if (!GetMonitorInfoW(MonitorFromWindow(hAnchor, MONITOR_DEFAULTTONEAREST), &Monitor))
	{
		return;
	}

	OffsetRect(&Client, Origin.x, Origin.y);

	const RECT& Work = Monitor.rcWork;
	const LONG w = min<LONG>(m_Settings.iWidth, Work.right - Work.left);
	const LONG h = min<LONG>(m_Settings.bForest ? 531 : 480, Work.bottom - Work.top);
	Chat::DOCK_LAYOUT Layout{};

	if (m_bManualPosition)
	{
		const LONG x = clamp(Previous.left, Work.left, Work.right - w);
		const LONG y = clamp(Previous.top, Work.top, Work.bottom - h);
		Layout.Area = {x, y, x + w, y + h};
	}
	else
	{
		Layout = Chat::Get_DockLayout(Monitor, Owner, Client, w, h, m_bOverlayOpen || m_View.bEditing);
	}

	if (!Layout.bOverlay)
	{
		m_bOverlayOpen = false;
	}

	if (!Layout.bCollapsed)
	{
		m_bUnread = false;
	}

	if (m_bOverGame != Layout.bOverlay || m_bCollapsed != Layout.bCollapsed)
	{
		m_bOverGame = Layout.bOverlay;
		m_bCollapsed = Layout.bCollapsed;
		InvalidateRect(m_hWindow, nullptr, FALSE);
	}

	const auto& Target = Layout.Area;

	if (!EqualRect(&Target, &Previous) || (m_bVisible && !IsWindowVisible(m_hWindow)))
	{
		SetWindowPos(m_hWindow, nullptr, Target.left, Target.top, Target.right - Target.left, Target.bottom - Target.top,
					 SWP_NOZORDER | SWP_NOACTIVATE | (m_bVisible ? SWP_SHOWWINDOW : 0));
	}
}

void CChatWindow::Arrange_Input()
{
	RECT Area{};

	GetClientRect(m_hWindow, &Area);
	m_Layout.Arrange(Area.right, Area.bottom, m_Settings.iFontSize);
	m_Fold = {Area.right - 92, 6, Area.right - 39, 36};

	const auto& Edit = m_Layout.Edit;

	MoveWindow(m_hEdit, Edit.left, Edit.top, Edit.right - Edit.left, Edit.bottom - Edit.top, TRUE);
}

void CChatWindow::Set_Visible(bool_t bVisible)
{
	m_bVisible = bVisible;
	CUIInputRouter::Get().Show_ChatPreview(bVisible);

	if (bVisible)
	{
		Arrange_Window();
		return;
	}

	if (GetActiveWindow() == m_hWindow)
	{
		Return_ToGame();
	}

	m_bOverlayOpen = false;
	m_bUnread = false;
	SetWindowTextW(m_hEdit, L"");
	ShowWindow(m_hWindow, SW_HIDE);
}

void CChatWindow::On_Click(POINT Point)
{
	if (m_bCollapsed)
	{
		m_bOverlayOpen = true;
		Arrange_Window();
	}
	else if (m_bOverGame && PtInRect(&m_Fold, Point))
	{
		Return_ToGame();
		Arrange_Window();
	}
	else if (PtInRect(&m_Layout.Close, Point))
	{
		Set_Visible(false);
	}
	else if (PtInRect(&m_Layout.Input, Point))
	{
		Begin_Edit();
	}
	else if (PtInRect(&m_Layout.Mine, Point) || PtInRect(&m_Layout.All, Point))
	{
		m_View.bOnlyMine = PtInRect(&m_Layout.Mine, Point) != FALSE;
		Scroll(-m_View.iScroll);
	}
	else if (m_View.iScroll && PtInRect(&m_Layout.Latest, Point))
	{
		Scroll(-m_View.iScroll);
	}
}

void CChatWindow::Scroll(int iDelta)
{
	int iCount{};

	for (const auto& Line : m_View.Lines)
	{
		if (!m_View.bOnlyMine || Line.bMine)
		{
			++iCount;
		}
	}

	m_View.iScroll = clamp(m_View.iScroll + iDelta, 0, max(0, iCount - 1));
	InvalidateRect(m_hWindow, nullptr, FALSE);
}

void CChatWindow::Refresh_Messages(const CReplication& Replication)
{
	const auto& Messages = Replication.Get_ChatMessages();
	const auto iNext = Replication.Get_ChatRevision();
	const auto iNew = iNext > m_iRevision ? min<uint64_t>(Messages.size(), iNext - m_iRevision) : 0;

	m_iRevision = iNext;
	m_View.Lines.clear();

	const size_t iLimit = static_cast<size_t>(m_Settings.iHistoryLimit);

	// 일반은 현재 맵만 표시한다. 채널과 모집은 서버가 허용한 다른 방의 발언도 전달된다.
	for (size_t i = 0; i < Messages.size(); ++i)
	{
		const auto& Message = Messages[i];
		const auto Command = Shared::Read_ChatCommand(Message.text);

		if (Command.eScope == Shared::CHAT_SCOPE::ROOM && Message.map != m_strMap)
		{
			continue;
		}

		const bool_t bMine = Message.sender == m_strCharacter;
		wstring strLine;
		const auto Prefix = Shared::Chat_Prefix(Command.eScope);

		if (!Prefix.empty())
		{
			strLine = L"[" + CSpriteAsset::To_Wide(string(Prefix.substr(1, Prefix.size() - 2))) + L"] ";
		}

		strLine += CSpriteAsset::To_Wide("[" + Message.sender + "]  " + string(Command.strBody));
		m_View.Lines.push_back({move(strLine), bMine, Command.eScope});

		if (m_View.iScroll && i >= Messages.size() - iNew && (!m_View.bOnlyMine || bMine))
		{
			++m_View.iScroll;
		}
	}

	if (m_View.Lines.size() > iLimit)
	{
		m_View.Lines.erase(m_View.Lines.begin(), m_View.Lines.end() - iLimit);
	}

	Scroll(0);
}

void CChatWindow::Update_Status(string_view strNotice)
{
	wstring strNext;

	if (GetTickCount64() < m_iErrorUntil)
	{
		strNext = m_strError;
	}
	else if (!strNotice.empty())
	{
		strNext = CSpriteAsset::To_Wide(strNotice);
	}
	else if (m_View.bEditing)
	{
		strNext = L"Enter 전송   Esc 취소   최대 " + to_wstring(m_Settings.iMaxCharacters) + L"자";
	}
	else
	{
		strNext = L"같은 방 대화  ·  Enter 입력  ·  휠로 이전 대화";
	}

	if (m_View.strStatus != strNext)
	{
		m_View.strStatus = move(strNext);
		InvalidateRect(m_hWindow, nullptr, FALSE);
	}
}

HRESULT CChatWindow::Initialize(HWND hOwner)
{
	if (!hOwner || !m_Settings.Load() || FAILED(m_Panel.Initialize(m_Settings)))
	{
		return E_FAIL;
	}

	m_hOwner = hOwner;

	// 표준 EDIT는 GDI+의 전용 컬렉션을 볼 수 없어 이 프로세스에만 같은 TTC를 등록한다.
	error_code Error;
	auto Path = filesystem::absolute(DnfUI::DefaultPath, Error);

	if (Error || !AddFontResourceExW(Path.c_str(), FR_PRIVATE, nullptr))
	{
		return E_FAIL;
	}

	m_FontPath = move(Path);
	m_hFont = CreateFontW(-m_Settings.iFontSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
						  OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, DnfUI::DefaultFamily);
	m_hBrush = CreateSolidBrush(RGB(18, 17, 8));

	if (!m_hFont || !m_hBrush)
	{
		return E_FAIL;
	}

	WNDCLASSW Class{};
	Class.style = CS_DBLCLKS;
	Class.hInstance = g_hInstance;
	Class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	Class.lpfnWndProc = Window_Proc;
	Class.lpszClassName = L"DNFRoomChat";

	if (!RegisterClassW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
	{
		return E_FAIL;
	}

	// 소유 창을 지정하면 최소화와 종료가 게임을 따라간다. WS_CHILD는 게임 영역 밖에서 잘리므로 팝업을 쓴다.
	m_hWindow = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, L"일반 채팅", WS_POPUP | WS_CLIPCHILDREN, 0, 0,
								m_Settings.iWidth, 480, hOwner, nullptr, g_hInstance, this);

	if (!m_hWindow)
	{
		return E_FAIL;
	}

	// 한글 자모 조합과 붙여넣기는 표준 EDIT가 처리한다. UTF-16은 한 글자가 두 코드 단위일 수 있다.
	m_hEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 0, m_hWindow, nullptr, g_hInstance,
							  nullptr);

	if (!m_hEdit)
	{
		DestroyWindow(m_hWindow);
		return E_FAIL;
	}

	SendMessageW(m_hEdit, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFont), FALSE);
	SendMessageW(m_hEdit, EM_SETLIMITTEXT, 2 * m_Settings.iMaxCharacters, 0);
	Arrange_Input();

	// Chat.exe 누락 또는 실행 실패 시 위에서 준비한 같은 프로세스의 편집창을 사용한다.
	Start_Companion();

	return S_OK;
}

NS_END
