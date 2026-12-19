#include "GameInstance.h"
#include "PipeLine.h"
#include "FontManager.h"
#include "GraphicDevice.h"
#include "InputDevice.h"
#include "SoundManager.h"
#include "MoviePlayer.h"
#include "LevelManager.h"
#include "ObjectManager.h"
#include "PrototypeManager.h"
#include "Renderer.h"
#include "TimerManager.h"

NS_BEGIN(Engine)

CGameInstance::CGameInstance() = default;

CGameInstance::~CGameInstance() = default;

// DLL이 지역 정적 객체를 단독 정의한다. EXE와 별도 도구에서도 같은 내보낸 함수를 통해 접근한다.
CGameInstance& CGameInstance::Get()
{
	static CGameInstance game;

	return game;
}

HRESULT CGameInstance::Begin_Frame()
{
	if (!m_pRenderer)
	{
		return E_UNEXPECTED;
	}

	m_pRenderer->Clear();

	if (m_pSoundManager)
	{
		m_pSoundManager->Collect_Finished();
	}

	if (m_pGraphicDevice->Has_PendingResize())
	{
		m_pFontManager->Release_Target();

		const HRESULT resize = m_pGraphicDevice->Apply_Resize();
		const HRESULT target = m_pFontManager->Ready_Target();

		if (FAILED(resize))
		{
			return resize;
		}

		if (FAILED(target))
		{
			return target;
		}
	}

	if (m_pLevelManager->Has_PendingLevel())
	{
		const uint32_t next = m_pLevelManager->Get_PendingLevelIndex();
		const uint32_t previous = m_pLevelManager->Get_CurrentLevelIndex();
		CObjectManager::SLOT oldObjects;
		CPrototypeManager::SLOT oldPrototypes;

		m_pObjectManager->Swap_Slot(next, oldObjects);
		m_pPrototypeManager->Swap_Slot(next, oldPrototypes);

		// 다음 레벨이 같은 번호여도 새 층과 원형은 빈 저장소에 만든다. 부분 실패 시 이전 인스턴스를 그대로 돌려놓는다.
		const HRESULT change = m_pLevelManager->Apply_PendingLevel();

		m_LastLevelChange = change;

		if (FAILED(change))
		{
			m_pObjectManager->Swap_Slot(next, oldObjects);
			m_pPrototypeManager->Swap_Slot(next, oldPrototypes);

			// 이전 레벨이 남았으면 그 화면이 다시 시도를 제공한다. 첫 레벨 실패만 프레임 시작 실패다.
			if (!previous)
			{
				return change;
			}
		}
		else if (previous && previous != next)
		{
			m_pObjectManager->Clear(previous);
			m_pPrototypeManager->Clear(previous);
		}
	}

	m_pInputDevice->Update_Input(m_pGraphicDevice->Get_Viewport(), m_vCanvasSize);

	return S_OK;
}

void CGameInstance::Update_Engine(f32_t elapsed)
{
	if (!m_pLevelManager)
	{
		return;
	}

	const uint32_t index = m_pLevelManager->Get_CurrentLevelIndex();

	m_pLevelManager->Update_Priority(elapsed);
	m_pObjectManager->Update_Priority(0, elapsed);

	if (index)
	{
		m_pObjectManager->Update_Priority(index, elapsed);
	}

	m_pPipeLine->Update();
	m_pObjectManager->Update(0, elapsed);

	if (index)
	{
		m_pObjectManager->Update(index, elapsed);
	}

	m_pObjectManager->Update_Late(0, elapsed);

	if (index)
	{
		m_pObjectManager->Update_Late(index, elapsed);
	}

	m_pLevelManager->Update(elapsed);
}

HRESULT CGameInstance::Render_Begin(const float4_t& color)
{
	return m_pGraphicDevice ? m_pGraphicDevice->Begin_Draw(color) : E_UNEXPECTED;
}

HRESULT CGameInstance::Render()
{
	if (!m_pRenderer)
	{
		return E_UNEXPECTED;
	}

	const HRESULT hr = m_pRenderer->Draw(m_pGraphicDevice.get(), m_eScreenEffect);

	return FAILED(hr) ? hr : m_pLevelManager->Render();
}

