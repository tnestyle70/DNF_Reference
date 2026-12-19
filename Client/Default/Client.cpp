#include "Client_Defines.h"
#include "MainApp.h"
#include "ClientTool.h"
#include "UIInputRouter.h"
#include "ChatWindow.h"
#include "NetworkManager.h"
#include "../../Chat/Public/ChatLink.h"
#include "PlayerController.h"
#include "ClientSettings.h"

#include "GameInstance.h"

#include <shellscalingapi.h>
#pragma comment(lib, "Shcore.lib")

#include <crtdbg.h>

using namespace Engine;
using namespace Client;

// 창을 가리키는 전역은 이 둘뿐이다. Engine은 읽지 않고 ENGINE_DESC로 받는다(4.4).
HINSTANCE g_hInstance{};
HWND g_hWnd{};

// WndProc은 CreateWindow 도중에도 호출된다. 실행 경로가 소유한 도구만 메시지 루프가 끝날 때까지 빌린다.
static IClientTool* g_pTool{};
constexpr wchar_t g_szTimerDefault[]{L"Timer_Default"};
constexpr wchar_t g_szTimer60[]{L"Timer_60"};
constexpr float g_fFrameTime{1.f / 60.f};
// 실행 파일이 Build/Bin/<구성>/에 있으므로 네 단계 위까지 Resource 폴더를 찾는다.
constexpr int32_t g_iMaxRootDepth{4};

static int32_t Run_Window(HINSTANCE hInstance, int32_t iCmdShow, const wchar_t* pCmdLine, const CLIENT_START& Start);
static HRESULT Ready_WorkingDirectory();
static HRESULT Register_WindowClass(HINSTANCE hInstance, const wchar_t* pClassName);
static HRESULT Create_Window(HINSTANCE hInstance, int32_t iCmdShow, const CLIENT_START& Start);
static HRESULT Fit_WindowRect(const RECT& WorkRect, DWORD iStyle, UINT iDpi, RECT& pOutWindowRect);
static void Fit_Monitor(HWND hWnd, UINT iDpi, const RECT& Suggested);
static int32_t Run_Frames(CMainApp* pMainApp);
static LRESULT CALLBACK WndProc(HWND hWnd, UINT iMessage, WPARAM wParam, LPARAM lParam);

int Client::Run_Client(HINSTANCE hInstance, int iCmdShow, const wchar_t* pCmdLine, const CLIENT_START& Start)
{
#ifdef _DEBUG
	// 끝날 때 해제하지 않은 힙을 출력 창에 남긴다. 수업의 #define new 대신 이 설정만 쓴다.
	_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif

	// 창을 만들기 전에 정해야 Windows가 그림을 늘려 그리지 않고 실제 픽셀 크기를 넘긴다.
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	// WIC 그림 읽기(G04)와 Media Foundation(G09)이 COM을 쓴다. 이 스레드에서 한 번 연다.
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
	{
		MSG_BOX("Failed to Initialize : COM");
		return EXIT_FAILURE;
	}

	g_pTool = Start.pTool;

	const int32_t iExitCode{Run_Window(hInstance, iCmdShow, pCmdLine, Start)};
	g_pTool = nullptr;

	CoUninitialize();

	return iExitCode;
}

