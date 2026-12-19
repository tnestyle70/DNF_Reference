#pragma once

#include "Prototype.h"

NS_BEGIN(Engine)

// GPU 자원은 각 원형이 만들고 사본은 같은 장치·컨텍스트를 사용한다.
class ENGINE_DLL CComponent : public CPrototype
{
protected:
	CComponent(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CComponent(const CComponent& Prototype) = default;

public:
	~CComponent() override;

public:
	// 원형과 사본의 초기화가 따로 필요 없는 부품은 이 기본 구현을 그대로 사용한다.
	HRESULT Initialize_Prototype() override;
	HRESULT Initialize(void* pArg) override;
};

NS_END