#include "StudioMain.h"
#include "MapTool.h"
#include "FieldPreview.h"
#include "Resources.h"
#include "Sequence.h"
#include "RaidActions.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <dxgi1_2.h>
#include <windows.h>

#include "ClientSettings.h"

NS_BEGIN(DnfStudio)

void SetPage(Studio& doc, TOOL_PAGE page)
{
	if (doc.page != page)
	{
		StopSequence();
		doc.windows.effectReturn.reset();
		doc.windows.bMovies = false;

		if (doc.resourceIndex)
		{
			auto& Index = *doc.resourceIndex;
			if (doc.page == TOOL_PAGE::EFFECT && doc.windows.tabBar && doc.windows.tabs[size_t(TOOL_PAGE::EFFECT)])
			{
				Index.inactiveEffects = move(Index.showcase);
				Index.inactiveEffectOwner = doc.ownerFilter;
				Index.inactiveEffectAsset = doc.selectedAsset;
			}
			Index.showcase.reset();
		}

		doc.showBox = false;
	}

	doc.page = page;
	doc.effectsOnly = page == TOOL_PAGE::EFFECT;
	doc.resourceCategory = RESOURCE_GROUP::ALL;

	if (page == TOOL_PAGE::BOSS)
	{
		doc.ownerFilter = raidBosses.at(doc.commands.bossIndex).owner;
	}
}

static TOOL_PAGE Page(const wstring& name)
{
	if (name == L"effects")
	{
		return TOOL_PAGE::EFFECT;
	}

	if (name == L"actions")
	{
		return TOOL_PAGE::ACTION;
	}

	if (name == L"town" || name == L"map")
	{
		return TOOL_PAGE::MAP;
	}

	if (name == L"raid")
	{
		return TOOL_PAGE::BOSS;
	}

	if (name == L"content")
	{
		return TOOL_PAGE::CONTENT;
	}

	return TOOL_PAGE::RESOURCES;
}

const char* OwnerName(const string& id)
{
	for (const auto& owner : owners)
	{
		if (id == owner.id)
		{
			return owner.name;
		}
	}

	return nullptr;
}

// 독립 검사에서 페이지와 직업을 실제 선택 경로로 전달한다.
WorkbenchRoute ParseRoute(const wstring& page, const wstring& job)
{
	WorkbenchRoute route{Page(page)};

	if (route.page == TOOL_PAGE::BOSS)
	{
		route.owner = 4;
	}

	if ((route.page == TOOL_PAGE::EFFECT || route.page == TOOL_PAGE::ACTION) && !job.empty())
	{
		for (int i = 1; i < static_cast<int>(owners.size()); ++i)
		{
			if (job == owners[i].job)
			{
				route.owner = i;
			}
		}
	}

	return route;
}

void SelectContext(Studio& doc, WorkbenchRoute route)
{
	StopSequence();
	SetPage(doc, route.page);
	doc.ownerFilter = owners.at(route.owner).id;

	if (route.page == TOOL_PAGE::MAP)
	{
		doc.selectedMap = "dock";
	}

	if (route.page == TOOL_PAGE::BOSS)
	{
		doc.selectedAction = "michaela.tide";
	}

	if (route.page == TOOL_PAGE::EFFECT && route.owner != 0)
	{
		// 게임 저작본의 두 번째 스킬 슬롯이 해당 직업의 Q다.
		const auto jobId = fs::path(owners.at(route.owner).job).string();

		for (const auto& job : doc.game.at("classes"))
		{
			if (job.at("id") == jobId)
			{
				doc.SelectAsset(job.at("skills").at(1).at("effectId").get<string>());
				break;
			}
		}
	}
}

View::~View()
{
	if (!ImGui::GetCurrentContext())
	{
		return;
	}

	preview.Close(context.Get());
	preview.Profiler().Finish_Live(context.Get());
	StopSequence();
	auto& io = ImGui::GetIO();

	if (io.BackendRendererUserData)
	{
		ImGui_ImplDX11_Shutdown();
	}

	if (io.BackendPlatformUserData)
	{
		ImGui_ImplWin32_Shutdown();
	}

	if (pDisplayDevice && iCurrentLatency != iGameLatency)
	{
		pDisplayDevice->SetMaximumFrameLatency(iGameLatency);
	}

	ImGui::DestroyContext();
}

