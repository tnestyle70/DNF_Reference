#include "ClientSettings.h"

NS_BEGIN(Client)

CClientSettings& CClientSettings::Get()
{
	static CClientSettings settings;

	return settings;
}

static wstring Window_ProfilePath()
{
	return L"Save/Window-p" + to_wstring(CPlayerController::Get().Get_Profile()) + L".json";
}

// 판단 1. 두 실행 파일이 같은 프로필을 열어도 저장 도중의 파일을 읽지 않도록 완성한 임시 파일을 교체한다.
// 키를 초기화할 때 창 선택이 함께 지워지지 않도록 키 목록과 따로 보관한다.
static bool_t Save_WindowSize(const WINDOW_PRESET& preset)
{
	error_code error;
	filesystem::create_directories("Save", error);

	if (error)
	{
		return false;
	}

	const auto path = Window_ProfilePath();
	const auto temp = path + L"." + to_wstring(GetCurrentProcessId()) + L".tmp";
	ofstream out(filesystem::path(temp), ios::binary | ios::trunc);
	out << json{{"width", preset.width}, {"height", preset.height}}.dump(2);
	out.close();

	if (!out || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		DeleteFileW(temp.c_str());
		return false;
	}

	return true;
}

// 창 모드에서는 선택한 크기가 게임이 그리는 영역이다. 모니터 DPI에 맞는 제목 표시줄과 테두리를 더한
// 바깥 사각형이 작업 영역을 넘으면 옵션을 임의로 축소하지 않고 기존 창과 저장값을 유지한다.
static bool_t Measure_Window(const WINDOW_PRESET& preset, const MONITORINFO& monitor, UINT dpi, DWORD& style, RECT& frame)
{
	// 패널과 같은 해상도는 제목 표시줄을 더할 공간이 없다. 독점 모드 전환 없이 모니터를 채운다.
	if (!preset.width || (preset.width == monitor.rcMonitor.right - monitor.rcMonitor.left &&
						  preset.height == monitor.rcMonitor.bottom - monitor.rcMonitor.top))
	{
		style = WS_POPUP;
		frame = monitor.rcMonitor;
		return true;
	}

	RECT outer{0, 0, preset.width, preset.height};

	if (!dpi || !AdjustWindowRectExForDpi(&outer, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi))
	{
		return false;
	}

	const LONG width = outer.right - outer.left;
	const LONG height = outer.bottom - outer.top;
	const auto& work = monitor.rcWork;

	if (width > work.right - work.left || height > work.bottom - work.top)
	{
		// 1920×1200에서 1920×1080처럼 테두리만 넘치는 경우 실제 게임 크기는 유지한다.
		if (preset.width > work.right - work.left || preset.height > work.bottom - work.top)
		{
			return false;
		}

		const LONG x = work.left + (work.right - work.left - preset.width) / 2;
		const LONG y = work.top + (work.bottom - work.top - preset.height) / 2;
		style = WS_POPUP;
		frame = {x, y, x + preset.width, y + preset.height};
		return true;
	}

	const LONG x = clamp(frame.left, work.left, work.right - width);
	const LONG y = clamp(frame.top, work.top, work.bottom - height);
	style = WS_OVERLAPPEDWINDOW;
	frame = {x, y, x + width, y + height};

	return true;
}

bool_t CClientSettings::Load_WindowSize(const MONITORINFO& monitor, DWORD& style, RECT& frame, UINT dpi)
{
	ifstream input(filesystem::path(Window_ProfilePath()), ios::binary);

	if (!input)
	{
		return false;
	}

	const auto saved = json::parse(input, nullptr, false);

	if (!saved.contains("width") || !saved.contains("height"))
	{
		return false;
	}

	// 판단 1. 목록 순서가 바뀌더라도 이전에 선택한 크기를 그대로 찾는다.
	for (int i = 0; i < static_cast<int>(size(g_WindowPresets)); ++i)
	{
		const auto& preset = g_WindowPresets[i];

		if (saved.at("width") == preset.width && saved.at("height") == preset.height &&
			Measure_Window(preset, monitor, dpi, style, frame))
		{
			Get().m_iWindowPreset = i;
			return true;
		}
	}

	return false;
}

