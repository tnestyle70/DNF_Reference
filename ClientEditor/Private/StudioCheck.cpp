#include "StudioMain.h"
#include "GameSession.h"
#include "ItemWorkbench.h"
#include "ToolLayout.h"
#include "Resources.h"
#include "EffectShowcase.h"
#include "Sequence.h"
#include "SequenceAudio.h"
#include "RaidActions.h"
#include "VenusAreas.h"
#include "imgui_internal.h"
#include "imgui_impl_dx11.h"
#include <wincodec.h>

NS_BEGIN(DnfStudio)

static void SavePng(View& v, const fs::path& file, ID3D11Texture2D* source = nullptr)
{
	if (!source)
	{
		source = v.target.Get();
	}

	D3D11_TEXTURE2D_DESC d{};
	source->GetDesc(&d);
	d.BindFlags = 0;
	d.Usage = D3D11_USAGE_STAGING;
	d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> cpu;

	if (FAILED(v.device->CreateTexture2D(&d, nullptr, &cpu)))
	{
		throw runtime_error("readback allocation");
	}

	v.context->CopyResource(cpu.Get(), source);
	D3D11_MAPPED_SUBRESOURCE mapped{};

	if (FAILED(v.context->Map(cpu.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
	{
		throw runtime_error("readback");
	}

	vector<BYTE> pixels(d.Width * d.Height * 4);

	for (UINT y = 0; y < d.Height; ++y)
	{
		memcpy(pixels.data() + y * d.Width * 4, (BYTE*)mapped.pData + y * mapped.RowPitch, d.Width * 4);
	}

	v.context->Unmap(cpu.Get(), 0);

	// WIC PNG 인코더의 BGRA 바이트 순서에 맞춘다. DX11 렌더 타깃은 RGBA다.
	for (size_t i = 0; i < pixels.size(); i += 4)
	{
		swap(pixels[i], pixels[i + 2]);
	}

	ComPtr<IWICImagingFactory> wic;
	ComPtr<IWICStream> stream;
	ComPtr<IWICBitmapEncoder> encoder;
	ComPtr<IWICBitmapFrameEncode> frame;
	auto format = GUID_WICPixelFormat32bppBGRA;

	if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
		FAILED(wic->CreateStream(&stream)) ||
		FAILED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) ||
		FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
		FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
		FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
		FAILED(frame->SetSize(d.Width, d.Height)) || FAILED(frame->SetPixelFormat(&format)) ||
		FAILED(frame->WritePixels(d.Height, d.Width * 4, (UINT)pixels.size(), pixels.data())) ||
		FAILED(frame->Commit()) || FAILED(encoder->Commit()))
	{
		throw runtime_error("PNG 쓰기 실패");
	}
}

// 0번부터 매긴 표본 번호와 60Hz 재생 프레임을 구분하고 중단 뒤에도 JSON과 이력이 같은지 확인한다.
static void Check_Profiler(View& view, const fs::path& output)
{
	auto& profile = view.preview.Profiler();
	auto& layout = view.doc.windows;
	profile.Start(view.device.Get(), output / "combo.csv", 16);

	for (int i = 0; i < 16; ++i)
	{
		view.Draw(true);
	}

	const auto data = profile.Capture(6);
	const auto& recent = data.at("frames");

	if (profile.Active() || recent.size() != 6 || recent.front().at("sample") != 10 ||
		recent.back().at("frame60") != 48 || recent.back().at("vertices") == 0 ||
		recent.back().at("layers") == 0 || recent.back().at("action").get<string>().empty())
	{
		throw runtime_error("W → E 재생 프레임과 최근 이력이 일치하지 않습니다.");
	}

	profile.Save_Capture(output / "combo.json", 6);
	profile.Load_Comparison(output / "combo.json", 0);
	Select_Showcase(view.doc, EFFECT_GROUP::KNIGHT, 15, 96);

	for (int warm = 0; warm < 3; ++warm)
	{
		view.Draw(true);
	}

	SavePng(view, output / "breaker-alt.png");
	SavePng(view, output / "breaker-alt-client.png", view.preview.Texture());
	profile.Start(view.device.Get(), output / "alt.csv", 64);

	for (int i = 0; i < 32; ++i)
	{
		view.Draw(true);

		// 무창 WARP에서는 Present가 없어 작업이 몰린다. 표본 구간 밖에서 일부씩 제출한다.
		if (i % 4 == 3)
		{
			view.context->Flush();
			Sleep(60);
		}
	}

	profile.Finish(view.context.Get());

	const auto alt = profile.Capture(0).at("frames");
	const auto asset = alt.front().at("texture").get<string>();

	if ((asset.starts_with("effect/") ? asset.substr(7) : asset) != view.doc.selectedAsset ||
		alt.front().at("sheet").get<int>() < 0 || alt.front().at("source").get<int>() < 0)
	{
		throw runtime_error("Alt 96F의 Profiler와 Effect Detail이 서로 다른 셀을 선택했습니다.");
	}

	if (alt.size() != 32 || alt.front().at("frame60") != 96 || !alt.front().at("frameIntervalMs").is_null() ||
		alt.back().at("vertices") == 0 || alt.back().at("layers") == 0 ||
		alt.front().at("action") == recent.front().at("action"))
	{
		throw runtime_error("Alt 중단 이력 또는 시연 레이어 오류");
	}

	profile.Save_Capture(output / "alt.json", 0);
	profile.Load_Comparison(output / "alt.json", 1);
	layout.profiler = layout.focusProfiler = true;

	for (int i = 0; i < 3; ++i)
	{
		view.Draw(true);
	}

	SavePng(view, output / "profiler.png");
	layout.profiler = false;
	Select_Showcase(view.doc, EFFECT_GROUP::KNIGHT, 1, 81);

	for (int i = 0; i < 3; ++i)
	{
		view.Draw(true);
	}

	SavePng(view, output / "breaker-q.png");
}

// F1의 실제 라우팅과 탭 변경을 같은 ImGui 프레임에서 실행해 이전 직업의 선택이 남는지 검사한다.
static void CheckOwnerViews(View& view, const fs::path& output)
{
	auto& doc = view.doc;
	fs::create_directories(output);

	const bool gameDirty = doc.dirtyGame, actionsDirty = doc.dirtyActions;

	for (const auto& owner : owners)
	{
		if (!*owner.job)
		{
			continue;
		}

		SelectContext(doc, ParseRoute(L"effects", owner.job));

		for (int i = 0; i < 3; ++i)
		{
			view.Draw(true);
		}

		if (doc.ownerFilter != owner.id || AssetOwner(doc, doc.selectedAsset) != owner.id)
		{
			throw runtime_error("F1 이펙트 직업 불일치 · " + doc.ownerFilter);
		}

		const wstring job = owner.job;

		SavePng(view, output / (job + L"-effects.png"));

		const auto selectedEffect = doc.selectedAsset;

		SetPage(doc, TOOL_PAGE::ACTION);
		view.Draw(true);
		bool matched = false;

		for (const auto& action : doc.actions.at("actions"))
		{
			if (action.at("owner") != owner.id)
			{
				continue;
			}

			for (const auto& cue : action.at("tracks"))
			{
				if (cue.at("kind") == "effect" && cue.at("asset") == selectedEffect)
				{
					OpenSequenceCue(doc, action, cue);

					for (int i = 0; i < 3; ++i)
					{
						view.Draw(true);
					}

					matched = doc.ownerFilter == owner.id && action.at("id") == doc.selectedAction;
					break;
				}
			}

			if (matched)
			{
				break;
			}
		}

		if (!matched)
		{
			throw runtime_error("시퀀서에서 직업 스킬 사용처 누락 · " + selectedEffect);
		}

		SavePng(view, output / (job + L"-sequence.png"));
		SetPage(doc, TOOL_PAGE::EFFECT);
		view.Draw(true);

		if (doc.ownerFilter != owner.id || AssetOwner(doc, doc.selectedAsset) != owner.id)
		{
			throw runtime_error("탭 이동 후 편집 대상 불일치");
		}
	}

	// 캐릭터용 합성 클립과 프레임 형식이 다른 레이드 원본도 같은 Effect Tool에서 열어 본다.
	for (int boss = 1; boss < int(raidBosses.size()); ++boss)
	{
		SetPage(doc, TOOL_PAGE::EFFECT);
		doc.ownerFilter = raidBosses[boss].owner;
		doc.selectedAsset.clear();

		for (int warm = 0; warm < 3; ++warm)
		{
			view.Draw(true);
		}

		if (!doc.selectedAsset.starts_with("Raid/") || AssetOwner(doc, doc.selectedAsset) != doc.ownerFilter)
		{
			throw runtime_error("레이드 이펙트 분류 오류 · " + doc.ownerFilter);
		}

		if (boss == 3)
		{
			SavePng(view, output / "venus-effects.png");
		}
	}

	Check_Showcase(doc);
	Select_Showcase(doc, EFFECT_GROUP::KNIGHT, 3, 48);

	for (int i = 0; i < 3; ++i)
	{
		view.Draw(true);
	}

	SavePng(view, output / "knight-combo.png");
	Check_Profiler(view, output);

	// 목록은 단축키 두 줄 순서다. 같은 Ctrl 위치에서 서로 다른 두 직업의 전용 연출을 비교한다.
	for (const auto group : {EFFECT_GROUP::WEAPON_MASTER, EFFECT_GROUP::GHOST_BLADE})
	{
		const bool weapon = group == EFFECT_GROUP::WEAPON_MASTER;
		Select_Showcase(doc, group, 7, (weapon ? 106 : 42) * 3);

		for (int i = 0; i < 3; ++i)
		{
			view.Draw(true);
		}

		SavePng(view, output / (weapon ? "weapon-ctrl.png" : "ghost-ctrl.png"));
	}
	// 관문·페이즈·서버 ID가 같은 행을 찾는다. 이름이나 전조를 편집해도 타격 중간을 캡처한다.
	const auto& Branches = doc.game.at("venusPatterns");
	const auto Branch = find_if(Branches.begin(), Branches.end(), [](const Json& Row)
	{
		return Row.at("gate") == 3 && Row.at("phase") == 3 && Row.at("id") == "sink";
	});

	if (Branch == Branches.end())
	{
		throw runtime_error("베누스 3페이즈 sink 분기가 없습니다.");
	}

	const int iStrike = (Branch->at("windup").get<int>() + 4) * 3;
	Select_Showcase(doc, EFFECT_GROUP::VENUS, int(Branch - Branches.begin()), iStrike);
	int iFrame{}, iLayers{};
	string strName, strSheet;

	if (!Describe_Showcase(doc, strName, iFrame, iLayers, strSheet) || iFrame != iStrike ||
		!strName.ends_with(Branch->at("name").get_ref<const string&>()) ||
		(Branch->at("formation") == "gemini" ? iLayers == 0 :
			(Branch->at("impact").at("alpha").get<float>() > 0.f && strSheet != "Raid/venus3/fx-sink.png")))
	{
		throw runtime_error("베누스 3페이즈 패턴 이름·타격 시트 연결 오류");
	}

	for (int i = 0; i < 3; ++i)
	{
		view.Draw(true);
	}

	SavePng(view, output / "venus-zodiac.png");
	const auto Stars = find_if(Branches.begin(), Branches.end(), [](const Json& Row)
	{
		return Row.at("gate") == 3 && Row.at("phase") == 3 && Row.at("id") == "tide";
	});
	if (Stars == Branches.end())
	{
		throw runtime_error("수선화 별자리 분기가 없습니다.");
	}
	if (Stars->at("formation") == "constellation" && Stars->at("windup") == Shared::VENUS_STAR_WINDUP &&
		Stars->at("logicDuration") == Shared::VENUS_STAR_TICKS - Shared::VENUS_STAR_WINDUP)
	{
		const auto Capture = [&](int iTick, const string& Name)
		{
			Select_Showcase(doc, EFFECT_GROUP::VENUS, int(Stars - Branches.begin()), iTick * 3);
			for (int i = 0; i < 3; ++i)
			{
				view.Draw(true);
			}
			if (!view.preview.Texture() || !Describe_Showcase(doc, strName, iFrame, iLayers, strSheet) ||
				iFrame != iTick * 3 || !strName.ends_with(Stars->at("name").get_ref<const string&>()) || !iLayers)
			{
				throw runtime_error(format("수선화 별자리 표본 재생 오류 · {}  {}F / {} · {} layers · {} · {}",
					Name, iFrame, iTick * 3, iLayers, strName, doc.status));
			}
			SavePng(view, output / (Name + ".png"));
			SavePng(view, output / (Name + "-client.png"), view.preview.Texture());
		};
		Capture(Shared::VENUS_STAR_WINDUP + Shared::VENUS_STAR_STEP + 1, "venus-stars-track");
		Capture((Shared::VENUS_STAR_LINE_HIT + Shared::VENUS_STAR_LINE_END) / 2, "venus-stars-sweep");
	}
	Select_Showcase(doc, EFFECT_GROUP::PARADOX, 12, 15 * 3);
	int iCell{};
	if (!Describe_Showcase(doc, strName, iFrame, iLayers, strSheet, &iCell) || iFrame != 15 * 3 || iCell != 8 ||
		strSheet != "Paradox/Pattern/disso_nantia.incoming.png")
	{
		throw runtime_error("역설의 미궁 3층 쌍둥이 등장 시트 연결 오류");
	}

	for (int i = 0; i < 3; ++i)
	{
		view.Draw(true);
	}
	SavePng(view, output / "paradox-twins.png");
	Select_Showcase(doc, EFFECT_GROUP::SOURCE);
	SelectContext(doc, ParseRoute(L"raid", L"keeper"));

	for (int i = 0; i < 3; ++i)
	{
		view.Draw(true);
	}

	if (doc.ownerFilter != "boss/warden" || doc.selectedAction != "michaela.tide")
	{
		throw runtime_error("미카엘라 레이드 F1 패턴 연결 실패");
	}

	SavePng(view, output / "michaela-sequence.png");

	const auto previousAction = doc.selectedAction;
	const auto previousOwner = doc.ownerFilter;
	for (int i : {4, 10})
	{
		Open_HarborSequence(doc, i);
		for (int j = 0; j < 3; ++j)
		{
			view.Draw(true);
		}
		SavePng(view, output / (i == 4 ? "rubra-sequence.png" : "selgeiper-sequence.png"));
		if (!view.preview.Texture() || doc.selectedAction != Shared::HarborPatterns[i].id ||
			!Describe_Showcase(doc, strName, iFrame, iLayers, strSheet) ||
			!strSheet.starts_with("Harbor/") || iLayers == 0)
		{
			throw runtime_error("항구 보스 시퀀서와 전용 시트 연결 실패");
		}
		SavePng(view, output / (i == 4 ? "rubra-client.png" : "selgeiper-client.png"), view.preview.Texture());
	}
	Select_Showcase(doc, EFFECT_GROUP::SOURCE);
	doc.ownerFilter = previousOwner;
	doc.selectedAction = previousAction;

	if (doc.dirtyGame != gameDirty || doc.dirtyActions != actionsDirty)
	{
		throw runtime_error("직업 조회 과정에서 저작 문서가 변경됨");
	}
}

// 미카엘라 타격 연출이 선택된 프레임에서 시간표에 실제로 제출된 박스·제목·선택선 색을 확인한다.
// 커서와 배경, 다른 패널의 아이콘은 선택 테두리 검사를 대신할 수 없다.
static void Check_BossTrackColors(const ImGuiWindow& timeline)
{
	set<ImU32> colors;

	for (const auto* panel : ImGui::GetCurrentContext()->Windows)
	{
		if (!panel->Active || panel->Hidden || panel->ParentWindow != &timeline ||
			string_view(panel->Name).find("/##tracks_") == string_view::npos)
		{
			continue;
		}

		for (const auto& vertex : panel->DrawList->VtxBuffer)
		{
			colors.insert(vertex.col);
		}
	}

	constexpr ImU32 expected[] = {
		IM_COL32(96, 96, 112, 255), // Stages
		IM_COL32(156, 108, 196, 255), IM_COL32(200, 170, 240, 255), // Scene Profile
		IM_COL32(72, 128, 200, 255), IM_COL32(240, 188, 98, 255),   // Animation
		IM_COL32(196, 118, 64, 255), IM_COL32(236, 170, 110, 255),  // Logic
		IM_COL32(94, 165, 151, 255), IM_COL32(180, 210, 200, 255),  // Effect, Sound, Collider
		IM_COL32(255, 224, 92, 255), IM_COL32(247, 247, 249, 255), IM_COL32_WHITE
	};

	for (const auto color : expected)
	{
		if (!colors.contains(color))
		{
			throw runtime_error(format("보스 시퀀서 박스 또는 제목 색 누락 · {:08X}", color));
		}
	}
}

// 검사 사본의 1초짜리 Logic 박스를 그린 정점에서 실제 폭을 잰다.
// 창 너비를 바꾸면 스크롤만 생기고, Fit을 누른 뒤에만 배율이 달라져야 한다.
static void Check_TimelineResize(View& view, ostream& report)
{
	ImGuiWindow* tracks = nullptr;
	for (auto* window : ImGui::GetCurrentContext()->Windows)
	{
		if (window->Active && !window->Hidden && string_view(window->Name).find("/##tracks_") != string_view::npos)
		{
			tracks = window;
			break;
		}
	}

	if (!tracks || !tracks->ParentWindow)
	{
		throw runtime_error("시퀀서 시간축을 찾지 못했습니다.");
	}
	const auto measure = [&]()
	{
		float left = FLT_MAX, right = -FLT_MAX;
		for (const auto& vertex : tracks->DrawList->VtxBuffer)
		{
			if (vertex.col == CompositionTimeline::LogicColor)
			{
				left = min(left, vertex.pos.x);
				right = max(right, vertex.pos.x);
			}
		}
		return right - left;
	};
	const auto draw = [&]()
	{
		for (int frame = 0; frame < 4; ++frame)
		{
			view.Draw(true);
		}
	};
	auto* panel = tracks->ParentWindow;
	const auto original = panel->Size;
	const auto before = measure();
	ImGui::SetWindowSize(panel, {1240.f, original.y});
	draw();
	const auto resized = measure();
	if (panel->Size.x != 1240.f || before < 100.f || abs(before - resized) > 1.f || tracks->ScrollMax.x <= 0.f)
	{
		throw runtime_error(format("창 크기 변경 후 1초 박스 폭 오류 · {} → {} / 창 {} / 스크롤 {}",
			before, resized, panel->Size.x, tracks->ScrollMax.x));
	}
	ImGui::ActivateItemByID(ImHashStr("Fit", 0, panel->ID));
	draw();
	const auto fit = measure();
	if (fit < 100.f || fit >= resized - 40.f || tracks->ScrollMax.x > 1.f)
	{
		throw runtime_error(format("Fit 이후 1초 박스 폭 오류 · {} → {} / 스크롤 {}", resized, fit, tracks->ScrollMax.x));
	}
	ImGui::SetWindowSize(panel, original);
	draw();
	if (abs(measure() - fit) > 1.f)
	{
		throw runtime_error("창을 다시 늘릴 때 Fit 배율이 유지되지 않았습니다.");
	}
	report << "1 s Logic width (px), 1800 -> 1240 -> Fit -> 1800: " << before << " / " << resized
		   << " / " << fit << " / " << measure() << "\n";
}

// 기본 도킹을 끝낸 뒤 실제 창의 경계로 확인한다. 좌우 패널이 같은 탭에 들어가거나
// 시퀀서가 다시 우측에 세로로 붙으면 미리보기 자체가 정상이어도 검사에서 검출한다.
static void CheckCompositionPanels(const TOOL_WINDOWS& layout, const ImGuiWindow& workbench, bool boss)
{
	const ImGuiWindow* resources = nullptr;
	const ImGuiWindow* timeline = nullptr;

	for (auto* panel : ImGui::GetCurrentContext()->Windows)
	{
		// 트랙과 목록은 부모 제목을 접두어로 쓰는 자식 창이다. 패널 자체의 바깥 경계만 대조한다.
		if (!panel->Active || panel->Hidden || (panel->Flags & ImGuiWindowFlags_ChildWindow))
		{
			continue;
		}

		const string_view title = panel->Name;

		if (title.starts_with("Composition Resources###"))
		{
			resources = panel;
		}

		if (title.starts_with("Composition Sequencer###"))
		{
			timeline = panel;
		}
	}

	const RECT center = DnfTools::PreviewArea(layout.Work, true);

	if (!resources || !timeline || resources->Pos.x + resources->Size.x > center.left ||
		workbench.Pos.x < center.right || timeline->Pos.y < center.bottom ||
		timeline->Size.x < layout.Work.right - layout.Work.left - 8)
	{
		throw runtime_error("통합 리소스·Composition Actions·하단 시퀀서 배치 오류");
	}

	if (boss)
	{
		Check_BossTrackColors(*timeline);
	}
}

// --check는 창을 열지 않는다. 검사 전용 표면을 도구와 나란히 배치하고 WARP 출력을 명시한다.
static void SaveCompositionLayout(View& view, const string& name, bool exact = false)
{
	ComPtr<ID3D11ShaderResourceView> image;

	if (FAILED(view.device->CreateShaderResourceView(view.preview.Texture(), nullptr, &image)))
	{
		throw runtime_error("검사용 Client 프레임을 열지 못했습니다.");
	}

	ImGui_ImplDX11_NewFrame();
	ImGui::NewFrame();
	view.DrawPanels();
	auto* canvas = ImGui::GetBackgroundDrawList();
	const RECT area = DnfTools::PreviewArea(view.doc.windows.Work, true);
	const float width = float(area.right - area.left);
	const float height = float(area.bottom - area.top) - 24.f;
	const float scale = min(width / 1280.f, height / 720.f);
	const float left = area.left + .5f * (width - 1280.f * scale);
	const float top = area.top + 24.f + .5f * (height - 720.f * scale);
	canvas->AddText({float(area.left + 8), float(area.top + 4)}, IM_COL32(187, 202, 222, 255), "Client Preview     /     DX11 WARP");
	canvas->AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(image.Get())),
		{left, top}, {left + 1280.f * scale, top + 720.f * scale});
	ImGui::Render();
	view.context->OMSetRenderTargets(1, view.rtv.GetAddressOf(), nullptr);
	ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
	SavePng(view, fs::path("out/StudioValidation") / (name + (exact ? ".png" : "-layout.png")));
}

