#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

class CGraphicDevice;
class CInputDevice;
class CSoundManager;
class CMoviePlayer;
class CTimerManager;
class CFontManager;
class CPrototypeManager;
class CObjectManager;
class CRenderer;
class CPipeLine;
class CLevelManager;
class CLevel;
class CPrototype;
class CComponent;
class CGameObject;

// Client는 이 창구로 프레임을 진행한다. 관리자의 구체적인 자료구조와 수명은 Engine 안에서 관리한다.
class ENGINE_DLL CGameInstance final
{
	friend struct CHeadlessClientFixture;
	NO_COPY(CGameInstance)

private:
	CGameInstance();
	~CGameInstance();

public:
	static CGameInstance& Get();

public:
	// Begin_Frame에서 창 크기·레벨 변경을 확정한다. Update_Engine이 등록한 객체를 그린 뒤 화면을 교체한다.
	HRESULT Begin_Frame();
	void Update_Engine(f32_t fTimeDelta);
	HRESULT Render_Begin(const float4_t& vClearColor);
	HRESULT Render();
	HRESULT Render_End();

public:
	// 기준 캔버스와 실제 창에 그려지는 뷰포트를 구분한다.
	void Set_ScreenEffect(SCREEN_EFFECT eMode);
	void Request_ResizeWindow(uint32_t iWinSizeX, uint32_t iWinSizeY);
	float2_t Get_CanvasSize() const;
	D3D11_VIEWPORT Get_Viewport() const;

public:
	// 영상 소유자가 받은 번호로 갱신·종료한다. 이전 레벨 소멸자가 새 영상의 장치를 닫지 않게 한다.
	HRESULT Open_Movie(const wstring& strPath, bool_t bMuted, bool_t bLoop, uint64_t& iOutHandle);
	HRESULT Update_Movie(uint64_t iHandle);
	ID3D11ShaderResourceView* Get_MovieView(uint64_t iHandle) const;
	bool_t Is_MovieFinished(uint64_t iHandle) const;
	void Close_Movie(uint64_t iHandle);

public:
	// 카메라는 우선 갱신에서 행렬을 쓰고, 스프라이트는 이번 프레임에 확정한 행렬을 읽는다.
	void XM_CALLCONV Set_Transform(D3D_TRANSFORM state, fmatrix_t matrix);
	const float4x4_t& Get_TransformFloat4x4(D3D_TRANSFORM state) const;

public:
	// 타이머마다 직전 측정 시각이 다르므로 갱신과 조회에 같은 태그를 쓴다.
	HRESULT Add_Timer(const wstring& strTimerTag);
	void Update_TimeDelta(wstring_view strTimerTag);
	f32_t Get_TimeDelta(wstring_view strTimerTag) const;

public:
	// 한 프레임의 입력을 한 번 읽어 둔다. 여러 객체가 같은 키의 변화를 조회할 수 있다.
	bool_t Is_KeyDown(uint8_t iKey) const;
	bool_t Is_KeyPressing(uint8_t iKey) const;
	bool_t Is_KeyUp(uint8_t iKey) const;
	bool_t Is_MouseDown(MOUSE_BUTTON eButton) const;
	bool_t Is_MousePressing(MOUSE_BUTTON eButton) const;
	bool_t Is_MouseUp(MOUSE_BUTTON eButton) const;
	int32_t Get_MouseMove(MOUSE_AXIS eAxis) const;
	bool_t Is_MouseInCanvas() const;
	float2_t Get_MouseCanvasPos() const;

public:
	// 변경 요청의 성공과 새 레벨의 초기화 성공은 시점이 다르다. 결과는 다음 Begin_Frame 뒤에 읽는다.
	HRESULT Request_ChangeLevel(uint32_t iLevelIndex, unique_ptr<CLevel> pNewLevel);
	// 현재 프레임 동안만 빌린다. 다음 Begin_Frame에서 레벨이 교체될 수 있다.
	const CLevel* Get_CurrentLevel() const;
	uint32_t Get_CurrentLevelIndex() const;
	HRESULT Get_LastLevelChangeResult() const;

public:
	// 레벨 번호와 태그로 원형을 찾고, 사본마다 다른 초기값을 pArg로 전달한다.
	HRESULT Add_Prototype(uint32_t iLevelIndex, const wstring& strPrototypeTag,
						  unique_ptr<CPrototype> pPrototype);
	shared_ptr<CPrototype> Clone_Prototype(uint32_t iLevelIndex, wstring_view strPrototypeTag, void* pArg);

public:
	// 레이어에서 객체를 찾은 뒤 그 객체의 태그로 컴포넌트를 빌린다.
	HRESULT Add_GameObjectToLayer(const LAYER_OBJECT_DESC& LayerObjectDesc);
	CComponent* Find_Component(uint32_t iLevelIndex, wstring_view strLayerTag, wstring_view strComponentTag,
							   uint32_t iIndex) const;

public:
	// 그룹에 등록한 객체는 다음 프레임의 Clear까지 살아 있다.
	HRESULT Add_RenderObject(RENDERGROUP eRenderGroup, shared_ptr<CGameObject> pRenderObject);

public:
	// 폰트 태그를 미리 등록하면 텍스트마다 서식을 다시 만들 필요가 없다.
	HRESULT Add_Font(const wstring& strFontTag, const wstring& strFontFamily, f32_t fSize, bool_t bBold);
	HRESULT Add_FileFont(const wstring& strFontTag, const wstring& strFile, f32_t fSize,
					 const wstring& strFamily = {});
	HRESULT Draw_Text(const TEXT_DESC& TextDesc);

public:
	// 파일 경로로 음원을 공유해도 재생과 정지는 각각의 발생 ID를 기준으로 한다.
	HRESULT Play_Sound(wstring_view occurrence, const wstring& path, f64_t offsetMs, f64_t durationMs,
					   f32_t fVolume = 1.f, bool_t bLoop = false);
	void Stop_Sound(wstring_view occurrence);
	HRESULT Set_Volume(f32_t volume);

private:
	// Release_Engine은 레벨과 렌더러를 먼저 해제하고 이들이 참조한 폰트 관리자와 그래픽 장치를 나중에 정리한다.
	unique_ptr<CGraphicDevice> m_pGraphicDevice{};
	unique_ptr<CInputDevice> m_pInputDevice{};
	unique_ptr<CSoundManager> m_pSoundManager{};
	unique_ptr<CMoviePlayer> m_pMoviePlayer;
	uint64_t m_MovieHandle{};
	unique_ptr<CTimerManager> m_pTimerManager{};
	unique_ptr<CFontManager> m_pFontManager{};
	unique_ptr<CPrototypeManager> m_pPrototypeManager{};
	unique_ptr<CObjectManager> m_pObjectManager{};
	unique_ptr<CRenderer> m_pRenderer{};
	unique_ptr<CPipeLine> m_pPipeLine{};
	unique_ptr<CLevelManager> m_pLevelManager{};

	// 초기화 때 정한 캔버스 크기와 프레임 경계를 넘어 유지할 상태다.
	float2_t m_vCanvasSize{};
	HRESULT m_LastLevelChange{S_OK};
	SCREEN_EFFECT m_eScreenEffect{SCREEN_EFFECT::OFF};

public:
	// 필수 관리자를 모두 준비한 뒤에 장치와 컨텍스트를 호출자에게 돌려준다.
	HRESULT Initialize_Engine(const ENGINE_DESC& EngineDesc, ComPtr<ID3D11Device>& pOutDevice,
							  ComPtr<ID3D11DeviceContext>& pOutDeviceContext);
	void Release_Engine();
};

NS_END