void View::Target(UINT w, UINT h)
{
	// 실제 패널마다 Win32/DX11 백엔드가 스왑 체인을 소유한다. 독립 검사만 한 장의 WARP 표면을 사용한다.
	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = w;
	desc.Height = h;
	desc.MipLevels = desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET;

	if (FAILED(device->CreateTexture2D(&desc, nullptr, &target)) ||
		FAILED(device->CreateRenderTargetView(target.Get(), nullptr, &rtv)))
	{
		throw runtime_error("DX11 렌더 타깃 초기화 실패");
	}
}

void View::Draw(bool offline)
{
	ImGui_ImplDX11_NewFrame();

	if (!offline)
	{
		ImGui_ImplWin32_NewFrame();
	}

	// 사용자가 고른 기준 크기만 반영한다. 각 패널의 모니터 배율은 ImGui가 FontScaleDpi에 따로 적용한다.
	ImGui::GetStyle().FontScaleMain = doc.windows.fontPixels / TOOL_WINDOWS::DefaultFontPixels;
	ImGui::NewFrame();
	doc.preview = {};
	doc.windows.bFieldOutput = false;
	doc.windows.strPreviewMotion.clear();
	doc.windows.previewViewport = 0;

	const auto& io = ImGui::GetIO();

	if (!askExit && !askReload && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift &&
		!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F7, false) && Client::CClientSettings::Get().Get_Binding() < 0)
	{
		auto& layout = doc.windows;
		layout.profiler = !visible || !layout.profiler;
		layout.focusProfiler = layout.profiler;

		if (!visible)
		{
			layout.hub = false;
		}

		visible = true;
	}

	if (!askExit && !askReload && ImGui::IsKeyPressed(ImGuiKey_F1, false) &&
		Client::CClientSettings::Get().Get_Binding() < 0)
	{
		// 게임 창과 분리한 도구 창이 동일한 ImGui 입력 큐를 쓴다. 한 번의 키 입력을 두 번 소비하지 않는다.
		visible = !visible || !doc.windows.hub;
		doc.windows.hub = visible;
		doc.windows.focusHub = visible;
	}

	if (!offline)
	{
		UpdateToolWorkArea();
		doc.windows.clientConnected = true;
	}

	if ((visible || offline) && !askReload && !askExit)
	{
		// 실제 접속에는 저작 문서, Node, 연습용 시트가 필요 없다. F7의 Game 계측도 독립적으로 연다.
		if (Ready_Documents())
		{
			if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false))
			{
				doc.Save();
			}

			DrawPanels();
			Draw_Navigation(doc);
		}

		if (doc.windows.profiler)
		{
			preview.Profiler().Draw_Panel(doc, context.Get(), offline, CClientPreview::Can_Preview(doc, offline));
		}

		if (!doc.resourceIndex && !doc.windows.hub && !doc.windows.profiler)
		{
			visible = false;
		}

		preview.Prepare(doc, context.Get(), offline);
	}
	else
	{
		preview.Close(context.Get());
	}

	DrawConfirmation();
	RenderPanels(offline);
}

// 로비가 보인 뒤 다른 편집기에서 저장한 문서를 첫 F1에 오래된 사본으로 열지 않는다.
static auto Document_Stamps()
{
	static constexpr array files{
		"Tool/Documents/game.json", "Tool/Documents/actionSequences.json", "Tool/Documents/raidActions.json",
		"Data/effectCatalog.json", "Data/runtime.json", "Data/actionSequences.json"};
	array<fs::file_time_type, files.size()> stamps{};
	for (size_t i = 0; i < files.size(); ++i)
	{
		error_code error;
		stamps[i] = fs::last_write_time(files[i], error);
	}
	return stamps;
}

