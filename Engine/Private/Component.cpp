#include "Component.h"

NS_BEGIN(Engine)

CComponent::CComponent(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CPrototype(move(pDevice), move(pContext))
{
}

CComponent::~CComponent() = default;

HRESULT CComponent::Initialize_Prototype()
{
	return m_pDevice && m_pContext ? S_OK : E_POINTER;
}

HRESULT CComponent::Initialize(void*)
{
	return S_OK;
}

NS_END