HRESULT CGameInstance::Render_End()
{
	return m_pGraphicDevice ? m_pGraphicDevice->Present() : E_UNEXPECTED;
}

void CGameInstance::Set_ScreenEffect(SCREEN_EFFECT eMode)
{
	if (To_Index(eMode) < To_Index(SCREEN_EFFECT::END))
	{
		m_eScreenEffect = eMode;
	}
}

void CGameInstance::Request_ResizeWindow(uint32_t x, uint32_t y)
{
	if (m_pGraphicDevice)
	{
		m_pGraphicDevice->Request_Resize(x, y);
	}
}

float2_t CGameInstance::Get_CanvasSize() const
{
	return m_vCanvasSize;
}

// 창과 렌더 타깃의 비율이 다르면 활성 영역에 여백이 생긴다. 렌더 스레드에서 사용 중인 값만 복사한다.
D3D11_VIEWPORT CGameInstance::Get_Viewport() const
{
	return m_pGraphicDevice ? m_pGraphicDevice->Get_Viewport() : D3D11_VIEWPORT{};
}

HRESULT CGameInstance::Open_Movie(const wstring& strPath, bool_t bMuted, bool_t bLoop, uint64_t& iOutHandle)
{
	if (!m_pGraphicDevice)
	{
		return E_UNEXPECTED;
	}

	if (!m_pMoviePlayer)
	{
		m_pMoviePlayer = make_unique<CMoviePlayer>(m_pGraphicDevice->Get_Device());
	}

	const HRESULT hr = m_pMoviePlayer->Open(strPath, bMuted, bLoop);

	if (SUCCEEDED(hr))
	{
		// 0은 영상이 없는 상태다. 교체가 성공해야 이전 레벨에서 보관한 번호를 무효화한다.
		++m_MovieHandle;

		if (m_MovieHandle == 0)
		{
			++m_MovieHandle;
		}

		iOutHandle = m_MovieHandle;
	}

	return hr;
}

HRESULT CGameInstance::Update_Movie(uint64_t iHandle)
{
	return iHandle && iHandle == m_MovieHandle && m_pMoviePlayer ? m_pMoviePlayer->Update() : E_INVALIDARG;
}

ID3D11ShaderResourceView* CGameInstance::Get_MovieView(uint64_t iHandle) const
{
	return iHandle && iHandle == m_MovieHandle && m_pMoviePlayer ? m_pMoviePlayer->Get_View() : nullptr;
}

bool_t CGameInstance::Is_MovieFinished(uint64_t iHandle) const
{
	return iHandle && iHandle == m_MovieHandle && m_pMoviePlayer && m_pMoviePlayer->Is_Finished();
}

void CGameInstance::Close_Movie(uint64_t iHandle)
{
	if (iHandle && iHandle == m_MovieHandle && m_pMoviePlayer)
	{
		m_pMoviePlayer->Close();
		++m_MovieHandle;
	}
}

void XM_CALLCONV CGameInstance::Set_Transform(D3D_TRANSFORM state, fmatrix_t matrix)
{
	m_pPipeLine->Set_Transform(state, matrix);
}

const float4x4_t& CGameInstance::Get_TransformFloat4x4(D3D_TRANSFORM state) const
{
	return m_pPipeLine->Get_TransformFloat4x4(state);
}

HRESULT CGameInstance::Add_Timer(const wstring& tag)
{
	return m_pTimerManager ? m_pTimerManager->Add_Timer(tag) : E_UNEXPECTED;
}

void CGameInstance::Update_TimeDelta(wstring_view tag)
{
	if (m_pTimerManager)
	{
		m_pTimerManager->Update_TimeDelta(tag);
	}
}

f32_t CGameInstance::Get_TimeDelta(wstring_view tag) const
{
	return m_pTimerManager ? m_pTimerManager->Get_TimeDelta(tag) : 0.f;
}

bool_t CGameInstance::Is_KeyDown(uint8_t k) const
{
	return m_pInputDevice && m_pInputDevice->Is_KeyDown(k);
}

bool_t CGameInstance::Is_KeyPressing(uint8_t k) const
{
	return m_pInputDevice && m_pInputDevice->Is_KeyPressing(k);
}

