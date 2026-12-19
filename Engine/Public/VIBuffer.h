#pragma once

#include "Component.h"

NS_BEGIN(Engine)

// 현재 렌더 스레드가 제출한 누적 작업량이다. 같은 스레드에서 두 시점의 차를 읽는다.
struct BUFFER_STATISTICS
{
	uint64_t iDraws{};
	uint64_t iVertices{};
};

class ENGINE_DLL CVIBuffer : public CComponent
{
protected:
	CVIBuffer(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CVIBuffer(const CVIBuffer& Prototype) = default;

public:
	~CVIBuffer() override;

public:
	// 정점과 인덱스를 입력 조립기에 연결한다. 호출자가 셰이더 패스를 적용한 뒤 Render로 제출한다.
	HRESULT Bind_Resources();
	HRESULT Render();
	static BUFFER_STATISTICS Get_Statistics();

protected:
	ComPtr<ID3D11Buffer> m_pVertices;
	ComPtr<ID3D11Buffer> m_pIndices;
	// 정점 버퍼는 정점 하나의 바이트 수를, DrawIndexed는 읽을 인덱스 개수를 쓴다.
	UINT m_Stride{};
	UINT m_VertexCount{};
	UINT m_IndexCount{};
};

NS_END
