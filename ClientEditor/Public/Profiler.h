#pragma once

#include "Studio_Defines.h"

NS_BEGIN(DnfStudio)

struct Studio;

// 시퀀서의 20Hz 틱과 재생기의 60Hz 프레임, 원본 클립의 시트 첨자는 서로 다른 값이다.
struct PROFILE_MARKER
{
	string action, texture, scene, pattern;
	int64_t tick = -1;
	int frame = -1, sheet = -1, source = -1, layers = -1;
};

// 편집기 렌더 스레드 한 곳에서만 사용한다. GPU 결과가 늦어져도 지정한 CPU 표본 수로 종료한다.
class CProfiler final
{
public:
	CProfiler() = default;
	CProfiler(const CProfiler&) = delete;
	CProfiler& operator=(const CProfiler&) = delete;

	// 한 프레임의 명령 생성 시간과 GPU 제출 시간을 따로 재고, 결과는 도착한 표본부터 회수한다.
public:
	bool Active() const;
	bool Game() const;
	void BeginFrame(ID3D11DeviceContext* context);
	void EndPlayback();
	void BeginDraw(ID3D11DeviceContext* context);
	void EndDraw(ID3D11DeviceContext* context, unsigned drawCalls, unsigned vertices = 0);
	void Mark_Last(PROFILE_MARKER marker);
	void Finish(ID3D11DeviceContext* context);
	void Finish_Live(ID3D11DeviceContext* context);
	void Draw_Panel(Studio& s, ID3D11DeviceContext* context, bool offline, bool canPreview);
	Json Capture(unsigned recent) const;
	void Save_Capture(const fs::path& path, unsigned recent) const;
	void Load_Comparison(const fs::path& path, size_t slot);

private:
	// QPC 원시 카운터와 밀리초 시계는 분해능이 다르다. 짧은 구간에서 tick_ms가 0이어도 유효하다.
	struct CPU_SPAN
	{
		void Begin();
		void End();

		LARGE_INTEGER Start{};
		DWORD dwStart{};
		int64_t iCounts{};
		DWORD dwElapsed{};
	};

	// 한 행은 BeginFrame부터 EndDraw까지의 요청 한 번이다. GPU 대기 중에도 원래 행을 유지한다.
	struct SAMPLE
	{
		CPU_SPAN Playback;
		CPU_SPAN Draw;
		unsigned iDrawCalls{};
		unsigned iVertices{};
		unsigned iLatency{};
		PROFILE_MARKER Marker;
		const char* pStatus = "unsupported";
		UINT64 iGpuTicks{};
		UINT64 iGpuFrequency{};
	};

	// 한 묶음의 세 결과를 모두 읽기 전에는 다음 그리기에 이 슬롯을 재사용하지 않는다.
	struct QUERY_SLOT
	{
		ComPtr<ID3D11Query> Disjoint;
		ComPtr<ID3D11Query> Start;
		ComPtr<ID3D11Query> End;
		unsigned iSample{};
		bool bPending = false;
	};

	enum class STAGE
	{
		READY,
		PLAYBACK,
		PLAYED,
		DRAW
	};

	QUERY_SLOT* Acquire_Query();
	bool Poll_Queries(ID3D11DeviceContext* pContext);
	void Save_Csv() const;
	double Milliseconds(int64_t counts) const;
	double Interval(unsigned index) const;
	static double Gpu(const SAMPLE& sample);
	void Draw_History();
	void Draw_Comparison();

private:
	// 배열은 Start에서 준비한다. 사용하는 동안 크기가 바뀌지 않아 그리기 전후에 같은 슬롯을 가리킨다.
	array<QUERY_SLOT, 32> m_Queries{};
	QUERY_SLOT* m_pRecording = nullptr;
	size_t m_iSlots{};
	size_t m_iNext{};
	ComPtr<ID3D11DeviceContext> m_pImmediate;
	vector<SAMPLE> m_Samples;
	unsigned m_iCompleted{};
	bool m_bRecording = false;
	bool m_bGame = false;
	uint64_t m_iDrawBegin{}, m_iVertexBegin{};
	array<char, 48> m_Label{};
	STAGE m_eStage = STAGE::READY;
	LARGE_INTEGER m_Frequency{};
	string m_strAdapter;
	fs::path m_Output;
	int m_iCount = 300, m_iHistory = 300, m_iSave = 300, m_iCursor = 0;
	bool m_bFollow = true, m_bGpuFirst = false, m_bRecent = true, m_bCaptureGame = false;
	array<Json, 2> m_Comparison{};
	string m_strNotice;
	fs::path m_File;
	vector<fs::path> m_Files;

	// 표본 수와 출력 파일을 확정하고 장치가 지원하는 만큼만 질의를 준비한다.
public:
	void Start(ID3D11Device* device, const fs::path& output, unsigned count, bool game = false);

private:
	void Ready_Queries(ID3D11Device* pDevice);
};

NS_END