bool_t CGameInstance::Is_KeyUp(uint8_t k) const
{
	return m_pInputDevice && m_pInputDevice->Is_KeyUp(k);
}

bool_t CGameInstance::Is_MouseDown(MOUSE_BUTTON b) const
{
	return m_pInputDevice && m_pInputDevice->Is_MouseDown(b);
}

bool_t CGameInstance::Is_MousePressing(MOUSE_BUTTON b) const
{
	return m_pInputDevice && m_pInputDevice->Is_MousePressing(b);
}

bool_t CGameInstance::Is_MouseUp(MOUSE_BUTTON b) const
{
	return m_pInputDevice && m_pInputDevice->Is_MouseUp(b);
}

int32_t CGameInstance::Get_MouseMove(MOUSE_AXIS a) const
{
	return m_pInputDevice ? m_pInputDevice->Get_MouseMove(a) : 0;
}

bool_t CGameInstance::Is_MouseInCanvas() const
{
	return m_pInputDevice && m_pInputDevice->Is_MouseInCanvas();
}

float2_t CGameInstance::Get_MouseCanvasPos() const
{
	return m_pInputDevice ? m_pInputDevice->Get_MouseCanvasPos() : float2_t{};
}

HRESULT CGameInstance::Request_ChangeLevel(uint32_t index, unique_ptr<CLevel> level)
{
	if (!m_pLevelManager || !m_pPrototypeManager->Has_Index(index))
	{
		return E_INVALIDARG;
	}

	return m_pLevelManager->Request_Level(index, move(level));
}

const CLevel* CGameInstance::Get_CurrentLevel() const
{
	return m_pLevelManager ? m_pLevelManager->Get_CurrentLevel() : nullptr;
}

uint32_t CGameInstance::Get_CurrentLevelIndex() const
{
	return m_pLevelManager ? m_pLevelManager->Get_CurrentLevelIndex() : 0;
}

HRESULT CGameInstance::Get_LastLevelChangeResult() const
{
	return m_LastLevelChange;
}

HRESULT CGameInstance::Add_Prototype(uint32_t index, const wstring& tag, unique_ptr<CPrototype> prototype)
{
	return m_pPrototypeManager ? m_pPrototypeManager->Add_Prototype(index, tag, move(prototype)) : E_UNEXPECTED;
}

shared_ptr<CPrototype> CGameInstance::Clone_Prototype(uint32_t index, wstring_view tag, void* arg)
{
	return m_pPrototypeManager ? m_pPrototypeManager->Clone_Prototype(index, tag, arg) : nullptr;
}

HRESULT CGameInstance::Add_GameObjectToLayer(const LAYER_OBJECT_DESC& desc)
{
	if (!m_pObjectManager)
	{
		return E_UNEXPECTED;
	}

	auto copy = dynamic_pointer_cast<CGameObject>(
		Clone_Prototype(desc.iPrototypeLevelIndex, desc.strPrototypeTag, desc.pArg));

	return m_pObjectManager->Add_GameObject(desc.iLayerLevelIndex, desc.strLayerTag, move(copy));
}

CComponent* CGameInstance::Find_Component(uint32_t level, wstring_view layer, wstring_view component,
										  uint32_t index) const
{
	return m_pObjectManager ? m_pObjectManager->Find_Component(level, layer, component, index) : nullptr;
}

HRESULT CGameInstance::Add_RenderObject(RENDERGROUP group, shared_ptr<CGameObject> item)
{
	return m_pRenderer ? m_pRenderer->Add_RenderObject(group, move(item)) : E_UNEXPECTED;
}

HRESULT CGameInstance::Add_Font(const wstring& tag, const wstring& family, f32_t size, bool_t bold)
{
	return m_pFontManager ? m_pFontManager->Add_Font(tag, family, size, bold) : E_UNEXPECTED;
}

HRESULT CGameInstance::Add_FileFont(const wstring& strFontTag, const wstring& strFile, f32_t fSize,
					 const wstring& strFamily)
{
	return m_pFontManager ? m_pFontManager->Add_FileFont(strFontTag, strFile, fSize, strFamily) : E_UNEXPECTED;
}

