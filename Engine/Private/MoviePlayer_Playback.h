#pragma once

#include "MoviePlayer.h"

#include <d3d10.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <wrl/implements.h>

NS_BEGIN(Engine)

// MediaEngine가 콜백을 비동기로 호출하므로 이 객체에 창·레벨·소유자의 포인터를 두지 않는다.
// 새 소스에는 새 콜백을 만들어 이전 영상의 종료 통지가 다음 영상에 적용되지 않게 한다.
class CMovieEvents final
	: public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
										  IMFMediaEngineNotify>
{
public:
	HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR first, DWORD second) override;

	// 비동기 콜백은 상태만 기록하고 Update가 읽는다. 여기서는 D3D 컨텍스트에 접근하지 않는다.
	atomic_bool m_Ready{};
	atomic_bool m_Ended{};
	atomic<HRESULT> m_Error{S_OK};
};

// 재생 중인 영상 한 개의 디코더와 프레임을 소유한다. 영상 교체 시 이전 인스턴스만 종료한다.
struct CMoviePlayer::PLAYBACK final
{
	PLAYBACK() = default;
	PLAYBACK(const PLAYBACK&) = delete;
	PLAYBACK& operator=(const PLAYBACK&) = delete;
	~PLAYBACK();

	ComPtr<IMFDXGIDeviceManager> manager;
	ComPtr<CMovieEvents> events;
	ComPtr<IMFMediaEngine> engine;
	ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID3D11ShaderResourceView> view;
	DWORD width{};
	DWORD height{};
	bool playing{};
	bool loop{};
	// 첫 프레임 전에는 텍스처를 만들었더라도 화면에 내보내지 않는다.
	bool hasFrame{};
};

NS_END
