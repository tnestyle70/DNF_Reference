#include "MainApp.h"
#include "SceneAudio.h"
#include "ClientSettings.h"
#include "ClientTool.h"
#include <dinput.h>

#include "LevelLoading.h"
#include "NetworkManager.h"
#include "UIInputRouter.h"
#include "BackGround.h"
#include "UIText.h"

#include "GameInstance.h"
#include "Shader.h"
#include "SpriteAsset.h"
#include "VIBufferRect.h"

using namespace Engine;

NS_BEGIN(Client)

CMainApp::CMainApp()
{
}

// Engine을 시작한 쪽이 끝낸다. 장치 참조를 먼저 놓아야 Engine이 장치를 마지막으로 해제한다.
CMainApp::~CMainApp()
{
	if (m_pTool)
	{
		// 보조 뷰포트와 레벨 세션이 장치를 빌린다. 네트워크 및 엔진보다 먼저 종료한다.
		m_pTool->Shutdown();
	}

	CUIInputRouter::Get().Reset();
	CSceneAudio::Get().Reset();
	IGameSession::Disconnect();
	m_pDeviceContext.Reset();
	m_pDevice.Reset();
	CGameInstance::Get().Release_Engine();
}

// 창 크기·레벨 교체·입력 표본을 먼저 확정한 뒤 객체를 갱신한다.
HRESULT CMainApp::Update(f32_t fTimeDelta)
{
	if (m_pTool)
	{
		// 도구가 제출한 레벨 변경은 객체 순회가 시작되기 전에 한 번만 처리한다.
		m_pTool->Update_ChangeLevel(fTimeDelta);
	}

	const HRESULT hr = CGameInstance::Get().Begin_Frame();

	if (FAILED(hr))
	{
		return Report_FrameError("Begin_Frame", hr);
	}

	if (m_pTool)
	{
		m_pTool->Finish_ChangeLevel();
	}

	CSceneAudio::Get().Begin_Frame();
	CUIInputRouter::Get().Begin_Frame();
	CNetworkManager::Get().Tick();

	// 화면 효과 비교는 현재 실행에만 유지한다. 단축키를 다시 지정하는 중에는 입력을 가로채지 않는다.
	if (CGameInstance::Get().Is_KeyDown(DIK_F9) && CClientSettings::Get().Get_Binding() < 0)
	{
		const uint32_t iNext = (To_Index(m_ePreviewEffect) + 1) % To_Index(SCREEN_EFFECT::END);

		m_ePreviewEffect = static_cast<SCREEN_EFFECT>(iNext);
		CGameInstance::Get().Set_ScreenEffect(m_ePreviewEffect);
	}

	CGameInstance::Get().Update_Engine(fTimeDelta);
	CUIInputRouter::Get().End_Frame();
	CSceneAudio::Get().End_Frame();

	return S_OK;
}

// 백 버퍼 전체를 검게 지운 뒤 16:9 뷰포트 안에 그린다. 남는 띠가 레터박스가 된다.
HRESULT CMainApp::Render()
{
	if (m_pTool)
	{
		m_pTool->Begin_Render();
	}

	const float4_t vClearColor{0.f, 0.f, 0.f, 1.f};

	HRESULT hr = CGameInstance::Get().Render_Begin(vClearColor);

	if (FAILED(hr))
	{
		return Report_FrameError("Render_Begin", hr);
	}

	hr = CGameInstance::Get().Render();

	if (FAILED(hr))
	{
		return Report_FrameError("Render", hr);
	}

	if (m_pTool)
	{
		// HUD와 도구의 그리기를 마친다. 화면 표시는 게임 창부터 시작한다.
		m_pTool->Render();
	}

	hr = CGameInstance::Get().Render_End();

	if (FAILED(hr))
	{
		return Report_FrameError("Render_End", hr);
	}

	if (m_pTool && FAILED(hr = m_pTool->Present_Windows()))
	{
		return Report_FrameError("Present_Windows", hr);
	}

	return S_OK;
}

const string& CMainApp::Get_FrameError() const
{
	return m_strFrameError;
}

// Run_Frames가 이 문구를 한 번만 표시한다. 실패한 단계와 서버가 확정한 맵을 남겨
// F1 요청이 거절된 경우와 이미 이동한 뒤 화면 제출이 실패한 경우를 구분한다.
HRESULT CMainApp::Report_FrameError(const char* pStage, HRESULT hr)
{
	const auto* pState = IGameSession::Get().Get_Replication().Get_State();

	m_strFrameError = format("MainApp / {} failed (0x{:08X})\nLevel {}", pStage, static_cast<uint32_t>(hr),
							 CGameInstance::Get().Get_CurrentLevelIndex());

	if (pState)
	{
		m_strFrameError += format(" / Map {} / Tick {}", pState->map, pState->tick);
	}

	// 장치 손실의 실제 원인은 Present의 반환값과 다를 수 있다. 정상 장치에서는 추가 문구를 생략한다.
	const HRESULT hrDevice = m_pDevice->GetDeviceRemovedReason();

	if (FAILED(hrDevice))
	{
		m_strFrameError += format("\nDevice removed (0x{:08X})", static_cast<uint32_t>(hrDevice));
	}

	OutputDebugStringA(m_strFrameError.c_str());

	if (m_pTool)
	{
		m_pTool->Report_Error(m_strFrameError);
	}

	return hr;
}