// 창과 MainApp을 준비하고 메시지 루프를 돈다. MainApp을 이 함수 안에서 만들고 지워서
// Engine이 COM보다 먼저 닫힌다.
static int32_t Run_Window(HINSTANCE hInstance, int32_t iCmdShow, const wchar_t* pCmdLine, const CLIENT_START& Start)
{
	if (FAILED(Ready_WorkingDirectory()))
	{
		MSG_BOX("Failed to Find : Resource");
		return EXIT_FAILURE;
	}

	const wstring_view profileArgument{pCmdLine ? pCmdLine : L""};

	if (Start.pTool && profileArgument.starts_with(L"--"))
	{
		return Start.pTool->Run_Check();
	}

	int profile = 1;

	if (profileArgument.size() == 2 && profileArgument[0] == L'p' &&
		profileArgument[1] >= L'1' && profileArgument[1] <= L'4')
	{
		profile = profileArgument[1] - L'0';
	}

	CPlayerController::Get().Select_Profile(profile);

	if (FAILED(Register_WindowClass(hInstance, Start.pWindowClass)))
	{
		MSG_BOX("Failed to Register : Window Class");
		return EXIT_FAILURE;
	}

	if (FAILED(Create_Window(hInstance, iCmdShow, Start)))
	{
		MSG_BOX("Failed to Create : Window");
		return EXIT_FAILURE;
	}

	// Create가 Engine 시작과 첫 레벨 요청까지 마친 MainApp을 돌려준다. 실패 이유는 Create가 이미 보여 줬다.
	unique_ptr<CMainApp> pMainApp{CMainApp::Create(Start.pTool)};

	if (!pMainApp)
	{
		return EXIT_FAILURE;
	}

	return Run_Frames(pMainApp.get());
}

// Resource와 Data는 프로젝트 루트 기준 상대 경로로 읽는다. 실행 파일 폴더에서 위로 올라가며
// Resource 폴더가 있는 곳을 작업 폴더로 정한다. 셰이더 CSO는 실행 파일 옆에서 읽으므로 이 값과 무관하다.
static HRESULT Ready_WorkingDirectory()
{
	wchar_t szModulePath[32768]{};
	const DWORD iLength{GetModuleFileNameW(nullptr, szModulePath, static_cast<DWORD>(size(szModulePath)))};

	if (iLength == 0 || iLength == size(szModulePath))
	{
		return E_FAIL;
	}

	filesystem::path Directory{szModulePath};

	for (int32_t i = 0; i < g_iMaxRootDepth; ++i)
	{
		Directory = Directory.parent_path();

		error_code ErrorCode{};

		if (!filesystem::is_directory(Directory / L"Resource", ErrorCode) ||
			!filesystem::is_regular_file(Directory / L"Data" / L"lobby.json", ErrorCode))
		{
			continue;
		}

		filesystem::current_path(Directory, ErrorCode);

		if (ErrorCode)
		{
			return E_FAIL;
		}

		return S_OK;
	}

	return E_FAIL;
}

static HRESULT Register_WindowClass(HINSTANCE hInstance, const wchar_t* pClassName)
{
	WNDCLASSEXW WindowClass{};
	WindowClass.cbSize = sizeof(WNDCLASSEXW);
	WindowClass.style = CS_HREDRAW | CS_VREDRAW;
	WindowClass.lpfnWndProc = WndProc;
	WindowClass.hInstance = hInstance;
	WindowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);

	// 레터박스 띠와 같은 색이라 크기를 바꾸는 동안 빈 곳이 튀지 않는다.
	WindowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
	WindowClass.lpszClassName = pClassName;

	if (!RegisterClassExW(&WindowClass))
	{
		return E_FAIL;
	}

	return S_OK;
}

// 프로필에 저장한 크기가 현재 모니터에 들어갈 때만 적용한다. 최초 실행과 모니터 변경 시에는 기존 기본 배치를 쓴다.
static HRESULT Create_Window(HINSTANCE hInstance, int32_t iCmdShow, const CLIENT_START& Start)
{
	g_hInstance = hInstance;

	POINT Cursor{};

	GetCursorPos(&Cursor);

	const HMONITOR hMonitor = MonitorFromPoint(Cursor, MONITOR_DEFAULTTONEAREST);
	MONITORINFO MonitorInfo{};
	MonitorInfo.cbSize = sizeof(MonitorInfo);

	if (!GetMonitorInfoW(hMonitor, &MonitorInfo))
	{
		return E_FAIL;
	}

	UINT iDpiX{}, iDpiY{};

	if (FAILED(GetDpiForMonitor(hMonitor, MDT_EFFECTIVE_DPI, &iDpiX, &iDpiY)))
	{
		iDpiX = GetDpiForSystem();
	}

	DWORD iStyle{WS_OVERLAPPEDWINDOW};
	RECT WindowRect{MonitorInfo.rcWork};

	if (!CClientSettings::Load_WindowSize(MonitorInfo, iStyle, WindowRect, iDpiX) &&
		FAILED(Fit_WindowRect(MonitorInfo.rcWork, iStyle, iDpiX, WindowRect)))
	{
		return E_FAIL;
	}

	g_hWnd = CreateWindowExW(0, Start.pWindowClass, Start.pTitle, iStyle, WindowRect.left, WindowRect.top,
							 WindowRect.right - WindowRect.left, WindowRect.bottom - WindowRect.top, nullptr, nullptr,
							 hInstance, nullptr);

	if (!g_hWnd)
	{
		return E_FAIL;
	}

	ShowWindow(g_hWnd, iCmdShow);
	UpdateWindow(g_hWnd);

	return S_OK;
}

