#pragma once

#include "VIBuffer.h"

NS_BEGIN(Engine)

class ENGINE_DLL CVIBufferRect final : public CVIBuffer
{
private:
	CVIBufferRect(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CVIBufferRect(const CVIBufferRect& Prototype) = default;

public:
	~CVIBufferRect() override;

public:
	// 사각형 정점 4개와 삼각형 두 개의 인덱스 6개를 원형에서 만들고 모든 사본이 공유한다.
	HRESULT Initialize_Prototype() override;
	static unique_ptr<CVIBufferRect> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END