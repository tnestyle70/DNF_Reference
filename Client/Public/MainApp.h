#pragma once

#include "Client_Defines.h"

NS_BEGIN(Client)

class IClientTool;

// 프레임 순서와 첫 레벨 시작만 맡는다. 화면별 기능은 Level·GameObject·UI가 가진다(4.9).
class CMainApp final
{
	NO_COPY(CMainApp)

private:
	CMainApp();

public:
	~CMainApp();

	// 프레임마다 레벨을 갱신한 다음, 같은 백 버퍼에 게임과 추가 화면을 차례로 그린다.
public:
	HRESULT Update(f32_t fTimeDelta);
	HRESULT Render();
	const string& Get_FrameError() const;

private:
	HRESULT Report_FrameError(const char* pStage, HRESULT hr);

	// 실행 진입점이 도구를 소유한다. 먼저 화면을 닫고 장치와 엔진을 차례로 반납한다.
private:
	IClientTool* m_pTool{};
	ComPtr<ID3D11Device> m_pDevice{};
	ComPtr<ID3D11DeviceContext> m_pDeviceContext{};
	string m_strFrameError{};
	Engine::SCREEN_EFFECT m_ePreviewEffect = Engine::SCREEN_EFFECT::OFF;

	// 객체 초기화와 공용 원형 등록, 첫 레벨 생성
private:
	HRESULT Initialize(IClientTool* pTool);
	HRESULT Ready_Fonts();
	HRESULT Ready_PrototypeForStatic();
	HRESULT Start_Level(LEVEL eStartLevel);

public:
	static unique_ptr<CMainApp> Create(IClientTool* pTool = nullptr);
};

NS_END