// 작업 영역에서 테두리를 뺀 공간에 들어가는 가장 큰 16:9 클라이언트 영역을 구한다.
// 1280×720 논리 크기를 모니터 배율로 한 번만 환산한다. 저장된 명시적 해상도는 이미 픽셀 단위다.
static HRESULT Fit_WindowRect(const RECT& WorkRect, DWORD iStyle, UINT iDpi, RECT& pOutWindowRect)
{
	RECT FrameRect{};

	if (!AdjustWindowRectExForDpi(&FrameRect, iStyle, FALSE, 0, iDpi))
	{
		return E_FAIL;
	}

	const LONG iFrameX{FrameRect.right - FrameRect.left};
	const LONG iFrameY{FrameRect.bottom - FrameRect.top};
	const LONG iMaxClientX{WorkRect.right - WorkRect.left - iFrameX};
	const LONG iMaxClientY{WorkRect.bottom - WorkRect.top - iFrameY};

	// 기본 창은 오른쪽에 채팅 한 칸을 예약한다. 저장해 둔 해상도와 전체 화면은 이 계산을 거치지 않는다.
	const LONG iSpace = iMaxClientX >= 960 + Chat::WINDOW_WIDTH ? Chat::WINDOW_WIDTH : 0;
	const LONG iWidth = min<LONG>(MulDiv(g_iCanvasSizeX, iDpi, USER_DEFAULT_SCREEN_DPI), iMaxClientX - iSpace);
	const LONG iUnit = min(iWidth / 16, iMaxClientY / 9);

	if (iUnit <= 0)
	{
		return E_FAIL;
	}

	const LONG iClientX = iUnit * 16;
	const LONG iClientY = iUnit * 9;
	pOutWindowRect.left = WorkRect.left + (iMaxClientX - iSpace - iClientX) / 2;
	pOutWindowRect.top = WorkRect.top + (iMaxClientY - iClientY) / 2;

	// RECT의 오른쪽과 아래쪽은 중앙에 배치한 창의 좌상단에서부터 계산한다.
	pOutWindowRect.right = pOutWindowRect.left + iClientX + iFrameX;
	pOutWindowRect.bottom = pOutWindowRect.top + iClientY + iFrameY;

	return S_OK;
}

