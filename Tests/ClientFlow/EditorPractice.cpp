#include "StudioMain.h"

class CWindowFlowFixture;
#include "ClientEditor.h"
#include "Sequence.h"
#include "EffectShowcase.h"
#include "Resources.h"
#include "FieldPreview.h"
#include "EditorSession.h"
#include "LevelDuel.h"
#include "DuelFrames.h"
#include "RaidActions.h"
#include "GameInstance.h"
#include "SoundManager.h"
#include "SequenceAudio.h"
#include "LevelManager.h"
#include "ObjectManager.h"
#include "PrototypeManager.h"
#include "PipeLine.h"
#include "FontManager.h"
#include "GraphicDevice.h"
#include "Renderer.h"
#include "Shader.h"
#include "VIBufferRect.h"
#include "UIInputRouter.h"
#include "UIText.h"
#include "imgui_internal.h"
#include "../Test_Defines.h"

HWND g_hWnd{};
HINSTANCE g_hInstance{};

using namespace Engine;
using namespace Client;
using namespace DnfStudio;

static void Require(bool ok, const char* reason)
{
	if (!ok)
	{
		throw std::runtime_error(reason);
	}
}

// WindowFlow의 임시 friend 헤더로 게임 창 대신 WARP 표면을 제공한다.
class CWindowFlowFixture final
{
public:
	// 실제 음성 제출 여부는 같은 발생 ID 재사용 결과로 확인한다. 검사 장치의 출력만 0으로 둔다.
	static void Check_SequenceVoices(View& Tool)
	{
		auto& Game = CGameInstance::Get();
		auto sound = make_unique<CSoundManager>();
		if (FAILED(sound->Initialize()))
		{
			printf("SKIP XAudio2 device unavailable\n");
			return;
		}
		Require(SUCCEEDED(sound->Set_Volume(0.f)), "audio fixture volume");
		Game.m_pSoundManager = move(sound);
		int count = 0;
		for (const auto& asset : Tool.doc.assets)
		{
			if (!Is_SequenceSound(asset.id))
			{
				continue;
			}
			const auto path = (std::filesystem::path("Resource") / Path_FromUtf8(asset.id)).wstring();
			Require(S_OK == Game.Play_Sound(L"fixture/wave", path, 0., 10., 0.f), "indexed sound voice");
			Game.Stop_Sound(L"fixture/wave");
			++count;
		}
		const auto check = [&](const Json& action)
		{
			const auto cues = Sequence_Sounds(Tool.doc, action);
			Require(!cues.empty(), "missing automatic sound");
			const auto path = (std::filesystem::path("Resource") / Path_FromUtf8(cues.front().asset)).wstring();
			const int frame = int(ceil(cues.front().startMs * .06));
			Play_SequenceAudio(Tool.doc, action, frame);
			Play_SequenceAudio(Tool.doc, action, frame);
			Require(S_FALSE == Game.Play_Sound(L"studio/timeline/0", path, 0., 10., 0.f), "sequencer voice missing");
			Stop_SequenceAudio();
			Require(S_OK == Game.Play_Sound(L"studio/timeline/0", path, 0., 10., 0.f), "sequencer voice retained");
			Game.Stop_Sound(L"studio/timeline/0");
		};
		for (const auto& action : Tool.doc.actions.at("actions"))
		{
			if (action.at("id") == "breaker.q")
			{
				check(action);
			}
		}
		for (int i = 1; i <= 3; ++i)
		{
			for (const auto* action : RaidPatterns(Tool.doc, i))
			{
				if (action->contains("venus"))
				{
					check(*action);
				}
			}
		}
		printf("PASS XAudio2 %d indexed waves / Q and Venus sequencer voices / stop\n", count);
		Game.m_pSoundManager.reset();
	}

