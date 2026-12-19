#include "GraphicDevice.h"

NS_BEGIN(Engine)

CGraphicDevice::~CGraphicDevice()
{
	if (m_Swap)
	{
		m_Swap->SetFullscreenState(FALSE, nullptr);
	}
}

HRESULT CGraphicDevice::Begin_Draw(const float4_t& color)
{
	if (!m_Target)
	{
		return E_UNEXPECTED;
	}

	m_Context->OMSetRenderTargets(1, m_Target.GetAddressOf(), nullptr);
	m_Context->ClearRenderTargetView(m_Target.Get(), &color.x);
	m_Context->RSSetViewports(1, &m_Viewport);

	return S_OK;
}

HRESULT CGraphicDevice::Apply_ScreenEffect(SCREEN_EFFECT eMode)
{
	// 장치가 결정한 게임 뷰포트만 후처리해 창 바깥 여백과 UI 위치를 유지한다.
	if (FAILED(m_ScreenEffect.Apply(m_Context.Get(), m_Target.Get(), eMode, m_Viewport)))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CGraphicDevice::Present()
{
	return m_Swap->Present(1, 0);
}

void CGraphicDevice::Request_Resize(uint32_t width, uint32_t height)
{
	m_Width = width;
	m_Height = height;
}

bool_t CGraphicDevice::Has_PendingResize() const
{
	return m_Width && m_Height;
}

HRESULT CGraphicDevice::Apply_Resize()
{
	if (!Has_PendingResize())
	{
		return S_FALSE;
	}

	m_Context->OMSetRenderTargets(0, nullptr, nullptr);
	m_Target.Reset();
	HRESULT hr = m_Swap->ResizeBuffers(0, m_Width, m_Height, DXGI_FORMAT_UNKNOWN, 0);

	if (FAILED(hr))
	{
		Ready_Target();
		return hr;
	}

	hr = Ready_Target();

	if (SUCCEEDED(hr))
	{
		m_Width = m_Height = 0;
	}

	return hr;
}

const D3D11_VIEWPORT& CGraphicDevice::Get_Viewport() const
{
	return m_Viewport;
}

IDXGISwapChain1* CGraphicDevice::Get_SwapChain() const
{
	return m_Swap.Get();
}

ComPtr<ID3D11Device> CGraphicDevice::Get_Device() const
{
	return m_Device;
}

ComPtr<ID3D11DeviceContext> CGraphicDevice::Get_Context() const
{
	return m_Context;
}

float2_t CGraphicDevice::Get_CanvasSize() const
{
	return m_Canvas;
}

HRESULT CGraphicDevice::Initialize(const ENGINE_DESC& desc)
{
	if (!desc.hWnd || !desc.iWinSizeX || !desc.iWinSizeY || !desc.iCanvasSizeX || !desc.iCanvasSizeY)
	{
		return E_INVALIDARG;
	}

	m_Canvas = {static_cast<f32_t>(desc.iCanvasSizeX), static_cast<f32_t>(desc.iCanvasSizeY)};
	UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
	flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
	// 디버그 런타임이 없는 배포 PC에서는 동일 드라이버를 일반 플래그로 재시도한다.
	for (auto driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
	{
		for (;;)
		{
			const HRESULT hr =
				D3D11CreateDevice(nullptr, driver, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
								  m_Device.ReleaseAndGetAddressOf(), nullptr, m_Context.ReleaseAndGetAddressOf());

			if (hr == DXGI_ERROR_SDK_COMPONENT_MISSING && (flags & D3D11_CREATE_DEVICE_DEBUG))
			{
				flags &= ~D3D11_CREATE_DEVICE_DEBUG;
				continue;
			}

			break;
		}

		if (m_Device)
		{
			break;
		}
	}

	if (!m_Device)
	{
		return E_FAIL;
	}

	ComPtr<IDXGIDevice1> dxgi;
	ComPtr<IDXGIAdapter> adapter;
	ComPtr<IDXGIFactory2> factory;

	if (FAILED(m_Device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) ||
		FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
	{
		return E_FAIL;
	}

	// 이미 제출된 프레임이 여러 장 쌓여 키 입력보다 오래된 화면을 뒤늦게 표시하지 않도록 한다.
	if (FAILED(dxgi->SetMaximumFrameLatency(1)))
	{
		return E_FAIL;
	}

	DXGI_SWAP_CHAIN_DESC1 swap{};
	swap.Width = desc.iWinSizeX;
	swap.Height = desc.iWinSizeY;
	swap.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	swap.SampleDesc.Count = 1;
	swap.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	swap.BufferCount = 2;
	swap.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	swap.Scaling = DXGI_SCALING_STRETCH;
	HRESULT hr = factory->CreateSwapChainForHwnd(m_Device.Get(), desc.hWnd, &swap, nullptr, nullptr, &m_Swap);

	if (FAILED(hr))
	{
		return hr;
	}

	if (FAILED(hr = factory->MakeWindowAssociation(desc.hWnd, DXGI_MWA_NO_ALT_ENTER)))
	{
		return hr;
	}

	if (desc.eWinMode == WINMODE::FULL && FAILED(hr = m_Swap->SetFullscreenState(TRUE, nullptr)))
	{
		return hr;
	}

	return Ready_Target();
}

HRESULT CGraphicDevice::Ready_Target()
{
	ComPtr<ID3D11Texture2D> buffer;
	HRESULT hr = m_Swap->GetBuffer(0, IID_PPV_ARGS(&buffer));

	if (FAILED(hr))
	{
		return hr;
	}

	hr = m_Device->CreateRenderTargetView(buffer.Get(), nullptr, m_Target.ReleaseAndGetAddressOf());

	if (FAILED(hr))
	{
		return hr;
	}

	D3D11_TEXTURE2D_DESC desc{};
	buffer->GetDesc(&desc);

	const f32_t w = static_cast<f32_t>(desc.Width);
	const f32_t h = static_cast<f32_t>(desc.Height);
	const f32_t scale = min(w / m_Canvas.x, h / m_Canvas.y);

	m_Viewport = {
		(w - m_Canvas.x * scale) * .5f, (h - m_Canvas.y * scale) * .5f, m_Canvas.x * scale, m_Canvas.y * scale, 0, 1};

	return S_OK;
}

unique_ptr<CGraphicDevice> CGraphicDevice::Create(const ENGINE_DESC& desc)
{
	auto pInstance = make_unique<CGraphicDevice>();

	if (FAILED(pInstance->Initialize(desc)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
