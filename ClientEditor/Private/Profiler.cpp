#include "Profiler.h"
#include "VIBuffer.h"

NS_BEGIN(DnfStudio)

// 낮은 분해능의 GetTickCount를 바깥에 배치해 QPC 구간에 다른 시계 호출이 포함되지 않게 한다.
void CProfiler::CPU_SPAN::Begin()
{
	dwStart = GetTickCount();
	QueryPerformanceCounter(&Start);
}

void CProfiler::CPU_SPAN::End()
{
	LARGE_INTEGER Now{};

	QueryPerformanceCounter(&Now);

	// DWORD의 뺄셈은 한 프레임 사이에 32비트 카운터가 0으로 돌아가도 올바른 차이를 돌려준다.
	dwElapsed = GetTickCount() - dwStart;
	iCounts = Now.QuadPart - Start.QuadPart;
}

// 모니터나 기본 그래픽 장치 대신 이 편집기를 실제로 그리는 어댑터를 기록한다.
static string AdapterName(ID3D11Device* pDevice)
{
	ComPtr<IDXGIDevice> Device;
	ComPtr<IDXGIAdapter> Adapter;
	DXGI_ADAPTER_DESC Desc{};

	if (!pDevice || FAILED(pDevice->QueryInterface(IID_PPV_ARGS(Device.GetAddressOf()))) ||
		FAILED(Device->GetAdapter(Adapter.GetAddressOf())) || FAILED(Adapter->GetDesc(&Desc)))
	{
		return "unknown";
	}

	char szName[512]{};

	if (!WideCharToMultiByte(CP_UTF8, 0, Desc.Description, -1, szName, sizeof(szName), nullptr, nullptr))
	{
		return "unknown";
	}

	return szName;
}

bool CProfiler::Active() const
{
	return m_bRecording && m_iCompleted < m_Samples.size();
}

bool CProfiler::Game() const
{
	return m_bGame;
}

void CProfiler::BeginFrame(ID3D11DeviceContext* context)
{
	if (!Active() || m_eStage != STAGE::READY)
	{
		return;
	}

	// 지난 프레임의 결과 회수는 재생 계산 시간에서 제외한다. 대기하거나 강제로 제출하지 않는다.
	if (context && context == m_pImmediate.Get())
	{
		Poll_Queries(context);
	}

	m_eStage = STAGE::PLAYBACK;
	m_Samples[m_iCompleted].Playback.Begin();
}

void CProfiler::EndPlayback()
{
	if (m_eStage == STAGE::PLAYBACK)
	{
		m_Samples[m_iCompleted].Playback.End();
		m_eStage = STAGE::PLAYED;
	}
}

void CProfiler::BeginDraw(ID3D11DeviceContext* context)
{
	if (!Active() || m_eStage != STAGE::PLAYED)
	{
		return;
	}

	auto& Sample = m_Samples[m_iCompleted];

	if (context && context == m_pImmediate.Get() && m_iSlots)
	{
		m_pRecording = Acquire_Query();

		if (m_pRecording)
		{
			context->Begin(m_pRecording->Disjoint.Get());
			context->End(m_pRecording->Start.Get());
			Sample.pStatus = "pending";
		}
		else
		{
			// 모든 슬롯이 회수 대기 중이면 이 프레임의 GPU 표본만 생략한다.
			Sample.pStatus = "busy";
		}
	}

	m_eStage = STAGE::DRAW;

	if (m_bGame)
	{
		const auto stats = Engine::CVIBuffer::Get_Statistics();

		m_iDrawBegin = stats.iDraws;
		m_iVertexBegin = stats.iVertices;
	}

	Sample.Draw.Begin();
}

void CProfiler::EndDraw(ID3D11DeviceContext* context, unsigned drawCalls, unsigned vertices)
{
	if (m_eStage != STAGE::DRAW)
	{
		return;
	}

	auto& Sample = m_Samples[m_iCompleted];
	Sample.Draw.End();

	if (m_bGame)
	{
		// 버퍼에 제출한 정점 수다. 시트의 고유 정점 수나 텍스트 렌더러 내부 호출과 구분한다.
		const auto stats = Engine::CVIBuffer::Get_Statistics();
		drawCalls = static_cast<unsigned>(stats.iDraws - m_iDrawBegin);
		vertices = static_cast<unsigned>(stats.iVertices - m_iVertexBegin);
	}

	Sample.iDrawCalls = drawCalls;
	Sample.iVertices = vertices;

	if (m_pRecording)
	{
		// CPU가 그리기를 요청한 시간과 장치가 실제 처리한 시간을 별도 열로 남긴다.
		m_pImmediate->End(m_pRecording->End.Get());
		m_pImmediate->End(m_pRecording->Disjoint.Get());
		m_pRecording->bPending = true;

		if (context != m_pImmediate.Get())
		{
			Sample.pStatus = "context_changed";
		}

		m_pRecording = nullptr;
	}

	++m_iCompleted;
	m_eStage = STAGE::READY;
}