// 패턴 데이터는 복사하지 않고 선택만 바꾼다. 사용자가 비워 둔 관문에 기본 패턴을 강제로 생성하지 않는다.
static void CheckGateViews(View& view)
{
	auto& doc = view.doc;
	const string previous = doc.selectedAction;
	const float previousSize = doc.windows.fontPixels;
	constexpr const char* names[] = {"michaela", "sereina", "ludis", "venus"};

	for (int i = 1; i < static_cast<int>(raidBosses.size()); ++i)
	{
		const auto patterns = RaidPatterns(doc, i);

		if (patterns.empty())
		{
			continue;
		}

		doc.windows.fontPixels = i == 1 ? 16.f : i == 2 ? 32.f : 20.f;
		doc.commands.bossIndex = i;
		doc.selectedAction = patterns.front()->at("id").get<string>();

		// 관문 저작본은 고유 효과가 시작하는 틱으로 이동한다.
		for (const auto& cue : patterns.front()->at("tracks"))
		{
			if (cue.at("id") == "signature" || cue.at("role") == "impact")
			{
				OpenSequenceCue(doc, *patterns.front(), cue);
				doc.showBox = false;
				break;
			}
		}

		for (int warm = 0; warm < 3; ++warm)
		{
			view.Draw(true);
		}

		if (!view.preview.Texture() || doc.selectedAction != patterns.front()->at("id").get_ref<const string&>())
		{
			throw runtime_error(string("관문별 편집 화면 검증 실패 · ") + names[i]);
		}

		SaveCompositionLayout(view, names[i]);
	}

	doc.windows.fontPixels = previousSize;
	doc.commands.bossIndex = 0;
	doc.ownerFilter = raidBosses.front().owner;
	doc.selectedAction = previous;
	view.Draw(true);
}

