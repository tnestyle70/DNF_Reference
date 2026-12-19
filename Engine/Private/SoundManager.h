#pragma once

#include "Engine_Defines.h"
#include <xaudio2.h>
#include <mmsystem.h>

NS_BEGIN(Engine)

// 한 발생 ID가 한 소스 보이스를 소유한다. 같은 WAV를 쓰는 다른 시전은 별도 위치부터 재생할 수 있다.
class CSoundManager final
{
public:
	~CSoundManager();

public:
	void Collect_Finished();
	HRESULT Play_Sound(wstring_view id, const filesystem::path& path, f64_t offsetMs, f64_t durationMs,
					   f32_t fVolume = 1.f, bool_t bLoop = false);
	void Stop_Sound(wstring_view id);
	HRESULT Set_Volume(f32_t volume);

private:
	// Load_Wave의 어느 검사에서 반환하더라도 연 파일은 한 번만 닫는다. 읽어 온 샘플은 SOUND가 소유한다.
	struct READER final
	{
		explicit READER(HMMIO hFile);
		READER(const READER&) = delete;
		READER& operator=(const READER&) = delete;
		~READER();

		HMMIO hFile{};
	};

	struct SOUND final
	{
		WAVEFORMATEX format{};
		vector<BYTE> samples;
	};

private:
	static HRESULT Load_Wave(const filesystem::path& path, SOUND& result);

private:
	ComPtr<IXAudio2> m_Engine;
	IXAudio2MasteringVoice* m_Master{};
	// 같은 경로의 WAV 샘플은 한 번만 읽는다. 재생 중인 보이스가 그 샘플 메모리를 참조한다.
	map<filesystem::path, SOUND> m_Sounds;
	// 동시에 같은 소리가 나더라도 발생 ID로 찾아 해당 재생만 중지할 수 있다.
	map<wstring, IXAudio2SourceVoice*, less<>> m_Voices;

public:
	HRESULT Initialize();
};

NS_END