	static View& Initialize()
	{
		auto& Editor = CClientEditor::Get();
		Editor.m_View = std::make_unique<View>();

		auto& Tool = *Editor.m_View;
		Require(
			SUCCEEDED(D3D11CreateDevice(
				nullptr,
				D3D_DRIVER_TYPE_WARP,
				nullptr,
				D3D11_CREATE_DEVICE_BGRA_SUPPORT,
				nullptr,
				0,
				D3D11_SDK_VERSION,
				&Tool.device,
				nullptr,
				&Tool.context)),
			"WARP device");

		auto& Game = CGameInstance::Get();
		Game.m_vCanvasSize = {1280, 720};
		Game.m_pPrototypeManager = make_unique<CPrototypeManager>(To_Index(LEVEL::END));
		Game.m_pObjectManager = make_unique<CObjectManager>(To_Index(LEVEL::END));
		Game.m_pLevelManager = make_unique<CLevelManager>();
		Game.m_pPipeLine = make_unique<CPipeLine>();
		Game.m_pGraphicDevice = make_unique<CGraphicDevice>();

		auto& Graphics = *Game.m_pGraphicDevice;
		Graphics.m_Device = Tool.device;
		Graphics.m_Context = Tool.context;
		Graphics.m_Canvas = Game.m_vCanvasSize;
		Graphics.m_Viewport = {0, 0, 1280, 720, 0, 1};

		D3D11_TEXTURE2D_DESC Desc{
			1280,
			720,
			1,
			1,
			DXGI_FORMAT_B8G8R8A8_UNORM,
			{1, 0},
			D3D11_USAGE_DEFAULT,
			D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
			0,
			0};
		ComPtr<ID3D11Texture2D> Image;
		ComPtr<IDXGISurface> Surface;
		Require(
			SUCCEEDED(Tool.device->CreateTexture2D(&Desc, nullptr, &Image)) &&
				SUCCEEDED(Tool.device->CreateRenderTargetView(Image.Get(), nullptr, &Graphics.m_Target)) &&
				SUCCEEDED(Image.As(&Surface)),
			"game render target");

		Game.m_pFontManager = make_unique<CFontManager>();

		auto& Fonts = *Game.m_pFontManager;
		Fonts.m_Device = &Graphics;

		const auto Properties = D2D1::RenderTargetProperties(
			D2D1_RENDER_TARGET_TYPE_DEFAULT,
			D2D1::PixelFormat(Desc.Format, D2D1_ALPHA_MODE_IGNORE),
			96,
			96);

		Require(
			SUCCEEDED(DWriteCreateFactory(
				DWRITE_FACTORY_TYPE_SHARED,
				__uuidof(IDWriteFactory),
				reinterpret_cast<IUnknown**>(Fonts.m_Write.GetAddressOf()))) &&
				SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, Fonts.m_Factory.GetAddressOf())) &&
				SUCCEEDED(
					Fonts.m_Factory->CreateDxgiSurfaceRenderTarget(Surface.Get(), &Properties, &Fonts.m_Target)) &&
				SUCCEEDED(Fonts.m_Target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &Fonts.m_Brush)) &&
				SUCCEEDED(CUIText::Add_Font(L"Font_Default", 16.f)),
			"game fonts");
		Game.m_pRenderer = CRenderer::Create(&Fonts);
		Require(
			Game.m_pRenderer &&
				SUCCEEDED(Game.Add_Prototype(
					0,
					L"Prototype_Component_VIBuffer_Rect",
					CVIBufferRect::Create(Tool.device, Tool.context))) &&
				SUCCEEDED(Game.Add_Prototype(
					0,
					L"Prototype_Component_Shader_VtxTex",
					CShader::Create(Tool.device, Tool.context, L"Shader_VtxTex", VTXTEX::Elements))) &&
				SUCCEEDED(Game.Add_Prototype(
					g_iStaticLevelIndex,
					L"Prototype_Component_Sprite",
					CSpriteAsset::Create_SpritePrototype(Tool.device, Tool.context))),
			"sprite prototypes");

		Tool.Target(1920, 1440);
		Tool.InitializeImGui();
		ImGui::GetIO().DisplaySize = {1920, 1440};
		ImGui::GetIO().DeltaTime = 1.f / 60;
		Tool.doc.windows.Work = {0, 0, 1920, 1440};
		Tool.doc.windows.clientConnected = true;
		Tool.doc.commands.current = LEVEL::LOBBY;

		return Tool;
	}

	static void Apply_Level(View& Tool, LEVEL eLevel)
	{
		// 실제 레벨 후보를 한 번 적용한다. Begin_Frame의 물리 키보드·마우스 폴링은 생략한다.
		auto& Game = CGameInstance::Get();
		Tool.levels.Update_ChangeLevel(Tool.doc, Tool.device.Get(), Tool.context.Get(), 0.f);
		Require(Game.m_pLevelManager->Has_PendingLevel(), Tool.doc.status.c_str());

		// 실제 Begin_Frame처럼 같은 레벨 번호도 빈 저장소에서 준비한다.
		const auto iPrevious = Game.m_pLevelManager->Get_CurrentLevelIndex();
		const auto iNext = Game.m_pLevelManager->Get_PendingLevelIndex();
		CObjectManager::SLOT OldObjects;
		CPrototypeManager::SLOT OldPrototypes;
		Game.m_pRenderer->Clear();
		Game.m_pObjectManager->Swap_Slot(iNext, OldObjects);
		Game.m_pPrototypeManager->Swap_Slot(iNext, OldPrototypes);
		Game.m_LastLevelChange = Game.m_pLevelManager->Apply_PendingLevel();

		if (FAILED(Game.m_LastLevelChange))
		{
			Game.m_pObjectManager->Swap_Slot(iNext, OldObjects);
			Game.m_pPrototypeManager->Swap_Slot(iNext, OldPrototypes);
		}
		else if (iPrevious && iPrevious != iNext)
		{
			// 성공한 전환에서만 지난 필드의 객체와 텍스처를 해제한다.
			Game.m_pObjectManager->Clear(iPrevious);
			Game.m_pPrototypeManager->Clear(iPrevious);
		}

		Tool.levels.Finish_ChangeLevel(Tool.doc);
		Require(
			SUCCEEDED(Game.m_LastLevelChange) && Tool.doc.commands.current == eLevel && Tool.levels.Get_Session() &&
				IGameSession::Is_Local(),
			Tool.doc.status.c_str());

		auto& Input = CUIInputRouter::Get();
		Input.Begin_Frame({}, false, false, false);
		Game.Update_Engine(1.f / 60);
		Input.End_Frame();
		Require(SUCCEEDED(Game.Render_Begin({0, 0, 0, 1})) && SUCCEEDED(Game.Render()), "training render");
	}
};