// 실제 게임 창에 키를 보내지 않고 Win32 백엔드 다음의 동일한 ImGui 입력 큐를 사용한다.
static void Check_Shortcuts(View& view)
{
	auto& layout = view.doc.windows;
	const auto* session = &Client::IGameSession::Get();

	auto& io = ImGui::GetIO();
	const auto key = [&](ImGuiKey value)
	{
		io.AddKeyEvent(value, true);
		view.Draw(true);
		io.AddKeyEvent(value, false);
		view.Draw(true);
	};

	view.visible = true;
	key(ImGuiKey_F1);

	if (view.visible || layout.hub)
	{
		throw runtime_error("F1 숨김 실패");
	}

	io.AddKeyEvent(ImGuiMod_Ctrl, true);
	key(ImGuiKey_F7);

	if (layout.profiler)
	{
		throw runtime_error("Ctrl+F7과 F7이 충돌합니다.");
	}

	io.AddKeyEvent(ImGuiMod_Ctrl, false);
	view.Draw(true);
	key(ImGuiKey_F7);

	if (!layout.profiler || layout.hub)
	{
		throw runtime_error("F7 독립 실행 실패");
	}

	key(ImGuiKey_F7);
	key(ImGuiKey_F1);

	if (!view.visible || !layout.hub || layout.profiler || session != &Client::IGameSession::Get() ||
		view.doc.commands.destination != Client::LEVEL::END || view.doc.commands.request != RAID_PLAY::NONE)
	{
		throw runtime_error("도구를 여는 동안 세션 또는 레벨 요청이 바뀌었습니다.");
	}
}

