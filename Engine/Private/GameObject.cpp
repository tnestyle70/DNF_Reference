#include "GameObject.h"
#include "GameInstance.h"

NS_BEGIN(Engine)

CGameObject::CGameObject(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CPrototype(move(pDevice), move(pContext))
{
}

CGameObject::CGameObject(const CGameObject& Prototype) : CPrototype(Prototype) {}

CGameObject::~CGameObject() = default;

bool_t CGameObject::Is_Text() const
{
	return false;
}

CTransform* CGameObject::Get_Transform() const
{
	return m_pTransformCom.get();
}

CComponent* CGameObject::Find_Component(wstring_view strComponentTag) const
{
	const auto it = m_Components.find(strComponentTag);

	return it == m_Components.end() ? nullptr : it->second.get();
}

shared_ptr<CPrototype> CGameObject::Clone_Component(uint32_t iPrototypeLevelIndex, wstring_view strPrototypeTag, void* pArg)
{
	return CGameInstance::Get().Clone_Prototype(iPrototypeLevelIndex, strPrototypeTag, pArg);
}

HRESULT CGameObject::Initialize_Prototype()
{
	return m_pDevice && m_pContext ? S_OK : E_POINTER;
}

HRESULT CGameObject::Initialize(void* pArg)
{
	// Transform은 각 사본이 소유한다. 원형과 사본 사이에서 월드 행렬을 공유하지 않는다.
	auto pTransform = CTransform::Create(m_pDevice, m_pContext);

	if (!pTransform || FAILED(pTransform->Initialize(pArg)))
	{
		return E_FAIL;
	}

	shared_ptr<CTransform> pTransformCom(move(pTransform));

	if (!m_Components.emplace(g_szTransformComTag, pTransformCom).second)
	{
		return E_FAIL;
	}

	m_pTransformCom = move(pTransformCom);

	return S_OK;
}

NS_END