#pragma once

#include "PlayerController.h"

NS_BEGIN(Client)

// 로비와 필드에서 같은 창 크기를 고른다. 숫자는 테두리를 제외한 실제 클라이언트 픽셀이며,
// 전체 화면은 모니터가 바뀌어도 그 모니터의 크기를 따르도록 0 × 0으로 기록한다.
struct WINDOW_PRESET
{
	LONG width, height;
	const wchar_t* label;
};

inline constexpr WINDOW_PRESET g_WindowPresets[] = {
	{960, 540, L"960×540"},
	{1280, 720, L"1280×720"},
	{1600, 900, L"1600×900"},
	{1920, 1080, L"1920×1080"},
	{0, 0, L"전체 화면"},
	{2560, 1600, L"2560×1600"}};

// 이전 프로필의 960×540, 1280×720, 모니터 전체 화면 값도 계속 복원한다.
inline constexpr int32_t g_DisplayChoices[]{2, 3, 5};

// 두 설정 화면의 창 선택, 편집 중인 슬롯과 실행 중 배경 선택을 공유한다. 실제 키 표와 저장은 CPlayerController가 갖는다.
class CClientSettings final
{
public:
	static CClientSettings& Get();
	static bool_t Load_WindowSize(const MONITORINFO& monitor, DWORD& style, RECT& frame, UINT dpi);
	static int Current_WindowSize();
	static bool_t Can_ApplyWindowSize(int index);
	bool_t Try_ApplyWindowSize(int index, wstring& strStatus);
	bool_t Fit_SelectedWindowSize(const MONITORINFO& monitor, UINT dpi, RECT& frame, DWORD* pStyle = nullptr) const;

	// 변경할 키를 기다리는 동안 한 슬롯만 기억한다. 취소 시 -1로 되돌린다.
	void Start_Bind(int slot);
	void Cancel_Bind();
	bool_t Apply_Key(int key);
	int Get_Binding() const;
	static const wchar_t* Get_Label(int slot);

	bool_t Uses_BC7() const;
	void Toggle_BC7();
	bool_t Shows_Grid() const;
	void Toggle_Grid();
	bool_t Shows_PartyHealth() const;
	void Toggle_PartyHealth();
	f32_t Camera_Zoom() const;
	void Toggle_CameraZoom();

private:
	// 직접 선택한 픽셀 크기만 모니터를 옮길 때 유지한다. 기본 창은 새 모니터의 DPI를 따른다.
	int m_iWindowPreset{-1};
	optional<RECT> m_WindowedFrame;
	int m_Binding{-1};
	bool_t m_BC7{true}, m_Grid{}, m_PartyHealth{true};
	f32_t m_CameraZoom{1.f};
};

NS_END
