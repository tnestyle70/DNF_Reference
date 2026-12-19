#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

// 원형은 등록자가 단독 소유하고 사본만 shared_from_this로 Layer·Renderer에 수명을 넘긴다.
class ENGINE_DLL CPrototype : public enable_shared_from_this<CPrototype>
{
protected:
	CPrototype(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CPrototype(const CPrototype& Prototype);

public:
	virtual ~CPrototype();

protected:
	// 원형과 사본이 같은 장치로 자원을 만들고 같은 컨텍스트에 그리기 명령을 제출한다.
	ComPtr<ID3D11Device> m_pDevice;
	ComPtr<ID3D11DeviceContext> m_pContext;

public:
	// 원형에서 공유 자원을 준비한다. Clone은 사본을 만든 뒤 Initialize에 객체별 설정을 전달한다.
	virtual HRESULT Initialize_Prototype() = 0;
	virtual HRESULT Initialize(void* pArg) = 0;
	virtual shared_ptr<CPrototype> Clone(void* pArg) = 0;
};

NS_END