static void Open_Hub(View& Tool)
{
	auto& IO = ImGui::GetIO();
	IO.AddKeyEvent(ImGuiKey_F1, true);
	Tool.Draw(true);
	IO.AddKeyEvent(ImGuiKey_F1, false);
	Tool.Draw(true);
	Require(Tool.visible && Tool.doc.windows.hub, "F1 hub");
}

// 창과 표의 실제 ImGui ID를 사용한다. 바탕 화면의 좌표와 입력 포커스는 건드리지 않는다.
static void Activate(View& Tool, const char* Label, const char* Table = nullptr)
{
	const auto* Hub = ImGui::FindWindowByName("DNF Developer Tools###DNFDeveloperTools");
	Require(Hub && Hub->WasActive, "active developer window");

	const ImGuiID Parent = Table ? ImHashStr(Table, 0, Hub->ID) : Hub->ID;
	ImGui::ActivateItemByID(ImHashStr(Label, 0, Parent));
	Tool.Draw(true);
}

// 패턴 행은 이름 앞에 PushID(배열 번호)를 쓴다. 열린 콤보 창의 ID를 기준으로 같은 행을 누른다.
static void Select_SpawnRow(View& Tool, const char* Combo, const char* Label, int iRow = -1)
{
	Activate(Tool, Combo);
	Tool.Draw(true);
	const auto& Popups = ImGui::GetCurrentContext()->OpenPopupStack;
	Require(!Popups.empty() && Popups.back().Window, "spawn combo");

	const auto Parent = Popups.back().Window->ID;
	const auto Seed = iRow < 0 ? Parent : ImHashData(&iRow, sizeof(iRow), Parent);
	ImGui::ActivateItemByID(ImHashStr(Label, 0, Seed));
	Tool.Draw(true);
	Require(Popups.empty(), "spawn row not selected");
}

static void Select_VenusPattern(View& Tool, const vector<Json*>& Patterns, int iRow)
{
	const auto& Action = *Patterns.at(iRow);
	const auto Label = std::format("{}페이즈 · {}", Action.at("venus").at("phase").get<int>(), Action.at("name").get<string>());
	Select_SpawnRow(Tool, "##spawnPattern", Label.c_str(), iRow);
}

