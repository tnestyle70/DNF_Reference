#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

class ENGINE_DLL CLevel
{
protected:
	CLevel(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	virtual ~CLevel();

public:
	// 프레임의 카메라를 먼저 정한다. Update에서는 이번 장면에 필요한 객체를 렌더러에 제출할 수 있다.
	virtual void Update_Priority(f32_t) {}
	virtual void Update(f32_t fTimeDelta) = 0;
	virtual HRESULT Render();

protected:
	ComPtr<ID3D11Device> m_pDevice;
	ComPtr<ID3D11DeviceContext> m_pContext;

public:
	// 다음 프레임 시작에 호출한다. 성공한 레벨만 현재 레벨로 교체한다.
	virtual HRESULT Initialize() = 0;
};

NS_END