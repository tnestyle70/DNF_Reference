#include "Transform.h"
#include "Shader.h"

using namespace DirectX;

NS_BEGIN(Engine)

CTransform::CTransform(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CComponent(move(pDevice), move(pContext))
{
}

CTransform::~CTransform() = default;

vector_t XM_CALLCONV CTransform::Get_State(STATE state) const
{
	if (To_Index(state) >= To_Index(STATE::END))
	{
		return XMVectorZero();
	}

	return XMLoadFloat4x4(&m_World).r[To_Index(state)];
}

void XM_CALLCONV CTransform::Set_State(STATE state, fvector_t value)
{
	if (To_Index(state) < To_Index(STATE::END))
	{
		matrix_t matrix = XMLoadFloat4x4(&m_World);
		matrix.r[To_Index(state)] = value;
		XMStoreFloat4x4(&m_World, matrix);
	}
}

void CTransform::Scale(f32_t x, f32_t y, f32_t z)
{
	// 기존 회전축의 방향은 유지한다. 폭·높이가 0이 된 UI도 다시 양수 크기로 돌아올 수 있다.
	matrix_t world = XMLoadFloat4x4(&m_World);
	const matrix_t unit = XMMatrixIdentity();
	const f32_t sizes[]{x, y, z};

	for (size_t axis = 0; axis < 3; ++axis)
	{
		const vector_t basis =
			XMVector3Equal(world.r[axis], XMVectorZero()) ? unit.r[axis] : XMVector3Normalize(world.r[axis]);

		world.r[axis] = XMVectorScale(basis, sizes[axis]);
	}

	XMStoreFloat4x4(&m_World, world);
}

HRESULT CTransform::Bind_ShaderResource(CShader* pShader, const char* pName) const
{
	return pShader ? pShader->Bind_Matrix(pName, &m_World) : E_POINTER;
}

HRESULT CTransform::Initialize(void* pArg)
{
	XMStoreFloat4x4(&m_World, XMMatrixIdentity());

	if (pArg)
	{
		m_Desc = *static_cast<const TRANSFORM_DESC*>(pArg);
	}

	return S_OK;
}

unique_ptr<CTransform> CTransform::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	auto pInstance = unique_ptr<CTransform>(new CTransform(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	// GameObject도 Create로 만든 Transform을 직접 사용하므로 원형부터 단위 행렬을 갖는다.
	if (FAILED(pInstance->Initialize(nullptr)))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CTransform::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CTransform>(new CTransform(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END