static void Check_SkillFrames(View& view, ostream& report)
{
	auto& doc = view.doc;
	SetPage(doc, TOOL_PAGE::ACTION);
	const fs::path root = "out/StudioValidation/skills";
	fs::create_directories(root);
	Json list = Json::array();
	set<pair<int, int>> slots;
	const auto& actions = doc.actions.at("actions");
	for (const auto& binding : Read_SkillBindings(doc))
	{
		if (!slots.emplace(binding.job, binding.slot).second)
		{
			continue;
		}
		const auto& id = binding.action;
		const auto found = find_if(actions.begin(), actions.end(), [&](const Json& row) { return row.at("id") == id; });
		if (found == actions.end())
		{
			throw runtime_error("키에 연결된 액션 누락 " + id);
		}
		const auto& action = *found;
		const auto& tracks = action.at("tracks");
		const auto actor = find_if(tracks.begin(), tracks.end(), [](const Json& row) { return row.at("id") == "actor"; });
		const auto skill = find_if(tracks.begin(), tracks.end(), [](const Json& row) { return row.at("id") == "skill"; });
		if (actor == tracks.end() || skill == tracks.end() || !doc.resourceIndex->clips.contains(actor->at("asset").get<string>()))
		{
			throw runtime_error("시전 동작이나 이펙트 누락 " + id);
		}
		const auto start = chrono::steady_clock::now();
		OpenSequenceCue(doc, action, *actor);
		const double openMs = chrono::duration<double, milli>(chrono::steady_clock::now() - start).count();
		// 전체 동작 표본 계산이 첫 프레임의 비용을 숨기지 않도록 먼저 한 프레임을 그린다.
		ShowPanel(doc, PANEL::LIST);
		set<string> existing;
		for (const auto& [path, _] : doc.textures)
		{
			existing.insert(path);
		}
		// 실제 창처럼 후속 페이지를 요청한다. 요청 프레임과 백그라운드 작업 완료를 구분해서 잰다.
		const auto connected = exchange(doc.windows.clientConnected, true);
		const auto paint = chrono::steady_clock::now();
		view.Draw(true);
		const auto firstDraw = chrono::steady_clock::now();
		const double firstDrawMs = chrono::duration<double, milli>(firstDraw - paint).count();
		while (!Ready_SkillPages(doc, id))
		{
			if (chrono::steady_clock::now() - firstDraw > chrono::seconds(30))
			{
				throw runtime_error("스킬 시트 준비 시간 초과 " + id);
			}
			Sleep(1);
		}
		const double pageMs = chrono::duration<double, milli>(chrono::steady_clock::now() - firstDraw).count();
		doc.windows.clientConnected = connected;
		for (const auto& [path, _] : doc.textures)
		{
			if (!existing.contains(path))
			{
				report << "FirstTexture " << id << " " << path << endl;
			}
		}
		auto ticks = Skill_SampleTicks(doc, binding);
		if (ticks.empty())
		{
			throw runtime_error("표시할 시전 표본이 없습니다 " + id);
		}

		// 선행 타격이 있는 스킬은 첫 판정과 시각 효과를 같은 프레임에서 대조한다.
		int sample = ticks[ticks.size() / 2];
		for (const auto& cue : tracks)
		{
			if (cue.contains("colliderId") && cue.at("start") < ticks.front())
			{
				sample = ticks.front() = cue.at("start").get<int>();
				break;
			}
		}
		Json samples = Json::array();
		for (const int tick : ticks)
		{
			Seek_SequenceSample(tick);
			for (int warm = 0; warm < 2; ++warm)
			{
				ShowPanel(doc, PANEL::LIST);
				view.Draw(true);
			}
			string selected, texture;
			int at{}, layers{};
			if (!view.preview.Texture() || !Describe_Sequence(doc, selected, at, layers, texture) ||
				selected != id || at != tick || layers < 2)
			{
				throw runtime_error("시퀀서 표본 불일치 " + id + " " + to_string(tick));
			}
			const auto file = id + "-" + to_string(tick) + ".png";
			SavePng(view, root / file, view.preview.Texture());
			samples.push_back({{"tick", tick}, {"file", file}});
			if (tick == sample)
			{
				SaveCompositionLayout(view, "skills/" + id, true);
			}
		}
		list.push_back({{"job", binding.job}, {"slot", binding.slot}, {"key", binding.key}, {"name", binding.name},
			{"action", id}, {"effect", binding.effect}, {"motion", actor->at("asset")}, {"ticks", binding.ticks},
			{"sample", sample}, {"samples", samples}});
		report << id << " " << binding.key << " " << actor->at("asset") << " " << binding.effect << " " <<
			binding.ticks << " ticks · " << ticks.size() << " samples · OpenSequenceCue " << openMs << " ms · FirstDraw " << firstDrawMs << " ms · SheetWait " << pageMs << " ms" << endl;
	}
	if (slots.size() != 45)
	{
		throw runtime_error("3직업 45키 시전 검증 누락");
	}
	ofstream(root / "index.json") << list.dump(2) << '\n';
}

static void Check_BossFrames(View& view, ostream& report)
{
	auto& doc = view.doc;
	SetPage(doc, TOOL_PAGE::BOSS);
	const fs::path root = "out/StudioValidation/skills";
	fs::create_directories(root);
	Json list = Json::array();
	for (int gate = 1; gate <= 3; ++gate)
	{
		for (const auto* action : RaidPatterns(doc, gate))
		{
			if (!action->contains("venus"))
			{
				continue;
			}
			const auto& row = action->at("venus");
			const auto id = action->at("id").get<string>();
			const auto form = row.at("formation").get<string>();
			const auto& tracks = action->at("tracks");
			Json samples = Json::array();
			int sample = -1;
			const auto capture = [&](const char* role, int percent, const char* label, bool primary)
			{
				const auto cue = find_if(tracks.begin(), tracks.end(), [&](const Json& item)
				{
					return item.at("kind") == "effect" && item.at("role") == role;
				});
				if (cue == tracks.end() || cue->at("end") <= cue->at("start"))
				{
					throw runtime_error("관문 연출 구간 누락 " + id);
				}
				const int start = cue->at("start"), end = cue->at("end");
				const int tick = start + (end - start) * percent / 100;
				OpenSequenceCue(doc, *action, *cue);
				Seek_SequenceSample(tick);
				doc.showBox = false;
				ShowPanel(doc, PANEL::WORKBENCH);
				for (int warm = 0; warm < 3; ++warm)
				{
					view.Draw(true);
				}
				string selected, texture;
				int at{}, layers{};
				if (!view.preview.Texture() || !doc.resourceIndex->venusAssets || doc.commands.bossIndex != gate ||
					!Describe_Sequence(doc, selected, at, layers, texture) || selected != id || at != tick || layers < 1)
				{
					throw runtime_error("관문 시퀀서 표본 불일치 " + id);
				}
				const auto file = id + "-" + to_string(tick) + ".png";
				SavePng(view, root / file, view.preview.Texture());
				samples.push_back({{"tick", tick}, {"label", label}, {"file", file}});
				if (primary)
				{
					sample = tick;
					SaveCompositionLayout(view, "skills/" + id, true);
				}
				report << id << " " << role << " tick=" << tick << " layers=" << layers << " texture=" << texture << '\n';
			};
			capture("warning", 80, "전조", form == "spotlight");
			capture("impact", form == "threads" ? 40 : 25, "발동", form != "spotlight");
			capture("impact", 76, "후반", false);
			list.push_back({{"gate", gate}, {"phase", row.at("phase")}, {"action", id}, {"formation", form},
				{"name", row.at("name")}, {"sample", sample}, {"samples", samples}});
		}
	}
	if (list.size() != doc.game.at("venusPatterns").size())
	{
		throw runtime_error("관문 시퀀서 표본 개수 불일치");
	}
	ofstream(root / "bosses.json") << list.dump(2) << '\n';
}

