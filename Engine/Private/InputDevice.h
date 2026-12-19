#pragma once

#define DIRECTINPUT_VERSION 0x0800
#include "Engine_Defines.h"
#include <dinput.h>

NS_BEGIN(Engine)

class CInputDevice final
{
public:
	~CInputDevice();

public:
	// 매 프레임 한 번만 장치를 읽는다. 키를 검사하는 객체마다 입력을 다시 소비하지 않는다.
	void Update_Input(const D3D11_VIEWPORT& viewport, const float2_t& canvas);

public:
	bool_t Is_KeyDown(uint8_t key) const;
	bool_t Is_KeyPressing(uint8_t key) const;
	bool_t Is_KeyUp(uint8_t key) const;

public:
	bool_t Is_MouseDown(MOUSE_BUTTON button) const;
	bool_t Is_MousePressing(MOUSE_BUTTON button) const;
	bool_t Is_MouseUp(MOUSE_BUTTON button) const;
	// DirectInput의 상대 이동량과 뷰포트를 반영한 커서의 캔버스 좌표를 구분한다.
	int32_t Get_MouseMove(MOUSE_AXIS axis) const;
	bool_t Is_MouseInCanvas() const;
	float2_t Get_MouseCanvasPos() const;

private:
	friend struct CHeadlessClientFixture;

	HWND m_hWnd{};
	ComPtr<IDirectInput8W> m_Input;
	ComPtr<IDirectInputDevice8W> m_Keyboard, m_Mouse;
	// 스캔 코드로 현재·직전 표본을 함께 찾는다. 한 번 누른 순간과 누르고 있는 상태를 구별한다.
	array<BYTE, 256> m_Keys{}, m_LastKeys{};
	DIMOUSESTATE2 m_Pointer{}, m_LastPointer{};
	bool_t m_HadKeys{}, m_HadMouse{}, m_InCanvas{};
	float2_t m_Cursor{};

private:
	HRESULT Initialize(HINSTANCE hInstance, HWND hWnd);

public:
	static unique_ptr<CInputDevice> Create(HINSTANCE hInstance, HWND hWnd);
};

NS_END