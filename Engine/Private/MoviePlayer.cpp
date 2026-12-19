#include "MoviePlayer_Playback.h"

NS_BEGIN(Engine)

HRESULT STDMETHODCALLTYPE CMovieEvents::EventNotify(DWORD event, DWORD_PTR first, DWORD second)
{
	switch (event)
	{
	case MF_MEDIA_ENGINE_EVENT_NOTIFYSTABLESTATE:
		if (first)
		{
			SetEvent(reinterpret_cast<HANDLE>(first));
		}
		break;
	case MF_MEDIA_ENGINE_EVENT_CANPLAY:
		m_Ready.store(true);
		break;
	case MF_MEDIA_ENGINE_EVENT_ENDED:
		m_Ended.store(true);
		break;
	case MF_MEDIA_ENGINE_EVENT_ERROR:
		m_Error.store(FAILED(static_cast<HRESULT>(second)) ? static_cast<HRESULT>(second) : E_FAIL);
		break;
	}

	return S_OK;
}

CMoviePlayer::PLAYBACK::~PLAYBACK()
{
	if (engine)
	{
		engine->Shutdown();
	}
}

CMoviePlayer::CMoviePlayer(ComPtr<ID3D11Device> device) : m_Device(move(device))
{
}

CMoviePlayer::~CMoviePlayer()
{
	Close();

	if (m_bStarted)
	{
		MFShutdown();
	}
}

HRESULT CMoviePlayer::Update()
{
	if (!m_Playback)
	{
		return S_FALSE;
	}

	auto& current = *m_Playback;
	const HRESULT fault = current.events->m_Error.load();

	if (FAILED(fault))
	{
		return fault;
	}

	if (!current.events->m_Ready.load())
	{
		return S_FALSE;
	}

	if (current.events->m_Ended.load())
	{
		if (!current.loop)
		{
			return S_FALSE;
		}

		const HRESULT rewind = current.engine->SetCurrentTime(0.);

		if (FAILED(rewind))
		{
			return rewind;
		}

		current.events->m_Ended.store(false);
		current.playing = false;
	}

	if (!current.playing)
	{
		const HRESULT hr = current.engine->Play();

		if (FAILED(hr))
		{
			return hr;
		}

		current.playing = true;
	}

	LONGLONG presentationTime{};
	HRESULT hr = current.engine->OnVideoStreamTick(&presentationTime);

	if (hr != S_OK)
	{
		return hr;
	}

	DWORD width{}, height{};
	hr = current.engine->GetNativeVideoSize(&width, &height);

	if (FAILED(hr))
	{
		return hr;
	}

	if (!width || !height || width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
		height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
	{
		return MF_E_INVALIDMEDIATYPE;
	}

	ComPtr<ID3D11Texture2D> texture = current.texture;
	ComPtr<ID3D11ShaderResourceView> view = current.view;

	if (!texture || current.width != width || current.height != height)
	{
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = width;
		desc.Height = height;
		desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		hr = m_Device->CreateTexture2D(&desc, nullptr, texture.ReleaseAndGetAddressOf());

		if (FAILED(hr))
		{
			return hr;
		}

		hr = m_Device->CreateShaderResourceView(texture.Get(), nullptr, view.ReleaseAndGetAddressOf());

		if (FAILED(hr))
		{
			return hr;
		}
	}

	RECT target{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
	MFVideoNormalizedRect source{0.f, 0.f, 1.f, 1.f};
	MFARGB black{0, 0, 0, 255};
	hr = current.engine->TransferVideoFrame(texture.Get(), &source, &target, &black);

	if (FAILED(hr))
	{
		return hr;
	}

	current.texture = move(texture);
	current.view = move(view);
	current.width = width;
	current.height = height;
	current.hasFrame = true;

	return S_OK;
}

bool CMoviePlayer::Is_Finished() const
{
	return m_Playback && !m_Playback->loop && m_Playback->events->m_Ended.load();
}

ID3D11ShaderResourceView* CMoviePlayer::Get_View() const
{
	return m_Playback && m_Playback->hasFrame ? m_Playback->view.Get() : nullptr;
}

HRESULT CMoviePlayer::Open(const wstring& url, bool muted, bool loop)
{
	if (!m_Device || url.empty())
	{
		return E_INVALIDARG;
	}

	if (!m_bStarted)
	{
		const HRESULT hr = MFStartup(MF_VERSION);

		if (FAILED(hr))
		{
			return hr;
		}

		m_bStarted = true;
	}

	// 디코더의 DXGI 장치 관리자와 메인 렌더링 스레드가 같은 immediate context를 사용한다.
	ComPtr<ID3D10Multithread> multithread;
	HRESULT protectedDevice = m_Device.As(&multithread);

	if (FAILED(protectedDevice))
	{
		return protectedDevice;
	}

	multithread->SetMultithreadProtected(TRUE);

	auto next = make_unique<PLAYBACK>();
	UINT token{};
	HRESULT hr = MFCreateDXGIDeviceManager(&token, next->manager.GetAddressOf());

	if (FAILED(hr))
	{
		return hr;
	}

	hr = next->manager->ResetDevice(m_Device.Get(), token);

	if (FAILED(hr))
	{
		return hr;
	}

	next->events = Microsoft::WRL::Make<CMovieEvents>();

	if (!next->events)
	{
		return E_OUTOFMEMORY;
	}

	ComPtr<IMFAttributes> attributes;
	hr = MFCreateAttributes(attributes.GetAddressOf(), 3);

	if (FAILED(hr))
	{
		return hr;
	}

	hr = attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, next->events.Get());

	if (FAILED(hr))
	{
		return hr;
	}

	hr = attributes->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, next->manager.Get());

	if (FAILED(hr))
	{
		return hr;
	}

	hr = attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);

	if (FAILED(hr))
	{
		return hr;
	}

	ComPtr<IMFMediaEngineClassFactory> factory;
	hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory,
						  nullptr,
						  CLSCTX_INPROC_SERVER,
						  IID_PPV_ARGS(factory.GetAddressOf()));

	if (FAILED(hr))
	{
		return hr;
	}

	hr = factory->CreateInstance(0, attributes.Get(), next->engine.GetAddressOf());

	if (FAILED(hr))
	{
		return hr;
	}

	hr = next->engine->SetMuted(muted);
	if (SUCCEEDED(hr))
	{
		// 미리보기 자체의 음소거 설정과 게임 전체의 출력 크기는 독립적이다.
		hr = next->engine->SetVolume(m_fVolume);
	}

	if (FAILED(hr))
	{
		return hr;
	}

	next->loop = loop;
	hr = next->engine->SetLoop(FALSE);

	if (FAILED(hr))
	{
		return hr;
	}

	BSTR source = SysAllocString(url.c_str());

	if (!source)
	{
		return E_OUTOFMEMORY;
	}

	hr = next->engine->SetSource(source);
	SysFreeString(source);

	if (FAILED(hr))
	{
		return hr;
	}

	hr = next->engine->Load();

	if (FAILED(hr))
	{
		return hr;
	}

	m_Playback = move(next);

	return S_OK;
}

HRESULT CMoviePlayer::Set_Volume(f32_t fVolume)
{
	m_fVolume = fVolume;
	return m_Playback ? m_Playback->engine->SetVolume(fVolume) : S_OK;
}

void CMoviePlayer::Close()
{
	m_Playback.reset();
}

NS_END
