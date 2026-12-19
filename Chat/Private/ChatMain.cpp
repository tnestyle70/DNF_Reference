#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ChatLink.h"
#include "../../Core/Public/UIFont.h"

#include <windowsx.h>
#include <imm.h>
#include "Chat_Defines.h"

#pragma comment(lib, "imm32.lib")
#pragma comment(lib, "gdiplus.lib")

NS_BEGIN(Chat)

static constexpr int WIDTH = Chat::WINDOW_WIDTH;
static constexpr int LINE_HEIGHT = 16;
static constexpr int HEADER = 24;
static constexpr int TAB_WIDTH = 50;
static constexpr int MINE_X = 5 + TAB_WIDTH * 3;
static constexpr int LATEST_X = MINE_X + 58;
static constexpr COLORREF GOLD = RGB(220, 184, 111);
static constexpr COLORREF EDGE = RGB(65, 57, 41);
static constexpr COLORREF MUTED = RGB(150, 145, 131);
static constexpr COLORREF INK = RGB(243, 237, 225);
static constexpr COLORREF BLACK = RGB(2, 2, 3);
static constexpr COLORREF PANEL = RGB(9, 9, 12);

struct DESTINATION
{
	const wchar_t* pLabel;
	const wchar_t* pAudience;
	COLORREF Color;
};

static constexpr DESTINATION DESTINATIONS[]{
	{L"일반", L"같은 방", INK},
	{L"채널", L"같은 서버의 같은 채널", RGB(244, 166, 220)},
	{L"모집", L"같은 서버 전체", RGB(99, 225, 247)},
	{L"메가폰", L"같은 서버 전체 · 무료 연습 방송", RGB(255, 219, 61)}};

static constexpr const DESTINATION& Get_Destination(SCOPE eScope)
{
	return DESTINATIONS[static_cast<unsigned>(eScope)];
}

// 목록이 갱신될 때 상태 안내만 바뀌어도 revision이 증가한다. 다른 탭의 실제 문장이 바뀌었을 때만 표시한다.
struct INBOX
{
	ULONGLONG iLast{};
	bool bNew{};

	void Update(ULONGLONG iNext, bool bVisible)
	{
		if (bVisible || !iNext)
		{
			bNew = false;
		}
		else if (iNext != iLast)
		{
			bNew = true;
		}

		iLast = iNext;
	}
};