// 창 가장자리를 직접 끌어 조절한 경우 실제 크기와 맞는 버튼만 표시한다. 이 경로에서는 파일을 쓰지 않는다.
int CClientSettings::Current_WindowSize()
{
	RECT client{};

	if (!g_hWnd || !GetClientRect(g_hWnd, &client))
	{
		return -1;
	}

	const bool_t fullscreen = (GetWindowLongPtrW(g_hWnd, GWL_STYLE) & WS_POPUP) != 0;

	if (fullscreen)
	{
		MONITORINFO monitor{sizeof(monitor)};
		RECT frame{};

		if (!GetMonitorInfoW(MonitorFromWindow(g_hWnd, MONITOR_DEFAULTTONEAREST), &monitor) ||
			!GetWindowRect(g_hWnd, &frame) ||
			client.right != frame.right - frame.left || client.bottom != frame.bottom - frame.top)
		{
			return -1;
		}

		if (!EqualRect(&frame, &monitor.rcMonitor) &&
			(frame.left < monitor.rcWork.left || frame.top < monitor.rcWork.top ||
			 frame.right > monitor.rcWork.right || frame.bottom > monitor.rcWork.bottom))
		{
			return -1;
		}
	}

	for (int i = 0; i < static_cast<int>(size(g_WindowPresets)); ++i)
	{
		const auto& preset = g_WindowPresets[i];

		if (preset.width && preset.width == client.right && preset.height == client.bottom)
		{
			return i;
		}
	}

	return fullscreen ? 4 : -1;
}

// 목록에 표시할 때와 실제 선택할 때 모두 현재 창이 놓인 모니터의 작업 영역으로 판정한다.
static const wchar_t* Prepare_WindowSize(int index, const optional<RECT>& windowedFrame, DWORD& style, RECT& frame)
{
	if (!g_hWnd || index < 0 || index >= static_cast<int>(size(g_WindowPresets)))
	{
		return L"창 크기 선택을 확인해 주세요.";
	}

	MONITORINFO monitor{sizeof(monitor)};

	if (!GetMonitorInfoW(MonitorFromWindow(g_hWnd, MONITOR_DEFAULTTONEAREST), &monitor) ||
		!GetWindowRect(g_hWnd, &frame))
	{
		return L"현재 모니터의 크기를 확인하지 못했습니다.";
	}

	const auto& preset = g_WindowPresets[index];

	if (preset.width && windowedFrame && (GetWindowLongPtrW(g_hWnd, GWL_STYLE) & WS_POPUP))
	{
		frame = *windowedFrame;
	}

	if (!Measure_Window(preset, monitor, GetDpiForWindow(g_hWnd), style, frame))
	{
		return L"창이 작업 영역보다 큽니다. 작은 크기나 전체 화면을 선택하세요.";
	}

	return nullptr;
}

bool_t CClientSettings::Can_ApplyWindowSize(int index)
{
	DWORD style{};
	RECT frame{};

	return !Prepare_WindowSize(index, Get().m_WindowedFrame, style, frame);
}

static bool_t Set_WindowFrame(DWORD style, const RECT& frame)
{
	SetLastError(ERROR_SUCCESS);

	if (!SetWindowLongPtrW(g_hWnd, GWL_STYLE, style) && GetLastError() != ERROR_SUCCESS)
	{
		return false;
	}

	return SetWindowPos(g_hWnd, nullptr, frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top,
						SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED) != FALSE;
}

