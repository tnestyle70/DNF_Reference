#include "WorkbenchMovies.h"
#include "Studio.h"
#include "AdvancementMovie.h"
#include "imgui_internal.h"
#include <atomic>
#include <d3d10.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <shlwapi.h>
#include <wrl/implements.h>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "oleaut32.lib")

NS_BEGIN(DnfStudio)

namespace
{
using CLIP = Client::CAdvancementMovie::CLIP;
constexpr pair<CLIP, const char*> movies[] = {
	{CLIP::BLACK_SHEEP, "블랙 쉽"}, {CLIP::SIREN, "세이렌"}, {CLIP::NEO_BREAKER, "진 브레이커"},
	{CLIP::WEAPON_MASTER, "웨펀마스터"}, {CLIP::GHOSTBLADE, "검귀"}, {CLIP::SOUL_BRINGER, "소울브링어"},
	{CLIP::BERSERKER, "버서커"}, {CLIP::ASURA, "아수라"}, {CLIP::CREATION, "캐릭터 생성"}};

// 디코더 스레드에서는 오류만 전달한다. 영상마다 콜백을 교체해 늦은 알림이 다음 영상을 닫지 않게 한다.
class CMovieNotify final : public Microsoft::WRL::RuntimeClass<
	Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFMediaEngineNotify>
{
public:
	HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR value, DWORD detail) override
	{
		if (event == MF_MEDIA_ENGINE_EVENT_NOTIFYSTABLESTATE && value)
		{
			SetEvent(reinterpret_cast<HANDLE>(value));
		}
		else if (event == MF_MEDIA_ENGINE_EVENT_CANPLAY)
		{
			ready.store(true);
		}
		else if (event == MF_MEDIA_ENGINE_EVENT_ERROR)
		{
			error.store(FAILED(HRESULT(detail)) ? HRESULT(detail) : E_FAIL);
		}
		return S_OK;
	}
	atomic_bool ready{};
	atomic<HRESULT> error{S_OK};
};

// CGameInstance의 영상 핸들은 캐릭터 선택 레벨이 사용 중일 수 있다. 이 탭은 장치만 빌린다.
struct MOVIE_PREVIEW
{
	ComPtr<IMFDXGIDeviceManager> manager;
	ComPtr<CMovieNotify> notify;
	ComPtr<IMFMediaEngine> player;
	ComPtr<ID3D11Texture2D> frame;
	ComPtr<ID3D11ShaderResourceView> view;
	DWORD width{}, height{};
	bool started{};
	bool playRequested{};

	~MOVIE_PREVIEW()
	{
		if (player)
		{
			player->Shutdown();
			player.Reset();
		}
		manager.Reset();
		if (started)
		{
			MFShutdown();
		}
	}

	HRESULT Open(ID3D11Device* device, const fs::path& file)
	{
		wchar_t url[32768]{};
		DWORD length = DWORD(size(url));
		HRESULT hr = UrlCreateFromPathW(file.c_str(), url, &length, 0);
		if (FAILED(hr) || !device)
		{
			return FAILED(hr) ? hr : E_POINTER;
		}
		hr = MFStartup(MF_VERSION);
		if (FAILED(hr))
		{
			return hr;
		}
		started = true;
		ComPtr<ID3D10Multithread> protection;
		if (FAILED(hr = device->QueryInterface(IID_PPV_ARGS(protection.GetAddressOf()))))
		{
			return hr;
		}
		protection->SetMultithreadProtected(TRUE);

		UINT token{};
		ComPtr<IMFAttributes> options;
		ComPtr<IMFMediaEngineClassFactory> factory;
		notify = Microsoft::WRL::Make<CMovieNotify>();
		if (!notify)
		{
			return E_OUTOFMEMORY;
		}
		if (FAILED(hr = MFCreateDXGIDeviceManager(&token, manager.GetAddressOf())) ||
			FAILED(hr = manager->ResetDevice(device, token)) ||
			FAILED(hr = MFCreateAttributes(options.GetAddressOf(), 3)) ||
			FAILED(hr = options->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify.Get())) ||
			FAILED(hr = options->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, manager.Get())) ||
			FAILED(hr = options->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM)) ||
			FAILED(hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
				IID_PPV_ARGS(factory.GetAddressOf()))) ||
			FAILED(hr = factory->CreateInstance(0, options.Get(), player.GetAddressOf())) ||
			FAILED(hr = player->SetMuted(TRUE)))
		{
			return hr;
		}

		BSTR source = SysAllocString(url);
		if (!source)
		{
			return E_OUTOFMEMORY;
		}
		hr = player->SetSource(source);
		SysFreeString(source);
		return FAILED(hr) ? hr : player->Load();
	}

	HRESULT Update(ID3D11Device* device)
	{
		HRESULT hr = notify->error.load();
		if (FAILED(hr) || !notify->ready.load())
		{
			return FAILED(hr) ? hr : S_FALSE;
		}
		if (!playRequested)
		{
			hr = player->Play();
			playRequested = SUCCEEDED(hr);
			return hr;
		}
		LONGLONG time{};
		if ((hr = player->OnVideoStreamTick(&time)) != S_OK)
		{
			return hr;
		}
		if (!frame)
		{
			if (FAILED(hr = player->GetNativeVideoSize(&width, &height)) || !width || !height)
			{
				return FAILED(hr) ? hr : S_FALSE;
			}
			D3D11_TEXTURE2D_DESC desc{};
			desc.Width = width;
			desc.Height = height;
			desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
			desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
			if (FAILED(hr = device->CreateTexture2D(&desc, nullptr, frame.GetAddressOf())) ||
				FAILED(hr = device->CreateShaderResourceView(frame.Get(), nullptr, view.GetAddressOf())))
			{
				return hr;
			}
		}
		MFVideoNormalizedRect source{0.f, 0.f, 1.f, 1.f};
		RECT target{0, 0, LONG(width), LONG(height)};
		MFARGB black{0, 0, 0, 255};
		return player->TransferVideoFrame(frame.Get(), &source, &target, &black);
	}
};