static void Fill_Box(HDC hDC, RECT Box, COLORREF Color)
{
	SetDCBrushColor(hDC, Color);
	FillRect(hDC, &Box, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

static void Draw_Frame(HDC hDC, RECT Box, COLORREF Color)
{
	SetDCBrushColor(hDC, Color);
	FrameRect(hDC, &Box, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

static void Draw_Label(HDC hDC, RECT Box, const wstring& Text, COLORREF Color, UINT iAlign = DT_LEFT)
{
	SetTextColor(hDC, Color);
	DrawTextW(hDC, Text.c_str(), -1, &Box, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS | iAlign);
}

static void Draw_Arrow(HDC hDC, int x, int y, int iDirection, COLORREF Color)
{
	for (int i = 0; i < 4; ++i)
	{
		const int iRow = y + iDirection * i;
		Fill_Box(hDC, {x - 3 + i, iRow, x + 4 - i, iRow + 1}, Color);
	}
}

struct ROW
{
	wstring Text;
	COLORREF Color;
};

// 픽셀 폭으로 줄을 나눈다. 공백이 없는 긴 한국어 문장과 UTF-16 보조 문자도 한 줄씩 스크롤한다.
static void Append_Rows(HDC hDC, vector<ROW>& Rows, const wchar_t* pText, COLORREF Color)
{
	int iLeft = lstrlenW(pText);

	while (iLeft > 0)
	{
		SIZE Size{};
		int iFit{};

		if (!GetTextExtentExPointW(hDC, pText, iLeft, WIDTH - 31, &iFit, nullptr, &Size) || iFit < 1)
		{
			return;
		}

		if (iFit < iLeft && IS_LOW_SURROGATE(pText[iFit]) && IS_HIGH_SURROGATE(pText[iFit - 1]))
		{
			--iFit;
		}

		if (iFit == 0)
		{
			return;
		}

		Rows.push_back({wstring(pText, iFit), Color});
		pText += iFit;
		iLeft -= iFit;
	}
}

// iOffset은 최신 줄부터 거슬러 올라간 줄 수다. 새 메시지를 받아도 읽고 있던 위치를 유지한다.
struct HISTORY
{
	vector<ROW> Rows;
	RECT Box{};
	int iOffset{};

	int Visible_Count() const
	{
		return std::max(1, static_cast<int>(Box.bottom - Box.top - 4) / LINE_HEIGHT);
	}

	int Max_Offset() const
	{
		return std::max(0, static_cast<int>(Rows.size()) - Visible_Count());
	}

	void Scroll(int iDelta)
	{
		iOffset = std::clamp(iOffset + iDelta, 0, Max_Offset());
	}

	// 기록 200개가 꽉 차 앞줄이 밀려도 마지막으로 읽은 줄을 새 목록에서 다시 찾는다.
	void Replace_Rows(vector<ROW>& Next)
	{
		if (iOffset)
		{
			const auto& Last = Rows[Rows.size() - iOffset - 1];
			const auto Found = std::find_if(
				Next.rbegin(),
				Next.rend(),
				[&](const ROW& Row)
				{
					return Last.Color == Row.Color && Last.Text == Row.Text;
				});

			iOffset = static_cast<int>(std::distance(Next.rbegin(), Found));
		}

		Rows.swap(Next);
		Scroll(0);
	}

	RECT Get_Thumb() const
	{
		const int y = Box.top + 13;
		const int h = std::max(1, static_cast<int>(Box.bottom - Box.top - 26));
		const int iLength = std::min(h, std::max(12, h * Visible_Count() / (Max_Offset() + Visible_Count())));
		const int iTop = y + h - iLength - (h - iLength) * iOffset / std::max(1, Max_Offset());

		return {Box.right - 10, iTop, Box.right - 1, iTop + iLength};
	}

	void Draw(HDC hDC, bool bFromTop) const
	{
		Fill_Box(hDC, Box, BLACK);
		Draw_Frame(hDC, Box, EDGE);

		const int iEnd = static_cast<int>(Rows.size()) - iOffset;
		const int iStart = std::max(0, iEnd - Visible_Count());
		int y = bFromTop ? Box.top + 2 : Box.bottom - 2 - (iEnd - iStart) * LINE_HEIGHT;

		for (int i = iStart; i < iEnd; ++i)
		{
			Draw_Label(hDC, {9, y, Box.right - 13, y + LINE_HEIGHT}, Rows[i].Text, Rows[i].Color);
			y += LINE_HEIGHT;
		}

		const COLORREF Color = Max_Offset() > 0 ? GOLD : RGB(65, 64, 61);
		Fill_Box(hDC, {Box.right - 11, Box.top + 1, Box.right - 1, Box.bottom - 1}, RGB(11, 11, 12));
		Draw_Arrow(hDC, Box.right - 6, Box.top + 8, -1, Color);
		Draw_Arrow(hDC, Box.right - 6, Box.bottom - 9, 1, Color);

		if (Max_Offset() > 0)
		{
			Fill_Box(hDC, Get_Thumb(), RGB(83, 69, 45));
			Draw_Frame(hDC, Get_Thumb(), RGB(144, 120, 73));
		}
	}
};

// 창은 대화 표시와 편집만 맡는다. 캐릭터, 전송 승인, 실제 수신 문장은 게임이 소유한다.
class CChatWindow final
{
public:
	explicit CChatWindow(Chat::LINK& Link) : m_Link(Link)
	{
	}
	CChatWindow(const CChatWindow&) = delete;
	CChatWindow& operator=(const CChatWindow&) = delete;
	~CChatWindow()
	{
		if (m_hWindow)
		{
			DestroyWindow(m_hWindow);
		}

		if (m_hTaskOwner)
		{
			DestroyWindow(m_hTaskOwner);
		}

		if (m_hFont)
		{
			DeleteObject(m_hFont);
		}

		if (!m_FontPath.empty())
		{
			RemoveFontResourceExW(m_FontPath.c_str(), FR_PRIVATE, nullptr);
		}

		if (m_hOwnerProcess)
		{
			CloseHandle(m_hOwnerProcess);
		}

		if (m_iToken)
		{
			m_pInput.reset();
			m_pFocus.reset();
			m_pNew.reset();
			Gdiplus::GdiplusShutdown(m_iToken);
		}
	}

	int Run(HINSTANCE hInstance)
	{
		m_hOwnerProcess = OpenProcess(SYNCHRONIZE, FALSE, m_Link.ownerPid);

		if (!Is_OwnerAlive() || !Create_Window(hInstance))
		{
			return 1;
		}

		Update();

		if (!m_hWindow)
		{
			return 1;
		}

		InterlockedExchange(&m_Link.ready, 1);

		MSG Message{};
		BOOL iResult{};

		while ((iResult = GetMessageW(&Message, nullptr, 0, 0)) > 0)
		{
			if (!Handle_Key(Message))
			{
				TranslateMessage(&Message);
				DispatchMessageW(&Message);
			}
		}

		return iResult < 0 ? 1 : 0;
	}

private:
	bool Is_OwnerAlive() const
	{
		DWORD iPid{};

		return m_hOwnerProcess && WaitForSingleObject(m_hOwnerProcess, 0) == WAIT_TIMEOUT &&
			   GetWindowThreadProcessId(m_Link.owner, &iPid) && iPid == m_Link.ownerPid &&
			   !InterlockedCompareExchange(&m_Link.closing, 0, 0);
	}

	void Update()
	{
		if (!Is_OwnerAlive())
		{
			DestroyWindow(m_hWindow);

			return;
		}

		// 부모가 이력을 복사하는 동안 겹친 Enter는 다음 30ms 타이머에서 다시 시도한다.
		if (m_iSubmitUntil)
		{
			Try_Submit();
		}

		const bool bOpen = Read_Link();

		if (bOpen)
		{
			m_bHidden = false;
			m_bOverlayOpen = true;
			m_iReturnKey = 0;
		}

		Follow_Owner();

		if (bOpen && IsWindowVisible(m_hWindow))
		{
			SetForegroundWindow(m_hWindow);
			Begin_Edit();
		}

		// 게임의 DirectInput에서 전송·취소 키를 새 입력으로 한 번 더 읽지 않게 한다.
		if (m_iReturnKey && !(GetAsyncKeyState(m_iReturnKey) & 0x8000))
		{
			m_iReturnKey = 0;
			SetFocus(nullptr);

			if (m_bOverlay)
			{
				m_bOverlayOpen = false;
				Follow_Owner();
			}

			if (GetForegroundWindow() == m_hWindow)
			{
				SetForegroundWindow(m_Link.owner);
			}
		}
	}

	bool Read_Link()
	{
		// 잠금 안에서는 고정 크기 값만 복사한다. EDIT 메시지와 GDI 호출은 반드시 잠금을 푼 뒤 처리한다.
		if (InterlockedCompareExchange(&m_Link.lock, 1, 0))
		{
			return false;
		}

		const bool bReset = !m_bInitialized || m_iGeneration != m_Link.generation;
		const bool bChanged = bReset || m_iRevision != m_Link.revision;
		const bool bOpen = m_iOpenId != m_Link.openId;
		m_iOpenId = m_Link.openId;

		if (bChanged)
		{
			m_bInitialized = true;
			m_iGeneration = m_Link.generation;
			m_iRevision = m_Link.revision;
			m_bEnabled = m_Link.enabled;
			m_iLimit = m_Link.maxChars;

			const auto iCount = std::clamp(m_Link.count, 0, static_cast<int>(std::size(m_Lines)));
			const auto iNotices = std::clamp(m_Link.noticeCount, 0, static_cast<int>(std::size(m_Notices)));

			if (m_bCollapsed && !bReset)
			{
				const bool bMessage =
					iCount && (!m_iCount || m_Link.lines[iCount - 1].sequence != m_Lines[m_iCount - 1].sequence);
				const bool bNotice =
					iNotices && (iNotices != m_iNoticeCount || !std::equal(
																   std::begin(m_Notices[iNotices - 1]),
																   std::end(m_Notices[iNotices - 1]),
																   std::begin(m_Link.notices[iNotices - 1])));

				m_bUnread = m_bUnread || bMessage || bNotice;
			}

			m_iCount = iCount;
			std::copy_n(m_Link.lines, m_iCount, m_Lines);
			Copy_Text(m_szCharacter, m_Link.character);
			Copy_Text(m_szStatus, m_Link.status);
			m_iNoticeCount = iNotices;

			for (int i = 0; i < m_iNoticeCount; ++i)
			{
				Copy_Text(m_Notices[i], m_Link.notices[i]);
			}
		}

		// 아직 번호를 받지 않은 초안에는 직전 요청의 응답을 적용하지 않는다.
		const bool bAck = !bReset && m_bSending && !m_iSubmitUntil && m_iSentId == m_Link.ackId;
		const bool bAccepted = bAck && m_Link.accepted;

		if (bAck)
		{
			Copy_Text(m_szError, m_Link.error);
		}

		InterlockedExchange(&m_Link.lock, 0);

		if (bReset)
		{
			m_iSubmitUntil = 0;
			m_bSending = false;
			m_iReturnKey = 0;
			m_eView = SCOPE::ROOM;
			m_bMine = false;
			m_bBroadcast = false;
			m_bUnread = false;
			m_Inbox = {};
			m_Room.iOffset = 0;
			m_Megaphone.iOffset = 0;
			m_System.iOffset = 0;
			m_System.Rows.clear();
			m_strError.clear();

			if (HIMC hIME = ImmGetContext(m_hEdit))
			{
				ImmNotifyIME(hIME, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
				ImmReleaseContext(m_hEdit, hIME);
			}

			SetWindowTextW(m_hEdit, L"");
		}

		if (bChanged)
		{
			Rebuild_Rows();
		}

		if (bAck)
		{
			m_bSending = false;

			if (bAccepted)
			{
				SetWindowTextW(m_hEdit, L"");
				(m_bBroadcast ? m_Megaphone : m_Room).iOffset = 0;
				m_iReturnKey = VK_RETURN;
			}
			else
			{
				m_strError = *m_szError ? m_szError : L"전송에 실패했습니다. 다시 시도해 주세요.";
			}
		}

		if (bChanged || bAck)
		{
			Update_Edit();
		}

		return bOpen;
	}

	template <size_t N> static void Copy_Text(wchar_t (&Dest)[N], const wchar_t (&Source)[N])
	{
		std::copy_n(Source, N - 1, Dest);
		Dest[N - 1] = L'\0';
	}

	void Rebuild_Rows()
	{
		HDC hDC = GetDC(m_hWindow);
		const auto hOld = SelectObject(hDC, m_hFont);
		vector<ROW> Notices;
		Append_Rows(hDC, Notices, m_szStatus, GOLD);

		for (int i = 0; i < m_iNoticeCount; ++i)
		{
			Append_Rows(hDC, Notices, m_Notices[i], INK);
		}

		m_System.Replace_Rows(Notices);

		vector<ROW> Rows, Broadcasts;
		ULONGLONG Last[3]{};

		for (int i = 0; i < m_iCount; ++i)
		{
			auto& Line = m_Lines[i];
			const auto iScope = static_cast<unsigned>(Line.scope);

			if (iScope >= std::size(DESTINATIONS))
			{
				continue;
			}

			Line.text[std::size(Line.text) - 1] = L'\0';

			const COLORREF Color = Get_Destination(Line.scope).Color;

			if (Line.scope == SCOPE::MEGAPHONE)
			{
				Append_Rows(hDC, Broadcasts, Line.text, Color);
			}
			else
			{
				Last[iScope] = Line.sequence;
			}

			if (m_bMine ? Line.mine : Line.scope == m_eView)
			{
				Append_Rows(hDC, Rows, Line.text, Line.mine ? RGB(126, 218, 248) : Color);
			}
		}

		SelectObject(hDC, hOld);
		ReleaseDC(m_hWindow, hDC);

		for (size_t i = 0; i < m_Inbox.size(); ++i)
		{
			m_Inbox[i].Update(Last[i], !m_bMine && m_eView == static_cast<SCOPE>(i));
		}

		m_Room.Replace_Rows(Rows);
		m_Megaphone.Replace_Rows(Broadcasts);
	}

	void Follow_Owner()
	{
		if (m_bHidden || IsIconic(m_Link.owner) || !IsWindowVisible(m_Link.owner))
		{
			if (IsWindowVisible(m_hWindow))
			{
				ShowWindow(m_hWindow, SW_HIDE);
			}

			return;
		}

		RECT Window{}, Client{};
		POINT Origin{};

		if (!GetWindowRect(m_Link.owner, &Window) || !GetClientRect(m_Link.owner, &Client) ||
			!ClientToScreen(m_Link.owner, &Origin) || Client.bottom <= 0)
		{
			return;
		}

		MONITORINFO Monitor{sizeof(MONITORINFO)};
		const auto hMonitor = m_bDocked ? MonitorFromWindow(m_Link.owner, MONITOR_DEFAULTTONEAREST)
										: MonitorFromPoint(m_Position, MONITOR_DEFAULTTONEAREST);

		if (!GetMonitorInfoW(hMonitor, &Monitor))
		{
			return;
		}

		RECT Target{};
		bool bOverlay = false;
		bool bCollapsed = false;

		if (m_bDocked)
		{
			// 해상도 변경 중에도 한글을 조합 중인 EDIT와 응답을 기다리는 초안은 접지 않는다.
			OffsetRect(&Client, Origin.x, Origin.y);

			const auto Layout = Chat::Get_DockLayout(
				Monitor,
				Window,
				Client,
				WIDTH,
				Client.bottom - Client.top,
				m_bOverlayOpen || GetFocus() == m_hEdit || m_bSending);

			Target = Layout.Area;
			bOverlay = Layout.bOverlay;
			bCollapsed = Layout.bCollapsed;
		}
		else
		{
			const auto& Work = Monitor.rcWork;
			const LONG h = std::min(Client.bottom, Work.bottom - Work.top);
			const LONG x = std::clamp(m_Position.x, Work.left, std::max(Work.left, Work.right - WIDTH));
			const LONG y = std::clamp(m_Position.y, Work.top, Work.bottom - h);
			Target = {x, y, x + WIDTH, y + h};
		}

		if (!bOverlay)
		{
			m_bOverlayOpen = false;
		}

		if (!bCollapsed)
		{
			m_bUnread = false;
		}

		if (bCollapsed != m_bCollapsed || bOverlay != m_bOverlay)
		{
			m_bOverlay = bOverlay;
			m_bCollapsed = bCollapsed;
			ShowWindow(m_hEdit, m_bCollapsed ? SW_HIDE : SW_SHOWNOACTIVATE);
			InvalidateRect(m_hWindow, nullptr, FALSE);
		}

		RECT Previous{};
		GetWindowRect(m_hWindow, &Previous);

		// 다른 프로세스와 입력 큐를 붙이지 않는다. 게임에 포커스가 돌아올 때만 겹치는 창의 순서를 맞춘다.
		const bool bGameActive = GetForegroundWindow() == m_Link.owner;
		const bool bRaise = bGameActive && !m_bGameActive;
		m_bGameActive = bGameActive;

		if (bRaise || !IsWindowVisible(m_hWindow) || !EqualRect(&Target, &Previous))
		{
			SetWindowPos(
				m_hWindow,
				HWND_TOP,
				Target.left,
				Target.top,
				Target.right - Target.left,
				Target.bottom - Target.top,
				SWP_NOACTIVATE | SWP_SHOWWINDOW | (bGameActive ? 0 : SWP_NOZORDER));
		}
	}

	void Begin_Edit()
	{
		if (m_bEnabled && !m_bSending)
		{
			if (m_bCollapsed)
			{
				m_bOverlayOpen = true;
				Follow_Owner();
			}

			SetFocus(m_hEdit);
			SendMessageW(m_hEdit, EM_SETSEL, static_cast<WPARAM>(-1), -1);
		}
	}

	void Update_Edit()
	{
		if (!m_bEnabled && GetFocus() == m_hEdit)
		{
			SetFocus(m_hWindow);
		}

		// 수신 목록만 갱신된 프레임에는 조합 중인 입력란의 상태를 건드리지 않는다.
		const bool bReadOnly = !m_bEnabled || m_bSending;

		if (bReadOnly != ((GetWindowLongPtrW(m_hEdit, GWL_STYLE) & ES_READONLY) != 0))
		{
			SendMessageW(m_hEdit, EM_SETREADONLY, bReadOnly, 0);
		}

		EnableWindow(m_hEdit, m_bEnabled);
		InvalidateRect(m_hWindow, nullptr, FALSE);
	}

	bool Handle_Key(const MSG& Message)
	{
		if ((Message.hwnd != m_hEdit && Message.hwnd != m_hWindow) || Message.message != WM_KEYDOWN)
		{
			return false;
		}

		const auto iKey = Message.wParam;

		if (iKey == VK_PRIOR || iKey == VK_NEXT)
		{
			m_Room.Scroll(m_Room.Visible_Count() * (iKey == VK_PRIOR ? 1 : -1));
			InvalidateRect(m_hWindow, &m_Room.Box, FALSE);

			return true;
		}

		if (iKey != VK_RETURN && iKey != VK_ESCAPE)
		{
			return false;
		}

		if (Message.lParam & (1L << 30))
		{
			return true;
		}

		// 조합 중인 마지막 자모의 확정과 취소는 표준 EDIT와 입력기에 맡긴다.
		if (HIMC hIME = ImmGetContext(m_hEdit))
		{
			const bool bComposing = ImmGetCompositionStringW(hIME, GCS_COMPSTR, nullptr, 0) > 0;
			ImmReleaseContext(m_hEdit, hIME);

			if (bComposing)
			{
				return false;
			}
		}

		if (iKey == VK_ESCAPE)
		{
			m_iReturnKey = VK_ESCAPE;
		}
		else if (GetFocus() != m_hEdit)
		{
			Begin_Edit();
		}
		else
		{
			Submit();
		}

		return true;
	}

	SCOPE Get_SendScope() const
	{
		// 위쪽 메가폰은 아래 목록을 유지한 채 전송 대상만 바꾼다. 내 대화에서 보내는 문장은 같은 방에만 간다.
		return m_bBroadcast ? SCOPE::MEGAPHONE : m_bMine ? SCOPE::ROOM : m_eView;
	}

	void Select_Tab(SCOPE eScope, bool bMine = false)
	{
		if (m_bSending)
		{
			return;
		}

		m_bBroadcast = eScope == SCOPE::MEGAPHONE;

		if (m_bBroadcast)
		{
			m_Megaphone.iOffset = 0;
		}
		else
		{
			m_eView = eScope;
			m_bMine = bMine;
			m_Room.iOffset = 0;
			Rebuild_Rows();
		}

		Begin_Edit();
	}

	void Submit()
	{
		if (m_bSending || !m_bEnabled)
		{
			return;
		}

		decltype(Chat::LINK::draft) Text{};

		if (GetWindowTextLengthW(m_hEdit) >= static_cast<int>(std::size(Text)))
		{
			m_strError = L"입력한 문장이 너무 깁니다. 길이를 줄여 주세요.";
			InvalidateRect(m_hWindow, nullptr, FALSE);

			return;
		}

		const int iLength = GetWindowTextW(m_hEdit, Text, static_cast<int>(std::size(Text)));

		if (std::all_of(
				Text,
				Text + iLength,
				[](wchar_t ch)
				{
					return std::iswspace(ch) != 0;
				}))
		{
			m_iReturnKey = VK_RETURN;

			return;
		}

		const auto iCount = std::count_if(
			Text,
			Text + iLength,
			[](wchar_t ch)
			{
				return !IS_LOW_SURROGATE(ch);
			});

		if (iCount > m_iLimit ||
			!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, Text, iLength, nullptr, 0, nullptr, nullptr))
		{
			m_strError = L"최대 " + std::to_wstring(m_iLimit) + L"자까지 입력해 주세요.";
		}
		else
		{
			// EDIT와 탭은 발행 전부터 응답까지 잠근다. 반복 Enter는 새 요청을 만들지 않는다.
			Copy_Text(m_szDraft, Text);
			m_bSending = true;
			m_iSubmitUntil = GetTickCount64() + 500;
			m_strError.clear();
			Try_Submit();
		}

		Update_Edit();
	}

	void Try_Submit()
	{
		if (GetTickCount64() < m_iSubmitUntil && !m_iReturnKey && !m_bHidden && IsWindowVisible(m_hWindow) &&
			GetFocus() == m_hEdit)
		{
			if (InterlockedCompareExchange(&m_Link.lock, 1, 0))
			{
				return;
			}

			const bool bReady = m_Link.enabled && m_Link.generation == m_iGeneration && m_Link.sendId == m_Link.ackId &&
								!InterlockedCompareExchange(&m_Link.closing, 0, 0);

			if (bReady)
			{
				Copy_Text(m_Link.draft, m_szDraft);
				m_Link.sendGeneration = m_iGeneration;
				m_Link.sendScope = Get_SendScope();
				m_iSentId = ++m_Link.sendId;
				m_iSubmitUntil = 0;
			}

			InterlockedExchange(&m_Link.lock, 0);

			if (bReady)
			{
				return;
			}
		}

		// 지연 중 창을 닫거나 방·포커스가 바뀌었으면 나중에 몰래 보내지 않는다. 입력란은 그대로 둔다.
		m_iSubmitUntil = 0;
		m_bSending = false;
		m_strError = L"전송하지 못했습니다. 다시 시도해 주세요.";
		Update_Edit();
	}

	void Arrange_Panels(int h)
	{
		m_iHeight = h;

		if (m_bCollapsed)
		{
			// 접기 전의 세 목록과 스크롤 위치를 그대로 둔다.
			return;
		}

		const int iSection = std::clamp((h - 119) / 2, 55, 96);
		m_System.Box = {5, 34, WIDTH - 6, 8 + iSection};
		m_Megaphone.Box = {5, 34 + iSection, WIDTH - 6, 8 + iSection * 2};
		m_Room.Box = {5, 34 + iSection * 2, WIDTH - 6, h - 53};
		m_System.Scroll(0);
		m_Megaphone.Scroll(0);
		m_Room.Scroll(0);
		m_Send = {WIDTH - 54, h - 30, WIDTH - 6, h - 6};

		if (m_hEdit)
		{
			MoveWindow(m_hEdit, 62, h - 26, WIDTH - 126, 17, TRUE);
		}
	}

	void Draw_Tab(HDC hDC, int x, int y, int w, const wchar_t* pText, bool bSelected, COLORREF Color) const
	{
		const int iBottom = y + HEADER;

		if (bSelected)
		{
			// 1픽셀 선과 작은 삼각형이 본문 위에서 선택한 구획을 가리킨다.
			for (int i = 0; i < w; ++i)
			{
				const int t = std::min(i, w - i) * 2;
				Fill_Box(hDC, {x + i, y + 1, x + i + 1, iBottom - 1}, RGB(9 + t, 9 + t / 2, 12 + t / 5));
			}

			Fill_Box(hDC, {x, iBottom - 1, x + w, iBottom}, GOLD);
			Draw_Arrow(hDC, x + w / 2, iBottom, 1, GOLD);
		}

		Draw_Label(hDC, {x, y, x + w, iBottom}, pText, Color, DT_CENTER);
	}

	int Find_Unread() const
	{
		for (int i = 0; i < static_cast<int>(m_Inbox.size()); ++i)
		{
			if (m_Inbox[i].bNew)
			{
				return i;
			}
		}

		return -1;
	}

	static bool Draw_Image(HDC hDC, Gdiplus::Bitmap* pImage, RECT Box, bool bCenter = false)
	{
		if (!pImage)
		{
			return false;
		}

		Gdiplus::Graphics Canvas(hDC);
		const Gdiplus::Rect Target(Box.left, Box.top, Box.right - Box.left, Box.bottom - Box.top);
		const int w = static_cast<int>(pImage->GetWidth());
		const int iSourceWidth = bCenter ? std::min(w, Target.Width) : w;

		return Canvas.DrawImage(
				   pImage,
				   Target,
				   (w - iSourceWidth) / 2,
				   0,
				   iSourceWidth,
				   static_cast<int>(pImage->GetHeight()),
				   Gdiplus::UnitPixel) == Gdiplus::Ok;
	}

	void Draw_Panel(HDC hDC) const
	{
		RECT Panel{};
		GetClientRect(m_hWindow, &Panel);
		Fill_Box(hDC, Panel, PANEL);
		Draw_Frame(hDC, Panel, RGB(76, 61, 39));
		SetBkMode(hDC, TRANSPARENT);

		const auto hOld = SelectObject(hDC, m_hFont);

		if (m_bCollapsed)
		{
			Draw_Frame(hDC, Panel, GOLD);
			Draw_Label(hDC, Panel, L"채팅 · 공지  ▼", GOLD, DT_CENTER);

			if (m_bUnread)
			{
				Fill_Box(hDC, {6, 6, 11, 11}, RGB(255, 100, 59));
			}

			SelectObject(hDC, hOld);

			return;
		}

		m_System.Draw(hDC, true);
		m_Megaphone.Draw(hDC, false);
		m_Room.Draw(hDC, false);

		for (const auto* pHistory : {&m_System, &m_Megaphone, &m_Room})
		{
			const int y = pHistory->Box.top - 3;
			Fill_Box(hDC, {5, y, WIDTH - 6, y + 1}, RGB(101, 81, 49));
		}

		for (int x = WIDTH / 2 - 8; x <= WIDTH / 2 + 8; x += 4)
		{
			Fill_Box(hDC, {x, 4, x + 2, 6}, EDGE);
		}

		Draw_Tab(hDC, 5, 8, 55, L"시스템", true, RGB(243, 208, 152));
		Draw_Label(hDC, m_Dock, m_bOverlay ? L"접기" : L"붙이기", m_bDocked && !m_bOverlay ? MUTED : GOLD, DT_CENTER);
		Draw_Label(hDC, m_Hide, L"×", GOLD, DT_CENTER);

		const auto& Broadcast = Get_Destination(SCOPE::MEGAPHONE);
		Draw_Tab(hDC, 5, m_System.Box.bottom, 55, Broadcast.pLabel, m_bBroadcast, Broadcast.Color);
		Draw_Label(
			hDC,
			{67, m_System.Box.bottom, WIDTH - 12, m_System.Box.bottom + HEADER},
			Broadcast.pAudience,
			m_bBroadcast ? GOLD : MUTED,
			DT_RIGHT);

		const int y = m_Megaphone.Box.bottom;

		for (int i = 0; i < static_cast<int>(m_Inbox.size()); ++i)
		{
			const auto eScope = static_cast<SCOPE>(i);
			const auto& Tab = Get_Destination(eScope);
			const int x = 5 + i * TAB_WIDTH;
			Draw_Tab(hDC, x, y, TAB_WIDTH, Tab.pLabel, !m_bMine && !m_bBroadcast && m_eView == eScope, Tab.Color);
			Fill_Box(hDC, {x + TAB_WIDTH, y + 5, x + TAB_WIDTH + 1, y + HEADER - 5}, EDGE);

			if (m_Inbox[i].bNew)
			{
				Fill_Box(hDC, {x + TAB_WIDTH - 9, y + 5, x + TAB_WIDTH - 4, y + 10}, RGB(255, 100, 59));
			}
		}

		Draw_Tab(hDC, MINE_X, y, LATEST_X - MINE_X, L"내 대화", m_bMine && !m_bBroadcast, INK);

		const RECT Latest{LATEST_X, y + 3, WIDTH - 6, y + 21};

		if (m_Room.iOffset)
		{
			Draw_Label(hDC, Latest, L"최신 ↓", GOLD, DT_CENTER);
		}
		else if (Find_Unread() >= 0 && !Draw_Image(hDC, m_pNew.get(), Latest, true))
		{
			Draw_Label(hDC, Latest, L"새 메시지", GOLD, DT_CENTER);
		}

		const auto& Destination = Get_Destination(Get_SendScope());
		wstring strHint;

		if (!m_strError.empty())
		{
			strHint = m_strError;
		}
		else if (!m_bEnabled)
		{
			strHint = *m_szCharacter ? L"현재 화면에서는 입력할 수 없습니다." : L"캐릭터 입장 후 대화할 수 있습니다.";
		}
		else if (m_bSending)
		{
			strHint = L"전송 확인 중…";
		}
		else
		{
			strHint = wstring(Destination.pAudience) + L"  ·  " + m_szCharacter;
		}

		Draw_Label(
			hDC,
			{9, m_iHeight - 53, WIDTH - 8, m_iHeight - 31},
			strHint,
			m_strError.empty() ? MUTED : RGB(255, 127, 91));

		const bool bInput = m_bEnabled && !m_bSending;
		const RECT Input{5, m_Send.top, m_Send.left - 4, m_Send.bottom};
		Fill_Box(hDC, Input, BLACK);

		const bool bFocused = GetFocus() == m_hEdit;

		if (!Draw_Image(hDC, bFocused ? m_pFocus.get() : m_pInput.get(), Input))
		{
			Draw_Frame(hDC, Input, bFocused ? GOLD : EDGE);
		}

		Draw_Label(hDC, {6, Input.top, 56, Input.bottom}, Destination.pLabel, Destination.Color, DT_CENTER);
		Fill_Box(hDC, {56, Input.top + 5, 57, Input.bottom - 5}, EDGE);
		Fill_Box(hDC, m_Send, bInput ? RGB(57, 39, 20) : PANEL);
		Draw_Frame(hDC, m_Send, bInput ? RGB(143, 108, 56) : EDGE);
		Draw_Label(hDC, m_Send, L"전송", bInput ? GOLD : MUTED, DT_CENTER);
		SelectObject(hDC, hOld);
	}

	void Paint()
	{
		PAINTSTRUCT Paint{};
		HDC hDC = BeginPaint(m_hWindow, &Paint);
		HDC hBuffer = CreateCompatibleDC(hDC);
		HBITMAP hBitmap = CreateCompatibleBitmap(hDC, WIDTH, m_iHeight);

		if (hBuffer && hBitmap)
		{
			const auto hOld = SelectObject(hBuffer, hBitmap);
			Draw_Panel(hBuffer);
			BitBlt(hDC, 0, 0, WIDTH, m_iHeight, hBuffer, 0, 0, SRCCOPY);
			SelectObject(hBuffer, hOld);
		}
		else
		{
			Draw_Panel(hDC);
		}

		DeleteObject(hBitmap);
		DeleteDC(hBuffer);
		EndPaint(m_hWindow, &Paint);
	}

	HISTORY& Get_History(POINT Point)
	{
		if (PtInRect(&m_System.Box, Point))
		{
			return m_System;
		}

		return PtInRect(&m_Megaphone.Box, Point) ? m_Megaphone : m_Room;
	}

	void Click(POINT Point)
	{
		if (m_bCollapsed)
		{
			m_bOverlayOpen = true;
			Follow_Owner();
		}
		else if (m_bOverlay && PtInRect(&m_Dock, Point))
		{
			m_bOverlayOpen = false;
			SetFocus(nullptr);
			Follow_Owner();
			SetForegroundWindow(m_Link.owner);
		}
		else if (PtInRect(&m_Dock, Point))
		{
			m_bDocked = true;
			Follow_Owner();
		}
		else if (PtInRect(&m_Hide, Point))
		{
			PostMessageW(m_hWindow, WM_CLOSE, 0, 0);
		}
		else if (Point.y < m_System.Box.top)
		{
			m_bDragging = true;
			m_Grab = Point;
			SetCapture(m_hWindow);
		}
		else if (PtInRect(&m_Send, Point))
		{
			Begin_Edit();
			Submit();
		}
		else if (Point.y >= m_Send.top)
		{
			Begin_Edit();
		}
		else if (Point.y >= m_System.Box.bottom && Point.y < m_Megaphone.Box.top)
		{
			Select_Tab(SCOPE::MEGAPHONE);
		}
		else if (Point.y >= m_Megaphone.Box.bottom && Point.y < m_Room.Box.top)
		{
			if (Point.x >= 5 && Point.x < MINE_X)
			{
				Select_Tab(static_cast<SCOPE>((Point.x - 5) / TAB_WIDTH));
			}
			else if (Point.x >= MINE_X && Point.x < LATEST_X)
			{
				Select_Tab(SCOPE::ROOM, true);
			}
			else if (Point.x >= LATEST_X && m_Room.iOffset)
			{
				m_Room.iOffset = 0;
			}
			else if (Point.x >= LATEST_X && Find_Unread() >= 0)
			{
				Select_Tab(static_cast<SCOPE>(Find_Unread()));
			}
		}
		else
		{
			auto& History = Get_History(Point);

			if (PtInRect(&History.Box, Point) && Point.x >= History.Box.right - 12 && History.Max_Offset())
			{
				const RECT Thumb = History.Get_Thumb();

				if (PtInRect(&Thumb, Point))
				{
					m_pScrolling = &History;
					m_Grab.y = Point.y - Thumb.top;
					SetCapture(m_hWindow);
				}
				else
				{
					const int iRows = Point.y < History.Box.top + 13 || Point.y >= History.Box.bottom - 13
										  ? 1
										  : History.Visible_Count();

					History.Scroll(Point.y < Thumb.top ? iRows : -iRows);
				}
			}
		}

		InvalidateRect(m_hWindow, nullptr, FALSE);
	}

	void Drag(POINT Point)
	{
		if (m_bDragging)
		{
			ClientToScreen(m_hWindow, &Point);
			m_Position = {Point.x - m_Grab.x, Point.y - m_Grab.y};
			m_bDocked = false;
			Follow_Owner();
			InvalidateRect(m_hWindow, nullptr, FALSE);
		}
		else if (m_pScrolling)
		{
			const auto& Box = m_pScrolling->Box;
			const auto Thumb = m_pScrolling->Get_Thumb();
			const int iTrack = Box.bottom - Box.top - 26 - (Thumb.bottom - Thumb.top);

			if (iTrack > 0)
			{
				const int iDistance = std::clamp(static_cast<int>(Point.y - m_Grab.y - Box.top - 13), 0, iTrack);
				m_pScrolling->iOffset = MulDiv(iTrack - iDistance, m_pScrolling->Max_Offset(), iTrack);
				InvalidateRect(m_hWindow, nullptr, FALSE);
			}
		}
	}

	LRESULT Handle_Message(UINT iMessage, WPARAM wParam, LPARAM lParam)
	{
		const POINT Point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};

		switch (iMessage)
		{
		case WM_TIMER:
			Update();
			return 0;
		case WM_SIZE:
			Arrange_Panels(HIWORD(lParam));
			InvalidateRect(m_hWindow, nullptr, FALSE);
			return 0;
		case WM_PRINTCLIENT:
			Draw_Panel(reinterpret_cast<HDC>(wParam));
			return 0;
		case WM_PAINT:
			Paint();
			return 0;
		case WM_ERASEBKGND:
			return 1;
		case WM_CTLCOLOREDIT:
		case WM_CTLCOLORSTATIC:
		{
			HDC hDC = reinterpret_cast<HDC>(wParam);
			SetTextColor(hDC, INK);
			SetBkColor(hDC, BLACK);
			SetDCBrushColor(hDC, BLACK);

			return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
		}
		case WM_COMMAND:
			if (reinterpret_cast<HWND>(lParam) == m_hEdit)
			{
				if (HIWORD(wParam) == EN_CHANGE)
				{
					m_strError.clear();
				}

				if (HIWORD(wParam) == EN_SETFOCUS || HIWORD(wParam) == EN_KILLFOCUS)
				{
					InterlockedExchange(&m_Link.focused, HIWORD(wParam) == EN_SETFOCUS ? 1 : 0);
				}

				InvalidateRect(m_hWindow, nullptr, FALSE);
			}
			return 0;
		case WM_MOUSEWHEEL:
		{
			if (m_bCollapsed)
			{
				return 0;
			}

			POINT Local = Point;
			ScreenToClient(m_hWindow, &Local);

			auto& History = Get_History(Local);
			m_iWheel += GET_WHEEL_DELTA_WPARAM(wParam);
			History.Scroll((m_iWheel / WHEEL_DELTA) * 3);
			m_iWheel %= WHEEL_DELTA;
			InvalidateRect(m_hWindow, nullptr, FALSE);

			return 0;
		}
		case WM_LBUTTONDOWN:
			Click(Point);
			return 0;
		case WM_LBUTTONDBLCLK:
			if (Point.y < m_System.Box.top)
			{
				m_bDocked = true;
				Follow_Owner();
				InvalidateRect(m_hWindow, nullptr, FALSE);
			}
			return 0;
		case WM_MOUSEMOVE:
			Drag(Point);
			return 0;
		case WM_LBUTTONUP:
			if (GetCapture() == m_hWindow)
			{
				ReleaseCapture();
			}
			return 0;
		case WM_CAPTURECHANGED:
			m_bDragging = false;
			m_pScrolling = nullptr;
			return 0;
		case WM_CLOSE:
			// 사용자가 숨겼을 때에는 프로세스를 유지한다. 게임의 다음 열기 요청으로 초안까지 복원한다.
			m_bHidden = true;
			Follow_Owner();
			if (Is_OwnerAlive())
			{
				SetForegroundWindow(m_Link.owner);
			}
			return 0;
		case WM_DESTROY:
			KillTimer(m_hWindow, 1);
			InterlockedExchange(&m_Link.focused, 0);
			PostQuitMessage(0);
			return 0;
		case WM_NCDESTROY:
		{
			const HWND hWindow = m_hWindow;
			m_hWindow = nullptr;

			return DefWindowProcW(hWindow, iMessage, wParam, lParam);
		}
		}

		return DefWindowProcW(m_hWindow, iMessage, wParam, lParam);
	}

	static LRESULT CALLBACK Window_Proc(HWND hWindow, UINT iMessage, WPARAM wParam, LPARAM lParam)
	{
		auto* pWindow = reinterpret_cast<CChatWindow*>(GetWindowLongPtrW(hWindow, GWLP_USERDATA));

		if (iMessage == WM_NCCREATE)
		{
			pWindow = static_cast<CChatWindow*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
			pWindow->m_hWindow = hWindow;
			SetWindowLongPtrW(hWindow, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pWindow));
		}

		return pWindow ? pWindow->Handle_Message(iMessage, wParam, lParam)
					   : DefWindowProcW(hWindow, iMessage, wParam, lParam);
	}

private:
	Chat::LINK& m_Link;
	HANDLE m_hOwnerProcess{};
	HWND m_hTaskOwner{};
	HWND m_hWindow{}, m_hEdit{};
	HFONT m_hFont{};
	std::filesystem::path m_FontPath;
	ULONG_PTR m_iToken{};
	std::unique_ptr<Gdiplus::Bitmap> m_pInput, m_pFocus, m_pNew;
	unsigned m_iGeneration{}, m_iRevision{}, m_iOpenId{}, m_iSentId{};
	ULONGLONG m_iSubmitUntil{};
	decltype(Chat::LINK::draft) m_szDraft{};
	SCOPE m_eView{SCOPE::ROOM};
	array<INBOX, 3> m_Inbox{};
	bool m_bInitialized{}, m_bEnabled{}, m_bSending{}, m_bMine{}, m_bBroadcast{};
	bool m_bHidden{}, m_bGameActive{}, m_bDocked{true}, m_bDragging{};
	bool m_bOverlay{}, m_bOverlayOpen{}, m_bCollapsed{}, m_bUnread{};
	int m_iLimit{}, m_iCount{}, m_iHeight{}, m_iWheel{}, m_iReturnKey{};
	decltype(Chat::LINK::lines) m_Lines{};
	decltype(Chat::LINK::character) m_szCharacter{};
	decltype(Chat::LINK::status) m_szStatus{};
	decltype(Chat::LINK::error) m_szError{};
	int m_iNoticeCount{};
	decltype(Chat::LINK::notices) m_Notices{};
	wstring m_strError;
	HISTORY m_System, m_Megaphone, m_Room;
	HISTORY* m_pScrolling{};
	RECT m_Dock{WIDTH - 74, 8, WIDTH - 27, 32};
	RECT m_Hide{WIDTH - 27, 8, WIDTH - 4, 32};
	RECT m_Send{};
	POINT m_Grab{}, m_Position{};

private:
	static std::unique_ptr<Gdiplus::Bitmap> Load_Image(const wchar_t* pName)
	{
		const wstring Path = wstring(L"Resource/UI/Chat/") + pName + L".png";
		auto pImage = std::make_unique<Gdiplus::Bitmap>(Path.c_str());

		if (pImage->GetLastStatus() != Gdiplus::Ok)
		{
			return {};
		}

		return pImage;
	}

	bool Create_Window(HINSTANCE hInstance)
	{
		Gdiplus::GdiplusStartupInput Startup;

		if (Gdiplus::GdiplusStartup(&m_iToken, &Startup, nullptr) == Gdiplus::Ok)
		{
			m_pInput = Load_Image(L"input");
			m_pFocus = Load_Image(L"input-focus");
			m_pNew = Load_Image(L"new-message");
		}

		WNDCLASSW Class{};
		Class.hInstance = hInstance;
		Class.lpszClassName = L"DNF_Chat";
		Class.style = CS_DBLCLKS;
		Class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
		Class.lpfnWndProc = Window_Proc;

		if (!RegisterClassW(&Class))
		{
			return false;
		}

		// OBS는 도구 창을 캡처 목록에서 제외한다. 같은 스레드의 숨은 소유 창으로 작업 표시줄만 감춘다.
		m_hTaskOwner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hInstance, nullptr);

		if (!m_hTaskOwner || !CreateWindowExW(
								 0,
								 Class.lpszClassName,
								 L"DNF 채팅",
								 WS_POPUP | WS_CLIPCHILDREN,
								 0,
								 0,
								 WIDTH,
								 720,
								 m_hTaskOwner,
								 nullptr,
								 hInstance,
								 this))
		{
			return false;
		}

		// Client의 전용 글꼴은 이 프로세스에 상속되지 않는다. 이력 측정과 EDIT에 같은 HFONT를 쓴다.
		std::error_code Error;
		auto Path = std::filesystem::absolute(DnfUI::DefaultPath, Error);

		if (Error || !AddFontResourceExW(Path.c_str(), FR_PRIVATE, nullptr))
		{
			return false;
		}

		m_FontPath = std::move(Path);
		m_hFont = CreateFontW(
			-12,
			0,
			0,
			0,
			FW_NORMAL,
			FALSE,
			FALSE,
			FALSE,
			DEFAULT_CHARSET,
			OUT_TT_PRECIS,
			CLIP_DEFAULT_PRECIS,
			CLEARTYPE_QUALITY,
			DEFAULT_PITCH,
			DnfUI::DefaultFamily);
		m_hEdit = CreateWindowExW(
			0,
			L"EDIT",
			L"",
			WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL | ES_READONLY,
			0,
			0,
			0,
			0,
			m_hWindow,
			nullptr,
			hInstance,
			nullptr);

		if (!m_hEdit || !m_hFont)
		{
			return false;
		}

		SendMessageW(m_hEdit, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFont), FALSE);
		SendMessageW(m_hEdit, EM_SETLIMITTEXT, std::size(m_Link.draft) - 1, 0);
		Arrange_Panels(720);

		return SetTimer(m_hWindow, 1, 30, nullptr) != 0;
	}
};