static void Check_SpawnShortcuts(View& Tool)
{
	auto& Doc = Tool.doc;
	const auto Patterns = RaidPatterns(Doc, 3);
	Require(Patterns.size() >= 2, "Venus shortcut samples");

	Select_SpawnRow(Tool, "##spawnBoss", raidBosses[0].title);
	Activate(Tool, "Boss Tool", "##toolButtons");
	Tool.Draw(true);
	Require(Doc.page == TOOL_PAGE::BOSS && Doc.commands.bossIndex == 0 &&
		Doc.selectedAction == RaidPatterns(Doc, 0).front()->at("id").get<std::string>(), "Boss Tool ignored spawn boss");

	Open_Hub(Tool);
	Select_SpawnRow(Tool, "##spawnBoss", raidBosses[3].title);
	Select_VenusPattern(Tool, Patterns, 1);
	Activate(Tool, "Boss Tool", "##toolButtons");
	Tool.Draw(true);
	Require(Doc.page == TOOL_PAGE::BOSS && Doc.commands.bossIndex == 3 && Doc.ownerFilter == raidBosses[3].owner &&
		Doc.selectedAction == Patterns[1]->at("id").get<std::string>(), "Boss Tool lost second Venus pattern");

	Open_Hub(Tool);
	Select_VenusPattern(Tool, Patterns, 0);
	Activate(Tool, "시퀀서", "##bossShortcuts");
	Tool.Draw(true);
	Require(Doc.page == TOOL_PAGE::BOSS && Doc.selectedAction == Patterns[0]->at("id").get<std::string>(), "sequencer spawn pattern");

	// 소환창은 첫 행이지만 작업 중인 패턴은 둘째 행의 타격이다. 다시 열 때 첫 박스로 이동하면 안 된다.
	const auto& Hit = Patterns[1]->at("tracks").back();
	OpenSequenceCue(Doc, *Patterns[1], Hit);
	Open_Hub(Tool);
	Activate(Tool, "Boss Tool", "##toolButtons");
	Tool.Draw(true);
	string Action, Texture;
	int iTick{}, iLayers{};
	Require(Describe_Sequence(Doc, Action, iTick, iLayers, Texture) &&
		Action == Patterns[1]->at("id").get<std::string>() && iTick == Hit.at("start").get<int>() && Doc.commands.destination == LEVEL::END,
		"reopening Boss Tool replaced the active track");
	puts("PASS F1 boss / pattern / sequencer / resume edited track");

	// 최상단 작업실에서도 같은 관문을 편집할 수 있어야 한다. 메뉴를 연 것만으로 재생을 시작하지 않는다.
	Open_Hub(Tool);
	Select_VenusPattern(Tool, Patterns, 0);
	Activate(Tool, "Open Action Workbench", "##toolButtons");
	Tool.Draw(true);
	Require(Doc.page == TOOL_PAGE::BOSS && Doc.commands.bossIndex == 3 &&
		Doc.selectedAction == Patterns[0]->at("id").get<std::string>() && !Doc.windows.clientPreview &&
		Doc.commands.destination == LEVEL::END && Doc.commands.request == RAID_PLAY::NONE,
		"workbench ignored spawn selection or started playback");
	puts("PASS F1 / Open Action Workbench / select without playback");
}

