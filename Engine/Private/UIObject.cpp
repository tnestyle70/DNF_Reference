#include "UIObject.h"

#include "GameInstance.h"
#include "Shader.h"
#include "Transform.h"

using namespace DirectX;

NS_BEGIN(Engine)

CUIObject::CUIObject(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pDeviceContext)
	: CGameObject{pDevice, pDeviceContext}
{
}

CUIObject::CUIObject(const CUIObject& Prototype) : CGameObject{Prototype} {}

CUIObject::~CUIObject() {}

int32_t CUIObject::Get_SortLayer() const
{
	return m_iSortLayer;
}

bool_t CUIObject::Is_Text() const
{
	return m_bText;
}

// 자기 시점·투영 행렬 하나를 셰이더 상수에 넣는다. 월드 행렬은 Transform이 넣는다.
HRESULT CUIObject::Bind_ShaderResource(CShader* pShader, const char* pConstantName, D3D_TRANSFORM eTransform) const
{
	if (!pShader || To_Index(eTransform) >= To_Index(D3D_TRANSFORM::END))
	{
		return E_INVALIDARG;
	}

	if (FAILED(pShader->Bind_Matrix(pConstantName, &m_TransformMatrices[To_Index(eTransform)])))
	{
		return E_FAIL;
	}

	return S_OK;
}

// 캔버스 좌표(왼쪽 위 원점, 아래로 +Y)를 직교 투영 공간(가운데 원점, 위로 +Y)으로 옮긴다.
// 사각형 정점이 -0.5~0.5이므로 크기를 배율로 곱하면 캔버스 픽셀 크기가 된다. 움직이는 UI는 이 함수를 다시 부른다.
void CUIObject::Set_CanvasRect(f32_t fX, f32_t fY, f32_t fSizeX, f32_t fSizeY)
{
	m_fX = fX;
	m_fY = fY;
	m_fSizeX = fSizeX;
	m_fSizeY = fSizeY;

	const float2_t vCanvasSize{CGameInstance::Get().Get_CanvasSize()};

	m_pTransformCom->Scale(fSizeX, fSizeY, 1.f);
	m_pTransformCom->Set_State(STATE::POSITION,
							   XMVectorSet(fX - vCanvasSize.x * 0.5f, -fY + vCanvasSize.y * 0.5f, 0.f, 1.f));
}

HRESULT CUIObject::Initialize_Prototype()
{
	return S_OK;
}

// 부모가 Transform을 만든 뒤 캔버스 자리와 크기를 넣는다. 배치 정보가 없는 UI는 만들 수 없다.
HRESULT CUIObject::Initialize(void* pArg)
{
	if (!pArg)
	{
		return E_FAIL;
	}

	const auto* pDesc = static_cast<const UIOBJECT_DESC*>(pArg);
	const float2_t vCanvasSize = CGameInstance::Get().Get_CanvasSize();

	if (!(vCanvasSize.x > 0 && vCanvasSize.y > 0) || !isfinite(vCanvasSize.x) || !isfinite(vCanvasSize.y) ||
		!isfinite(pDesc->fX) || !isfinite(pDesc->fY) || !(pDesc->fSizeX >= 0 && pDesc->fSizeY >= 0) ||
		!isfinite(pDesc->fSizeX) || !isfinite(pDesc->fSizeY))
	{
		return E_INVALIDARG;
	}

	if (FAILED(CGameObject::Initialize(pArg)))
	{
		return E_FAIL;
	}

	m_iSortLayer = pDesc->iSortLayer;
	m_bText = pDesc->bText;
	Set_CanvasRect(pDesc->fX, pDesc->fY, pDesc->fSizeX, pDesc->fSizeY);

	XMStoreFloat4x4(&m_TransformMatrices[To_Index(D3D_TRANSFORM::VIEW)], XMMatrixIdentity());
	XMStoreFloat4x4(&m_TransformMatrices[To_Index(D3D_TRANSFORM::PROJ)],
					XMMatrixOrthographicLH(vCanvasSize.x, vCanvasSize.y, 0.f, 1.f));

	return S_OK;
}

NS_END