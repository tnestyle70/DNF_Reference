#include "VIBufferRect.h"

NS_BEGIN(Engine)

CVIBufferRect::CVIBufferRect(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CVIBuffer(move(pDevice), move(pContext))
{
}

CVIBufferRect::~CVIBufferRect() = default;

HRESULT CVIBufferRect::Initialize_Prototype()
{
	if (FAILED(CComponent::Initialize_Prototype()))
	{
		return E_POINTER;
	}

	// 원점 중심 단위 사각형은 모든 자세가 공유한다. 픽셀 크기는 World, 잘라낼 칸은 UV로 바뀐다.
	// 매 프레임 버퍼를 다시 만들거나 Map하지 않아도 되므로 두 버퍼를 IMMUTABLE로 만든다.
	const VTXTEX vertices[]{{{-.5f, .5f, 0.f}, {0.f, 0.f}},
							{{.5f, .5f, 0.f}, {1.f, 0.f}},
							{{.5f, -.5f, 0.f}, {1.f, 1.f}},
							{{-.5f, -.5f, 0.f}, {0.f, 1.f}}};
	const uint16_t indices[]{0, 1, 2, 0, 2, 3};
	D3D11_BUFFER_DESC desc{};
	desc.ByteWidth = sizeof(vertices);
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	D3D11_SUBRESOURCE_DATA data{};
	data.pSysMem = vertices;
	ComPtr<ID3D11Buffer> vb;
	HRESULT result = m_pDevice->CreateBuffer(&desc, &data, vb.GetAddressOf());

	if (FAILED(result))
	{
		return result;
	}

	desc.ByteWidth = sizeof(indices);
	desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
	data.pSysMem = indices;
	ComPtr<ID3D11Buffer> ib;
	result = m_pDevice->CreateBuffer(&desc, &data, ib.GetAddressOf());

	if (FAILED(result))
	{
		return result;
	}

	m_pVertices = move(vb);
	m_pIndices = move(ib);
	m_Stride = sizeof(VTXTEX);
	m_VertexCount = static_cast<UINT>(size(vertices));
	m_IndexCount = static_cast<UINT>(size(indices));

	return S_OK;
}

unique_ptr<CVIBufferRect> CVIBufferRect::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	auto pInstance = unique_ptr<CVIBufferRect>(new CVIBufferRect(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CVIBufferRect::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CVIBufferRect>(new CVIBufferRect(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