// 생성된 기본 배치는 저장 목록에 넣지 않는다. 모든 관문의 사본에서만 새 박스를 배치하고
// 실제 파일을 쓰지 않은 채 직렬화·재조회 후에도 같은 정의를 참조하는지 확인한다.
static void Check_VenusLayouts(const Studio& source)
{
	Studio test = source;
	test.actions.erase("venusActions");
	test.venusActions.clear();
	for (int gate = 1; gate <= 3; ++gate)
	{
		RaidPatterns(test, gate);
	}
	if (!Edited_VenusActions(test).empty())
	{
		throw runtime_error("조회한 베누스 기본 배치가 저장 대상으로 표시됐습니다.");
	}

	const auto& Catalog = test.actions.at("logicCatalog");
	const string ID = Catalog.back().at("id");
	for (auto& take : test.venusActions)
	{
		for (auto& box : take.at("tracks"))
		{
			if (box.at("kind") == "stage")
			{
				box["logicId"] = ID;
				box["label"] = "검사 · 저장한 구간";
				break;
			}
		}
	}

	test.actions["venusActions"] = Edited_VenusActions(test);
	test.venusActions = Json::parse(test.actions.dump()).at("venusActions");
	string reason;
	if (test.venusActions.size() != test.game.at("venusPatterns").size() || !CheckSequence(test, reason))
	{
		throw runtime_error("베누스 시퀀서 저장 사본 · " + reason);
	}
	for (int gate = 1; gate <= 3; ++gate)
	{
		RaidPatterns(test, gate);
	}
	if (Edited_VenusActions(test) != test.actions.at("venusActions"))
	{
		throw runtime_error("베누스 관문 재선택 후 편집 배치가 초기화됐습니다.");
	}
}

// 실제 ImGui 항목에 입력을 보내 F1의 두 입구, 편집 대상과 독립 창의 수명을 함께 확인한다.
static void Check_ToolWindows(View& view)
{
	auto& doc = view.doc;
	auto& layout = doc.windows;
	const auto Draw = [&](int frames = 3)
	{
		for (int i = 0; i < frames; ++i)
		{
			view.Draw(true);
		}
	};

	const auto Activate = [&](const char* button, const char* table = nullptr)
	{
		const auto* hub = ImGui::FindWindowByName("###DNFDeveloperTools");
		if (!hub || !hub->Active || !layout.hub)
		{
			throw runtime_error("F1 도구 목록이 닫혔습니다.");
		}
		const auto id = table ? ImHashStr(table, 0, hub->ID) : hub->ID;
		ImGui::ActivateItemByID(ImHashStr(button, 0, id));
		Draw(5);
	};

	const auto Hub = [&]()
	{
		layout.hub = layout.focusHub = true;
		Draw();
	};

	Activate("Open Action Workbench", "##toolButtons");
	if (doc.page != TOOL_PAGE::ACTION && doc.page != TOOL_PAGE::BOSS)
	{
		throw runtime_error("F1에서 액션 작업실을 열 수 없습니다.");
	}
	ShowPanel(doc, PANEL::LIST);
	Draw();
	SaveCompositionLayout(view, "action-workbench");
	// 실제 Animation 탭의 버튼을 눌러 같은 클립 시각이 게임 출력까지 전달되고 정지하면 지워지는지 확인한다.
	bool motionChecked = false;
	for (auto* panel : ImGui::GetCurrentContext()->Windows)
	{
		if (panel->Active && string_view(panel->Name).starts_with("Composition Resources###"))
		{
			const auto tab = ImHashStr("Animation", 0, ImHashStr("##composition-tabs", 0, panel->ID));
			ImGui::ActivateItemByID(ImHashStr("Preview Action", 0, tab));
			Draw();
			if (layout.strPreviewMotion.empty() || layout.dPreviewSeconds < 0. || layout.fPreviewSize <= 0.f)
			{
				throw runtime_error("Preview Action 재생 표본 누락");
			}
			SaveCompositionLayout(view, "preview-action");
			ImGui::ActivateItemByID(ImHashStr("Stop Preview", 0, tab));
			Draw();
			if (!layout.strPreviewMotion.empty())
			{
				throw runtime_error("Stop Preview 후 배우가 남았습니다.");
			}
			motionChecked = true;
			break;
		}
	}
	if (!motionChecked)
	{
		throw runtime_error("Composition Resources 패널 누락");
	}
	Hub();
	Activate("Effect Tool", "##toolButtons");
	string name, texture;
	int frame{}, layers{};
	if (!Describe_Showcase(doc, name, frame, layers, texture) || !name.starts_with("Q "))
	{
		throw runtime_error("Effect Tool 진입 시 현재 직업의 스킬이 열리지 않았습니다.");
	}

	const auto FindPanel = [](string_view text) -> ImGuiWindow*
	{
		for (auto* panel : ImGui::GetCurrentContext()->Windows)
		{
			if (panel->Active && string_view(panel->Name).find(text) != string_view::npos)
			{
				return panel;
			}
		}
		throw runtime_error("편집 창 누락 · " + string(text));
	};

	const auto* preview = FindPanel("Effect Preview###");
	const auto* timeline = FindPanel("Effect Sequencer###");
	const auto* list = FindPanel("Effect Tool###");
	if (preview->ParentWindow || preview->Pos.y < list->Pos.y + list->Size.y ||
		preview->Pos.x + preview->Size.x > timeline->Pos.x)
	{
		throw runtime_error("미리보기와 요소 목록 또는 시간표가 겹칩니다.");
	}

	// 브레이커의 W → E 연계를 포함한 원본 인덱스에서 R을 펼친다.
	const int iRow = 5;
	const auto* takes = FindPanel("/##takes_");
	const auto tree = ImHashStr("##take", 0, ImHashData(&iRow, sizeof(iRow), takes->ID));
	ImGui::ActivateItemByID(tree);
	Draw();
	ImGui::ActivateItemByID(ImHashStr("Open Editor", 0, tree));
	Draw();
	if (!Describe_Showcase(doc, name, frame, layers, texture) || !name.starts_with("R ") ||
		layers < 1 || texture.empty())
	{
		throw runtime_error("All Effects → R → Open Editor · " + name + " · " + texture);
	}

	SavePng(view, "out/StudioValidation/effect-editor.png");
	const auto original = doc.actions;
	const auto dirty = doc.dirtyActions;
	Check_EffectGroups(doc);
	Draw(5);
	SavePng(view, "out/StudioValidation/effect-groups.png");
	doc.actions = original;
	doc.dirtyActions = dirty;
	layout.open[size_t(PANEL::PREVIEW)] = false;
	Draw();
	if (preview->Active || !timeline->Active || !list->Active)
	{
		throw runtime_error("미리보기 닫기와 편집기 표시가 결합되어 있습니다.");
	}

	Hub();
	Activate("Open All Tools", "##toolControl");
	if (!layout.tabBar || !layout.profiler || !preview->Active ||
		find(layout.tabs.begin(), layout.tabs.end(), false) != layout.tabs.end())
	{
		throw runtime_error("Open All Tools 탭/패널 복원 실패");
	}

	Hub();
	Activate("Close Tool", "##toolControl");
	if (!layout.tabBar || layout.tabs[size_t(TOOL_PAGE::EFFECT)] || doc.page == TOOL_PAGE::EFFECT)
	{
		throw runtime_error("현재 작업만 닫지 못했습니다.");
	}

	Hub();
	Activate("Close All Tools");
	if (layout.tabBar || layout.profiler || !layout.hub || doc.page != TOOL_PAGE::HUB || doc.resourceIndex->showcase)
	{
		throw runtime_error("Close All Tools 후 작업 창이 남았습니다.");
	}
}

