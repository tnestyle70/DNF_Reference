#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

// UI가 있는 메인 스레드에서 호출한다. MF 콜백은 상태 플래그만 전달하고 D3D 텍스처 교체는 Update에서 수행한다.
class CMoviePlayer final
{
public:
	explicit CMoviePlayer(ComPtr<ID3D11Device> device);
	~CMoviePlayer();

public:
	// 새로 디코딩한 프레임이 있으면 화면에서 읽을 텍스처를 갱신한다.
	HRESULT Update();
	bool Is_Finished() const;
	ID3D11ShaderResourceView* Get_View() const;

public:
	HRESULT Open(const wstring& url, bool muted, bool loop);
	HRESULT Set_Volume(f32_t fVolume);
	void Close();

private:
	struct PLAYBACK;
	ComPtr<ID3D11Device> m_Device;
	// 영상 하나의 디코더·콜백·프레임을 함께 교체한다. Media Foundation의 시작 여부는 별도로 유지한다.
	unique_ptr<PLAYBACK> m_Playback;
	f32_t m_fVolume{1.f};
	bool m_bStarted{};
};

NS_END
