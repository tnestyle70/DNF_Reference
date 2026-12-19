#include "SoundManager.h"

NS_BEGIN(Engine)

CSoundManager::READER::READER(HMMIO hInput) : hFile(hInput)
{
}

CSoundManager::READER::~READER()
{
	mmioClose(hFile, 0);
}

CSoundManager::~CSoundManager()
{
	for (const auto& [id, voice] : m_Voices)
	{
		voice->DestroyVoice();
	}

	if (m_Master)
	{
		m_Master->DestroyVoice();
	}
}

// 단발음도 마지막 버퍼가 소비된 다음 프레임에 해제한다. 재생 중인 배경 루프는 명시적으로 중지한다.
void CSoundManager::Collect_Finished()
{
	for (auto it = m_Voices.begin(); it != m_Voices.end();)
	{
		XAUDIO2_VOICE_STATE State{};
		it->second->GetState(&State, XAUDIO2_VOICE_NOSAMPLESPLAYED);

		if (State.BuffersQueued)
		{
			++it;
			continue;
		}

		it->second->DestroyVoice();
		it = m_Voices.erase(it);
	}
}

HRESULT CSoundManager::Play_Sound(wstring_view id,
								  const filesystem::path& path,
								  f64_t offsetMs,
								  f64_t durationMs,
								  f32_t fVolume,
								  bool_t bLoop)
{
	if (!m_Master || id.empty() || !isfinite(offsetMs) || !isfinite(durationMs) || offsetMs < 0. ||
		durationMs <= 0. || !isfinite(fVolume) || fVolume < 0.f || fVolume > 1.f)
	{
		return E_INVALIDARG;
	}

	if (m_Voices.contains(id))
	{
		return S_FALSE;
	}

	auto it = m_Sounds.find(path);

	if (it == m_Sounds.end())
	{
		SOUND sound;
		const HRESULT loaded = Load_Wave(path, sound);

		if (FAILED(loaded))
		{
			return loaded;
		}

		it = m_Sounds.emplace(path, move(sound)).first;
	}

	const auto& sound = it->second;
	const f64_t samplesPerMs = sound.format.nSamplesPerSec / 1000.;
	const UINT32 total = static_cast<UINT32>(sound.samples.size() / sound.format.nBlockAlign);
	const UINT32 begin = static_cast<UINT32>(min<f64_t>(total, offsetMs * samplesPerMs));
	const UINT32 count = static_cast<UINT32>(min<f64_t>(total - begin, durationMs * samplesPerMs));

	if (!count)
	{
		return S_FALSE;
	}

	auto voiceSlot = m_Voices.try_emplace(wstring(id), nullptr).first;
	IXAudio2SourceVoice*& voice = voiceSlot->second;
	HRESULT hr = m_Engine->CreateSourceVoice(&voice, &sound.format);

	if (SUCCEEDED(hr))
	{
		hr = voice->SetVolume(fVolume);
	}

	if (SUCCEEDED(hr))
	{
		XAUDIO2_BUFFER buffer{};
		buffer.Flags = XAUDIO2_END_OF_STREAM;
		buffer.AudioBytes = static_cast<UINT32>(sound.samples.size());
		buffer.pAudioData = sound.samples.data();
		buffer.PlayBegin = begin;
		buffer.PlayLength = count;

		if (bLoop)
		{
			buffer.LoopBegin = begin;
			buffer.LoopLength = count;
			buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
		}

		hr = voice->SubmitSourceBuffer(&buffer);

		if (SUCCEEDED(hr))
		{
			hr = voice->Start();
		}
	}

	if (FAILED(hr))
	{
		Stop_Sound(id);
	}

	return hr;
}

void CSoundManager::Stop_Sound(wstring_view id)
{
	const auto it = m_Voices.find(id);

	if (it != m_Voices.end())
	{
		if (it->second)
		{
			it->second->DestroyVoice();
		}

		m_Voices.erase(it);
	}
}

HRESULT CSoundManager::Set_Volume(f32_t volume)
{
	if (!m_Master || !isfinite(volume) || volume < 0.f || volume > 1.f)
	{
		return E_INVALIDARG;
	}

	return m_Master->SetVolume(volume);
}

