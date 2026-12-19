#pragma once

#include "Client_Defines.h"
#include "Texture.h"

NS_BEGIN(Client)

// 조인 전에는 worker만 m_Texture에 쓴다. MainApp 종료 시 장치와 컨텍스트보다 먼저 worker를 정리한다.
class CLoader final
{
	NO_COPY(CLoader)

private:
	CLoader(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLoader();

public:
	bool_t Is_Finished() const;
	HRESULT Get_Result() const;
	unique_ptr<Engine::CTexture> Take_Texture();

private:
	// 작업자는 결과를 마지막에 기록한다. 메인 스레드는 완료를 확인하고 합류한 뒤 텍스처를 꺼낸다.
	atomic<HRESULT> m_Result{E_PENDING};
	ComPtr<ID3D11Device> m_Device;
	ComPtr<ID3D11DeviceContext> m_Context;
	wstring m_Image;
	unique_ptr<Engine::CTexture> m_Texture;
	thread m_Worker;

private:
	HRESULT Initialize(LEVEL eNextLevel, const wstring& strImage);
	void Load();

public:
	static unique_ptr<CLoader> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext,
									  LEVEL eNextLevel, const wstring& strImage);
};

NS_END