HRESULT CGameInstance::Draw_Text(const TEXT_DESC& desc)
{
	return m_pFontManager ? m_pFontManager->Draw_Text(desc) : E_UNEXPECTED;
}

HRESULT CGameInstance::Play_Sound(wstring_view occurrence, const wstring& path, f64_t offsetMs, f64_t durationMs,
								 f32_t fVolume, bool_t bLoop)
{
	return m_pSoundManager ? m_pSoundManager->Play_Sound(occurrence, path, offsetMs, durationMs, fVolume, bLoop) : S_FALSE;
}

void CGameInstance::Stop_Sound(wstring_view occurrence)
{
	if (m_pSoundManager)
	{
		m_pSoundManager->Stop_Sound(occurrence);
	}
}

HRESULT CGameInstance::Set_Volume(f32_t volume)
{
	if (!isfinite(volume) || volume < 0.f || volume > 1.f)
	{
		return E_INVALIDARG;
	}

	const HRESULT hr = m_pSoundManager ? m_pSoundManager->Set_Volume(volume) : S_FALSE;

	// 영상 음성은 XAudio2를 통과하지 않는다. 디코더가 열리기 전에도 출력 크기를 보관한다.
	if (!m_pMoviePlayer && m_pGraphicDevice)
	{
		m_pMoviePlayer = make_unique<CMoviePlayer>(m_pGraphicDevice->Get_Device());
	}

	if (m_pMoviePlayer)
	{
		const HRESULT hrMovie = m_pMoviePlayer->Set_Volume(volume);
		if (FAILED(hrMovie))
		{
			return hrMovie;
		}
	}

	return hr;
}

HRESULT CGameInstance::Initialize_Engine(const ENGINE_DESC& desc, ComPtr<ID3D11Device>& device,
										 ComPtr<ID3D11DeviceContext>& context)
{
	if (m_pGraphicDevice || desc.iNumLevels < 2 || !desc.hInstance || To_Index(desc.eWinMode) >= To_Index(WINMODE::END))
	{
		return E_INVALIDARG;
	}

	auto graphics = CGraphicDevice::Create(desc);

	if (!graphics)
	{
		return E_FAIL;
	}

	auto input = CInputDevice::Create(desc.hInstance, desc.hWnd);
	auto sound = make_unique<CSoundManager>();

	if (FAILED(sound->Initialize()))
	{
		sound.reset();
	}

	auto font = CFontManager::Create(graphics.get());
	auto renderer = CRenderer::Create(font.get());

	if (!input || !font || !renderer)
	{
		return E_FAIL;
	}

	auto pipeline = make_unique<CPipeLine>();
	auto timer = make_unique<CTimerManager>();
	auto prototypes = make_unique<CPrototypeManager>(desc.iNumLevels);
	auto objects = make_unique<CObjectManager>(desc.iNumLevels);
	auto levels = make_unique<CLevelManager>();

	m_pGraphicDevice = move(graphics);
	m_pInputDevice = move(input);
	m_pSoundManager = move(sound);
	m_pTimerManager = move(timer);
	m_pFontManager = move(font);
	m_pPrototypeManager = move(prototypes);
	m_pObjectManager = move(objects);
	m_pRenderer = move(renderer);
	m_pPipeLine = move(pipeline);
	m_pLevelManager = move(levels);
	m_vCanvasSize = m_pGraphicDevice->Get_CanvasSize();
	device = m_pGraphicDevice->Get_Device();
	context = m_pGraphicDevice->Get_Context();

	return S_OK;
}

void CGameInstance::Release_Engine()
{
	m_pLevelManager.reset();
	m_pMoviePlayer.reset();
	++m_MovieHandle;
	m_pRenderer.reset();
	m_pPipeLine.reset();
	m_pObjectManager.reset();
	m_pPrototypeManager.reset();
	m_pFontManager.reset();
	m_pSoundManager.reset();
	m_pTimerManager.reset();
	m_pInputDevice.reset();
	m_pGraphicDevice.reset();
	m_eScreenEffect = SCREEN_EFFECT::OFF;
	m_vCanvasSize = {};
	m_LastLevelChange = S_OK;
}

NS_END