struct MOVIE_BROWSER
{
	int selected{};
	int lastFrame{-1};
	HRESULT result{S_OK};
	array<fs::path, size(movies)> files;
	unique_ptr<MOVIE_PREVIEW> preview;
};

// 탭을 닫거나 다른 도구로 이동한 프레임에는 이 창의 호출 자체가 없다.
// 컨텍스트별로 수명을 묶어 DX 장치와 COM이 종료되기 전에 재생을 멈춘다.
static void On_MovieFrame(ImGuiContext* context, ImGuiContextHook* hook)
{
	auto* browser = static_cast<MOVIE_BROWSER*>(hook->UserData);
	if (hook->Type == ImGuiContextHookType_Shutdown)
	{
		delete browser;
	}
	else if (browser->lastFrame != context->FrameCount)
	{
		browser->preview.reset();
	}
}

static MOVIE_BROWSER& Movie_Browser()
{
	auto* context = ImGui::GetCurrentContext();
	for (auto& hook : context->Hooks)
	{
		if (hook.Callback == On_MovieFrame)
		{
			return *static_cast<MOVIE_BROWSER*>(hook.UserData);
		}
	}
	ImGuiContextHook hook;
	hook.Callback = On_MovieFrame;
	hook.UserData = new MOVIE_BROWSER;
	hook.Type = ImGuiContextHookType_EndFramePost;
	ImGui::AddContextHook(context, &hook);
	hook.Type = ImGuiContextHookType_Shutdown;
	ImGui::AddContextHook(context, &hook);
	return *static_cast<MOVIE_BROWSER*>(hook.UserData);
}
}

void Draw_WorkbenchMovies(Studio& s)
{
	auto& browser = Movie_Browser();
	auto& preview = browser.preview;
	ImGui::SeparatorText("Movie");
	// 영상 위치는 클라이언트와 같은 표를 읽되 매 프레임 파일 시스템을 조회하지 않는다.
	if (ImGui::SmallButton("Refresh") || browser.lastFrame < 0 || browser.lastFrame + 1 < ImGui::GetFrameCount())
	{
		preview.reset();
		browser.result = S_OK;
		for (size_t i = 0; i < size(movies); ++i)
		{
			error_code ec;
			const auto* file = Client::CAdvancementMovie::Get_Filename(movies[i].first);
			const auto path = fs::absolute(fs::path(L"Resource/Video/Advancement") / file, ec);
			browser.files[i] = !ec && fs::is_regular_file(path, ec) ? path : fs::path{};
		}
	}
	browser.lastFrame = ImGui::GetFrameCount();
	for (int i = 0; i < int(size(movies)); ++i)
	{
		const string label = string(movies[i].second) + (browser.files[i].empty() ? " · 파일 없음" : "");
		if (ImGui::Selectable(label.c_str(), browser.selected == i) && browser.selected != i)
		{
			preview.reset();
			browser.selected = i;
			browser.result = S_OK;
		}
	}
	const auto* filename = Client::CAdvancementMovie::Get_Filename(movies[browser.selected].first);
	ImGui::SeparatorText("Preview");
	ImGui::TextDisabled("%ls  ·  음소거", filename);
	if (!preview)
	{
		const auto& path = browser.files[browser.selected];
		if (path.empty())
		{
			ImGui::TextDisabled("로컬 영상 파일이 없습니다.");
			return;
		}
		if (ImGui::Button("Play"))
		{
			preview = make_unique<MOVIE_PREVIEW>();
			browser.result = preview->Open(s.device, path);
		}
	}
	else
	{
		auto* player = preview->player.Get();
		const bool paused = player->IsPaused() || player->IsEnded();
		ImGui::BeginDisabled(!preview->playRequested);
		if (ImGui::Button(paused ? "Play" : "Pause"))
		{
			if (player->IsEnded())
			{
				browser.result = player->SetCurrentTime(0.);
			}
			if (SUCCEEDED(browser.result))
			{
				browser.result = paused ? player->Play() : player->Pause();
			}
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Stop"))
		{
			preview.reset();
			return;
		}
		const double duration = player->GetDuration();
		if (isfinite(duration) && duration > 0.)
		{
			float time = float(player->GetCurrentTime());
			ImGui::SetNextItemWidth(-1.f);
			if (ImGui::SliderFloat("##movie-time", &time, 0.f, float(duration), "%.2f s"))
			{
				browser.result = player->SetCurrentTime(time);
			}
		}
	}
	if (preview && SUCCEEDED(browser.result))
	{
		browser.result = preview->Update(s.device);
	}
	if (FAILED(browser.result))
	{
		preview.reset();
		ImGui::TextWrapped("영상 재생 실패 (0x%08lX)", static_cast<unsigned long>(browser.result));
	}
	else if (preview && preview->view)
	{
		const float width = max(1.f, ImGui::GetContentRegionAvail().x);
		ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(preview->view.Get())),
			{width, width * float(preview->height) / float(preview->width)});
	}
	else if (preview)
	{
		ImGui::TextDisabled("영상을 준비하고 있습니다.");
	}
}

NS_END