static void Check_OverlayPixels(View& Tool)
{
	auto* pSource = Tool.preview.Texture();
	Require(pSource, "field preview render target");

	D3D11_TEXTURE2D_DESC Desc{};
	pSource->GetDesc(&Desc);
	Desc.Usage = D3D11_USAGE_STAGING;
	Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	Desc.BindFlags = 0;

	ComPtr<ID3D11Texture2D> Read;
	Require(SUCCEEDED(Tool.device->CreateTexture2D(&Desc, nullptr, &Read)), "preview staging");
	Tool.context->CopyResource(Read.Get(), pSource);

	D3D11_MAPPED_SUBRESOURCE Result{};
	Require(SUCCEEDED(Tool.context->Map(Read.Get(), 0, D3D11_MAP_READ, 0, &Result)), "preview readback");

	size_t iPixels = 0, iOpaque = 0;
	int iMinAlpha = 255;

	for (UINT y = 0; y < Desc.Height; ++y)
	{
		const auto* Row = static_cast<const BYTE*>(Result.pData) + y * Result.RowPitch;

		for (UINT x = 0; x < Desc.Width; ++x)
		{
			const int alpha = Row[x * 4 + 3];
			iPixels += alpha > 0;
			iOpaque += alpha == 255;
			iMinAlpha = min(iMinAlpha, alpha);
		}
	}

	Tool.context->Unmap(Read.Get(), 0);
	Require(iPixels > 100, "empty field preview");
	Require(iMinAlpha < 255, "opaque preview covered the entire field");
	printf("WARP field preview pixels=%zu opaque=%zu minAlpha=%d\n", iPixels, iOpaque, iMinAlpha);
}

static void Check_Pixels(View& Tool)
{
	Require(Tool.doc.windows.bFieldOutput, "effect was not submitted to the field");
	Check_OverlayPixels(Tool);
}