// DPI가 바뀌어도 기준 캔버스는 그대로다. 창은 새 모니터 안으로 옮기고, 백 버퍼 크기는 WM_SIZE에서 받는다.
static void Fit_Monitor(HWND hWnd, UINT iDpi, const RECT& Suggested)
{
	if (!iDpi || IsIconic(hWnd) || IsZoomed(hWnd))
	{
		return;
	}

	MONITORINFO Monitor{};
	Monitor.cbSize = sizeof(Monitor);

	if (!GetMonitorInfoW(MonitorFromRect(&Suggested, MONITOR_DEFAULTTONEAREST), &Monitor))
	{
		return;
	}

	const DWORD iStyle = static_cast<DWORD>(GetWindowLongPtrW(hWnd, GWL_STYLE));
	RECT Frame = Suggested;
	DWORD iSelectedStyle{};
	UINT iFlags = SWP_NOZORDER | SWP_NOACTIVATE;

	if (CClientSettings::Get().Fit_SelectedWindowSize(Monitor, iDpi, Frame, &iSelectedStyle))
	{
		const DWORD iNewStyle = (iStyle & ~(WS_OVERLAPPEDWINDOW | WS_POPUP)) | iSelectedStyle;

		if (iNewStyle != iStyle)
		{
			SetWindowLongPtrW(hWnd, GWL_STYLE, iNewStyle);
			iFlags |= SWP_FRAMECHANGED;
		}
	}
	else if (iStyle & WS_POPUP)
	{
		Frame = Monitor.rcMonitor;
	}
	else
	{
		const RECT& Work = Monitor.rcWork;
		LONG iWidth = Frame.right - Frame.left;
		LONG iHeight = Frame.bottom - Frame.top;

		if (iWidth > Work.right - Work.left || iHeight > Work.bottom - Work.top)
		{
			if (FAILED(Fit_WindowRect(Work, WS_OVERLAPPEDWINDOW, iDpi, Frame)))
			{
				return;
			}

			iWidth = Frame.right - Frame.left;
			iHeight = Frame.bottom - Frame.top;
		}

		const LONG iX = clamp(Suggested.left, Work.left, Work.right - iWidth);
		const LONG iY = clamp(Suggested.top, Work.top, Work.bottom - iHeight);
		Frame = {iX, iY, iX + iWidth, iY + iHeight};
	}

	SetWindowPos(hWnd, nullptr, Frame.left, Frame.top, Frame.right - Frame.left, Frame.bottom - Frame.top,
				 iFlags);
}

