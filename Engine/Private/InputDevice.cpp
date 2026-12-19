#include "InputDevice.h"

NS_BEGIN(Engine)

CInputDevice::~CInputDevice()
{
	if (m_Keyboard)
	{
		m_Keyboard->Unacquire();
	}

	if (m_Mouse)
	{
		m_Mouse->Unacquire();
	}
}

static bool_t Read_Input(IDirectInputDevice8W* device, DWORD bytes, void* state)
{
	HRESULT hr = device->GetDeviceState(bytes, state);

	if ((hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) && SUCCEEDED(device->Acquire()))
	{
		hr = device->GetDeviceState(bytes, state);
	}

	return SUCCEEDED(hr);
}

void CInputDevice::Update_Input(const D3D11_VIEWPORT& viewport, const float2_t& canvas)
{
	m_LastKeys = m_Keys;
	m_LastPointer = m_Pointer;

	const bool_t keyboard = Read_Input(m_Keyboard.Get(), static_cast<DWORD>(m_Keys.size()), m_Keys.data());
	const bool_t mouse = Read_Input(m_Mouse.Get(), sizeof(m_Pointer), &m_Pointer);

	if (!keyboard)
	{
		m_Keys.fill(0);
	}

	if (!mouse)
	{
		m_Pointer = {};
	}

	// 포커스를 놓거나 다시 잡은 첫 표본은 양쪽 이력에 넣어 단축키·버튼 에지가 발생하지 않게 한다.
	if (!keyboard || !m_HadKeys)
	{
		m_LastKeys = m_Keys;
	}

	if (!mouse || !m_HadMouse)
	{
		m_LastPointer = m_Pointer;
	}

	m_HadKeys = keyboard;
	m_HadMouse = mouse;
	POINT pixel{};

	m_InCanvas = false;

	if (GetCursorPos(&pixel) && ScreenToClient(m_hWnd, &pixel) && viewport.Width > 0 && viewport.Height > 0)
	{
		m_Cursor = {(static_cast<f32_t>(pixel.x) - viewport.TopLeftX) * canvas.x / viewport.Width,
					(static_cast<f32_t>(pixel.y) - viewport.TopLeftY) * canvas.y / viewport.Height};
		m_InCanvas = m_Cursor.x >= 0 && m_Cursor.x < canvas.x && m_Cursor.y >= 0 && m_Cursor.y < canvas.y;
	}
}

bool_t CInputDevice::Is_KeyDown(uint8_t key) const
{
	return (m_Keys[key] & 128) && !(m_LastKeys[key] & 128);
}

bool_t CInputDevice::Is_KeyPressing(uint8_t key) const
{
	return (m_Keys[key] & 128) != 0;
}

bool_t CInputDevice::Is_KeyUp(uint8_t key) const
{
	return !(m_Keys[key] & 128) && (m_LastKeys[key] & 128);
}

bool_t CInputDevice::Is_MouseDown(MOUSE_BUTTON button) const
{
	const auto i = To_Index(button);

	return i < To_Index(MOUSE_BUTTON::END) && (m_Pointer.rgbButtons[i] & 128) && !(m_LastPointer.rgbButtons[i] & 128);
}

bool_t CInputDevice::Is_MousePressing(MOUSE_BUTTON button) const
{
	const auto i = To_Index(button);

	return i < To_Index(MOUSE_BUTTON::END) && (m_Pointer.rgbButtons[i] & 128);
}

bool_t CInputDevice::Is_MouseUp(MOUSE_BUTTON button) const
{
	const auto i = To_Index(button);

	return i < To_Index(MOUSE_BUTTON::END) && !(m_Pointer.rgbButtons[i] & 128) && (m_LastPointer.rgbButtons[i] & 128);
}

int32_t CInputDevice::Get_MouseMove(MOUSE_AXIS axis) const
{
	switch (axis)
	{
	case MOUSE_AXIS::X:
		return m_Pointer.lX;
	case MOUSE_AXIS::Y:
		return m_Pointer.lY;
	case MOUSE_AXIS::WHEEL:
		return m_Pointer.lZ;
	default:
		return 0;
	}
}

bool_t CInputDevice::Is_MouseInCanvas() const
{
	return m_InCanvas;
}

float2_t CInputDevice::Get_MouseCanvasPos() const
{
	return m_Cursor;
}

HRESULT CInputDevice::Initialize(HINSTANCE hInstance, HWND hWnd)
{
	m_hWnd = hWnd;
	HRESULT hr = DirectInput8Create(hInstance, DIRECTINPUT_VERSION, IID_IDirectInput8W,
									reinterpret_cast<void**>(m_Input.GetAddressOf()), nullptr);

	if (FAILED(hr))
	{
		return hr;
	}

	if (FAILED(hr = m_Input->CreateDevice(GUID_SysKeyboard, &m_Keyboard, nullptr)) ||
		FAILED(hr = m_Input->CreateDevice(GUID_SysMouse, &m_Mouse, nullptr)) ||
		FAILED(hr = m_Keyboard->SetDataFormat(&c_dfDIKeyboard)) || FAILED(hr = m_Mouse->SetDataFormat(&c_dfDIMouse2)) ||
		FAILED(hr = m_Keyboard->SetCooperativeLevel(hWnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE)) ||
		FAILED(hr = m_Mouse->SetCooperativeLevel(hWnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE)))
	{
		return hr;
	}

	return S_OK;
}

unique_ptr<CInputDevice> CInputDevice::Create(HINSTANCE hInstance, HWND hWnd)
{
	auto pInstance = make_unique<CInputDevice>();

	if (FAILED(pInstance->Initialize(hInstance, hWnd)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END