HRESULT CSoundManager::Load_Wave(const filesystem::path& path, SOUND& result)
{
	// waveOut 장치 상태와 무관하게 RIFF의 실제 청크 크기·프레임 정렬부터 검사한다.
	auto fileName = path.wstring();
	const HMMIO file = mmioOpenW(fileName.data(), nullptr, MMIO_READ | MMIO_ALLOCBUF);

	if (!file)
	{
		return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
	}

	READER Reader{file};

	// 버퍼링된 mmioRead가 마지막 청크의 누락을 가리지 않도록 같은 핸들에서 실제 끝을 확인한다.
	const LONG iFileEnd = mmioSeek(file, 0, SEEK_END);

	if (iFileEnd < 12 || mmioSeek(file, 0, SEEK_SET) != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// mmioDescend는 잘린 파일에서 청크 크기를 줄여 돌려줄 수 있다. 원본 길이와 일치해야 한다.
	const auto Matches_Size = [file, iFileEnd](const MMCKINFO& Chunk)
	{
		if (Chunk.dwDataOffset < 4 || uint64_t(Chunk.dwDataOffset) + Chunk.cksize > static_cast<uint64_t>(iFileEnd))
		{
			return false;
		}

		const LONG iPosition = mmioSeek(file, 0, SEEK_CUR);
		const LONG iSizeField = static_cast<LONG>(Chunk.dwDataOffset) - 4;
		DWORD iDeclared{};

		return iPosition >= 0 && mmioSeek(file, iSizeField, SEEK_SET) == iSizeField &&
			   mmioRead(file, reinterpret_cast<char*>(&iDeclared), sizeof(iDeclared)) == sizeof(iDeclared) &&
			   iDeclared == Chunk.cksize && mmioSeek(file, iPosition, SEEK_SET) == iPosition;
	};
	MMCKINFO riff{};
	riff.fccType = mmioFOURCC('W', 'A', 'V', 'E');
	MMCKINFO fmt{};
	fmt.ckid = mmioFOURCC('f', 'm', 't', ' ');
	constexpr LONG pcmSize = 16;
	SOUND next;

	if (mmioDescend(file, &riff, nullptr, MMIO_FINDRIFF) || !Matches_Size(riff) ||
		mmioDescend(file, &fmt, &riff, MMIO_FINDCHUNK) || !Matches_Size(fmt) ||
		uint64_t(fmt.dwDataOffset) + fmt.cksize > uint64_t(riff.dwDataOffset) + riff.cksize ||
		fmt.cksize < pcmSize || mmioRead(file, reinterpret_cast<char*>(&next.format), pcmSize) != pcmSize ||
		mmioAscend(file, &fmt, 0))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	const auto& format = next.format;

	if (format.wFormatTag != WAVE_FORMAT_PCM || format.wBitsPerSample != 16 || !format.nChannels ||
		format.nChannels > XAUDIO2_MAX_AUDIO_CHANNELS || format.nSamplesPerSec < XAUDIO2_MIN_SAMPLE_RATE ||
		format.nSamplesPerSec > XAUDIO2_MAX_SAMPLE_RATE || format.nBlockAlign != format.nChannels * 2 ||
		format.nAvgBytesPerSec != format.nSamplesPerSec * format.nBlockAlign)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	MMCKINFO data{};
	data.ckid = mmioFOURCC('d', 'a', 't', 'a');

	if (mmioDescend(file, &data, &riff, MMIO_FINDCHUNK) || !Matches_Size(data) ||
		!data.cksize || data.cksize > XAUDIO2_MAX_BUFFER_BYTES ||
		uint64_t(data.dwDataOffset) + data.cksize > uint64_t(riff.dwDataOffset) + riff.cksize ||
		data.cksize > LONG_MAX || data.cksize % format.nBlockAlign)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	next.samples.resize(data.cksize);

	const LONG bytes = static_cast<LONG>(data.cksize);

	if (mmioRead(file, reinterpret_cast<char*>(next.samples.data()), bytes) != bytes)
	{
		return HRESULT_FROM_WIN32(ERROR_READ_FAULT);
	}

	result = move(next);

	return S_OK;
}

HRESULT CSoundManager::Initialize()
{
	ComPtr<IXAudio2> engine;
	HRESULT hr = XAudio2Create(engine.GetAddressOf(), 0, XAUDIO2_DEFAULT_PROCESSOR);

	if (FAILED(hr))
	{
		return hr;
	}

	IXAudio2MasteringVoice* master{};
	hr = engine->CreateMasteringVoice(&master);

	if (SUCCEEDED(hr))
	{
		m_Engine = move(engine);
		m_Master = master;
	}

	return hr;
}

NS_END