void CProfiler::Mark_Last(PROFILE_MARKER marker)
{
	// 문자열 조합과 자산 조회는 재생 및 그리기 계측이 모두 끝난 뒤에만 수행한다.
	if (m_iCompleted && m_bRecording && m_eStage == STAGE::READY)
	{
		m_Samples[m_iCompleted - 1].Marker = move(marker);
	}
}

void CProfiler::Finish(ID3D11DeviceContext* context)
{
	if (!m_bRecording)
	{
		return;
	}

	// 창을 닫으며 중단한 경우 열린 쿼리 쌍을 마친다. 완료된 EndDraw 행까지만 CSV에 기록한다.
	if (m_pRecording)
	{
		m_pImmediate->End(m_pRecording->End.Get());
		m_pImmediate->End(m_pRecording->Disjoint.Get());
		m_pRecording = nullptr;
	}

	m_eStage = STAGE::READY;

	if (m_iSlots && m_pImmediate)
	{
		if (context != m_pImmediate.Get())
		{
			context = m_pImmediate.Get();
		}

		if (Poll_Queries(context))
		{
			// 마지막 프레임 뒤에는 다음 Present가 없을 수 있다. 이때만 한 번 제출하고 대기 시간을 제한한다.
			const auto Deadline = chrono::steady_clock::now() + chrono::milliseconds(500);
			context->Flush();

			while (Poll_Queries(context) && chrono::steady_clock::now() < Deadline)
			{
				Sleep(1);
			}
		}

		for (size_t i = 0; i < m_iSlots; ++i)
		{
			const auto& Slot = m_Queries[i];

			if (Slot.bPending)
			{
				m_Samples[Slot.iSample].pStatus = "timeout";
			}
		}
	}

	m_Queries = {};
	m_iSlots = 0;
	m_pImmediate.Reset();
	m_bRecording = false;
	m_Samples.resize(m_iCompleted);

	if (m_iCompleted)
	{
		Save_Csv();
	}
}

void CProfiler::Finish_Live(ID3D11DeviceContext* context)
{
	if (!m_bRecording)
	{
		return;
	}

	try
	{
		Finish(context);
		m_strNotice = m_iCompleted ? m_Output.generic_string() : "완료된 표본 없음";
	}
	catch (const exception& err)
	{
		m_strNotice = string("CSV 저장 실패 · 이력 유지 · ") + err.what();
	}
}

CProfiler::QUERY_SLOT* CProfiler::Acquire_Query()
{
	for (size_t i = 0; i < m_iSlots; ++i)
	{
		auto& Slot = m_Queries[m_iNext];

		m_iNext = (m_iNext + 1) % m_iSlots;

		if (!Slot.bPending)
		{
			Slot.iSample = m_iCompleted;
			return &Slot;
		}
	}

	return nullptr;
}

// S_FALSE는 아직 GPU가 그 지점까지 가지 않았다는 뜻이다. 이 호출에서는 각 슬롯을 한 번만 본다.
bool CProfiler::Poll_Queries(ID3D11DeviceContext* pContext)
{
	bool bWaiting = false;
	constexpr UINT Flags = D3D11_ASYNC_GETDATA_DONOTFLUSH;

	for (size_t i = 0; i < m_iSlots; ++i)
	{
		auto& Slot = m_Queries[i];

		if (!Slot.bPending)
		{
			continue;
		}

		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT Clock{};
		UINT64 iBegin{};
		UINT64 iEnd{};
		HRESULT Result = pContext->GetData(Slot.Disjoint.Get(), &Clock, sizeof(Clock), Flags);

		if (Result == S_OK)
		{
			Result = pContext->GetData(Slot.Start.Get(), &iBegin, sizeof(iBegin), Flags);
		}

		if (Result == S_OK)
		{
			Result = pContext->GetData(Slot.End.Get(), &iEnd, sizeof(iEnd), Flags);
		}

		if (Result == S_FALSE)
		{
			bWaiting = true;
			continue;
		}

		Slot.bPending = false;
		auto& Sample = m_Samples[Slot.iSample];
		Sample.iLatency = m_iCompleted - Slot.iSample;

		if (string_view(Sample.pStatus) != "pending")
		{
			continue;
		}

		if (FAILED(Result))
		{
			Sample.pStatus = "error";
		}
		else if (Clock.Disjoint || !Clock.Frequency || iEnd < iBegin)
		{
			// 중간에 GPU 시계가 불연속이면 두 카운터의 차이를 시간으로 환산할 수 없다.
			Sample.pStatus = "disjoint";
		}
		else
		{
			Sample.pStatus = "ok";
			Sample.iGpuTicks = iEnd - iBegin;
			Sample.iGpuFrequency = Clock.Frequency;
		}
	}

	return bWaiting;
}