// 문서만 전환한다. 목록의 실제 ImGui ID로 이동하고 효과 편집기를 닫은 뒤 부모 문서의 틱을 비교한다.
// 실제 ImGui 좌표를 사용한다. 창 배율이 달라도 그려진 Logic 박스의 꼭짓점으로 입력을 보낸다.
static void Check_BoxGestures(View& view, const Json& sample, ostream& report)
{
	auto& io = ImGui::GetIO();
	ImGuiWindow* panel = nullptr;
	for (auto* window : ImGui::GetCurrentContext()->Windows)
	{
		if (window->Active && !window->Hidden && string_view(window->Name).find("/##tracks_") != string_view::npos)
		{
			panel = window;
			break;
		}
	}
	if (!panel)
	{
		throw runtime_error("선택 검사 시간축 누락");
	}
	// 너비가 다른 사각형도 같은 박스로 읽는다. 둥근 모서리의 투명 정점은 같은 채움의 일부이고
	// 다음 윤곽선이나 흰색 손잡이부터 별도 그리기 명령이다.
	vector<pair<float, float>> spans;
	float top = FLT_MAX, bottom = -FLT_MAX;
	bool inBar = false;
	for (const auto& v : panel->DrawList->VtxBuffer)
	{
		if (v.col != CompositionTimeline::LogicColor)
		{
			if (v.col & IM_COL32_A_MASK)
			{
				inBar = false;
			}
			continue;
		}
		if (!inBar)
		{
			spans.emplace_back(v.pos.x, v.pos.x);
			inBar = true;
		}
		spans.back().first = min(spans.back().first, v.pos.x);
		spans.back().second = max(spans.back().second, v.pos.x);
		top = min(top, v.pos.y);
		bottom = max(bottom, v.pos.y);
	}
	sort(spans.begin(), spans.end());
	const auto read = [&]()
	{
		map<string, int> result;
		for (const auto& cue : sample.at("tracks"))
		{
			if (cue.contains("colliderId") || cue.contains("quad"))
			{
				result.emplace(cue.at("id").get<string>(), cue.at("start").get<int>());
			}
		}
		return result;
	};
	const auto before = read();
	if (spans.size() != 4 || before.size() != 8)
	{
		throw runtime_error(format("브레이커 Q 입력 검사 박스 수 오류 {} / {}", spans.size(), before.size()));
	}
	const float y = (top + bottom) * .5f;
	const auto center = [&](int i) { return (spans[i].first + spans[i].second) * .5f; };
	const auto move = [&](float x)
	{
		io.AddMousePosEvent(x, y);
		view.Draw(true);
	};
	const auto button = [&](bool down)
	{
		io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
		view.Draw(true);
	};
	// 역방향 드래그로 첫 두 타격, Shift로 세 번째 타격까지 선택한다.
	move(spans[1].second + 14);
	button(true);
	move(spans[0].first - 16);
	button(false);
	move(center(2));
	io.AddKeyEvent(ImGuiMod_Shift, true);
	view.Draw(true);
	button(true);
	button(false);
	io.AddKeyEvent(ImGuiMod_Shift, false);
	move(center(0));
	button(true);
	move(center(0) + (center(1) - center(0)) / 10.f);
	button(false);
	int moved = 0;
	for (const auto& [id, tick] : read())
	{
		const int old = before.at(id);
		if (tick != old)
		{
			++moved;
			if (tick != old + 1)
			{
				throw runtime_error("시퀀서 묶음 이동 거리 오류");
			}
		}
	}
	if (moved != 6)
	{
		throw runtime_error(format("드래그·Shift 선택 후 함께 이동한 Logic/Collider 박스 {} / 6", moved));
	}
	ImGui::ActivateItemByID(ImHashStr("Undo", 0, panel->ParentWindow->ID));
	view.Draw(true);
	view.Draw(true);
	if (read() != before)
	{
		throw runtime_error("묶음 이동 취소 오류");
	}
	io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
	report << "ImGui · reverse drag + Shift · 3 linked pairs moved 1 tick · undo OK\n";
}

static void Check_SequenceMedia(View& view, ostream& report)
{
	auto& doc = view.doc;
	if (!Check_SequenceAudio())
	{
		throw runtime_error("사운드 커서 중복 발음 또는 중간 재생 오류");
	}

	int skills = 0, hits = 0, audible = 0, events = 0;
	const auto verify = [&](const Json& take)
	{
		auto sounds = Sequence_Sounds(doc, take);
		for (const auto& cue : take.at("tracks"))
		{
			if (cue.at("kind") == "sound")
			{
				sounds.push_back({cue.at("asset"), "", 50. * cue.at("start").get<int>(), 50. * cue.at("end").get<int>()});
			}
		}
		const string id = take.at("id");
		bool reached = false;
		for (const auto& sound : sounds)
		{
			if (sound.startMs < 0 || sound.startMs >= sound.endMs ||
				!doc.resourceIndex->positions.contains(sound.asset) || !fs::is_regular_file(fs::path("Resource") / Path_FromUtf8(sound.asset)))
			{
				throw runtime_error("등록된 원음 누락 " + id + " · " + sound.asset);
			}
			if (sound.startMs < take.at("duration").get<int>() * 50.)
			{
				reached = true;
				++events;
			}
		}
		if (!reached)
		{
			throw runtime_error("시퀀서에서 재생 가능한 소리 누락 " + id);
		}
		++audible;
	};
	const Json* sample = nullptr;
	for (const auto& take : doc.actions.at("actions"))
	{
		if (take.contains("skillEffectId"))
		{
			++skills;
			verify(take);
			for (const auto& cue : take.at("tracks"))
			{
				if (cue.contains("colliderId"))
				{
					++hits;
				}
			}
			if (take.at("id") == "breaker.q")
			{
				sample = &take;
			}
		}
		else if (take.at("id").get_ref<const string&>().starts_with("michaela."))
		{
			verify(take);
		}
	}
	for (int gate = 1; gate <= 3; ++gate)
	{
		for (const auto* action : RaidPatterns(doc, gate))
		{
			if (action->contains("venus"))
			{
				verify(*action);
			}
		}
	}
	for (const auto& rule : Harbor_Rules(doc))
	{
		Json take = {{"id",rule.id},{"duration",rule.windup + rule.tail + Shared::Harbor_Delay(rule)},
			{"tracks",Json::array({{{"kind","effect"},{"role","warning"},{"start",0}},{{"kind","effect"},{"role","impact"},{"start",rule.windup}}})}};
		verify(take);
	}
	report << "Sequence sound · skills " << skills << " · hits " << hits << " · audible documents " << audible
		<< " · reachable cues " << events << " · seek, restart, stop, duplicate frames OK\n";
	if (!sample)
	{
		throw runtime_error("브레이커 Q 기준 문서 누락");
	}

	const auto& tracks = sample->at("tracks");
	const auto actor = find_if(tracks.begin(), tracks.end(), [](const auto& cue){ return cue.at("kind") == "actor"; });
	if (actor == tracks.end())
	{
		throw runtime_error("기준 동작 누락");
	}
	OpenSequenceCue(doc, *sample, *actor);
	doc.showBox = false;
	ShowPanel(doc, PANEL::RESOURCES);
	for (int i = 0; i < 5; ++i)
	{
		view.Draw(true);
	}
	auto& io = ImGui::GetIO();
	const auto dt = io.DeltaTime;
	bool checked = false;
	for (auto* window : ImGui::GetCurrentContext()->Windows)
	{
		if (!window->Active || !string_view(window->Name).starts_with("Composition Resources###"))
		{
			continue;
		}
		const auto tab = ImHashStr("Animation", 0, ImHashStr("##composition-tabs", 0, window->ID));
		ImGui::ActivateItemByID(ImHashStr("Preview Action", 0, tab));
		view.Draw(true);
		io.DeltaTime = 3.5f;
		view.Draw(true);
		io.DeltaTime = .05f;
		if (doc.windows.strPreviewMotion.empty() || doc.windows.dPreviewSeconds > .051)
		{
			throw runtime_error("프리뷰 시작 시 로딩 시간을 소비했습니다.");
		}
		ShowPanel(doc, PANEL::PREVIEW);
		for (int i = 0; i < 6; ++i)
		{
			view.Draw(true);
		}
		SaveCompositionLayout(view, "breaker-action-preview");
		for (int i = 0; i <= sample->at("duration").get<int>(); ++i)
		{
			view.Draw(true);
		}
		io.DeltaTime = dt;
		string id, texture;
		int tick{}, layers{};
		if (!doc.windows.strPreviewMotion.empty() || Describe_Sequence(doc, id, tick, layers, texture))
		{
			throw runtime_error("한 번 재생한 뒤 프리뷰가 유지됩니다.");
		}
		checked = true;
		break;
	}
	if (!checked)
	{
		throw runtime_error("Animation 리소스 창 누락");
	}
	report << "Preview Action · breaker.q · 3500 ms stall bounded · one shot cleanup OK\n";
	Check_BoxGestures(view, *sample, report);
	const auto* rule = Shared::Find_HarborPattern("harbor.selgeiper.wall");
	if (!rule)
	{
		throw runtime_error("항구 패턴 누락");
	}
	const int index = int(rule - Shared::HarborPatterns);
	Open_HarborSequence(doc, index);
	Seek_SequenceSample(Harbor_Rules(doc)[index].windup);
	ShowPanel(doc, PANEL::PREVIEW);
	for (int i = 0; i < 5; ++i)
	{
		view.Draw(true);
	}
	SaveCompositionLayout(view, "harbor-wall");

}

