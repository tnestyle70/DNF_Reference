#include "VIBuffer.h"

NS_BEGIN(Engine)

static thread_local BUFFER_STATISTICS g_BufferStatistics{};

CVIBuffer::CVIBuffer(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CComponent(move(pDevice), move(pContext))
{
}

CVIBuffer::~CVIBuffer() = default;

HRESULT CVIBuffer::Bind_Resources()
{
	if (!m_pVertices || !m_pIndices)
	{
		return E_UNEXPECTED;
	}

	// IA는 정점 4개의 주소·간격과 uint16 인덱스 6개를 기억한다. 연속된 같은 사각형은 이 연결을 재사용한다.
	const UINT offset = 0;

	m_pContext->IASetVertexBuffers(0, 1, m_pVertices.GetAddressOf(), &m_Stride, &offset);
	m_pContext->IASetIndexBuffer(m_pIndices.Get(), DXGI_FORMAT_R16_UINT, 0);
	m_pContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	return S_OK;
}

HRESULT CVIBuffer::Render()
{
	// 현재 패스와 변수로 인덱스 0~2, 3~5가 가리키는 두 삼각형을 제출한다. GPU 완료를 기다리지 않는다.
	m_pContext->DrawIndexed(m_IndexCount, 0, 0);
	++g_BufferStatistics.iDraws;
	g_BufferStatistics.iVertices += m_VertexCount;

	return S_OK;
}

BUFFER_STATISTICS CVIBuffer::Get_Statistics()
{
	return g_BufferStatistics;
}

NS_END
