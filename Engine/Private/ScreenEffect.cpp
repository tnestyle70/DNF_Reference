#include "ScreenEffect.h"

#include "Shader.h"
#include "VIBufferRect.h"

NS_BEGIN(Engine)

CScreenEffect::CScreenEffect() = default;

CScreenEffect::~CScreenEffect() = default;

// 픽셀 중심이 영역 안에 들어오는 첫 정수 좌표다. 화면 왼쪽이나 위로 넘어간 편집 영역도 잘라낸다.
static uint32_t Clip_Edge(f32_t fEdge, uint32_t iLimit)
{
	return static_cast<uint32_t>(clamp(ceil(fEdge - .5f), 0.f, static_cast<f32_t>(iLimit)));
}

HRESULT CScreenEffect::Apply(ID3D11DeviceContext* pContext, ID3D11RenderTargetView* pTarget,
							 SCREEN_EFFECT eMode, const D3D11_VIEWPORT& Viewport)
{
	// 판단 1. 기본 화면에서는 셰이더 준비와 백 버퍼 복사를 모두 생략한다.
	if (eMode == SCREEN_EFFECT::OFF)
	{
		return S_OK;
	}

	if (!pContext || !pTarget || To_Index(eMode) >= To_Index(SCREEN_EFFECT::END) ||
		!isfinite(Viewport.TopLeftX) || !isfinite(Viewport.TopLeftY) ||
		!isfinite(Viewport.Width) || !isfinite(Viewport.Height) ||
		Viewport.Width <= 0 || Viewport.Height <= 0)
	{
		return E_FAIL;
	}

	ComPtr<ID3D11Resource> pResource;
	ComPtr<ID3D11Texture2D> pSurface;
	pTarget->GetResource(pResource.GetAddressOf());

	if (FAILED(pResource.As(&pSurface)))
	{
		return E_FAIL;
	}

	D3D11_TEXTURE2D_DESC Desc{};
	pSurface->GetDesc(&Desc);

	if (Desc.ArraySize != 1 || Desc.MipLevels != 1 || Desc.SampleDesc.Count != 1)
	{
		return E_FAIL;
	}

	// 판단 2. 미리보기가 화면 밖에 있으면 이번 프레임은 적용할 픽셀이 없다.
	const D3D11_BOX Box{Clip_Edge(Viewport.TopLeftX, Desc.Width), Clip_Edge(Viewport.TopLeftY, Desc.Height), 0,
						Clip_Edge(Viewport.TopLeftX + Viewport.Width, Desc.Width),
						Clip_Edge(Viewport.TopLeftY + Viewport.Height, Desc.Height), 1};

	if (Box.left >= Box.right || Box.top >= Box.bottom)
	{
		return S_OK;
	}

	if (FAILED(Ready_Program(pContext)) ||
		FAILED(Ready_Copy(Box.right - Box.left, Box.bottom - Box.top, Desc.Format)))
	{
		return E_FAIL;
	}

	// DX11은 동일한 표면을 읽기와 쓰기에 동시에 연결할 수 없다. 현재 영역만 독립 텍스처로 복사한다.
	D3D11_VIEWPORT Saved[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
	UINT iCount = static_cast<UINT>(size(Saved));
	pContext->RSGetViewports(&iCount, Saved);
	pContext->OMSetRenderTargets(0, nullptr, nullptr);
	pContext->CopySubresourceRegion(m_pCopy.Get(), 0, 0, 0, 0, pSurface.Get(), 0, &Box);
	pContext->OMSetRenderTargets(1, &pTarget, nullptr);

	const D3D11_VIEWPORT Area{f32_t(Box.left), f32_t(Box.top), f32_t(m_CopyDesc.Width), f32_t(m_CopyDesc.Height), 0, 1};
	pContext->RSSetViewports(1, &Area);

	const bool_t bFailed = FAILED(Draw_Effect(eMode));
	ID3D11ShaderResourceView* pEmpty = nullptr;
	pContext->PSSetShaderResources(0, 1, &pEmpty);
	pContext->RSSetViewports(iCount, Saved);

	if (FAILED(m_pShader->Bind_ShaderResourceView("g_Texture", nullptr)) || bFailed)
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CScreenEffect::Draw_Effect(SCREEN_EFFECT eMode)
{
	const float4_t vInput{f32_t(m_CopyDesc.Width), f32_t(m_CopyDesc.Height), f32_t(To_Index(eMode)),
						  f32_t(GetTickCount64() % 1000) * .001f};

	if (FAILED(m_pShader->Bind_Vector("g_vScreenEffect", &vInput)) ||
		FAILED(m_pShader->Bind_ShaderResourceView("g_Texture", m_pView.Get())) ||
		FAILED(m_pRect->Bind_Resources()) ||
		FAILED(m_pShader->Begin(To_Index(VTXTEX_PASS::SCREEN_EFFECT))) ||
		FAILED(m_pRect->Render()))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CScreenEffect::Ready_Program(ID3D11DeviceContext* pContext)
{
	if (pContext == m_pContext.Get())
	{
		return S_OK;
	}

	// 컨텍스트가 바뀌면 그 장치에서 사각형과 FX11 프로그램을 다시 만든다.
	// 후처리용 프로그램은 스프라이트 셰이더의 상수를 덮어쓰지 않는다.
	ComPtr<ID3D11Device> pDevice;
	pContext->GetDevice(pDevice.GetAddressOf());

	auto pShader = CShader::Create(pDevice, pContext, L"Shader_VtxTex", VTXTEX::Elements);
	auto pRect = CVIBufferRect::Create(pDevice, pContext);

	if (!pShader || !pRect)
	{
		return E_FAIL;
	}

	m_pContext = pContext;
	m_pShader = move(pShader);
	m_pRect = move(pRect);
	m_pView.Reset();
	m_pCopy.Reset();

	return S_OK;
}

HRESULT CScreenEffect::Ready_Copy(uint32_t iWidth, uint32_t iHeight, DXGI_FORMAT eFormat)
{
	if (m_pCopy && m_CopyDesc.Width == iWidth && m_CopyDesc.Height == iHeight && m_CopyDesc.Format == eFormat)
	{
		return S_OK;
	}

	// 크기나 포맷을 변경할 때도 새 SRV까지 준비되어야 이전 복사본을 교체한다.
	D3D11_TEXTURE2D_DESC Desc{};
	Desc.Width = iWidth;
	Desc.Height = iHeight;
	Desc.MipLevels = Desc.ArraySize = Desc.SampleDesc.Count = 1;
	Desc.Format = eFormat;
	Desc.Usage = D3D11_USAGE_DEFAULT;
	Desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	ComPtr<ID3D11Device> pDevice;

	m_pContext->GetDevice(pDevice.GetAddressOf());
	ComPtr<ID3D11Texture2D> pCopy;
	ComPtr<ID3D11ShaderResourceView> pView;

	if (FAILED(pDevice->CreateTexture2D(&Desc, nullptr, pCopy.GetAddressOf())) ||
		FAILED(pDevice->CreateShaderResourceView(pCopy.Get(), nullptr, pView.GetAddressOf())))
	{
		return E_FAIL;
	}

	m_pCopy = move(pCopy);
	m_pView = move(pView);
	m_CopyDesc = Desc;

	return S_OK;
}

NS_END