// 쌓인 메시지를 모두 처리한 뒤, 기본 타이머로 모은 시간이 1/60초를 넘을 때 한 프레임을 돈다(수업 구조).
static int32_t Run_Frames(CMainApp* pMainApp)
{
	if (FAILED(CGameInstance::Get().Add_Timer(g_szTimerDefault)))
	{
		MSG_BOX("Failed to Add : Timer_Default");
		return EXIT_FAILURE;
	}

	if (FAILED(CGameInstance::Get().Add_Timer(g_szTimer60)))
	{
		MSG_BOX("Failed to Add : Timer_60");
		return EXIT_FAILURE;
	}

	// 편집용과 배포용이 같은 채팅창을 쓴다. 준비 실패는 채팅에만 한정한다.
	CChatWindow Chat;

	if (FAILED(Chat.Initialize(g_hWnd)))
	{
		MessageBoxW(g_hWnd, L"채팅 설정과 Resource/UI/Chat 그림을 확인해 주세요.", L"채팅창 초기화 실패", MB_ICONWARNING);
	}

	MSG Message{};
	float fTimeAcc{};
	optional<bool_t> bAudioActive;

	while (true)
	{
		// 한 번에 하나만 꺼내면 입력이 몰릴 때 메시지가 프레임 뒤로 밀린다.
		while (PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE))
		{
			if (Message.message == WM_QUIT)
			{
				return static_cast<int32_t>(Message.wParam);
			}

			if (Chat.Handle_Message(Message))
			{
				continue;
			}

			TranslateMessage(&Message);
			DispatchMessageW(&Message);
		}

		CGameInstance::Get().Update_TimeDelta(g_szTimerDefault);
		fTimeAcc += CGameInstance::Get().Get_TimeDelta(g_szTimerDefault);

		if (fTimeAcc < g_fFrameTime)
		{
			const DWORD wait = static_cast<DWORD>((g_fFrameTime - fTimeAcc) * 1000.f);

			MsgWaitForMultipleObjectsEx(0, nullptr, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
			continue;
		}

		// 수직 동기화가 끝난 뒤 남은 시간을 버리면 작은 초과분마다 입력을 한 주기 더 기다리게 된다.
		// 긴 정지 뒤에는 과거 프레임을 몰아서 그리지 않는다.
		fTimeAcc = fTimeAcc < 2.f * g_fFrameTime ? fTimeAcc - g_fFrameTime : 0.f;
		CGameInstance::Get().Update_TimeDelta(g_szTimer60);

		// F1 창은 게임과 같은 프로세스다. 따로 실행한 채팅은 이 창에서 시작한 프로세스만 인정한다.
		DWORD iForegroundPID{};
		GetWindowThreadProcessId(GetForegroundWindow(), &iForegroundPID);
		const bool_t bActive = iForegroundPID == GetCurrentProcessId() || Chat.Owns_Companion(iForegroundPID);

		if (bAudioActive != bActive && SUCCEEDED(CGameInstance::Get().Set_Volume(bActive ? 1.f : 0.f)))
		{
			bAudioActive = bActive;
		}

		if (FAILED(pMainApp->Update(CGameInstance::Get().Get_TimeDelta(g_szTimer60))))
		{
			MessageBoxA(g_hWnd, pMainApp->Get_FrameError().c_str(), "MainApp", MB_OK | MB_ICONERROR);
			DestroyWindow(g_hWnd);
			continue;
		}

		Chat.Update();
		CNetworkManager::Get().Flush_Input();

		// 최소화하면 클라이언트 영역이 0이라 그릴 곳이 없다. 갱신은 계속해 타이머와 수신이 밀리지 않게 한다.
		if (!g_hWnd || IsIconic(g_hWnd))
		{
			continue;
		}

		if (FAILED(pMainApp->Render()))
		{
			MessageBoxA(g_hWnd, pMainApp->Get_FrameError().c_str(), "MainApp", MB_OK | MB_ICONERROR);
			DestroyWindow(g_hWnd);
		}
	}
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT iMessage, WPARAM wParam, LPARAM lParam)
{
	if (g_pTool && g_pTool->Handle_Message(hWnd, iMessage, wParam, lParam))
	{
		return 0;
	}

	switch (iMessage)
	{
	case WM_IME_COMPOSITION:
	case WM_IME_ENDCOMPOSITION:
		if (Client::CUIInputRouter::Get().On_Ime(hWnd, iMessage, lParam))
		{
			return 0;
		}
		break;
	case WM_CHAR:
		if (Client::CUIInputRouter::Get().On_Char(static_cast<wchar_t>(wParam)))
		{
			return 0;
		}
		break;
	case WM_KILLFOCUS:
		Client::CUIInputRouter::Get().Lost_Focus();
		break;
	case WM_CANCELMODE:
		Client::CUIInputRouter::Get().Cancel_Pointer();
		break;
	case WM_CAPTURECHANGED:
		// 정상적으로 버튼을 놓아 캡처를 해제해도 이 메시지가 온다. 다음 입력 표본이 클릭을
		// 완성할 수 있도록 다른 창으로 캡처가 넘어간 경우에만 누른 버튼을 잊는다.
		if (lParam && reinterpret_cast<HWND>(lParam) != hWnd)
		{
			Client::CUIInputRouter::Get().Cancel_Pointer();
		}
		break;
	case WM_SIZE:
		// 최소화와 0 크기는 백 버퍼를 만들 수 없어 넘긴다. 교체는 다음 프레임의 Begin_Frame이 한다.
		if (wParam != SIZE_MINIMIZED && LOWORD(lParam) && HIWORD(lParam))
		{
			CGameInstance::Get().Request_ResizeWindow(LOWORD(lParam), HIWORD(lParam));
		}
		return 0;

	case WM_DPICHANGED:
		Fit_Monitor(hWnd, LOWORD(wParam), *reinterpret_cast<const RECT*>(lParam));
		return 0;

	case WM_DISPLAYCHANGE:
	{
		RECT Frame{};

		if (GetWindowRect(hWnd, &Frame))
		{
			Fit_Monitor(hWnd, GetDpiForWindow(hWnd), Frame);
		}

		return 0;
	}

	case WM_SYSCOMMAND:
		// Alt만 누르면 창 메뉴로 포커스가 넘어가 게임 입력이 멈춘다. Alt+F4는 SC_CLOSE라 그대로 지나간다.
		if ((wParam & 0xFFF0) == SC_KEYMENU)
		{
			return 0;
		}
		break;

	case WM_DESTROY:
		g_hWnd = nullptr;
		PostQuitMessage(0);
		return 0;

	default:
		break;
	}

	return DefWindowProcW(hWnd, iMessage, wParam, lParam);
}