static string CsvText(const string& text)
{
	string result = "\"";

	for (const char c : text)
	{
		if (c == '"')
		{
			result += '"';
		}

		result += c;
	}

	return result + '"';
}

void CProfiler::Save_Csv() const
{
	if (m_Output.has_parent_path())
	{
		fs::create_directories(m_Output.parent_path());
	}

	ofstream File;
	File.exceptions(ios::badbit | ios::failbit);
	File.open(m_Output, ios::binary | ios::trunc);
	File.imbue(locale::classic());
	File << "sample,playback_qpc_ticks,playback_qpc_ms,playback_tick_ms,draw_qpc_ticks,draw_qpc_ms,"
			"draw_tick_ms,draw_calls,gpu_status,gpu_ticks,gpu_frequency,gpu_ms,qpc_frequency,adapter,"
			"scope,interval_ms,gpu_latency_frames,vertices,action,tick,frame60,sheet,source,layers,texture,scene,pattern\n";
	File << fixed << setprecision(9);

	const double dMsPerCount = 1000. / double(m_Frequency.QuadPart);

	for (unsigned i = 0; i < m_iCompleted; ++i)
	{
		const auto& Sample = m_Samples[i];
		File << i << ',' << Sample.Playback.iCounts << ',' << Sample.Playback.iCounts * dMsPerCount
			 << ',' << Sample.Playback.dwElapsed << ',' << Sample.Draw.iCounts << ','
			 << Sample.Draw.iCounts * dMsPerCount << ',' << Sample.Draw.dwElapsed << ',';
		File << Sample.iDrawCalls << ',' << Sample.pStatus << ',';

		if (Sample.iGpuFrequency)
		{
			File << Sample.iGpuTicks << ',' << Sample.iGpuFrequency << ','
				 << 1000. * double(Sample.iGpuTicks) / double(Sample.iGpuFrequency);
		}
		else
		{
			// 무효 GPU 값을 0ms로 쓰면 평균이 낮아진다. 숫자 세 칸을 비워 통계 대상에서 제외한다.
			File << ",,";
		}

		File << ',' << m_Frequency.QuadPart << ',' << CsvText(m_strAdapter) << ','
			 << (m_bGame ? "game" : "preview") << ',';

		if (i)
		{
			File << Interval(i);
		}

		File << ',';

		if (Sample.iLatency)
		{
			File << Sample.iLatency;
		}

		File << ',';
		File << Sample.iVertices;

		const auto& M = Sample.Marker;
		File << ',' << CsvText(M.action) << ',' << M.tick << ',' << M.frame << ',' << M.sheet << ','
			 << M.source << ',' << M.layers << ',' << CsvText(M.texture) << ',' << CsvText(M.scene)
			 << ',' << CsvText(M.pattern) << '\n';
	}

	File.close();
}

void CProfiler::Start(ID3D11Device* device, const fs::path& output, unsigned count, bool game)
{
	if (m_bRecording)
	{
		throw logic_error("기존 계측을 Finish로 마친 뒤 다시 시작하세요.");
	}

	if (count == 0)
	{
		return;
	}

	if (!QueryPerformanceFrequency(&m_Frequency) || m_Frequency.QuadPart <= 0)
	{
		throw runtime_error("QPC 주파수를 가져올 수 없습니다.");
	}

	m_Output = output;
	m_strAdapter = AdapterName(device);
	m_iCompleted = 0;
	m_iNext = 0;
	m_eStage = STAGE::READY;
	m_Samples.assign(count, SAMPLE{});
	m_bRecording = true;
	m_bGame = game;
	m_bCaptureGame = game;
	m_bFollow = true;
	m_iCursor = 0;
	m_strNotice.clear();
	Ready_Queries(device);
}

void CProfiler::Ready_Queries(ID3D11Device* pDevice)
{
	if (!pDevice)
	{
		return;
	}

	pDevice->GetImmediateContext(m_pImmediate.GetAddressOf());

	const D3D11_QUERY_DESC Clock{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
	const D3D11_QUERY_DESC Time{D3D11_QUERY_TIMESTAMP, 0};
	const size_t iLimit = min(m_Queries.size(), m_Samples.size());

	for (size_t i = 0; i < iLimit; ++i)
	{
		// 일부 장치는 GPU 타임스탬프를 지원하지 않는다. 완성된 묶음만 사용하고 CPU 측정은 계속한다.
		auto& Slot = m_Queries[i];

		if (FAILED(pDevice->CreateQuery(&Clock, Slot.Disjoint.GetAddressOf())) ||
			FAILED(pDevice->CreateQuery(&Time, Slot.Start.GetAddressOf())) ||
			FAILED(pDevice->CreateQuery(&Time, Slot.End.GetAddressOf())))
		{
			break;
		}

		++m_iSlots;
	}
}

NS_END