// Engine 시작 → 글꼴 → 모든 레벨이 쓰는 원형 → 첫 레벨 요청 순서다. 창 크기는 지금 클라이언트 영역에서 읽는다.
HRESULT CMainApp::Initialize(IClientTool* pTool)
{
	RECT ClientRect{};

	if (!GetClientRect(g_hWnd, &ClientRect))
	{
		return E_FAIL;
	}

	ENGINE_DESC EngineDesc{};
	EngineDesc.hInstance = g_hInstance;
	EngineDesc.hWnd = g_hWnd;
	EngineDesc.eWinMode = WINMODE::WIN;
	EngineDesc.iNumLevels = To_Index(LEVEL::END);
	EngineDesc.iWinSizeX = static_cast<uint32_t>(ClientRect.right - ClientRect.left);
	EngineDesc.iWinSizeY = static_cast<uint32_t>(ClientRect.bottom - ClientRect.top);
	EngineDesc.iCanvasSizeX = static_cast<uint32_t>(g_iCanvasSizeX);
	EngineDesc.iCanvasSizeY = static_cast<uint32_t>(g_iCanvasSizeY);

	if (FAILED(CGameInstance::Get().Initialize_Engine(EngineDesc, m_pDevice, m_pDeviceContext)))
	{
		return E_FAIL;
	}

	if (FAILED(Ready_Fonts()))
	{
		return E_FAIL;
	}

	if (FAILED(Ready_PrototypeForStatic()))
	{
		return E_FAIL;
	}

	if (FAILED(Start_Level(LEVEL::LOBBY)))
	{
		return E_FAIL;
	}

	if (pTool && FAILED(pTool->Initialize(g_hWnd, m_pDevice.Get(), m_pDeviceContext.Get())))
	{
		return E_FAIL;
	}

	m_pTool = pTool;

	return S_OK;
}

HRESULT CMainApp::Ready_Fonts()
{
	return CUIText::Add_Font(L"Font_Default", 16.f);
}

// 모든 레벨이 함께 쓰는 원형을 STATIC에 한 번 등록한다. 사각형 정점 버퍼와 2D 셰이더 하나로 UI와 2D 세계를 모두 그린다.
HRESULT CMainApp::Ready_PrototypeForStatic()
{
	if (FAILED(CGameInstance::Get().Add_Prototype(To_Index(LEVEL::STATIC), TEXT("Prototype_Component_VIBuffer_Rect"),
												  CVIBufferRect::Create(m_pDevice, m_pDeviceContext))))
	{
		return E_FAIL;
	}

	if (FAILED(CGameInstance::Get().Add_Prototype(
			To_Index(LEVEL::STATIC), TEXT("Prototype_Component_Shader_VtxTex"),
			CShader::Create(m_pDevice, m_pDeviceContext, TEXT("Shader_VtxTex"), VTXTEX::Elements))))
	{
		return E_FAIL;
	}

	// 사각형과 셰이더가 등록된 뒤에만 스프라이트 원형을 준비할 수 있다.
	if (FAILED(CGameInstance::Get().Add_Prototype(
		To_Index(LEVEL::STATIC),
		L"Prototype_Component_Sprite",
		CSpriteAsset::Create_SpritePrototype(m_pDevice, m_pDeviceContext))))
	{
		return E_FAIL;
	}

	if (FAILED(CGameInstance::Get().Add_Prototype(To_Index(LEVEL::STATIC), L"Prototype_GameObject_BackGround",
												  CBackGround::Create(m_pDevice, m_pDeviceContext))) ||
		FAILED(CGameInstance::Get().Add_Prototype(To_Index(LEVEL::STATIC), L"Prototype_GameObject_Text",
												  CUIText::Create(m_pDevice, m_pDeviceContext))))
	{
		return E_FAIL;
	}

	return S_OK;
}

// 첫 레벨도 로딩 레벨을 거친다. Request_ChangeLevel은 요청만 받고, 실제 교체는 첫 프레임의 Begin_Frame이 한다.
HRESULT CMainApp::Start_Level(LEVEL eStartLevel)
{
	unique_ptr<CLevelLoading> pLevelLoading{CLevelLoading::Create(m_pDevice, m_pDeviceContext, eStartLevel)};

	if (!pLevelLoading)
	{
		return E_FAIL;
	}

	if (FAILED(CGameInstance::Get().Request_ChangeLevel(To_Index(LEVEL::LOADING), move(pLevelLoading))))
	{
		return E_FAIL;
	}

	return S_OK;
}

unique_ptr<CMainApp> CMainApp::Create(IClientTool* pTool)
{
	auto pInstance = unique_ptr<CMainApp>(new CMainApp());

	if (FAILED(pInstance->Initialize(pTool)))
	{
		MSG_BOX("Failed to initialize CMainApp");
		return nullptr;
	}

	return pInstance;
}

NS_END