static void Check_Practice(View& Tool)
{
	auto& Doc = Tool.doc;
	Require(Tool.loading.valid() && !Doc.resourceIndex, "lobby did not start document preparation");
	const auto start = std::chrono::steady_clock::now();
	Open_Hub(Tool);
	int frames = 2;
	while (!Doc.resourceIndex && !Tool.loadFailed && std::chrono::steady_clock::now() - start < std::chrono::seconds(60))
	{
		Tool.Draw(true);
		++frames;
		Sleep(1);
	}
	Require(Doc.resourceIndex && !Tool.loading.valid() && Tool.visible && Doc.windows.hub &&
		Doc.device == Tool.device.Get() && Doc.commands.current == LEVEL::LOBBY, Doc.status.c_str());
	printf("PASS lobby preload with F1 / %d frames / %.1f ms / device and level retained\n", frames,
		std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	// 문서 인수 프레임에 처음 생긴 본 창의 WasActive는 다음 프레임부터 유효하다.
	Tool.Draw(true);
	Activate(Tool, "Show Navigation");
	Require(Doc.windows.bNavigation && !IGameSession::Is_Local(), "navigation changed game session");
	Doc.commands.iPracticeJob = 1;
	Activate(Tool, "Practice", "##Destinations");
	Require(Doc.commands.destination == LEVEL::TRAINING, "Practice request");
	CWindowFlowFixture::Apply_Level(Tool, LEVEL::TRAINING);
	Tool.Draw(true);

	const auto Field = Read_FieldView();
	Require(Field && Field->bOpen && Field->pState->practice && Field->pState->job == 1, "practice replication");

	const auto* pSession = Tool.levels.Get_Session();
	const auto iRevision = pSession->Get_Replication().Get_StateRevision();
	bool bGrid = false;

	for (const auto* List : ImGui::GetDrawData()->CmdLists)
	{
		for (const auto& Vertex : List->VtxBuffer)
		{
			bGrid |= Vertex.col == IM_COL32(18, 211, 140, 27);
		}
	}

	Require(bGrid, "navigation overlay");
	Activate(Tool, "All Effects", "##toolButtons");
	Tool.Draw(true);
	Require(Doc.page == TOOL_PAGE::EFFECT && Doc.ownerFilter == "character/diver", "All Effects job");
	Require(!Doc.windows.clientPreview && !Doc.windows.bFieldOutput, "opening All Effects spawned a preview");
	// 도구를 열고 목록만 확인할 때는 게임에 출력하지 않는다. 소환한 뒤에만 WARP 표면을 읽는다.
	Doc.windows.clientPreview = true;
	Tool.Draw(true);
	Check_Pixels(Tool);

	for (const auto Group : {EFFECT_GROUP::KNIGHT, EFFECT_GROUP::GHOST_BLADE})
	{
		Select_Showcase(Doc, Group, 1, 6);
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
		while (!Ready_SkillPages(Doc, Group == EFFECT_GROUP::KNIGHT ? "breaker.q" : "ghostblade.q"))
		{
			Require(std::chrono::steady_clock::now() < deadline, "effect sheet timeout");
			Tool.Draw(true);
			std::string action, texture;
			int frame{}, layers{};
			Require(Describe_Showcase(Doc, action, frame, layers, texture) && frame == 6, "seek moved during load");
		}
		Tool.Draw(true);
		Check_Pixels(Tool);
	}

	Open_Hub(Tool);
	Select_SpawnRow(Tool, "##spawnBoss", raidBosses[3].title);

	const auto Patterns = RaidPatterns(Doc, 3);
	Require(Patterns.size() >= 2, "Venus patterns missing");

	const auto& First = *Patterns.front();
	const string Expected = std::format("{}관문 · {}페이즈 · {}", First.at("venus").at("gate").get<int>(),
		First.at("venus").at("phase").get<int>(), First.at("name").get<string>());
	Activate(Tool, "내 옆에 소환 · Play");
	Require(Doc.selectedAction == Patterns.front()->at("id").get<std::string>(), "field spawn selection");

	int iFirst = -1;

	for (int i = 0; i < 5; ++i)
	{
		Tool.Draw(true);

		string Name, Texture;
		int iFrame{}, iLayers{};
		Require(Describe_Showcase(Doc, Name, iFrame, iLayers, Texture) && Name == Expected, "selected Venus pattern");

		if (!i)
		{
			iFirst = iFrame;
		}

		if (i == 4)
		{
			Require(iFrame > iFirst, "pattern did not advance");
		}
	}

	Check_Pixels(Tool);
	Require(
		Doc.commands.destination == LEVEL::END && Doc.commands.request == RAID_PLAY::NONE &&
			Tool.levels.Get_Session() == pSession && pSession->Get_Replication().Get_StateRevision() == iRevision,
		"preview changed the training room");
	puts("PASS F1 / Show Navigation / Practice / All Effects / Venus Play");

	// 대기 상태에서 같은 관문의 미리보기는 이미 생성된 보스를 그대로 움직인다.
	Open_Hub(Tool);
	Activate(Tool, "3 · 베누스", "##Gates");
	Require(Doc.commands.request == RAID_PLAY::DEFAULT, "Venus gate request");
	CWindowFlowFixture::Apply_Level(Tool, LEVEL::RAID);

	const auto Raid = Read_FieldView();
	Require(
		Raid && Raid->bOpen && Raid->pState->map == "vault" && Tool.levels.Get_Session()->Get_BossIndex() == 3,
		"Venus practice gate");
	Activate(Tool, "내 옆에 소환 · Play");
	Tool.Draw(true);
	Require(Field_BossTime(Doc).has_value(), "existing raid boss was not reused");
	Check_Pixels(Tool);
	Open_Hub(Tool);
	Select_VenusPattern(Tool, Patterns, 1);
	Activate(Tool, "Play Pattern", "##bossShortcuts");
	Require(Doc.commands.request == RAID_PLAY::PATTERN && !Doc.windows.clientPreview &&
		Doc.selectedAction == Patterns[1]->at("id").get<std::string>() && Doc.commands.patternId == Patterns[1]->at("patternId").get<std::string>(),
		"raid play request");
	CWindowFlowFixture::Apply_Level(Tool, LEVEL::RAID);

	const auto* pPlay = Tool.levels.Get_Session();
	Require(pPlay && pPlay->Get_Mode() == RAID_PLAY::PATTERN && !Field_BossTime(Doc), "duplicate boss playback");

	bool bCue = false;

	for (int i = 0; i < 1200 && pPlay->Get_Mode() == RAID_PLAY::PATTERN; ++i)
	{
		Tool.levels.Update_ChangeLevel(Doc, Tool.device.Get(), Tool.context.Get(), 1.f / 20.f);

		const auto* pState = pPlay->Get_Replication().Get_State();

		for (const auto& Cue : pState->bossCues)
		{
			// 패턴 이름은 페이즈끼리 겹친다. 서버가 보낸 관문·페이즈를 포함한 시퀀스 ID도 확인한다.
			Require(
				Cue.patternId == Patterns[1]->at("venus").at("id").get<std::string>() &&
				Cue.sequenceId == Patterns[1]->at("patternId").get<std::string>(),
				"different pattern selected");
			bCue = true;
		}
	}

	Require(bCue && pPlay->Get_Mode() == RAID_PLAY::DEFAULT, "pattern did not finish");
	puts("PASS three job poses / gate 3 on existing boss / Play Pattern once");
}

// 실제 결투 입장 명령을 사용한다. 시퀀서의 소환은 두 사람의 세션과 HP를 그대로 둬야 한다.
static void Check_ArenaPreview(View& Tool)
{
	auto& Doc = Tool.doc;
	auto& Game = CGameInstance::Get();
	Doc.commands.destination = LEVEL::VILLAGE;
	Doc.commands.mapId = "dock";
	Doc.commands.iPracticeJob = 0;
	CWindowFlowFixture::Apply_Level(Tool, LEVEL::VILLAGE);
	auto* Session = Tool.levels.Get_Session();
	Require(Session && Session->Start_Duel(), "arena matchmaking");
	Session->Update(0.f);
	for (uint32_t frame = 0; frame < 3 * Shared::DUEL_FPS; ++frame)
	{
		Session->Update(1.f / Shared::DUEL_FPS);
	}

	const auto* State = Session->Get_Replication().Get_State();
	Require(State && State->map == "arena" && State->phase == "battle" && State->duel &&
		State->duel->fighters.size() == 2, "arena battle state");
	Require(SUCCEEDED(Game.Request_ChangeLevel(To_Index(LEVEL::DUEL),
		CLevelDuel::Create(Tool.device, Tool.context))), "arena level request");
	CWindowFlowFixture::Apply_Level(Tool, LEVEL::DUEL);

	const auto Field = Read_FieldView();
	Require(Field && Field->bOpen && Field->pState->map == "arena", "arena field missing");
	const auto Before = *Field->pState;
	const auto Revision = Session->Get_Replication().Get_StateRevision();
	Doc.windows.clientConnected = true;
	Doc.windows.bActionNearPlayer = true;
	Doc.windows.strPreviewMotion.clear();
	const auto Check = [&](const Json& Action, const Json& Cue, int Tick)
	{
		OpenSequenceCue(Doc, Action, Cue);
		const auto start = std::chrono::steady_clock::now();
		int pending = 0;
		while (!Ready_SkillPages(Doc, Action.at("id").get_ref<const std::string&>()))
		{
			Require(std::chrono::steady_clock::now() - start < std::chrono::seconds(15), "skill sheet timeout");
			++pending;
			Sleep(1);
		}
		if (Action.at("id") == "breaker.q")
		{
			for (int page = 0; page < 3; ++page)
			{
				Require(Doc.textures.contains("Effect/Breaker/q" + std::to_string(page) + ".png"), "missing Q page");
			}
			printf("PASS Q pages 0/1/2 ready before playback / %d pending polls\n", pending);
		}
		Seek_SequenceSample(Tick);
		Doc.windows.page = Doc.page;
		Doc.windows.clientPreview = true;
		Require(CClientPreview::Can_Preview(Doc, false), "arena preview rejected by game renderer");
		ImDrawList Draw(ImGui::GetDrawListSharedData());
		Draw._ResetForNewFrame();
		Draw.PushTexture(ImGui::GetIO().Fonts->TexRef);
		Draw.PushClipRect({0, 0}, {1280, 720});
		DrawClientSequence(Doc, Draw);
		Draw.PopClipRect();
		Draw.PopTexture();
		Require(Draw.IdxBuffer.Size > 6, "empty arena overlay");
		for (const auto& Vertex : Draw.VtxBuffer)
		{
			Require(Vertex.col != IM_COL32(14, 19, 26, 255), "offline background over arena");
		}

		// 결투장의 카메라를 사용하고 투명한 WARP 표면에서 실제로 그려진 픽셀까지 확인한다.
		Tool.preview.Prepare(Doc, Tool.context.Get(), true);
		Tool.preview.Render(Doc, Tool.context.Get());
		Check_OverlayPixels(Tool);

		if (Action.at("id") == "breaker.q")
		{
			// 동일한 결투장 프레임에서 Q의 효과 창과 액션 창이 같은 장소에 그리는지 대조한다.
			const TOOL_WINDOWS::EFFECT_RETURN previous{Doc.page, Doc.selectedAction, Doc.ownerFilter, Doc.selectedAsset};
			SetPage(Doc, TOOL_PAGE::EFFECT);
			Doc.windows.page = Doc.page;
			Doc.windows.effectReturn = previous;
			Doc.windows.bNearPlayer = true;
			Select_Showcase(Doc, EFFECT_GROUP::KNIGHT, 1, Tick * 3);
			Doc.windows.clientPreview = true;
			Require(CClientPreview::Can_Preview(Doc, false), "arena workbench effect rejected");
			ImDrawList Effect(ImGui::GetDrawListSharedData());
			Effect._ResetForNewFrame();
			Effect.PushTexture(ImGui::GetIO().Fonts->TexRef);
			Effect.PushClipRect({0, 0}, {1280, 720});
			DrawClientEffect(Doc, Effect);
			Effect.PopClipRect();
			Effect.PopTexture();
			int matches = 0;
			for (const auto& vertex : Effect.VtxBuffer)
			{
				if (any_of(Draw.VtxBuffer.begin(), Draw.VtxBuffer.end(), [&](const auto& candidate)
					{
						return candidate.col == vertex.col && candidate.uv.x == vertex.uv.x && candidate.uv.y == vertex.uv.y &&
							abs(candidate.pos.x - vertex.pos.x) < .01f && abs(candidate.pos.y - vertex.pos.y) < .01f;
					}))
				{
					++matches;
				}
			}
			printf("arena Q Action / Effect matching vertices %d / %d\n", matches, Effect.VtxBuffer.Size);
			Require(matches >= 12 && matches * 10 >= Effect.VtxBuffer.Size * 9, "workbench placement mismatch");
			Tool.preview.Prepare(Doc, Tool.context.Get(), true);
			Tool.preview.Render(Doc, Tool.context.Get());
			Check_OverlayPixels(Tool);
		}

		const auto After = Read_FieldView();
		Require(After && After->pLevel == Field->pLevel && Tool.levels.Get_Session() == Session &&
			Doc.commands.current == LEVEL::DUEL && Doc.commands.destination == LEVEL::END &&
			Doc.commands.request == RAID_PLAY::NONE && Session->Get_Replication().Get_StateRevision() == Revision &&
			*After->pState == Before, "preview replaced arena or changed fighter state");
		printf("PASS arena / %s at %d ticks / %d indices / unchanged duel\n",
			Action.at("id").get_ref<const string&>().c_str(), Tick, Draw.IdxBuffer.Size);
	};

	const auto& Actions = Doc.actions.at("actions");
	const auto Q = find_if(Actions.begin(), Actions.end(), [](const Json& Row) { return Row.at("id") == "breaker.q"; });
	Require(Q != Actions.end(), "breaker Q document");
	const auto& Tracks = Q->at("tracks");
	const auto Actor = find_if(Tracks.begin(), Tracks.end(), [](const Json& Row) { return Row.at("id") == "actor"; });
	Require(Actor != Tracks.end(), "breaker Q actor");
	Check(*Q, *Actor, 8);

	for (const auto* Pattern : RaidPatterns(Doc, 3))
	{
		if (!Pattern->contains("venus") || Pattern->at("venus").at("formation") != "spotlight")
		{
			continue;
		}
		for (const auto& Cue : Pattern->at("tracks"))
		{
			if (Cue.at("kind") == "effect" && Cue.at("role") == "warning")
			{
				const int Start = Cue.at("start"), End = Cue.at("end");
				Check(*Pattern, Cue, Start + (End - Start) * 4 / 5);
				return;
			}
		}
	}
	throw std::runtime_error("Venus spotlight warning");
}

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
	{
		return 1;
	}

	int result = 0;

	try
	{
		auto& Tool = CWindowFlowFixture::Initialize();
		Check_Practice(Tool);
		Check_SpawnShortcuts(Tool);
		Check_ArenaPreview(Tool);
		CWindowFlowFixture::Check_SequenceVoices(Tool);
	}
	catch (const std::exception& Error)
	{
		fprintf(stderr, "EditorPractice failed: %s\n", Error.what());
		result = 1;
	}

	CClientEditor::Get().Shutdown();
	CGameInstance::Get().Release_Engine();
	CoUninitialize();

	return result;
}