void View::Start_Documents()
{
	if (loading.valid() || doc.resourceIndex)
	{
		return;
	}

	try
	{
		loadFailed = false;
		loading = async(launch::async, [graphics = device]()
		{
			DOCUMENT_BATCH batch;
			batch.stamps = Document_Stamps();
			batch.documents = Studio::Prepare_Documents();
			if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
			{
				// 선행 디코딩은 선택적이다. 실패해도 검증을 마친 저작본은 사용할 수 있다.
				try
				{
					Prime_OpeningTextures(*batch.documents, graphics.Get());
				}
				catch (const exception& error)
				{
					OutputDebugStringA(error.what());
				}
				CoUninitialize();
			}
			return batch;
		});
	}
	catch (const exception& error)
	{
		doc.status = error.what();
		loadFailed = true;
	}
}

// 무창 검사와 표본 내보내기에서만 첫 표본을 만들기 전에 대기한다.
void View::Wait_OfflineDocuments()
{
	if (!loading.valid())
	{
		throw runtime_error(doc.status);
	}
	auto batch = loading.get();
	doc.Adopt_Documents(*batch.documents);
}

bool View::Ready_Documents()
{
	if (doc.resourceIndex)
	{
		return true;
	}

	if (!doc.windows.hub)
	{
		return false;
	}

	if (!loadFailed)
	{
		try
		{
			if (!loading.valid())
			{
				Start_Documents();
			}
			if (loading.valid() && loading.wait_for(chrono::seconds(0)) == future_status::ready)
			{
				auto batch = loading.get();
				if (batch.stamps == Document_Stamps())
				{
					doc.Adopt_Documents(*batch.documents);
					return true;
				}
				Start_Documents();
			}
		}
		catch (const exception& error)
		{
			doc.status = error.what();
			loadFailed = true;
		}
	}

	if (!loadFailed)
	{
		ImGui::SetNextWindowSize({380.f, 96.f}, ImGuiCond_Appearing);
		if (ImGui::Begin("DNF Developer Tools###DocumentLoading", &doc.windows.hub, ImGuiWindowFlags_NoDocking))
		{
			ImGui::TextUnformatted("편집 문서와 스킬 리소스를 준비하고 있습니다.");
		}
		ImGui::End();
		return false;
	}

	// 검증을 통과하기 전에는 미완성 문서를 패널에 넘기거나 사용자의 소켓을 바꾸지 않는다.
	ImGui::SetNextWindowSize({520.f, 210.f}, ImGuiCond_Appearing);

	if (ImGui::Begin("DNF Developer Tools###DocumentError", &doc.windows.hub, ImGuiWindowFlags_NoDocking))
	{
		ImGui::TextWrapped("F1 편집 문서를 열지 못했습니다. 게임과 F7 계측은 계속 사용할 수 있습니다.");
		ImGui::TextWrapped("%s", doc.status.c_str());

		if (ImGui::Button("다시 열기"))
		{
			Start_Documents();
		}

		ImGui::SameLine();

		if (ImGui::Button("게임으로 돌아가기"))
		{
			doc.windows.hub = false;
		}
	}

	ImGui::End();

	return false;
}

// F1은 도구의 표시만 바꾼다. 최대화·크기·위치는 게임 창의 소유자와 사용자가 관리한다.
void View::UpdateToolWorkArea()
{
	if (!visible)
	{
		return;
	}

	// 도구는 모니터의 작업 영역을 기준으로 배치한다. 게임 창을 드래그하거나 크기를 조절해도
	// 작업 영역이 같으면 사용자가 직접 분리하고 옮긴 도구들의 도킹 상태를 유지한다.
	MONITORINFO info{sizeof(info)};

	if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info))
	{
		return;
	}

	auto& layout = doc.windows;

	const float dpi = ImGui::GetMainViewport()->DpiScale;
	if (!EqualRect(&info.rcWork, &layout.Work) || dpi != layout.workDpi)
	{
		layout.Work = info.rcWork;
		layout.workDpi = dpi;
		layout.placeHub = true;
		layout.reset = true;
	}
}

