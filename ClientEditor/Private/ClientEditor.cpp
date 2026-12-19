#include "ClientEditor.h"
#include "StudioMain.h"
#include "GameSession.h"
#include "Resources.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

NS_BEGIN(DnfStudio)

CClientEditor::~CClientEditor() = default;

CClientEditor& CClientEditor::Get()
{
	static CClientEditor editor;

	return editor;
}

void CClientEditor::Update_ChangeLevel(float deltaSeconds)
{
	auto& profile = m_View->preview.Profiler();

	if (profile.Game() && profile.Active())
	{
		profile.BeginFrame(m_View->context.Get());
	}

	m_View->levels.Update_ChangeLevel(m_View->doc, m_View->device.Get(), m_View->context.Get(), deltaSeconds);
}

void CClientEditor::Finish_ChangeLevel()
{
	m_View->levels.Finish_ChangeLevel(m_View->doc);
}

void CClientEditor::Begin_Render()
{
	auto& profile = m_View->preview.Profiler();

	if (profile.Game() && profile.Active())
	{
		profile.EndPlayback();
		profile.BeginDraw(m_View->context.Get());
	}
}

static PROFILE_MARKER Read_GameMarker()
{
	PROFILE_MARKER marker;

	if (const auto* state = Client::IGameSession::Get().Get_Replication().Get_State())
	{
		marker.scene = state->map;
		marker.tick = static_cast<int64_t>(state->tick);

		for (const auto& cast : state->casts)
		{
			if (cast.id == state->me)
			{
				marker.action = "job " + to_string(cast.job) + " / slot " + to_string(cast.skill);
				marker.texture = cast.effectId.value_or("");
				break;
			}
		}

		for (const auto& cue : state->bossCues)
		{
			if (!marker.pattern.empty())
			{
				marker.pattern += " | ";
			}

			marker.pattern += cue.patternId + " " + cue.stage + " @" + to_string(cue.hitTick) + " " + cue.effectId;
		}
	}

	return marker;
}

void CClientEditor::Render()
{
	// HUD까지 그린 시각에서 닫는다. F1 패널과 보조 창, Present 대기는 게임 측정에 넣지 않는다.
	auto& profile = m_View->preview.Profiler();

	if (profile.Game() && profile.Active())
	{
		profile.EndDraw(m_View->context.Get(), 0);
		profile.Mark_Last(Read_GameMarker());

		if (!profile.Active())
		{
			profile.Finish_Live(m_View->context.Get());
		}
	}

	m_View->Draw(false);

	if (m_View->quit)
	{
		// 저장 확인이 완료된 뒤에만 실제 게임 루프를 종료한다. F1은 창 표시 상태만 바꾼다.
		PostQuitMessage(0);
	}
}

HRESULT CClientEditor::Present_Windows()
{
	return m_View->Present_Windows();
}

Studio* CClientEditor::Get_Studio()
{
	return m_View ? &m_View->doc : nullptr;
}

bool CClientEditor::Handle_Message(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	// CreateWindow와 백엔드 정리 도중에도 메시지가 들어온다. 유효한 편집 세션만 입력을 받는다.
	if (!m_View)
	{
		return false;
	}

	// 게임 HWND는 Client의 Fit_Monitor가 처리한다. ImGui 보조 창에는 별도의 Win32 창 프로시저가 있다.
	if (message == WM_DPICHANGED && window == m_View->window)
	{
		return false;
	}

	auto& doc = m_View->doc;

	if (message == WM_CLOSE && (doc.dirtyActions || doc.dirtyGame || doc.dirtyRaids ||
		(doc.resourceIndex && !doc.resourceIndex->StyleDrafts.empty())))
	{
		m_View->visible = true;
		m_View->askExit = true;
		return true;
	}

	return ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam) != 0;
}

CEditorSession* CClientEditor::Get_Session()
{
	return m_View ? m_View->levels.Get_Session() : nullptr;
}

void CClientEditor::Report_Error(const string& strError)
{
	// 로그 폴더를 만들 수 없어도 게임이 기록한 HRESULT는 바꾸지 않는다.
	error_code Error;
	fs::create_directories("out", Error);
	ofstream("out/LastFrameError.txt") << strError << '\n';
}

void CClientEditor::Shutdown()
{
	m_View.reset();
}

HRESULT CClientEditor::Initialize(HWND window, ID3D11Device* device, ID3D11DeviceContext* context)
{
	try
	{
		// 장치, HWND, 메시지 루프의 소유자는 게임이다. 로비 진입 후 편집 문서 준비를 시작한다.
		auto view = make_unique<View>();
		view->window = window;
		view->device = device;
		view->context = context;
		view->InitializeImGui();
		m_View = move(view);
		return S_OK;
	}
	catch (const exception& error)
	{
		MessageBoxW(window, Path_FromUtf8(error.what()).c_str(), L"ClientEditor", MB_ICONERROR);
		return E_FAIL;
	}
}

int CClientEditor::Run_Check()
{
	return RunEditorCheck();
}

NS_END
