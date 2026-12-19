#pragma once

#include "Engine_Defines.h"
#include "ScreenEffect.h"
#include <dxgi1_2.h>

NS_BEGIN(Engine)

class CGraphicDevice final
{
public:
	~CGraphicDevice();

public:
	// 백 버퍼를 지운 뒤 월드를 그리고, 필요하면 UI 직전에 후처리한다. Present로 완성한 화면을 보여 준다.
	HRESULT Begin_Draw(const float4_t& color);
	HRESULT Apply_ScreenEffect(SCREEN_EFFECT eMode);
	HRESULT Present();

public:
	// 창 메시지에서는 마지막 크기만 저장한다. 렌더 타깃 교체는 다음 Begin_Frame에서 처리한다.
	void Request_Resize(uint32_t width, uint32_t height);
	bool_t Has_PendingResize() const;
	HRESULT Apply_Resize();

public:
	const D3D11_VIEWPORT& Get_Viewport() const;
	IDXGISwapChain1* Get_SwapChain() const;
	ComPtr<ID3D11Device> Get_Device() const;
	ComPtr<ID3D11DeviceContext> Get_Context() const;
	float2_t Get_CanvasSize() const;

private:
	ComPtr<ID3D11Device> m_Device;
	ComPtr<ID3D11DeviceContext> m_Context;
	ComPtr<IDXGISwapChain1> m_Swap;
	ComPtr<ID3D11RenderTargetView> m_Target;
	CScreenEffect m_ScreenEffect;
	// 캔버스는 게임 좌표의 기준이다. 뷰포트는 실제 백 버퍼에서 화면 비율을 유지하는 영역이다.
	float2_t m_Canvas{};
	D3D11_VIEWPORT m_Viewport{};
	uint32_t m_Width{}, m_Height{};

private:
	HRESULT Initialize(const ENGINE_DESC& desc);
	HRESULT Ready_Target();

public:
	static unique_ptr<CGraphicDevice> Create(const ENGINE_DESC& desc);
};

NS_END