void View::DrawPanels()
{
	auto& layout = doc.windows;

	// 전체 열기에서는 작업 탭 아래의 영역만 패널에 할당한다. 모니터 작업 영역은 그대로 돌려놓는다.
	const RECT Work = layout.Work;
	Draw_ToolTabs(doc);
	BeginWorkspace(doc);

	switch (layout.page)
	{
	case TOOL_PAGE::RESOURCES:
	case TOOL_PAGE::EFFECT:
		DrawResources(doc);
		break;
	case TOOL_PAGE::BOSS:
	case TOOL_PAGE::ACTION:
		DrawSequence(doc);
		break;
	case TOOL_PAGE::MAP:
		DrawMapTool(doc);
		break;
	case TOOL_PAGE::CONTENT:
		if (BeginPanel(doc, PANEL::PREVIEW))
		{
			DrawContent(doc);
		}
		EndPanel(doc);
		break;
	default:
		break;
	}

	layout.Work = Work;

	if (layout.hub)
	{
		DrawLauncher(doc);
	}

	if (layout.home || layout.closeTool ||
		(!layout.anyOpen && layout.page == doc.page && doc.page != TOOL_PAGE::HUB && !layout.reset))
	{
		Close_Tools(doc, layout.home);
	}

	askReload |= exchange(layout.reload, false);

	if (exchange(layout.close, false) || (doc.page == TOOL_PAGE::HUB && !layout.hub && !layout.profiler && !layout.reset))
	{
		visible = false;
	}
}

void View::DrawConfirmation()
{
	if (!askExit && !askReload)
	{
		return;
	}

	// 대화 중에는 다른 패널에서 편집 명령을 받지 않는다. 저장에 실패하면 현재 문서를 그대로 유지한다.
	const bool drafts = doc.resourceIndex && !doc.resourceIndex->StyleDrafts.empty();

	if (doc.dirtyActions || doc.dirtyGame || doc.dirtyRaids || drafts)
	{
		const auto& work = doc.windows.Work;
		ImGui::SetNextWindowPos({float(work.left + 16), float(work.top + 60)}, ImGuiCond_Appearing);
		ImGui::SetNextWindowFocus();
		bool proceed = false;

		if (ImGui::Begin("저장하지 않은 변경", nullptr, ImGuiWindowFlags_AlwaysAutoResize |
			ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse))
		{
			ImGui::TextUnformatted("열어 둔 문서에 저장하지 않은 변경이 있습니다.");

			if (drafts)
			{
				ImGui::Text("미적용 이펙트 %zu개 · 개별 적용은 취소 후 Effect Detail에서 선택하세요.",
					doc.resourceIndex->StyleDrafts.size());
			}

			ImGui::TextWrapped("%s", doc.status.c_str());

			if (ImGui::Button(drafts ? "초안 모두 적용 후 저장" : "저장"))
			{
				if (drafts)
				{
					// Save가 실패해도 방금 적용한 값은 수정 중인 문서에 남겨 다시 저장할 수 있게 한다.
					doc.game = Preview_Game(doc);
					doc.resourceIndex->StyleDrafts.clear();
					doc.dirtyGame = true;
				}

				proceed = doc.Save();
			}

			ImGui::SameLine();

			if (ImGui::Button("변경 버리기"))
			{
				proceed = true;
			}

			ImGui::SameLine();

			if (ImGui::Button("취소"))
			{
				askExit = askReload = false;

				if (doc.page == TOOL_PAGE::HUB)
				{
					doc.windows.hub = true;
					doc.windows.focusHub = true;
				}
			}
		}

		ImGui::End();

		if (!proceed)
		{
			return;
		}
	}

	if (askExit)
	{
		quit = true;
		return;
	}

	try
	{
		StopSequence();
		doc.Load();
	}
	catch (const exception& e)
	{
		doc.status = e.what();
	}

	askReload = false;
}