static HANDLE Parse_Handle(const wchar_t* pText)
{
	UINT_PTR iValue{};

	for (; *pText; ++pText)
	{
		if (*pText < L'0' || *pText > L'9')
		{
			return nullptr;
		}

		const UINT_PTR iDigit = *pText - L'0';

		if (iValue > (std::numeric_limits<UINT_PTR>::max() - iDigit) / 10)
		{
			return nullptr;
		}

		iValue = iValue * 10 + iDigit;
	}

	return reinterpret_cast<HANDLE>(iValue);
}

NS_END

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR pCommand, int)
{
	const HANDLE hMapping = Chat::Parse_Handle(pCommand);

	if (!hMapping || hMapping == INVALID_HANDLE_VALUE)
	{
		return 1;
	}

	auto* pLink =
		static_cast<Chat::LINK*>(MapViewOfFile(hMapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(Chat::LINK)));

	CloseHandle(hMapping);

	if (!pLink)
	{
		return 1;
	}

	// 다른 버전이 섞였으면 공유 구조체에 쓰지 않고 게임 내부 채팅창으로 복귀한다.
	if (pLink->version != Chat::LINK_VERSION || pLink->bytes != sizeof(Chat::LINK))
	{
		UnmapViewOfFile(pLink);

		return 1;
	}

	// 창 크기와 모니터 작업 영역을 실제 화면 픽셀로 맞춘다. 게임 쪽의 DPI를 다시 곱하지 않는다.
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	const int iResult = std::make_unique<Chat::CChatWindow>(*pLink)->Run(hInstance);
	UnmapViewOfFile(pLink);

	return iResult;
}
