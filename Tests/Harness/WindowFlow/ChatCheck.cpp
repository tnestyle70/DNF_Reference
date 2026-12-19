#include "WindowFlowFixture.h"
#include "ChatWindow.h"
#include "ChatLink.h"
#include "LevelWorld.h"
#include "UIInputRouter.h"

#include "../../Test_Defines.h"

using namespace Client;

#define CHECK_CHAT(expr)                                                                                               \
	do                                                                                                                 \
	{                                                                                                                  \
		if (!(expr))                                                                                                   \
		{                                                                                                              \
			std::printf("Chat failure line %d: %s\n", __LINE__, #expr);                                                \
			return false;                                                                                              \
		}                                                                                                              \
	} while (false)

bool CWindowFlowFixture::Check_ChatLayout()
{
	// 창을 만들지 않고도 글꼴 파일 로드와 실제 대화의 줄바꿈·출력을 확인한다.
	CHAT_SETTINGS settings;
	CChatPanel panel;
	CHECK_CHAT(settings.Load() && SUCCEEDED(panel.Initialize(settings)));

	wchar_t folder[MAX_PATH]{};
	const auto length = GetEnvironmentVariableW(L"WINDOWFLOW_SCREENSHOTS", folder, MAX_PATH);

	if (length && length < MAX_PATH)
	{
		CHAT_VIEW view;
		view.Lines = {{L"[검귀]  마을에서 만나요", false}, {L"[winter77]  CH.73  베누스 대기실", true}};
		view.strStatus = L"같은 방 대화  ·  Enter 입력  ·  휠로 이전 대화";

		const auto path = std::filesystem::path(folder) / L"chat-panel.png";
		CHECK_CHAT(panel.Save_Preview(path.c_str(), settings.iWidth, 420, view));
	}

	// 실제 모니터나 창을 바꾸지 않고 보조 모니터의 음수 원점과 작업 표시줄 영역까지 확인한다.
	{
		const MONITORINFO Monitor{sizeof(MONITORINFO), {-2560, 0, 0, 1600}, {-2560, 0, 0, 1552}, 0};
		const auto Dock = [&](const RECT& Frame, const RECT& Client, bool bExpand)
		{
			return Chat::Get_DockLayout(
				Monitor,
				Frame,
				Client,
				Chat::WINDOW_WIDTH,
				Client.bottom - Client.top,
				bExpand);
		};
		const auto Right = Dock({-2180, 100, -580, 1040}, {-2172, 132, -588, 1032}, false);
		CHECK_CHAT(!Right.bOverlay && Right.Area.left == -580 && Right.Area.top == 132);

		const auto Left = Dock({-1650, 100, -50, 1040}, {-1642, 132, -58, 1032}, false);
		CHECK_CHAT(!Left.bOverlay && Left.Area.right == -1650 && Left.Area.left >= Monitor.rcWork.left);

		const auto Folded = Dock(Monitor.rcMonitor, Monitor.rcMonitor, false);
		CHECK_CHAT(Folded.bOverlay && Folded.bCollapsed && Folded.Area.right == -8 && Folded.Area.bottom <= 80);
		CHECK_CHAT(Folded.Area.right - Folded.Area.left == 112 && Folded.Area.bottom - Folded.Area.top == 28);

		const auto Expanded = Dock(Monitor.rcMonitor, Monitor.rcMonitor, true);
		CHECK_CHAT(Expanded.bOverlay && !Expanded.bCollapsed && Expanded.Area.right == -8);
		CHECK_CHAT(
			Expanded.Area.right - Expanded.Area.left == Chat::WINDOW_WIDTH &&
			Expanded.Area.bottom <= Monitor.rcMonitor.bottom);

		const RECT Wide{-2560, 32, 0, 1472};
		const auto Header = Dock(Wide, Wide, false);
		CHECK_CHAT(Header.bCollapsed && Header.Area.right < Wide.left + 1088 * 2 && Header.Area.top >= Wide.top);
	}

	return true;
}

bool CWindowFlowFixture::Check_Chat(CLevelWorld& Field, CNetworkManager& Peer)
{
	// 검사 프로세스가 소유한 창과 자식 PID만 대상으로 한다. 테스트 DB는 메모리에만 존재한다.
	const auto PreviousDpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	g_hInstance = GetModuleHandleW(nullptr);

	const auto hOwner = CreateWindowExW(
		WS_EX_TOOLWINDOW,
		L"STATIC",
		L"Chat test",
		WS_POPUP,
		5,
		5,
		32,
		720,
		nullptr,
		nullptr,
		g_hInstance,
		nullptr);

	CHECK_CHAT(hOwner);

	const std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)> Owner(hOwner, DestroyWindow);
	ShowWindow(hOwner, SW_SHOWNOACTIVATE);

	CChatWindow Window;
	CHECK_CHAT(SUCCEEDED(Window.Initialize(hOwner)));
	CHECK_CHAT(Window.m_hChatProcess && Window.m_pLink && Window.m_iChatPid != GetCurrentProcessId());

	const auto& Mine = CNetworkManager::Get().Get_Replication();
	const auto& Other = Peer.Get_Replication();
	auto Wait = [&](auto Ready)
	{
		const auto iUntil = GetTickCount64() + 5000;

		do
		{
			MSG Message{};

			while (PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE))
			{
				TranslateMessage(&Message);
				DispatchMessageW(&Message);
			}

			Peer.Tick();
			Frame(Field);
			Window.Update();

			if (!Window.m_pLink)
			{
				return false;
			}

			if (Ready())
			{
				return true;
			}

			Sleep(5);
		} while (GetTickCount64() < iUntil);

		return false;
	};

	CHECK_CHAT(Wait(
		[&]
		{
			return InterlockedCompareExchange(&Window.m_pLink->ready, 0, 0) && Window.m_bInField;
		}));

	HWND hChat{};
	DWORD iPid{};

	while ((hChat = FindWindowExW(nullptr, hChat, L"DNF_Chat", nullptr)) != nullptr)
	{
		GetWindowThreadProcessId(hChat, &iPid);

		if (iPid == Window.m_iChatPid)
		{
			break;
		}
	}

	CHECK_CHAT(hChat && IsWindowVisible(hChat));

	// OBS 윈도우 캡처 목록에 표시되는 독립 창이어야 한다.
	CHECK_CHAT(!(GetWindowLongPtrW(hChat, GWL_EXSTYLE) & WS_EX_TOOLWINDOW));
	CHECK_CHAT(!(GetWindowLongPtrW(hChat, GWL_STYLE) & WS_CHILD));
	const auto hTaskOwner = GetWindow(hChat, GW_OWNER);
	CHECK_CHAT(hTaskOwner && !IsWindowVisible(hTaskOwner));
	CHECK_CHAT(GetWindowThreadProcessId(hTaskOwner, nullptr) == GetWindowThreadProcessId(hChat, nullptr));

	RECT r{};
	GetClientRect(hChat, &r);
	CHECK_CHAT(r.right == Chat::WINDOW_WIDTH && r.bottom >= 311);

	const auto hEdit = FindWindowExW(hChat, nullptr, L"EDIT", nullptr);
	CHECK_CHAT(hEdit);

	const auto IsReadOnly = [&]
	{
		return (GetWindowLongPtrW(hEdit, GWL_STYLE) & ES_READONLY) != 0;
	};
	const auto Open = [&]
	{
		return Window.Handle_Message(MSG{hOwner, WM_KEYDOWN, VK_RETURN, 1}) &&
			   Wait(
				   [&]
				   {
					   return IsWindowVisible(hChat) && IsWindowEnabled(hEdit) && !IsReadOnly() &&
							  InterlockedCompareExchange(&Window.m_pLink->focused, 0, 0);
				   });
	};
	const auto SetDraft = [&](const wchar_t* pText)
	{
		DWORD_PTR iResult{};

		return SendMessageTimeoutW(
				   hEdit,
				   WM_SETTEXT,
				   0,
				   reinterpret_cast<LPARAM>(pText),
				   SMTO_ABORTIFHUNG,
				   1000,
				   &iResult) &&
			   iResult;
	};
	const auto Enter = [&]
	{
		return PostMessageW(hEdit, WM_KEYDOWN, VK_RETURN, 1);
	};

	CHECK_CHAT(PostMessageW(hChat, WM_CLOSE, 0, 0));
	CHECK_CHAT(Wait(
		[&]
		{
			return !IsWindowVisible(hChat);
		}));
	CHECK_CHAT(Open());

	const auto iLines = Other.Get_ChatMessages().size();
	CHECK_CHAT(SetDraft(L"/tr") && Enter());
	CHECK_CHAT(Wait(
		[&]
		{
			return Window.m_iErrorUntil && !Window.m_iPendingReply && !IsReadOnly();
		}));

	wchar_t Text[32]{};
	DWORD_PTR iLength{};
	CHECK_CHAT(
		SendMessageTimeoutW(
			hEdit,
			WM_GETTEXT,
			std::size(Text),
			reinterpret_cast<LPARAM>(Text),
			SMTO_ABORTIFHUNG,
			1000,
			&iLength) &&
		std::wstring_view(Text) == L"/tr");
	CHECK_CHAT(Other.Get_ChatMessages().size() == iLines);

	// 부모가 이력 복사 중인 상황을 강제한다. 동기 창 메시지와 네트워크 프레임은 잠금 밖에서만 처리한다.
	// 실제 EDIT가 전송 대기로 바뀌면 잠금을 풀고, 추가 Enter 없이 두 사용자의 수신을 확인한다.
	CHECK_CHAT(SetDraft(L"원정대 안녕하세요"));

	auto& Link = *Window.m_pLink;
	CHECK_CHAT(Wait(
		[&]
		{
			return InterlockedCompareExchange(&Link.lock, 1, 0) == 0;
		}));

	const unsigned iBeforeSend = Link.sendId;
	const bool bPosted = Enter();
	const auto iUntil = GetTickCount64() + 1000;

	while (bPosted && !IsReadOnly() && GetTickCount64() < iUntil)
	{
		Sleep(1);
	}

	const bool bDeferred = bPosted && IsReadOnly() && Link.sendId == iBeforeSend && Link.ackId == iBeforeSend;
	InterlockedExchange(&Link.lock, 0);
	CHECK_CHAT(bDeferred);

	const bool bReceivedOnce = Wait(
		[&]
		{
			return Other.Get_ChatMessages().size() == iLines + 1 && !Mine.Get_ChatMessages().empty() &&
				   Mine.Get_ChatMessages().back().text == "원정대 안녕하세요" &&
				   Other.Get_ChatMessages().back().text == "원정대 안녕하세요" &&
				   !InterlockedCompareExchange(&Window.m_pLink->focused, 0, 0);
		});

	if (!bReceivedOnce && Window.m_pLink)
	{
		std::printf(
			"Chat echo: peer lines=%zu expected=%zu mine=%zu pending=%u accepted=%d focused=%ld readonly=%d\n",
			Other.Get_ChatMessages().size(),
			iLines + 1,
			Mine.Get_ChatMessages().size(),
			Window.m_iPendingReply,
			int(Window.m_bAccepted),
			InterlockedCompareExchange(&Link.focused, 0, 0),
			int(IsReadOnly()));
	}

	CHECK_CHAT(bReceivedOnce);

	// 새 방에서 직전 세대의 요청을 수락하지 않아야 한다.
	CHECK_CHAT(Wait(
		[&]
		{
			return InterlockedCompareExchange(&Link.lock, 1, 0) == 0;
		}));

	const bool bEcho = Link.sendId == iBeforeSend + 1 && Link.ackId == Link.sendId && Link.accepted &&
					   Link.count >= 2 && Link.lines[Link.count - 1].mine;

	Link.sendGeneration = Link.generation - 1;
	wcscpy_s(Link.draft, L"이전 방의 초안");
	++Link.sendId;
	InterlockedExchange(&Link.lock, 0);
	CHECK_CHAT(bEcho);
	CHECK_CHAT(Wait(
		[&]
		{
			return Window.m_iPendingReply && !Window.m_bAccepted;
		}));
	CHECK_CHAT(Wait(
		[&]
		{
			return !Window.m_iPendingReply;
		}));
	CHECK_CHAT(Other.Get_ChatMessages().size() == iLines + 1);

	// 311픽셀 이상에서는 위 두 패널이 96픽셀 간격이다. 전송 직후에는 서버의 쿨다운만큼 기다린다.
	struct SAMPLE
	{
		int x, y;
		const char* pExpected;
	};

	for (const auto& Sample :
		 {SAMPLE{80, 212, "/채널 안녕"},
		  SAMPLE{130, 212, "/모집 안녕"},
		  SAMPLE{30, 116, "/메가폰 안녕"},
		  SAMPLE{180, 212, "안녕"}})
	{
		const auto iStart = Mine.Get_State()->tick;
		CHECK_CHAT(Wait(
			[&]
			{
				return Mine.Get_State()->tick >= iStart + 12;
			}));
		CHECK_CHAT(Open());
		CHECK_CHAT(SendMessageTimeoutW(
			hChat,
			WM_LBUTTONDOWN,
			MK_LBUTTON,
			MAKELPARAM(Sample.x, Sample.y),
			SMTO_ABORTIFHUNG,
			1000,
			nullptr));
		CHECK_CHAT(PostMessageW(hChat, WM_LBUTTONUP, 0, MAKELPARAM(Sample.x, Sample.y)));

		const auto iBefore = Other.Get_ChatMessages().size();
		CHECK_CHAT(SetDraft(L"안녕") && Enter());

		const bool bReceived = Wait(
			[&]
			{
				return Other.Get_ChatMessages().size() > iBefore && !InterlockedCompareExchange(&Link.focused, 0, 0);
			});

		CHECK_CHAT(bReceived && Other.Get_ChatMessages().size() == iBefore + 1);
		CHECK_CHAT(Other.Get_ChatMessages().back().text == Sample.pExpected);
	}

	if (GetEnvironmentVariableW(L"WINDOWFLOW_SCREENSHOTS", nullptr, 0))
	{
		// 검사 중인 자식 창이 직접 그린 픽셀만 저장한다. 바탕 화면과 다른 앱은 읽지 않는다.
		BITMAPINFO Info{};
		Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		Info.bmiHeader.biWidth = r.right;
		Info.bmiHeader.biHeight = -r.bottom;
		Info.bmiHeader.biPlanes = 1;
		Info.bmiHeader.biBitCount = 32;

		HDC hDC = CreateCompatibleDC(nullptr);
		void* pPixels{};
		HBITMAP hImage = CreateDIBSection(hDC, &Info, DIB_RGB_COLORS, &pPixels, nullptr, 0);
		CHECK_CHAT(hDC && hImage && pPixels);

		const auto hPrevious = SelectObject(hDC, hImage);
		const bool bSaved = PrintWindow(hChat, hDC, PW_CLIENTONLY) &&
							Save_Frame(L"chat.png", {pPixels, static_cast<UINT>(4 * r.right), 0}, r.right, r.bottom);

		SelectObject(hDC, hPrevious);
		DeleteObject(hImage);
		DeleteDC(hDC);
		CHECK_CHAT(bSaved);
	}

	InterlockedExchange(&Link.closing, 1);
	CHECK_CHAT(WaitForSingleObject(Window.m_hChatProcess, 2000) == WAIT_OBJECT_0);
	Window.Update();
	CHECK_CHAT(!Window.m_pLink && Window.m_bInField && Window.Begin_Edit() && Window.m_View.bEditing);
	Window.Return_ToGame();
	SetThreadDpiAwarenessContext(PreviousDpi);
	std::puts("PASS Chat.exe open, invalid trade draft, Korean peer echo, stale room rejection, shutdown and fallback");

	return true;
}