// RenderWindow 직후 해당 플랫폼 창의 RTV가 연결돼 있다. 원본 리소스나 다른 패널에는 후처리를 적용하지 않는다.
static void FilterPreview(View& view, ImGuiViewport* viewport, bool offline)
{
	auto& s = view.doc;

	if (!s.screenMode || s.windows.previewViewport != viewport->ID || s.preview.Width <= 0 || s.preview.Height <= 0)
	{
		return;
	}

	ComPtr<ID3D11RenderTargetView> active;
	view.context->OMGetRenderTargets(1, &active, nullptr);

	if (!active || FAILED(view.screenEffect.Apply(view.context.Get(), active.Get(),
		static_cast<Engine::SCREEN_EFFECT>(s.screenMode), s.preview)))
	{
		s.status = "화면 효과를 적용할 수 없습니다.";
		s.screenMode = 0;

		if (offline)
		{
			throw runtime_error(s.status);
		}
	}
}

// 각 도구는 플랫폼 뷰포트에 렌더링한다. 게임 백 버퍼의 참조는 이 함수 안에서만 유지해야
// 다음 WM_SIZE가 ResizeBuffers를 호출할 때 이전 크기의 참조가 남지 않는다.
void View::RenderPanels(bool offline)
{
	const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
	ImGui::Render();
	ComPtr<ID3D11RenderTargetView> game;

	if (offline)
	{
		game = rtv;

		const float clear[] = {.035f, .04f, .048f, 1.f};
		context->ClearRenderTargetView(game.Get(), clear);
		context->OMSetRenderTargets(1, game.GetAddressOf(), nullptr);
	}
	else
	{
		context->OMGetRenderTargets(1, &game, nullptr);
	}

	preview.Render(doc, context.Get());
	context->OMSetRenderTargets(1, game.GetAddressOf(), nullptr);
	ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

	if (offline)
	{
		if (!popup)
		{
			FilterPreview(*this, ImGui::GetMainViewport(), true);
		}

		return;
	}

	ImGui::UpdatePlatformWindows();
	auto& platform = ImGui::GetPlatformIO();

	UINT iOutputs = 1;
	for (int i = 1; i < platform.Viewports.Size; ++i)
	{
		auto* viewport = platform.Viewports[i];

		if (viewport->Flags & ImGuiViewportFlags_IsMinimized)
		{
			continue;
		}

		++iOutputs;

		if (platform.Platform_RenderWindow)
		{
			platform.Platform_RenderWindow(viewport, nullptr);
		}

		platform.Renderer_RenderWindow(viewport, nullptr);

		if (!popup)
		{
			FilterPreview(*this, viewport, false);
		}

		context->OMSetRenderTargets(0, nullptr, nullptr);
	}

	context->OMSetRenderTargets(1, game.GetAddressOf(), nullptr);

	// 한 장치에서 게임과 보조 창을 모두 표시한다. 마지막 창을 닫으면 원래 한도로 돌아간다.
	const UINT iLatency = clamp(iOutputs, iGameLatency, 16u);
	if (iCurrentLatency != iLatency && SUCCEEDED(pDisplayDevice->SetMaximumFrameLatency(iLatency)))
	{
		iCurrentLatency = iLatency;
	}
}

// 게임 창의 Present가 끝나야 여기에 들어온다. 한 창이 바쁠 때는 그 창만 다음 프레임으로 넘긴다.
HRESULT View::Present_Windows()
{
	auto& platform = ImGui::GetPlatformIO();
	const int iCount = platform.Viewports.Size - 1;

	if (iCount <= 0)
	{
		return S_OK;
	}

	// 매번 같은 창만 먼저 제출하면 뒤쪽 패널이 계속 밀릴 수 있다.
	const int iFirst = ImGui::GetFrameCount() % iCount;
	for (int i = 0; i < iCount; ++i)
	{
		auto* viewport = platform.Viewports[1 + (iFirst + i) % iCount];

		if (viewport->Flags & ImGuiViewportFlags_IsMinimized)
		{
			continue;
		}

		auto* pSwap = ImGui_ImplDX11_GetViewportSwapChain(viewport);
		if (!pSwap)
		{
			continue;
		}

		if (platform.Platform_SwapBuffers)
		{
			platform.Platform_SwapBuffers(viewport, nullptr);
		}

		const HRESULT hr = pSwap->Present(0, DXGI_PRESENT_DO_NOT_WAIT);
		if (FAILED(hr) && hr != DXGI_ERROR_WAS_STILL_DRAWING)
		{
			return hr;
		}
	}

	return S_OK;
}