static void Check_WorkbenchTargets(View& view, ostream& report)
{
	auto& doc = view.doc;
	const auto draw = [&]()
	{
		for (int i = 0; i < 5; ++i)
		{
			view.Draw(true);
		}
	};
	const auto click = [&](const char* button)
	{
		for (auto* window : ImGui::GetCurrentContext()->Windows)
		{
			if (window->Active && !window->Hidden && string_view(window->Name).starts_with("Composition Actions###"))
			{
				ImGui::ActivateItemByID(ImHashStr(button, 0, window->ID));
				draw();
				return;
			}
		}
		SavePng(view, "out/StudioValidation/missing-target.png");
		throw runtime_error(string("문서 선택기 누락 · ") + button);
	};
	const auto actions = doc.actions;
	const auto destination = doc.commands.destination;
	const auto request = doc.commands.request;
	for (const auto& action : doc.actions.at("actions"))
	{
		const string id = action.at("id");
		if (id != "breaker.w" && id != "michaela.tide")
		{
			continue;
		}
		OpenSequenceCue(doc, action, action.at("tracks").front());
		doc.showBox = false;
		draw();
		ShowPanel(doc, PANEL::LIST);
		draw();
		const auto page = doc.page;
		const auto owner = doc.ownerFilter;
		Seek_SequenceSample(5);
		if (id == "breaker.w")
		{
			click("Movie · 영상");
			if (!doc.windows.bMovies || doc.selectedAction != id)
			{
				throw runtime_error("영상 탐색 중 편집 대상 변경");
			}
			SaveCompositionLayout(view, "workbench-movie");
			click("Effect");
			click("< Action Workbench");
			if (!doc.windows.bMovies || doc.windows.effectReturn || doc.selectedAction != id)
			{
				throw runtime_error("이펙트에서 영상 목록으로 돌아오지 못했습니다.");
			}
			click("Character");
		}

		click("Effect");
		string name, texture;
		int frame{}, layers{};
		if (doc.page != TOOL_PAGE::EFFECT || !doc.windows.effectReturn ||
			!Describe_Showcase(doc, name, frame, layers, texture) ||
			!name.starts_with(id == "breaker.w" ? "W " : "미카엘라"))
		{
			throw runtime_error("선택한 액션과 이펙트 문서 불일치 · " + id + " · " + name);
		}
		for (const auto title : {"Effect Tool", "Effect Detail", "Effect Data Files", "Composition Resources", "Composition Sequencer"})
		{
			const auto& windows = ImGui::GetCurrentContext()->Windows;
			if (none_of(windows.begin(), windows.end(), [&](const auto* p)
				{ return p->Active && string_view(p->Name).starts_with(string(title) + "###"); }))
			{
				throw runtime_error(string("Effect 작업실 창 누락 · ") + title);
			}
		}
		if (id == "breaker.w")
		{
			// 편집 원본을 바꾸지 않고 두 카탈로그에서 같은 관문 데이터를 조회한다.
			for (const auto group : {RESOURCE_GROUP::COLLIDER, RESOURCE_GROUP::LOGIC})
			{
				doc.resourceCategory = group;
				draw();
				if (doc.resourceIndex->Composition.eCategory != group ||
					doc.venusActions.size() != doc.game.at("venusPatterns").size() || doc.selectedAction != id)
				{
					throw runtime_error("통합 리소스의 베누스 판정 목록 또는 원래 선택 누락");
				}
			}
			doc.resourceCategory = RESOURCE_GROUP::ALL;
			draw();
			report << "Catalog Logic / Collider · " << doc.venusActions.size() << " Venus actions OK\n";
			// Play All은 Effect Tool 안의 현재 문서 명령이다. 오른쪽의 전체 목록 순회와 구별한다.
			const auto& windows = ImGui::GetCurrentContext()->Windows;
			const auto panel = find_if(windows.begin(), windows.end(), [](const auto* p)
				{ return p->Active && string_view(p->Name).starts_with("Effect Tool###"); });
			if (panel == windows.end())
			{
				throw runtime_error("Effect Tool의 재생 버튼 누락");
			}
			ImGui::ActivateItemByID(ImHashStr("Play All", 0, (*panel)->ID));
			for (int i = 0; i < 48 && frame < 38; ++i)
			{
				view.Draw(true);
				if (!Describe_Showcase(doc, name, frame, layers, texture) || !name.starts_with("W "))
				{
					throw runtime_error("작업실 W 재생 중 잘못된 표본 선택");
				}
			}
			if (frame < 24 || !layers || texture.empty())
			{
				throw runtime_error(format("작업실 W 재생 오류 · {} frames, {} layers", frame, layers));
			}
			report << "W Play All frame=" << frame << " layers=" << layers << " texture=" << texture << "\n";
		}
		SavePng(view, fs::path("out/StudioValidation") / ("workbench-effect-" + id + ".png"), view.preview.Texture());
		SaveCompositionLayout(view, "workbench-effect-" + id);
		click("< Action Workbench");
		if (doc.page != page || doc.windows.effectReturn || doc.ownerFilter != owner ||
			doc.selectedAction != id || !Describe_Sequence(doc, name, frame, layers, texture) || frame != 5 ||
			doc.actions != actions || doc.commands.destination != destination || doc.commands.request != request)
		{
			throw runtime_error("이펙트 편집 후 문서·커서·세션 보존 실패 · " + id);
		}
		report << "Workbench " << id << " / Effect / back at tick " << frame << " OK\n";
	}
}

