#include "BackGround.h"

#include "GameInstance.h"
#include "Shader.h"
#include "Texture.h"
#include "Transform.h"
#include "VIBufferRect.h"

using namespace Engine;

NS_BEGIN(Client)

CBackGround::CBackGround(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pDeviceContext)
	: CUIObject{pDevice, pDeviceContext}
{
}

CBackGround::CBackGround(const CBackGround& Prototype) : CUIObject{Prototype}
{
}

CBackGround::~CBackGround()
{
}

// 이번 프레임의 위치가 정해진 뒤 그리기 목록에 넣는다. 그리는 순서는 Renderer가 정렬 층으로 정한다.
void CBackGround::Update_Late(f32_t)
{
	if (m_pState)
	{
		if (!m_pState->visible || m_pState->color.w <= 0)
		{
			return;
		}

		m_vColor = m_pState->color;

		const auto& r = m_pState->rect;

		Set_CanvasRect(r.x + r.w * .5f, r.y + r.h * .5f, r.w, r.h);
	}

	CGameInstance::Get().Add_RenderObject(RENDERGROUP::UI, static_pointer_cast<CGameObject>(shared_from_this()));
}

// 셰이더 상수 → 정점·색인 버퍼 → pass 적용 → 그리기 순서다(수업과 같다).
HRESULT CBackGround::Render()
{
	if (FAILED(Bind_ShaderResources()))
	{
		return E_FAIL;
	}

	if (FAILED(m_pVIBufferCom->Bind_Resources()))
	{
		return E_FAIL;
	}

	if (FAILED(m_pShaderCom->Begin(To_Index(
			(m_pTextureCom || (m_pState && m_pState->movieView)) ? VTXTEX_PASS::ALPHA_BLEND : VTXTEX_PASS::COLOR))))
	{
		return E_FAIL;
	}

	if (FAILED(m_pVIBufferCom->Render()))
	{
		return E_FAIL;
	}

	return S_OK;
}

// 월드 행렬은 Transform이, 시점·투영은 CUIObject의 캔버스 행렬이 넣는다. COLOR pass는 그림 없이 g_vColor만 칠한다.
HRESULT CBackGround::Bind_ShaderResources()
{
	if (FAILED(m_pTransformCom->Bind_ShaderResource(m_pShaderCom.get(), "g_WorldMatrix")))
	{
		return E_FAIL;
	}

	if (FAILED(Bind_ShaderResource(m_pShaderCom.get(), "g_ViewMatrix", D3D_TRANSFORM::VIEW)))
	{
		return E_FAIL;
	}

	if (FAILED(Bind_ShaderResource(m_pShaderCom.get(), "g_ProjMatrix", D3D_TRANSFORM::PROJ)))
	{
		return E_FAIL;
	}

	if (m_pTextureCom || (m_pState && m_pState->movieView))
	{
		const float4_t entireImage = m_pState ? m_pState->uv : float4_t{0, 0, 1, 1};

		if (FAILED(m_pShaderCom->Bind_Vector("g_vUVRect", &entireImage)) ||
			FAILED(m_pState && m_pState->movieView
					   ? m_pShaderCom->Bind_ShaderResourceView("g_Texture", m_pState->movieView.Get())
					   : m_pTextureCom->Bind_ShaderResource(m_pShaderCom.get(), "g_Texture", 0)))
		{
			return E_FAIL;
		}
	}

	if (FAILED(m_pShaderCom->Bind_Vector("g_vColor", &m_vColor)))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CBackGround::Initialize_Prototype()
{
	if (FAILED(CUIObject::Initialize_Prototype()))
	{
		return E_FAIL;
	}

	return S_OK;
}

// 부모가 캔버스 자리를 정한 뒤 색을 받고 그리기에 쓸 컴포넌트를 붙인다.
// 하나의 원형에서 만든 사본마다 다른 캔버스 영역과 텍스처를 지정할 수 있다.
HRESULT CBackGround::Initialize(void* pArg)
{
	if (FAILED(CUIObject::Initialize(pArg)))
	{
		return E_FAIL;
	}

	const auto& desc = *static_cast<const BACKGROUND_DESC*>(pArg);

	m_vColor = desc.vColor;
	m_pState = desc.state;

	if (!desc.textureTag.empty() &&
		FAILED(Add_Component(desc.textureLevel, desc.textureTag, L"Com_Texture", nullptr, m_pTextureCom)))
	{
		return E_FAIL;
	}

	if (FAILED(Ready_Components()))
	{
		return E_FAIL;
	}

	return S_OK;
}

// 사각형 정점 버퍼와 2D 셰이더는 MainApp이 STATIC에 한 번 등록한 원형을 복제한다.
HRESULT CBackGround::Ready_Components()
{
	if (FAILED(Add_Component(To_Index(LEVEL::STATIC), TEXT("Prototype_Component_Shader_VtxTex"), TEXT("Com_Shader"),
							 nullptr, m_pShaderCom)))
	{
		return E_FAIL;
	}

	if (FAILED(Add_Component(To_Index(LEVEL::STATIC), TEXT("Prototype_Component_VIBuffer_Rect"), TEXT("Com_VIBuffer"),
							 nullptr, m_pVIBufferCom)))
	{
		return E_FAIL;
	}

	return S_OK;
}

unique_ptr<CBackGround> CBackGround::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pDeviceContext)
{
	auto pInstance = unique_ptr<CBackGround>(new CBackGround(pDevice, pDeviceContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	return pInstance;
}

// 수업은 실패해도 사본을 돌려준다. 여기서는 nullptr을 돌려 Add_GameObjectToLayer가 실패를 받게 한다.
shared_ptr<CPrototype> CBackGround::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CBackGround>(new CBackGround(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