void View::InitializeImGui()
{
	const bool offline = !window;
	doc.device = device.Get();

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;

	if (!offline)
	{
		if (FAILED(device.As(&pDisplayDevice)) || FAILED(pDisplayDevice->GetMaximumFrameLatency(&iGameLatency)))
		{
			throw runtime_error("DXGI 창 표시 설정을 읽지 못했습니다.");
		}
		iCurrentLatency = iGameLatency;

		io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
		// LostArk와 같이 분리한 창이 다른 모니터로 넘어갈 때 글꼴과 창 크기를 함께 맞춘다.
		io.ConfigDpiScaleFonts = true;
		io.ConfigDpiScaleViewports = true;
		io.ConfigViewportsNoAutoMerge = true;
		io.ConfigViewportsNoDecoration = true;

		// 게임이 최대화되어 있어도 분리한 도구 창은 게임 위에서 입력을 받아야 한다.
		io.ConfigViewportsNoDefaultParent = false;
	}

	// 구형 단일 창 레이아웃을 다시 불러오지 않는다. 선택과 배치는 이번 편집 세션에서만 유지한다.
	io.IniFilename = nullptr;
	ImGui::StyleColorsDark();

	// 도구 영상과 같은 좁은 행, 차가운 청색 선택 영역, 검은 배경으로 시간표 옆에 세부 값을 함께 둔다.
	auto& style = ImGui::GetStyle();
	style.WindowPadding = {6, 6};

	// 좁은 오른쪽 도구 창에서도 작업 탭의 제목을 읽을 수 있게 남은 탭은 가로 스크롤로 보낸다.
	style.TabMinWidthShrink = 174.f;
	style.FramePadding = {5, 3};
	style.ItemSpacing = {5, 4};
	style.Colors[ImGuiCol_WindowBg] = {.055f, .064f, .073f, 1};
	style.Colors[ImGuiCol_ChildBg] = {.052f, .060f, .070f, 1};
	style.Colors[ImGuiCol_FrameBg] = {.11f, .17f, .24f, 1};
	style.Colors[ImGuiCol_Header] = {.14f, .24f, .36f, 1};
	style.Colors[ImGuiCol_Button] = {.15f, .25f, .37f, 1};

	// LostArk와 동일한 편집기 전용 글꼴 순서다. 게임의 바탕체 설정과 도구의 배율을 공유하지 않는다.
	const auto LoadFont = [&](const fs::path& path)
	{
		if (!fs::is_regular_file(path))
		{
			return false;
		}

		const auto utf8 = path.generic_u8string();
		return io.Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(utf8.c_str()),
											TOOL_WINDOWS::DefaultFontPixels, nullptr, io.Fonts->GetGlyphRangesKorean()) != nullptr;
	};

	wchar_t exe[32768]{};
	wchar_t windows[MAX_PATH]{};
	const auto length = GetModuleFileNameW(nullptr, exe, DWORD(size(exe)));
	const auto systemLength = GetWindowsDirectoryW(windows, UINT(size(windows)));

	if (!(length && length < size(exe) && LoadFont(fs::path(exe).parent_path() / L"Resources/Fonts/HANYoonGothic330.ttf")) &&
		!(systemLength && systemLength < size(windows) && LoadFont(fs::path(windows) / L"Fonts/malgun.ttf")))
	{
		io.Fonts->AddFontDefault();
	}

	if (!offline && !ImGui_ImplWin32_Init(window))
	{
		throw runtime_error("ImGui Win32 backend");
	}

	if (!ImGui_ImplDX11_Init(device.Get(), context.Get()))
	{
		throw runtime_error("ImGui DX11 backend");
	}

	// 로비 화면과 F7 계측이 준비 작업의 완료를 기다리지 않도록 한다.
	Start_Documents();
}

NS_END