void View::CheckViews(const fs::path& exe)
{
	auto& view = *this;

	Check_ItemWorkbench(doc.game);
	auto& io = ImGui::GetIO();
	string reason;

	if (!CheckSequenceEditing(view.doc, reason))
	{
		throw runtime_error(reason);
	}

	fs::create_directories("out/StudioValidation");
	io.DisplaySize = {1800, 1024};
	view.doc.windows.Work = {0, 0, 1800, 1024};
	io.DeltaTime = 1.f / 60;
	doc.commands.current = Client::LEVEL::LOBBY;

	for (int frame = 0; frame < 4; ++frame)
	{
		view.Draw(true);
	}

	// 글꼴 크기 슬라이더를 건드리기 전 ImGui가 실제 선택한 파일을 확인한다.
	const string toolFont = io.Fonts->Fonts[0]->GetDebugName();
	if (toolFont.find("batang") != string::npos || doc.windows.fontPixels != 16.f)
	{
		throw runtime_error("편집기 글꼴과 게임 UI 글꼴을 분리해야 합니다.");
	}

	SavePng(view, "out/StudioValidation/developer.png");
	Check_Shortcuts(view);
	Check_ToolWindows(view);

	const char* names[] = {"resources", "effects", "sequencer", "content", "map", "boss"};

	for (int i = 0; i < 6; ++i)
	{
		SetPage(view.doc, static_cast<TOOL_PAGE>(i));

		if (i == 0)
		{
			view.doc.SelectAsset("motion/fitting/odyssey/pony_a");
		}

		if (i == 1)
		{
			view.doc.SelectAsset("q");
		}

		if (i == 2)
		{
			view.doc.selectedAction = "breaker.q";
		}

		if (view.doc.page == TOOL_PAGE::BOSS)
		{
			// 첫 보스의 타격 틱에서 전조 종료, 타격 효과와 콜라이더가 같은 위치를 가리키는지 확인한다.
			for (const auto& action : view.doc.actions.at("actions"))
			{
				if (action.at("id") != "michaela.tide")
				{
					continue;
				}

				for (const auto& cue : action.at("tracks"))
				{
					if (cue.at("role") == "impact")
					{
						OpenSequenceCue(view.doc, action, cue);
						view.doc.showBox = false;
						break;
					}
				}
			}
		}

		for (int warm = 0; warm < 5; ++warm)
		{
			view.Draw(true);
		}

		if (doc.page == TOOL_PAGE::BOSS || doc.page == TOOL_PAGE::ACTION || doc.page == TOOL_PAGE::EFFECT)
		{
			const auto* node = ImGui::DockBuilderGetNode(doc.windows.dock);
			const char* first = doc.page == TOOL_PAGE::EFFECT ? "Effect Detail" : "Composition Actions";

			if (!node || !node->VisibleWindow || !string_view(node->VisibleWindow->Name).starts_with(first) ||
				!preview.Texture())
			{
				throw runtime_error(string("기본 편집 탭 또는 Client 출력 오류 · ") + first);
			}

			if (doc.page != TOOL_PAGE::EFFECT)
			{
				CheckCompositionPanels(doc.windows, *node->VisibleWindow, doc.page == TOOL_PAGE::BOSS);
			}

			SavePng(view, fs::path("out/StudioValidation") / (string(names[i]) + "-client.png"), preview.Texture());
		}

		SavePng(view, fs::path("out/StudioValidation") / (string(names[i]) + ".png"));

		if (doc.page == TOOL_PAGE::CONTENT)
		{
			Focus_ItemWorkbench(doc);

			for (int warm = 0; warm < 4; ++warm)
			{
				view.Draw(true);
			}

			SavePng(view, "out/StudioValidation/items.png");
		}

		if (doc.page == TOOL_PAGE::BOSS || doc.page == TOOL_PAGE::ACTION)
		{
			SaveCompositionLayout(view, names[i]);
		}
	}

	for (const auto& action : doc.actions.at("actions"))
	{
		if (action.at("id") != "michaela.tide")
		{
			continue;
		}

		for (const auto& cue : action.at("tracks"))
		{
			if (cue.at("role") != "hit" && cue.at("role") != "hitbox")
			{
				continue;
			}

			OpenSequenceCue(doc, action, cue);
			doc.showBox = true;
			ShowPanel(doc, PANEL::DETAIL);

			for (int warm = 0; warm < 3; ++warm)
			{
				view.Draw(true);
			}

			SaveCompositionLayout(view, cue.at("role") == "hit" ? "boss-logic" : "boss-collider");
		}
	}

	ShowPanel(doc, PANEL::WORKBENCH);
	CheckGateViews(*this);
	ShowPanel(view.doc, PANEL::PREVIEW);

	for (int frame = 0; frame < 4; ++frame)
	{
		view.Draw(true);
	}

	SavePng(view, "out/StudioValidation/boss-preview.png");
	view.doc.screenMode = static_cast<int>(Engine::SCREEN_EFFECT::GRAY);
	view.Draw(true);

	if (view.doc.preview.Width <= 0)
	{
		throw runtime_error("Boss preview is empty");
	}

	SavePng(view, "out/StudioValidation/boss-gray.png");
	view.doc.screenMode = 0;
	SetPage(view.doc, TOOL_PAGE::RESOURCES);

	// 원본 비교 폴더가 없어도 제품 맵은 항상 열려야 한다. 실제 SRV 생성까지 확인한다.
	view.doc.resourceCategory = RESOURCE_GROUP::MAP;
	view.doc.SelectAsset("Map/reef.png");

	for (int i = 0; i < 3; ++i)
	{
		view.Draw(true);
	}

	SavePng(view, "out/StudioValidation/dungeon.png");

	for (const auto& asset : view.doc.assets)
	{
		if (asset.id.starts_with("Map/") || asset.id.starts_with("BC7/") || asset.id.starts_with("Source/"))
		{
			if (!view.doc.Texture(asset.path))
			{
				throw runtime_error("맵 텍스처 오류 · " + asset.path);
			}
		}
	}

	const auto configuration = fs::path(exe).parent_path().filename() == L"Debug" ? "Debug" : "Release";

	CheckOwnerViews(view, fs::path("out/StudioValidation") / configuration);
	// 마지막 장면의 Create → Append는 디스크에 쓰지 않고 현재 검사 사본에서만 실행한다.
	SetPage(doc, TOOL_PAGE::BOSS);
	if (!Open_LogicExample(doc, reason))
	{
		throw runtime_error(reason);
	}
	doc.showBox = true;
	for (int i = 0; i < 6; ++i)
	{
		ShowPanel(doc, PANEL::DETAIL);
		view.Draw(true);
	}
	SaveCompositionLayout(view, "logic-catalog");
	Check_VenusLayouts(doc);

	ofstream report("out/StudioValidation/check.txt");
	Check_TimelineResize(view, report);
	for (const auto& action : doc.actions.at("actions"))
	{
		if (action.at("id") != "breaker.q" && action.at("id") != "breaker.r" &&
			action.at("id") != "weaponmaster.ctrl" && action.at("id") != "ghostblade.ctrl")
		{
			continue;
		}
		bool quad = false, logic = false;
		for (const auto& cue : action.at("tracks"))
		{
			if ((quad || !cue.contains("quad")) && (logic || !cue.contains("colliderId")))
			{
				continue;
			}
			OpenSequenceCue(doc, action, cue);
			doc.showBox = true;
			for (int i = 0; i < 5; ++i)
			{
				ShowPanel(doc, PANEL::DETAIL);
				view.Draw(true);
			}
			const bool area = cue.contains("quad");
			const auto id = action.at("id").get<string>();
			SaveCompositionLayout(view, (id == "breaker.q" ? string("skill") : id) + (area ? "-quad" : "-logic"));
			quad |= area;
			logic |= !area;
		}
	}
	Check_WorkbenchTargets(view, report);
	Check_BossFrames(view, report);
	Check_SkillFrames(view, report);
	Check_SequenceMedia(view, report);
	report << "Effect group create / duplicate / reload / sample / end OK\n";
	report << "Dear ImGui " << IMGUI_VERSION << " Win32/DX11\nEditor font=" << toolFont << "\nassets=" << view.doc.assets.size()
		   << " actions=" << view.doc.actions.at("actions").size()
		   << " raidDrafts=" << view.doc.raidActions.at("actions").size()
		   << "\nWARP 1800x1024: developer/resources/effects/sequencer/content/map/boss\n"
		   << configuration << " F1: three job effects and sequence references, raid actors, gates, damage and rewards OK\n"
		   << "F1 / F7 / Ctrl+F7 input and session OK\n"
		   << "F1 Open Action Workbench / Effect Tool / R / Open Editor / independent preview / Open All / Close Tool / Close All OK\n"
		   << "Composition Actions / Create Logic / Append / Box Detail OK\n"
		   << "Item & Shop / Boss Box Detail / Preview Profiler W-E 48F + Alt 96F / JSON recent + partial capture OK\n";
}

// 실제 프레임을 순회하되 메뉴·스왑 체인·디스크 저장·첫 로딩 시간을 표본 구간에서 제외한다.
// 같은 표면에 동일한 명령을 제출하므로 Client 접속 여부가 측정값에 섞이지 않는다.
void View::ProfileEffects()
{
	auto& io = ImGui::GetIO();
	io.DisplaySize = {1280, 720};
	io.DeltaTime = 1.f / 60;
	doc.windows.Work = {0, 0, 1280, 720};
	SelectContext(doc, ParseRoute(L"effects", L"pilot"));
	doc.windows.page = TOOL_PAGE::EFFECT;
	auto& playback = doc.resourceIndex->EffectPreview;
	playback.strAsset = doc.selectedAsset;

	const auto& clip = doc.resourceIndex->clips.at(playback.strAsset);

	if (clip.frames.empty() || !clip.bCatalogEffect)
	{
		throw runtime_error("측정할 브레이커 이펙트가 없습니다.");
	}

	constexpr unsigned warmup = 60;
	constexpr unsigned samples = 1000;
	const fs::path folder = "out/Profiler";
	fs::create_directories(folder);

	for (unsigned copies : {1u, 32u})
	{
		for (unsigned frame = 0; frame < warmup + samples; ++frame)
		{
			ImGui_ImplDX11_NewFrame();
			ImGui::NewFrame();
			playback.iFrame = int(frame % clip.frames.size());
			playback.dSeconds = nextafter(playback.iFrame / clip.fps, numeric_limits<double>::infinity());

			if (frame == warmup)
			{
				preview.Profiler().Start(device.Get(), folder / (copies == 1 ? "effects.csv" : "effects32.csv"), samples);
			}

			preview.Prepare(doc, context.Get(), true, copies);
			RenderPanels(true);

			// 무창 검사에는 Present가 없다. 8개씩 명시적으로 제출하고 표본 밖에서 GPU에 실행 기회를 준다.
			// 실제 편집 중에는 이 대기를 사용하지 않는다. GPU를 기다리는 시간도 CPU 제출 측정에 섞지 않는다.
			if (frame % 8 == 7)
			{
				context->Flush();
				Sleep(1);
			}
		}
	}

	ofstream(folder / "run.txt") << "clip=" << playback.strAsset << " frames=" << clip.frames.size()
		<< " fps=" << clip.fps << " warmup=" << warmup << " samples=" << samples << " size=1280x720\n";
}

NS_END