// WM_SIZE로 예약한 백 버퍼 교체는 다음 Begin_Frame이 맡는다. 여기서는 실제 창 안쪽 픽셀을 확인하고
// 프로필 교체까지 성공해야 선택을 확정한다. 실패하면 전체 화면 진입 전의 위치와 최대화 상태도 되돌린다.
bool_t CClientSettings::Try_ApplyWindowSize(int index, wstring& strStatus)
{
	DWORD style{};
	RECT frame{};

	if (const auto* pError = Prepare_WindowSize(index, m_WindowedFrame, style, frame))
	{
		strStatus = pError;
		return false;
	}

	const bool_t bMaximized = IsZoomed(g_hWnd) != FALSE;

	if (bMaximized)
	{
		ShowWindow(g_hWnd, SW_RESTORE);
	}

	RECT previousFrame{};
	const DWORD previous = static_cast<DWORD>(GetWindowLongPtrW(g_hWnd, GWL_STYLE));

	if (!previous || !GetWindowRect(g_hWnd, &previousFrame))
	{
		if (bMaximized)
		{
			ShowWindow(g_hWnd, SW_MAXIMIZE);
		}

		strStatus = L"현재 창의 위치를 확인하지 못했습니다.";
		return false;
	}

	const DWORD next = (previous & ~(WS_OVERLAPPEDWINDOW | WS_POPUP)) | style;
	const bool_t bApplied = Set_WindowFrame(next, frame) &&
		(g_WindowPresets[index].width ? Current_WindowSize() == index : (GetWindowLongPtrW(g_hWnd, GWL_STYLE) & WS_POPUP) != 0);

	if (!bApplied || !Save_WindowSize(g_WindowPresets[index]))
	{
		strStatus = bApplied ? L"프로필에 창 크기를 저장하지 못했습니다." : L"선택한 창 크기를 적용하지 못했습니다.";

		if (!Set_WindowFrame(previous, previousFrame))
		{
			strStatus += L" 이전 창으로 복원하지 못했습니다.";
		}

		if (bMaximized)
		{
			ShowWindow(g_hWnd, SW_MAXIMIZE);
		}

		return false;
	}

	if (style == WS_POPUP && !(previous & WS_POPUP))
	{
		m_WindowedFrame = previousFrame;
	}

	m_iWindowPreset = index;
	Cancel_Bind();
	strStatus = L"창 크기를 적용하고 프로필에 저장했습니다.";

	return true;
}

bool_t CClientSettings::Fit_SelectedWindowSize(const MONITORINFO& monitor, UINT dpi, RECT& frame, DWORD* pStyle) const
{
	// 직접 늘린 창이나 기본 창에는 Windows 추천 크기를 쓴다. 저장한 창은 테두리만 새 DPI로 계산한다.
	if (m_iWindowPreset < 0)
	{
		return false;
	}

	RECT Client{};
	const auto& Preset = g_WindowPresets[m_iWindowPreset];

	if (!GetClientRect(g_hWnd, &Client) || (Preset.width && (Client.right != Preset.width || Client.bottom != Preset.height)) ||
		(!Preset.width && !(GetWindowLongPtrW(g_hWnd, GWL_STYLE) & WS_POPUP)))
	{
		return false;
	}

	DWORD style{};

	if (!Measure_Window(Preset, monitor, dpi, style, frame))
	{
		return false;
	}

	if (pStyle)
	{
		*pStyle = style;
	}

	return true;
}

void CClientSettings::Start_Bind(int slot)
{
	if (slot >= 0 && static_cast<size_t>(slot) < CPlayerController::Get().Get_Bindings().Get_Keys().size())
	{
		m_Binding = slot;
	}
}

void CClientSettings::Cancel_Bind()
{
	m_Binding = -1;
}

bool_t CClientSettings::Apply_Key(int key)
{
	if (m_Binding < 0)
	{
		return false;
	}

	if (key == VK_ESCAPE || CPlayerController::Get().Bind(m_Binding, key))
	{
		m_Binding = -1;
	}

	return true;
}

int CClientSettings::Get_Binding() const
{
	return m_Binding;
}

const wchar_t* CClientSettings::Get_Label(int slot)
{
	static constexpr const wchar_t* labels[] = {L"왼쪽",     L"오른쪽",    L"위",     L"아래",   L"기본 공격",
												L"Q 슬롯",   L"Ctrl 슬롯", L"W 슬롯", L"E 슬롯", L"R 슬롯",
												L"A 슬롯",   L"S 슬롯",    L"D 슬롯", L"F 슬롯", L"G 슬롯",
												L"Alt 슬롯", L"T 슬롯",    L"Y 슬롯", L"H 슬롯"};

	return slot >= 0 && static_cast<size_t>(slot) < size(labels) ? labels[slot] : L"";
}

bool_t CClientSettings::Uses_BC7() const
{
	return m_BC7;
}

void CClientSettings::Toggle_BC7()
{
	m_BC7 = !m_BC7;
}

bool_t CClientSettings::Shows_Grid() const
{
	return m_Grid;
}

void CClientSettings::Toggle_Grid()
{
	m_Grid = !m_Grid;
}

bool_t CClientSettings::Shows_PartyHealth() const
{
	return m_PartyHealth;
}

void CClientSettings::Toggle_PartyHealth()
{
	m_PartyHealth = !m_PartyHealth;
}

f32_t CClientSettings::Camera_Zoom() const
{
	return m_CameraZoom;
}

void CClientSettings::Toggle_CameraZoom()
{
	m_CameraZoom = m_CameraZoom == 1.f ? 1.5f : 1.f;
}

NS_END
