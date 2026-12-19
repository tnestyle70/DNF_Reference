#include "../Test_Defines.h"

// Client가 Engine 이름을 열기 전에 두 네임스페이스의 동명 검사 대상을 구분한다.
NS_BEGIN(Engine)
struct CHeadlessClientFixture;
NS_END

NS_BEGIN(Client)
struct CHeadlessClientFixture;
NS_END

#include "GameInstance.h"
#include "InputDevice.h"
#include "ClientSettings.h"
#include "LobbyScreen.h"
#include "UIInventory.h"
#include "UIMenu.h"
#include "UISkillTree.h"
#include "UIWorldMap.h"
#include "UIDuel.h"
#include "ImperialKnight.h"
#include "PlayerController.h"
#include "FieldOverlay.h"
#include "LevelManager.h"
#include "LevelVillage.h"
#include "LevelDungeon.h"
#include "Effect_Paradox.h"
#include "ParadoxAreas.h"
#include "LevelTraining.h"
#include "FontManager.h"
#include "UIFont.h"
#include "GraphicDevice.h"
#include "PipeLine.h"
#include "Renderer.h"
#include "CharacterSelectScreen.h"
#include "ObjectManager.h"
#include "PrototypeManager.h"
#include "BackGround.h"
#include "UIText.h"
#include "NetworkManager.h"
#include "UIInputRouter.h"
#include "KeyBindings.h"
#include "Shader.h"
#include "SpriteAsset.h"
#include "Transform.h"
#include "Texture.h"
#include "VIBufferRect.h"
#include <d3d11.h>
#include <wincodec.h>

HWND g_hWnd{};
HINSTANCE g_hInstance{};

using namespace Client;
using namespace Engine;
using namespace DirectX;

#define CHECK(x)                                                                                                       \
	do                                                                                                                 \
	{                                                                                                                  \
		++checks;                                                                                                      \
		if (!(x))                                                                                                      \
		{                                                                                                              \
			std::printf("FAILED line=%d\n", __LINE__);                                                                 \
			return 1;                                                                                                  \
		}                                                                                                              \
	} while (false)

static bool Wait(unsigned step)
{
	auto& net = CNetworkManager::Get();
	const auto limit = GetTickCount64() + 7000;

	while (GetTickCount64() < limit)
	{
		net.Tick();

		const auto& rep = net.Get_Replication();

		if (net.Get_Status() == CNetworkManager::STATUS::FAILED)
		{
			return false;
		}

		if (step == 0 && net.Get_Status() == CNetworkManager::STATUS::ONLINE)
		{
			return true;
		}

		if (step == 1 && rep.Get_Servers().size() == 8)
		{
			return true;
		}

		if (step == 2 && rep.Get_Slots() && !rep.Get_Slots()->slots.empty())
		{
			return true;
		}

		if (step == 3 && rep.Get_Token() && rep.Get_State() && rep.Get_State()->trial &&
			rep.Get_State()->phase == "battle")
		{
			return true;
		}

		if (step == 4 && rep.Get_State() && rep.Get_State()->profile.created &&
			rep.Get_State()->profile.name == "가나다")
		{
			return true;
		}

		if (const auto* state = rep.Get_State(); state && state->paradox)
		{
			if (step == 5 && state->phase == "town" && !state->paradox->gate)
			{
				return true;
			}

			if (step == 6 && state->phase == "battle" && state->paradox->gate == 1)
			{
				return true;
			}

			if (step == 7 && state->phase == "battle" && state->paradox->gate == 5)
			{
				return true;
			}
		}

		Sleep(1);
	}

	return false;
}

// WindowFlow의 임시 검사 헤더에서만 접근한다. 렌더러와 UI 객체는 실제 빌드와 같은 경로를 쓴다.
class CWindowFlowFixture final
{
public:
	int Initialize(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context)
	{
		auto& game = CGameInstance::Get();
		game.m_pGraphicDevice = std::make_unique<CGraphicDevice>();

		auto& graphics = *game.m_pGraphicDevice;
		graphics.m_Device = device;
		graphics.m_Context = context;
		graphics.m_Canvas = {1280, 720};
		graphics.m_Viewport = {0, 0, 1280, 720, 0, 1};

		D3D11_TEXTURE2D_DESC desc{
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

		CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &m_Target)));
		CHECK(SUCCEEDED(device->CreateRenderTargetView(m_Target.Get(), nullptr, &graphics.m_Target)));

		ComPtr<IDXGISurface> surface;
		CHECK(SUCCEEDED(m_Target.As(&surface)));
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &m_Read)));
		game.m_pFontManager = std::make_unique<CFontManager>();

		auto& fonts = *game.m_pFontManager;
		fonts.m_Device = &graphics;
		CHECK(SUCCEEDED(DWriteCreateFactory(
			DWRITE_FACTORY_TYPE_SHARED,
			__uuidof(IDWriteFactory),
			reinterpret_cast<IUnknown**>(fonts.m_Write.GetAddressOf()))));
		CHECK(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, fonts.m_Factory.GetAddressOf())));

		const auto props = D2D1::RenderTargetProperties(
			D2D1_RENDER_TARGET_TYPE_DEFAULT,
			D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_IGNORE),
			96,
			96);

		CHECK(SUCCEEDED(fonts.m_Factory->CreateDxgiSurfaceRenderTarget(surface.Get(), &props, &fonts.m_Target)));
		CHECK(SUCCEEDED(fonts.m_Target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &fonts.m_Brush)));
		fonts.m_Target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
		CHECK(SUCCEEDED(CUIText::Add_Font(L"Font_Default", 16.f)));
		game.m_pRenderer = CRenderer::Create(&fonts);
		CHECK(game.m_pRenderer);

		// 고정 UI 스프라이트도 게임의 직교 투영 행렬을 읽는다.
		game.m_pPipeLine = std::make_unique<CPipeLine>();
		game.m_pPipeLine->Set_Transform(D3D_TRANSFORM::PROJ, XMMatrixOrthographicLH(1280, 720, 0, 1));
		game.m_pPipeLine->Update();

		return 0;
	}

	int Select_Map(CLevelWorld& field)
	{
		CHECK(dynamic_cast<CUIMenu*>(field.m_Window.get()));
		field.m_Window->Command(Client::WINDOW_ACTION::MENU_PICK, 32);
		CHECK(field.Handle_UIWindows() && field.m_strWindowKey == "worldmap");

		return Render(field, L"월드맵(N)", L"esc-worldmap.png");
	}

	int Select_Channel(CLevelWorld& field)
	{
		CHECK(dynamic_cast<CUIMenu*>(field.m_Window.get()));
		field.m_Window->Command(Client::WINDOW_ACTION::MENU_PICK, 59);
		CHECK(field.Handle_UIWindows() && field.m_strWindowKey == "channel");
		return Render(field, L"채널선택", L"town-channel.png");
	}

	int Check_Shop(CLevelWorld& field)
	{
		// 마을에서 하던 주문 준비를 메모리 세션 안에서만 실행한다. 디스크의 주문 정보는 읽지 않는다.
		CNetworkManager preview;
		preview.m_Replication = CNetworkManager::Get().Get_Replication();
		IGameSession::Set_Local(&preview);
		const int result = [&]()
		{
			const auto* state = preview.Get_Replication().Get_State();
			CHECK(state && state->job == 0 && state->phase == "town");
			CHECK(field.m_Purchase.Select(*state, "cain"));
			field.Open_UIWindow("shop");
			CHECK(field.m_Window && field.m_strWindowKey == "shop");
			CHECK(Render(field, L"피팅 상품 선물하기", L"sera-shop.png") == 0);
			field.m_Window->Wheel(-120);
			field.m_Window->Command(Client::WINDOW_ACTION::HAIR_PREVIEW, 7);
			return Render(field, L"레이어드컷[D타입]", L"sera-shop-last.png");
		}();
		IGameSession::Set_Local(nullptr);
		return result;
	}

	// 실제 생성 응답에서 출발하고, 각 단계의 장비와 지급물만 바꿔 가방의 아이콘과 비교 수치를 검사한다.
	int Check_WeaponBag(CLevelWorld& field)
	{
		const auto& live = CNetworkManager::Get().Get_Replication();
		auto state = *live.Get_State();
		CHECK(state.job == 0 && state.profile.weapon == "anchor" && state.profile.items.size() == 2);
		CHECK(state.profile.items[1].item == "potion" && state.profile.items[1].quantity == 10);

		CNetworkManager preview;
		preview.m_Replication = live;

		auto* bag = dynamic_cast<CUIInventory*>(field.m_Window.get());
		CHECK(bag);

		auto& input = *CGameInstance::Get().m_pInputDevice;
		const auto shot = [&](const std::string& id, const wchar_t* label, const wchar_t* file)
		{
			++state.tick;

			Shared::TCP_MESSAGE message = state;
			CHECK(preview.m_Replication.Apply(message));
			IGameSession::Set_Local(&preview);
			bag->Sync_BagLayout();

			const auto it = std::find(bag->m_BagCells.begin(), bag->m_BagCells.end(), id);
			CHECK(it != bag->m_BagCells.end());

			const auto cell = it - bag->m_BagCells.begin();
			input.m_Cursor = {767.f + (cell % 8) * 32.9f, 344.f + (cell / 8) * 30.1f};
			input.m_InCanvas = true;

			const auto result = Render(field, label, file);
			IGameSession::Set_Local(nullptr);
			input.m_InCanvas = false;

			return result;
		};

		state.profile.items.push_back({Shared::PARADOX_BOX, 1, 0});
		state.profile.items.push_back({Shared::VENUS_BOX, 1, 0});
		state.profile.items.push_back({"venus_silk", 1, 0});
		state.profile.items[1].quantity += Shared::PARADOX_POTIONS + Shared::VENUS_POTIONS;
		CHECK(shot(Shared::PARADOX_BOX, L"미궁 레전더리 무기 상자", L"bag-legend.png") == 0);
		state.profile.items[2].item = "jade_anchor";
		state.profile.weapon = "jade_anchor";
		state.stats[Shared::STAT::FAME] = 15696;
		CHECK(shot(Shared::VENUS_BOX, L"베누스 에픽 무기 상자", L"bag-epic.png") == 0);
		state.profile.items[3].item = "tide_anchor";
		CHECK(shot("tide_anchor", L"+800", L"bag-upgrade.png") == 0);
		state.profile.weapon = "tide_anchor";
		state.stats[Shared::STAT::FAME] = 16496;
		CHECK(shot("anchor", L"-2000", L"bag-swap.png") == 0);

		return 0;
	}

	int Check_WeaponRightClick(CLevelWorld& field)
	{
		CParadoxSession session;
		session.replica = CNetworkManager::Get().Get_Replication();
		auto state = *session.replica.Get_State();
		CHECK(state.job == 0 && !state.skills.empty());
		const auto epic = Shared::Box_Weapon(Shared::VENUS_BOX, state.job);
		state.profile.items.push_back({epic, 1, 0});
		IGameSession::Set_Local(&session);

		const auto equip = [&](bool equipped)
		{
			state.profile.weapon = equipped ? epic : "";
			state.stats = Shared::Calculate_Stats(Shared::Base_Stats(state.job), equipped ? 26 : 0, 1, 1);
			state.stats[Shared::STAT::FAME] += Shared::Weapon_Info(state.profile.weapon).iFame;
			++state.tick;
			Shared::TCP_MESSAGE packet = state;
			return session.replica.Apply(packet);
		};

		auto& input = *CGameInstance::Get().m_pInputDevice;
		const auto rightClick = [&]()
		{
			// 누른 순간과 길게 누른 다음 프레임 모두 통과시키고, 한 번만 보냈는지 확인한다.
			input.m_Pointer.rgbButtons[To_Index(MOUSE_BUTTON::RB)] = 0x80;
			field.m_Window->Handle_Input();
			input.m_LastPointer = input.m_Pointer;
			field.m_Window->Handle_Input();
			input.m_Pointer = {};
			input.m_LastPointer = {};
		};
		const auto requested = [&](const std::string& id)
		{
			return session.requests.size() == 1 && std::holds_alternative<Shared::C2S_EQUIP>(session.requests.front()) &&
				std::get<Shared::C2S_EQUIP>(session.requests.front()).item == id;
		};

		input.m_InCanvas = true;
		CHECK(equip(true));
		input.m_Cursor = {963.f, 146.f};
		CHECK(Render(field, L"11.4%", L"bag-weapon-equipped.png") == 0);
		rightClick();
		CHECK(requested(Shared::UNEQUIP_WEAPON + epic) && session.replica.Get_State()->profile.weapon == epic);
		session.requests.clear();
		CHECK(equip(false));
		CHECK(Render(field, L"무기 미장착", L"bag-weapon-empty.png") == 0);
		rightClick();
		CHECK(session.requests.empty());

		const auto& cells = dynamic_cast<CUIInventory&>(*field.m_Window).m_BagCells;
		const auto it = std::find(cells.begin(), cells.end(), epic);
		CHECK(it != cells.end());
		const auto cell = it - cells.begin();
		input.m_Cursor = {767.f + (cell % 8) * 32.9f, 344.f + (cell / 8) * 30.1f};
		CHECK(Render(field, L"11.4%", L"bag-weapon-returned.png") == 0);
		rightClick();
		CHECK(requested(epic));
		session.requests.clear();

		CHECK(equip(true));
		field.Open_UIWindow("character");
		input.m_Cursor = {532.f, 116.f};
		CHECK(Render(field, L"장비 Lv.115", L"my-info-epic.png") == 0);
		rightClick();
		CHECK(requested(Shared::UNEQUIP_WEAPON + epic));
		session.requests.clear();
		CHECK(equip(false));
		CHECK(Render(field, L"무기 미장착", L"my-info-empty.png") == 0);
		rightClick();
		CHECK(session.requests.empty());

		input.m_InCanvas = false;
		field.Open_UIWindow("inventory");
		return 0;
	}

	int Preview_Area(CLevelWorld& field)
	{
		auto* window = dynamic_cast<CUIWorldMap*>(field.m_Window.get());
		CHECK(window && Shared::Paradox_Page(window->m_iGate) == 2 && !window->m_bDetail);

		const auto& board = field.m_Assets->Paradox_Board();
		const auto& live = CNetworkManager::Get().Get_Replication();
		CHECK(live.Get_State() && live.Get_State()->paradox);

		CParadoxSession preview;
		preview.replica = live;

		auto sample = *live.Get_State();
		sample.paradox->cleared = {15, true, 0};

		Shared::TCP_MESSAGE message = sample;
		CHECK(preview.replica.Apply(message));
		IGameSession::Set_Local(&preview);
		CHECK(Render(field, L"역설의 미궁 : 제 2구역", L"area-2-open.png") == 0);

		// 제목은 안개가 걷히기 전부터 바뀐다. 관문 입력과 상세창 제목을 따로 확인한다.
		CHECK(!window->m_iPendingGate);
		sample.paradox->cleared = {31, true, 0};
		message = sample;
		CHECK(preview.replica.Apply(message));
		window->Command(Client::WINDOW_ACTION::PARADOX_SELECT, 6);
		CHECK(window->m_iGate == 6 && window->m_bDetail);
		CHECK(Render(field, L"멈춘 광장", L"area-2-plaza.png", 6) == 0);
		window->Command(Client::WINDOW_ACTION::PARADOX_BACK, 0);
		CHECK(!window->m_bDetail);

		constexpr const wchar_t* titles[]{L"흐릿한 경계", L"멈춘 광장", L"유리 무덤", L"침묵의 극장", L"미련의 전당"};

		for (uint8_t page = 1; page <= Shared::PARADOX_PAGE_COUNT; ++page)
		{
			const auto& layout = board.Layout(page);
			CHECK(layout.Rows.size() == Shared::PARADOX_FLOOR_COUNT);

			for (uint8_t floor = 1; floor <= Shared::PARADOX_FLOOR_COUNT; ++floor)
			{
				const auto gate = Shared::Paradox_Id(page, floor);
				const auto& look = field.m_Assets->Paradox_Look(gate);
				CHECK(look.strTitle == titles[floor - 1]);
				CHECK(Shared::Paradox_Page(gate) == page && Shared::Paradox_Floor(gate) == floor);
				CHECK(!look.RecordedPortraits.empty() && look.RecordedPortraits.size() == look.BossNames.size());
			}
		}

		// 맨 끝까지 반복 대기하지 않고 전환 종료 시각을 넘긴다. 전환 중 클릭과 선택은 여전히 차단한다.
		const auto finish = [&]()
		{
			window->m_iMistStartMs -= board.EndMs.back() + 1;
		};

		CHECK(window->Key(VK_END) && window->m_iPendingGate == 246);
		CHECK(window->Key('5') && !window->m_bDetail);
		finish();
		CHECK(Render(field, L"역설의 미궁 : 제 50구역", L"area-50-skip.png") == 0);
		CHECK(window->m_iGate == 246 && !window->m_iPendingGate);
		CHECK(window->Key(VK_DOWN) && !window->m_iPendingGate);
		CHECK(window->Key('5') && window->m_iGate == 250);
		CHECK(Render(field, L"미련의 전당", L"gate-250-skip.png", 250) == 0);
		CHECK(Check_EntryPrompt(field, preview, sample) == 0);
		message = sample;
		CHECK(preview.replica.Apply(message));
		CHECK(window->Key(VK_ESCAPE));
		window->Wheel(120);
		CHECK(window->m_iPendingGate == 241);
		finish();
		CHECK(Render(field, L"역설의 미궁 : 제 49구역", L"area-49.png") == 0);
		sample.paradox->cleared = {255, true, 249};
		message = sample;
		CHECK(preview.replica.Apply(message));
		CHECK(window->Progress_Page() == 50);
		window->Command(Client::WINDOW_ACTION::PARADOX_PAGE, 1);
		CHECK(window->m_iPendingGate == 250);
		finish();
		CHECK(Render(field, L"역설의 미궁 : 제 50구역", L"area-50-open.png") == 0);
		window->Command(Client::WINDOW_ACTION::PARADOX_SELECT, 10);
		CHECK(!window->m_bDetail);
		CHECK(window->Key(VK_RETURN) && window->m_bDetail);
		CHECK(Render(field, L"미련의 전당", L"gate-250-open.png", 250) == 0);
		CHECK(window->Key(VK_ESCAPE) && window->Key(VK_HOME));
		finish();
		CHECK(Render(field, L"역설의 미궁 : 제 1구역", L"area-home.png") == 0);
		CHECK(window->Key(VK_UP) && !window->m_iPendingGate);
		CHECK(window->Key('5') && window->m_iGate == 9 && window->Key(VK_ESCAPE));
		CHECK(window->Key(VK_NEXT));
		finish();
		CHECK(Render(field, L"역설의 미궁 : 제 2구역", L"area-2-back.png") == 0);
		CHECK(window->Key('5') && window->m_iGate == 10 && window->Key(VK_ESCAPE));
		IGameSession::Set_Local(nullptr);
		CHECK(!live.Get_State()->paradox->cleared);

		return 0;
	}

	// 실제 다리의 입력 상태와 포탈 거리는 보존한다. 세 직업 모두 노아가 보이는 같은 발 위치에서 비교한다.
	int Check_Bridge(CLevelWorld& field, const std::array<Shared::S2C_STATE, 2>& swordTrials)
	{
		const auto& live = CNetworkManager::Get().Get_Replication();
		CHECK(live.Get_State() && live.Get_State()->job == 0);
		CHECK(Check_BridgeFrames(field, *live.Get_State()) == 0);

		CNetworkManager preview;
		preview.m_Replication = live;

		for (const auto& trial : swordTrials)
		{
			auto state = *live.Get_State();
			state.job = trial.job;
			state.me = trial.me;
			state.players = trial.players;
			state.profile = trial.profile;
			state.skills = trial.skills;
			++state.tick;

			Shared::TCP_MESSAGE message = state;
			CHECK(preview.m_Replication.Apply(message));
			IGameSession::Set_Local(&preview);
			const int result = Check_BridgeFrames(field, state);
			IGameSession::Set_Local(nullptr);
			CHECK(result == 0);
		}

		CGameInstance::Get().m_pRenderer->Clear();
		field.m_UsedOverlays = 0;
		return 0;
	}

	bool At_Portal(CLevelWorld& field)
	{
		const auto* window = dynamic_cast<const CUIWorldMap*>(field.m_Window.get());

		if (!window)
		{
			return false;
		}

		std::printf(
			"Bridge x=%.1f y=%.1f, page=%d, gate=%u, key=%u, scan=%u\n",
			window->m_vFeet.x,
			window->m_vFeet.y,
			int(window->m_ePage),
			unsigned(window->m_iGate),
			unsigned(CPlayerController::Get().Get_Bindings().Get_Keys()[0]),
			MapVirtualKeyW(VK_LEFT, MAPVK_VK_TO_VSC_EX));

		return window->m_iGate == 1;
	}

	int Render(CLevelWorld& field, const wchar_t* label, const wchar_t* file, uint8_t gate = 0)
	{
		auto& game = CGameInstance::Get();
		auto& ui = CUIInputRouter::Get();
		game.m_pRenderer->Clear();
		field.m_UsedOverlays = 0;
		ui.Begin_Frame({}, false, false, false);

		const auto* state = IGameSession::Get().Get_Replication().Get_State();

		if (dynamic_cast<CLevelDungeon*>(&field))
		{
			// 일반 던전과 똑같이 카메라, 배경, 지형, 배우, 전투 HUD 순서로 제출한다.
			field.Update_Priority(0.f);
			CHECK(state && state->paradox && field.m_Actors.contains(state->me));
			CHECK(field.m_Background == "paradox-" + field.m_Assets->Paradox_Look(state->paradox->gate).strEnvironment);
		}
		else if (dynamic_cast<CLevelTraining*>(&field))
		{
			field.Update_Priority(0.f);
			CHECK(state && state->trial && state->practice && field.Accepts_GameInput());
			CHECK(field.m_Assets->Get_Textures()->contains("trial/portrait"));

			size_t iPortraits = 0;

			for (size_t i = 0; i < field.m_Used; ++i)
			{
				for (const auto& Layer : field.m_Sprites.at(i)->Get_Layers())
				{
					if (Layer.strTexture == "trial/portrait")
					{
						CHECK(Layer.ePass == VTXTEX_PASS::TRIAL_PORTRAIT);
						CHECK(Layer.vColor.w > 0.f && Layer.vUV.z < 0.f);
						++iPortraits;
					}
				}
			}

			CHECK(iPortraits == (wcscmp(file, L"trial-portrait.png") == 0 ? 1u : 0u));
		}
		else
		{
			field.Compose_UIWindows();
		}

		ui.End_Frame();

		const auto contains = [&](const std::wstring& text)
		{
			for (size_t i = 0; i < field.m_UsedOverlays; ++i)
			{
				const auto& item = field.m_Overlays.at(i);

				if (item->Is_Text() && item->m_Text.find(text) != std::wstring::npos)
				{
					return true;
				}
			}

			return false;
		};

		CHECK(!contains(L"그림을 불러오지 못했습니다"));

		if (field.m_strWindowKey == "character" && state && !state->skills.empty())
		{
			const auto damage = Shared::Pve_Damage(state->stats, state->job, state->profile.weapon, state->skills.front().damage);
			CHECK(contains(L"기본 피해"));
			bool matches = false;
			for (size_t i = 0; i < field.m_UsedOverlays; ++i)
			{
				const auto& item = field.m_Overlays.at(i);
				matches |= item->Is_Text() && item->m_Point.x == 595.f && item->m_Point.y >= 413.f &&
					item->m_Point.y < 434.f && item->m_Text == std::to_wstring(Shared::Pve_CombatValue(damage));
			}
			CHECK(matches);
		}

		if (wcscmp(file, L"worldmap.png") == 0 || wcscmp(file, L"esc-worldmap.png") == 0)
		{
			// 벨 마이어 북부의 지도와 열 칸, 보상 표기, 하단 안내는 한 원본이다.
			CHECK(field.m_Window && !contains(L"청연 광장"));
			int maps = 0;
			for (size_t i = 0; i < field.m_UsedOverlays; ++i)
			{
				const auto& item = field.m_Overlays.at(i);
				if (item->Is_Text())
				{
					continue;
				}
				const auto& quad = item->m_Quad;
				CHECK(quad.strTexture != "window/Paradox/Entrance/world/land22.png");
				if (quad.strTexture == "window/UI/Venus/WorldMap.png")
				{
					CHECK(quad.vUV.x == 0.f && quad.vUV.y == 0.f && quad.vUV.z == 1.f && quad.vUV.w == 1.f);
					CHECK(quad.Rect.x == 102 && quad.Rect.y == 84 && quad.Rect.w == 1076 && quad.Rect.h == 570);
					++maps;
				}
			}
			CHECK(maps == 1);
			const auto& buttons = field.m_Window->m_Buttons;
			const auto Has = [&](Client::WINDOW_ACTION action, LONG x, LONG y)
			{
				return std::count_if(buttons.begin(), buttons.end(), [&](const auto& b)
				{
					return b.action == action && b.rect.Contains({x, y});
				}) == 1;
			};
			CHECK(buttons.size() == 3);
			CHECK(Has(Client::WINDOW_ACTION::HARBOR_TRAVEL, 197, 225));
			CHECK(Has(Client::WINDOW_ACTION::VENUS_TRAVEL, 197, 272));
			CHECK(Has(Client::WINDOW_ACTION::CLOSE_PANEL, 1167, 74));
		}
		else if (wcscmp(file, L"venus-prompt.png") == 0)
		{
			CHECK(contains(L"이동") && contains(L"닫기"));
		}
		else if (wcscmp(file, L"town-channel.png") == 0 || wcscmp(file, L"paradox-channel.png") == 0)
		{
			CHECK(contains(L"지역채널") && contains(L"특수채널") && contains(L"역설의 미궁") && contains(L"채널변경"));
			CHECK(contains(L"벨 마이어 공국") && contains(L"천해천") && contains(L"콘텐츠채널"));
			CHECK(contains(L"상급 던전 (주간)") && contains(L"특수 던전") && contains(L"월간 던전"));
			CHECK(!contains(L"베누스로 이동") && !contains(L"중천으로 복귀") && !contains(L"월드맵"));
		}
		else if (wcscmp(file, L"auction.png") == 0)
		{
			CHECK(contains(L"경매장") && contains(L"검색") && contains(L"구매") && contains(L"닫기"));
		}
		else if (wcscmp(file, L"sera-shop.png") == 0 || wcscmp(file, L"sera-shop-last.png") == 0)
		{
			CHECK(contains(L"6,200") && contains(L"피팅룸") && !contains(L"미리보기 전용"));
			const auto preview = wcscmp(file, L"sera-shop.png") == 0 ? L"웨이브 포니테일[A타입]" : L"레이어드컷[D타입]";
			size_t cards = 0, slots = 0;
			bool fitted = false;
			for (size_t i = 0; i < field.m_UsedOverlays; ++i)
			{
				const auto& item = field.m_Overlays.at(i);
				if (item->Is_Text())
				{
					fitted |= item->m_Point.x >= 1000 && item->m_Text == preview;
					continue;
				}

				const auto& quad = item->m_Quad;
				if (quad.strTexture == "window/shop/offer")
				{
					CHECK(quad.Rect.x >= 0 && quad.Rect.x + quad.Rect.w <= 1000);
					CHECK(quad.Rect.y >= 144 && quad.Rect.y + quad.Rect.h <= 660);
					CHECK(quad.vUV.z == 1.f && quad.vUV.w == 1.f);
					++cards;
				}
				else if (quad.strTexture == "window/shop/slot-grid")
				{
					CHECK(quad.vUV.z == 1.f && quad.vUV.w == 1.f);
					++slots;
				}
			}
			CHECK(cards == 8 && slots == 1 && fitted);
		}

		if (label)
		{
			CHECK(contains(label));
		}

		const bool revealed = wcscmp(file, L"result-revealed.png") == 0;
		if (!label || revealed)
		{
			// 첫 카드를 열면 나머지 세 번호만 흐려지고 우측 위에 남은 시간이 나타난다.
			size_t cards = 0, prompts = 0, timers = 0;
			std::wstring numbers;

			for (size_t i = 0; i < field.m_UsedOverlays; ++i)
			{
				const auto& item = field.m_Overlays.at(i);

				if (!item->Is_Text())
				{
					const auto& key = item->m_Quad.strTexture;
					cards += key == "Paradox/Result/card.png";
					CHECK(key != "Paradox/Result/prompt.png" && !key.starts_with("Paradox/Result/slot-") &&
						  !key.starts_with("Paradox/Result/timer-"));
				}
				else if (item->m_Text == L"보상을 선택해주세요. (단축키 1~4)")
				{
					CHECK(item->m_Point.x == 640.f && item->m_Font.starts_with(L"Field"));
					++prompts;
				}
				else if (item->m_Point.x == 1125.f && item->m_Point.y == 0.f)
				{
					CHECK(item->m_Text == L"1" || item->m_Text == L"2");
					++timers;
				}
				else if (item->m_Point.y == 181.f && item->m_Text.size() == 1)
				{
					const wchar_t digit = item->m_Text.front();
					CHECK(digit >= L'1' && digit <= L'4' && item->m_Point.x == 242.f + (digit - L'1') * 264.f);
					CHECK(item->m_Color.w == (revealed ? .4f : 1.f));
					numbers += digit;
				}
			}

			CHECK(prompts == 1 && timers == (revealed ? 1u : 0u));
			CHECK(numbers == (revealed ? L"234" : L"1234") && cards == numbers.size());
			CHECK(!contains(L"탐험 성공") && !contains(L"획득 보상"));
		}

		if (gate)
		{
			// 앞 층을 깨지 않았어도 중앙 문은 선택되고 진입 버튼은 살아 있어야 한다.
			const auto& look = field.m_Assets->Paradox_Look(gate);
			CHECK(state && state->paradox);
			const bool cleared = Shared::Is_ParadoxCleared(gate, state->paradox->cleared);
			const auto icon = "window/Paradox/Board/door/" + std::to_string(look.iIcon + (cleared ? 3 : 1)) + ".png";
			const auto pass = cleared ? VTXTEX_PASS::POINT_SPRITE : VTXTEX_PASS::SPRITE_BLOOM;
			bool selected = false;

			for (size_t i = 0; i < field.m_UsedOverlays; ++i)
			{
				const auto& item = field.m_Overlays.at(i);
				selected |= !item->Is_Text() && item->m_Quad.strTexture == icon && item->m_Quad.ePass == pass;
			}

			if (!selected)
			{
				std::printf(
					"Missing %s pass=%d, PgDn DIK=%x VK scan=%x\n",
					icon.c_str(),
					int(pass),
					DIK_NEXT,
					MapVirtualKeyW(VK_NEXT, MAPVK_VK_TO_VSC_EX));
			}

			CHECK(selected && contains(look.strTitle));
			CHECK(!contains(L"앞선 메인 관문 돌파 필요"));
			CHECK(contains(cleared ? L"무료 재입장" : L"골드 x1"));
			CHECK(contains(L"보유 골드"));

			const auto& buttons = field.m_Window->m_Buttons;
			CHECK(
				std::any_of(
					buttons.begin(),
					buttons.end(),
					[](const auto& b)
					{
						return b.action == Client::WINDOW_ACTION::PARADOX_ENTER && b.index == 0;
					}));
		}

		if (wcscmp(file, L"skills.png") == 0)
		{
			// 마을에 처음 들어간 브레이커의 Q 카드와 두 비교 열이 단축키 줄의 기술과 일치해야 한다.
			CHECK(state && !state->practice && state->job == 0 && state->profile.tree == "base");
			CHECK(state->skills.size() == CKeyBindings::g_iCombatSlots);

			for (const auto& entry : Shared::g_BreakerPractice)
			{
				const auto& skill = state->skills.at(entry.iSlot);
				CHECK(skill.name == entry.pName && skill.iconId == entry.pIcon && skill.effectId == entry.pKey);
			}

			const auto& active = state->skills.at(1);
			const auto name = CSpriteAsset::To_Wide(active.name);
			CHECK(contains(L"현재    /    " + name) && contains(L"선택    /    " + name));

			bool card = false, icon = false, focus = false, surge = false;

			for (size_t i = 0; i < field.m_UsedOverlays; ++i)
			{
				const auto& item = field.m_Overlays.at(i);

				if (item->Is_Text())
				{
					card |= item->m_Text == name;
					continue;
				}

				const auto& key = item->m_Quad.strTexture;
				icon |= key == "window/skill/" + *active.iconId;
				focus |= key == "window/skill/focus";
				surge |= key == "window/skill/surge";
			}

			CHECK(card && icon && focus && surge);
		}

		if (field.m_strWindowKey == "tree" && state && state->job != 0)
		{
			CHECK(state->skills.size() == CKeyBindings::g_iCombatSlots);

			for (const auto& skill : state->skills)
			{
				CHECK(contains(CSpriteAsset::To_Wide(skill.name)));
			}

			for (const auto& button : field.m_Window->m_Buttons)
			{
				CHECK(
					button.action != Client::WINDOW_ACTION::SELECT_NODE &&
					button.action != Client::WINDOW_ACTION::APPLY_NODE);
			}
		}

		return Save_Render(file);
	}

	int Render_Lobby()
	{
		auto& game = CGameInstance::Get();
		game.m_pRenderer->Clear();
		game.m_pObjectManager->Update_Late(To_Index(LEVEL::LOBBY), .016f);

		return Save_Render(L"lobby.png");
	}

	int Render_Classes(const wchar_t* file)
	{
		auto& game = CGameInstance::Get();
		const auto& fonts = *game.m_pFontManager;
		const auto usesFont = [&](const wchar_t* tag)
		{
			const auto format = fonts.m_Formats.find(tag);
			const auto fileFont = fonts.m_FileFonts.find(DnfUI::DefaultPath);
			wchar_t family[64]{};
			ComPtr<IDWriteFontCollection> collection;

			return format != fonts.m_Formats.end() && fileFont != fonts.m_FileFonts.end() &&
				   format->second->GetFontWeight() == DWRITE_FONT_WEIGHT_NORMAL &&
				   SUCCEEDED(format->second->GetFontFamilyName(family, 64)) &&
				   (wcscmp(family, DnfUI::DefaultFamily) == 0 || wcscmp(family, L"바탕체") == 0) &&
				   SUCCEEDED(format->second->GetFontCollection(&collection)) &&
				   collection.Get() == fileFont->second.Get();
		};

		CHECK(fonts.m_FileFonts.size() == 1);

		for (const auto* tag : {L"Font_Default", L"ClassBody", L"ClassAction", L"SettingsLabel", L"ClassName",
								L"ClassTitle", L"AdvanceTitle", L"AdvanceLevel"})
		{
			CHECK(usesFont(tag));
		}

		game.m_pRenderer->Clear();
		game.m_pObjectManager->Update_Late(To_Index(LEVEL::CHARACTER_SELECT), .016f);

		return Save_Render(file);
	}

	int Save_Render(const wchar_t* file, std::array<uint64_t, 2>* bridgePixels = nullptr)
	{
		auto& game = CGameInstance::Get();
		CHECK(SUCCEEDED(game.Render_Begin({0, 0, 0, 1})));
		const auto hr = game.m_pRenderer->Draw(game.m_pGraphicDevice.get(), SCREEN_EFFECT::OFF);
		if (FAILED(hr))
		{
			std::printf("Render %ls failed (0x%08X)\n", file, static_cast<unsigned>(hr));
		}
		CHECK(SUCCEEDED(hr));

		auto* context = game.m_pGraphicDevice->m_Context.Get();
		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->CopyResource(m_Read.Get(), m_Target.Get());

		D3D11_MAPPED_SUBRESOURCE pixels{};
		CHECK(SUCCEEDED(context->Map(m_Read.Get(), 0, D3D11_MAP_READ, 0, &pixels)));

		size_t bright = 0;

		for (unsigned y = 40; y < 680; ++y)
		{
			const auto* row = static_cast<const BYTE*>(pixels.pData) + y * pixels.RowPitch;

			for (unsigned x = 120; x < 1160; ++x)
			{
				bright += row[4 * x + 2] > 160 && row[4 * x + 1] > 120;
			}
		}

		// 19틱 컷인의 하늘과 전조 원 안쪽 바다를 읽는다. BGRA와 RGBA 양쪽에서 녹색은 두 번째다.
		const auto* data = static_cast<const BYTE*>(pixels.pData);

		// 노아와 플레이어의 주위만 읽는다. 문과 포탈의 불빛은 바뀌어도 정지한 배우가 통과하지 않아야 한다.
		if (bridgePixels)
		{
			const auto region = [&](unsigned x, unsigned y, unsigned w, unsigned h)
			{
				uint64_t hash{};

				for (unsigned row = y; row < y + h; ++row)
				{
					const auto* begin = data + row * pixels.RowPitch + x * 4;
					for (unsigned i = 0; i < w * 4; ++i)
					{
						hash = hash * 131 + begin[i];
					}
				}

				return hash;
			};
			*bridgePixels = {region(162, 140, 143, 190), region(390, 220, 275, 236)};
		}

		// REP 평면이 움직여도 같은 19틱 장면끼리 비교한다. 한 픽셀의 경곗값 대신 7×7 영역을 쓴다.
		const auto Green = [&](int x, int y)
		{
			int sum{};

			for (int j = y - 3; j <= y + 3; ++j)
			{
				for (int i = x - 3; i <= x + 3; ++i)
				{
					sum += data[j * pixels.RowPitch + i * 4 + 1];
				}
			}

			return sum / 49;
		};
		const int iSky = Green(512, 64);
		const int iSea = Green(555, 477);

		// 녹색 보상 표기가 있는 다섯 행의 오른쪽 아래에 원본 픽셀이 남아 있어야 한다.
		int iPaintedBanners = 0;

		if (wcscmp(file, L"worldmap.png") == 0)
		{
			for (int i = 0; i < 5; ++i)
			{
				const int top = 231 + 47 * i;
				int iGreen = 0;

				for (int y = top; y < top + 11; ++y)
				{
					for (int x = 228; x < 284; ++x)
					{
						const auto* p = data + y * pixels.RowPitch + x * 4;
						iGreen += p[1] > 130 && p[1] > p[0] + 65 && p[1] > p[2] + 65;
					}
				}

				iPaintedBanners += iGreen > 10;
			}
		}

		const int saved = Save_Frame(file, pixels);
		context->Unmap(m_Read.Get(), 0);

		if (wcscmp(file, L"worldmap.png") == 0)
		{
			CHECK(iPaintedBanners == 5);
		}

		CHECK(bright > 500 && saved == 0);

		const bool bWarning = wcscmp(file, L"breaker-alt-warning.png") == 0;

		if (bWarning || wcscmp(file, L"breaker-alt.png") == 0)
		{
			std::printf("Alt sky=%d sea=%d warning=%d\n", iSky, iSea, int(bWarning));

			// 같은 40틱에 하늘은 그대로이고 바다 위 전조만 어두워진다.
			CHECK(iSky >= 192 && iSky <= 210 && bright > 160000);

			if (!bWarning)
			{
				CHECK(iSea >= 140 && iSea <= 162);
				m_iSky = iSky;
				m_iSea = iSea;
			}
			else
			{
				CHECK(std::abs(iSky - m_iSky) <= 1);
				CHECK(m_iSea - iSea >= 10 && m_iSea - iSea <= 28);
			}
		}

		std::printf("WARP %ls bright=%zu\n", file, bright);

		return 0;
	}

	int Enter_Dungeon(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context, unsigned step)
	{
		auto& game = CGameInstance::Get();
		auto& ui = CUIInputRouter::Get();

		// 단축키 검사에 쓴 임시 필드의 원형을 비우고, 서버 응답을 읽기 전에 실제 마을을 준비한다.
		game.m_pPrototypeManager->Clear(To_Index(LEVEL::VILLAGE));
		game.m_pLevelManager = std::make_unique<CLevelManager>();

		auto& levels = *game.m_pLevelManager;
		CHECK(SUCCEEDED(game.Request_ChangeLevel(To_Index(LEVEL::VILLAGE), CLevelVillage::Create(device, context))));
		CHECK(levels.Apply_PendingLevel() == S_OK);

		auto* village = dynamic_cast<CLevelVillage*>(levels.m_Current.get());
		CHECK(village && village->m_Background == "dock");
		// 앞의 키 입력용 임시 필드에서 선택한 지역을 실제 마을에 전달한다.
		village->Remember_Bridge(88);
		ui.Reset();
		game.m_pRenderer->Clear();
		ui.Begin_Frame({}, false, false, false);
		levels.Update_Priority(.016f);
		ui.End_Frame();
		CHECK(Save_Render(L"before-entry.png") == 0);

		// Tick에서 ruins를 받은 프레임에도 현재 레벨은 마을이다. 던전 초기화 전에 이 목록을 먼저 그린다.
		game.m_pRenderer->Clear();
		ui.Begin_Frame({}, false, false, false);
		CHECK(Wait(step));

		const auto* state = IGameSession::Get().Get_Replication().Get_State();
		CHECK(state && state->map == "ruins" && state->enemies.size() == 1);
		game.Update_Engine(.016f);
		ui.End_Frame();
		CHECK(game.Get_CurrentLevelIndex() == To_Index(LEVEL::VILLAGE));
		CHECK(levels.Has_PendingLevel() && levels.Get_PendingLevelIndex() == To_Index(LEVEL::DUNGEON));
		CHECK(SUCCEEDED(game.Render_Begin({0, 0, 0, 1})));

		const HRESULT hr = game.Render();
		std::printf(
			"Entry level=%u map=%s gate=%u render=0x%08lX\n",
			game.Get_CurrentLevelIndex(),
			state->map.c_str(),
			unsigned(state->paradox->gate),
			hr);
		CHECK(SUCCEEDED(hr));
		CHECK(village->m_Background == "dock" && !village->m_Actors.contains(state->enemies.front().id));
		game.m_pRenderer->Clear();
		CHECK(levels.Apply_PendingLevel() == S_OK && game.Get_CurrentLevelIndex() == To_Index(LEVEL::DUNGEON));

		return 0;
	}

	int Check_Vanitas()
	{
		auto& net = CNetworkManager::Get();
		const auto* first = net.Get_Replication().Get_State();
		CHECK(
			first && first->paradox && first->paradox->gate == 5 &&
			first->paradox->cleared == Shared::PARADOX_PROGRESS(15, true, 0));
		CHECK(first->enemies.size() == 1 && first->enemies.front().name == "정예 바니타스 대원");

		auto* dungeon = dynamic_cast<CLevelDungeon*>(CGameInstance::Get().m_pLevelManager->m_Current.get());
		CHECK(dungeon);
		CUIInputRouter::Get().Reset();
		CHECK(Render(*dungeon, L"흐릿한 경계", L"entry-live.png") == 0);

		// 첫 장을 디스크에 쓰는 동안 진행된 불완전한 주기는 건너뛴다.
		// 산탄 전조부터 관찰한 주기에서는 반드시 정면 전조를 거쳐 같은 발생의 타격까지 도달해야 한다.
		bool scatter = false, front = false;
		std::string strFront;
		const auto until = GetTickCount64() + 32000;

		while (GetTickCount64() < until)
		{
			net.Tick();

			const auto* state = net.Get_Replication().Get_State();
			CHECK(state && state->paradox && state->paradox->gate == 5 && state->phase == "battle");

			if (!state->bossCues.empty())
			{
				const auto& cue = state->bossCues.front();
				const auto elapsed = state->tick - cue.startTick;

				if (!scatter && cue.effectId == "vanitas.scatter.telegraph" && elapsed >= 18)
				{
					CHECK(Render(*dungeon, L"흐릿한 경계", L"scatter-live.png") == 0);
					scatter = true;
				}

				if (scatter && !front && cue.effectId == "vanitas.front.telegraph" && elapsed >= 49)
				{
					CHECK(cue.hitTick == cue.startTick + 70 && cue.radius == 6.8);
					CHECK(Render(*dungeon, L"흐릿한 경계", L"front-live.png") == 0);
					strFront = cue.occurrenceId;
					front = true;
				}

				if (scatter && cue.effectId == "vanitas.front.impact")
				{
					CHECK(front && strFront == cue.occurrenceId && state->tick >= cue.hitTick);
					CHECK(Render(*dungeon, L"흐릿한 경계", L"impact-live.png") == 0);
					std::puts("PASS live gate 5, scatter, expanding band and impact");

					return 0;
				}
			}

			Sleep(5);
		}

		std::puts("No complete live Vanitas cycle");

		return 1;
	}

	void Clear_Training()
	{
		CGameInstance::Get().m_pPrototypeManager->Clear(To_Index(LEVEL::TRAINING));
	}

	static constexpr int weaponTicks[]{8, 15, Shared::WEAPON_MASTER_CTRL_TICKS, 92, 37, 38, 32, 18, 36, 23, 28, 64, 37, 58, 8};
	static constexpr int ghostTicks[]{8, 37, Shared::GHOST_BLADE_CTRL_TICKS, 30, 22, 13, 33, 42, 24, 27, 23, 64, 51, 51, 33};

	int Check_HeldSword(CLevelTraining& training, const Shared::S2C_STATE& state)
	{
		// 라이브 수련장의 직업과 기술 표를 복사하고 각 시점의 발 위치와 시전만 고정한다.
		CHECK(state.practice && state.trial && state.players.size() == 1 && !state.enemies.empty());
		CHECK(state.skills.size() == 15 && state.skills.at(7).cooldown == 0);

		// 키를 한 번 누른 뒤 계속 유지한다. 같은 시전의 다음 표본을 두 번째 공격으로 세지 않는다.
		auto& net = CNetworkManager::Get();
		auto& input = *CGameInstance::Get().m_pInputDevice;
		input.m_Keys.fill(0);
		input.m_LastKeys.fill(0);

		const int key = CPlayerController::Get().Get_Bindings().Get_Keys()[CKeyBindings::g_iMovementKeys + 7];
		input.m_Keys[MapVirtualKeyW(key, MAPVK_VK_TO_VSC)] = 0x80;

		std::optional<uint64_t> first;
		bool repeated = false;
		const auto until = GetTickCount64() + 2500;

		while (GetTickCount64() < until)
		{
			net.Tick();

			const auto* live = net.Get_Replication().Get_State();
			CHECK(live && live->cooldowns.at(7) == 0);

			if (!live->casts.empty())
			{
				const auto& cast = live->casts.back();
				CHECK(cast.skill == 7 && cast.id == live->me);

				const auto start = live->tick - (cast.total - cast.left);

				if (!first)
				{
					first = start;
				}
				else if (live->tick >= *first + 3 && live->recoveryTicks == 3)
				{
					CHECK(start == *first && cast.total == (state.job == 1 ? weaponTicks[7] : ghostTicks[7]));
					CHECK(cast.left < cast.total);
					repeated = true;
					break;
				}
			}

			training.Handle_CombatKeys(*live);
			net.Flush_Input();
			input.m_LastKeys = input.m_Keys;
			Sleep(2);
		}

		input.m_Keys.fill(0);
		input.m_LastKeys.fill(0);
		CHECK(repeated);

		return 0;
	}

	int Check_Practice(CLevelTraining& training, Shared::S2C_STATE state)
	{
		CHECK(state.practice && state.trial && state.players.size() == 1 && !state.enemies.empty());

		if (state.job != 0)
		{
			CHECK(Check_HeldSword(training, state) == 0);
		}

		auto& hero = state.players.front();
		hero.x = 12;
		hero.y = 7;
		hero.facing = -1;
		state.enemies.resize(1);
		state.enemies.front().x = 7;
		state.enemies.front().y = 7;

		while (CActorMotion::Clock_Ms() < 1350.)
		{
			Sleep(10);
		}

		training.m_fEnteredMs = 0.;

		CNetworkManager preview;
		preview.m_Replication = CNetworkManager::Get().Get_Replication();

		const auto shot = [&](uint8_t slot, int total, int elapsed, const wchar_t* file, bool rain = false,
							  bool continuous = false)
		{
			state.tick += continuous && elapsed ? 1 : 160;
			state.casts.clear();

			if (total)
			{
				auto& cast = state.casts.emplace_back();
				cast.id = state.me;
				cast.job = state.job;
				cast.skill = slot;
				cast.effectId = state.skills.at(slot).effectId;
				cast.originX = hero.x;
				cast.originY = hero.y;
				cast.facing = hero.facing;
				cast.x = state.enemies.front().x;
				cast.y = state.enemies.front().y;
				cast.targetId = state.enemies.front().id;
				cast.total = total;
				cast.left = total - elapsed;

				if (rain)
				{
					// 녹화에서 유성락을 쓴 약 2.1초 뒤에 환영검무가 시작한다.
					auto previous = cast;
					previous.skill = 3;
					previous.effectId = state.skills.at(3).effectId;
					previous.total = weaponTicks[3];
					previous.left = previous.total - 42 - elapsed;
					state.casts.insert(state.casts.begin(), previous);
				}
			}

			Shared::TCP_MESSAGE message = state;
			CHECK(preview.m_Replication.Apply(message));
			IGameSession::Set_Local(&preview);

			const auto result = Render(training, state.job == 0 ? L"제국기사" : L"귀검사", file);
			IGameSession::Set_Local(nullptr);
			CHECK(result == 0);

			return 0;
		};

		// 비교 영상이 필요할 때만 서버 틱마다 한 장씩 저장한다. 기본 회귀 검사는 핵심 시각만 남긴다.
		if (GetEnvironmentVariableW(L"SELECTIONFLOW_SEQUENCE", nullptr, 0))
		{
			constexpr uint8_t order[]{1, 3, 4, 5, 12, 13, 6, 7, 8, 9, 10, 14, 2, 11, 0};

			for (const auto slot : order)
			{
				const auto* skill = Shared::Find_BreakerPractice(state.job, slot, {});
				const int ticks = state.job == 1 ? weaponTicks[slot] : state.job == 2 ? ghostTicks[slot] :
								  slot == 2 ? Shared::BREAKER_CTRL_TICKS : slot == 11 ? Shared::BREAKER_ALT_TICKS :
								  skill ? skill->iDuration : 8;
				const auto prefix = std::to_wstring(state.job) + L"-" + std::to_wstring(slot) + L"-";

				for (int i = 0; i < ticks; ++i)
				{
					const auto name = prefix + std::to_wstring(i) + L".png";
					CHECK(shot(slot, ticks, i, name.c_str(), false, true) == 0);
					CNetworkManager::Get().Tick();
				}
			}
		}

		if (state.job == 0)
		{
			CHECK(state.skills.at(8).name == "교룡아" && state.skills.at(8).iconId == "pilot.practice.d");

			for (const auto& skill : Shared::g_BreakerPractice)
			{
				const auto file = L"practice-breaker-" + std::wstring(1, wchar_t(skill.pKey[0])) + L".png";
				CHECK(shot(uint8_t(skill.iSlot), skill.iDuration, skill.iDuration / 2, file.c_str()) == 0);
			}

			CHECK(shot(0, 8, 4, L"practice-breaker-basic.png") == 0);
			CHECK(shot(2, Shared::BREAKER_CTRL_TICKS, 16, L"practice-breaker-cutin.png") == 0);
			CHECK(shot(2, Shared::BREAKER_CTRL_TICKS, 64, L"practice-breaker-ctrl.png") == 0);
			CHECK(shot(11, Shared::BREAKER_ALT_TICKS, 40, L"practice-breaker-alt.png") == 0);

			// 같은 시전을 세 번의 회전, 청룡 머리, 내리찍기와 잔광 시점에 각각 고정한다.
			CHECK(shot(8, 43, 9, L"practice-roll1.png") == 0);
			CHECK(shot(8, 43, 17, L"practice-roll2.png") == 0);
			CHECK(shot(8, 43, 20, L"practice-roll3.png") == 0);
			CHECK(shot(8, 43, 23, L"practice-dragon.png") == 0);
			CHECK(shot(8, 43, 25, L"practice-impact.png") == 0);
			CHECK(shot(8, 43, 28, L"practice-wave.png") == 0);
		}
		else if (state.job == 1)
		{
			for (const int age : {0, 13, 88, 106, 119})
			{
				const auto file = L"practice-weapon-ctrl-" + std::to_wstring(age) + L".png";
				CHECK(shot(2, weaponTicks[2], age, file.c_str()) == 0);
			}

			constexpr uint8_t order[]{1, 3, 4, 5, 12, 13, 6, 7, 8, 9, 10};
			constexpr int at[]{8, 46, 14, 10, 11, 39, 14, 10, 17, 9, 9};

			for (size_t i = 0; i < std::size(order); ++i)
			{
				const auto slot = order[i];
				const auto file = L"practice-weapon-" + std::wstring(1, L"qwertyasdfg"[i]) + L".png";
				CHECK(shot(slot, weaponTicks[slot], at[i], file.c_str()) == 0);
			}

			CHECK(shot(4, weaponTicks[4], 11, L"practice-rain-combo.png", true) == 0);
			CHECK(shot(11, 64, 29, L"practice-alt.png") == 0);
			CHECK(shot(0, 0, 0, L"practice-fan.png") == 0);

			// 제출 뒤 월드 요청의 키는 실제 스프라이트 레이어로 이동한다.
			const auto count = [&](VTXTEX_PASS pass)
			{
				size_t n = 0;

				for (size_t i = 0; i < training.m_Used; ++i)
				{
					for (const auto& layer : training.m_Sprites.at(i)->Get_Layers())
					{
						n += layer.strTexture == "effect/weaponmaster/handling" && layer.ePass == pass;
					}
				}

				return n;
			};

			CHECK(count(VTXTEX_PASS::ALPHA_BLEND) == 5);
			// 같은 공격의 출발·상승·낙하·착탄을 이어서 관찰한다. 서버 시전 시작 틱을 고정한다.
			for (int i = 0; i < 18; ++i)
			{
				const auto file = L"practice-launch-" + std::to_wstring(i) + L".png";
				CHECK(shot(7, 18, i, file.c_str(), false, true) == 0);
				CNetworkManager::Get().Tick();
			}

			CHECK(shot(7, 18, 10, L"practice-strike.png") == 0);
			CHECK(count(VTXTEX_PASS::ADDITIVE) >= 5);
		}
		else
		{
			CHECK(shot(0, 0, 0, L"practice-ghost.png") == 0);
			CHECK(shot(0, 8, 4, L"practice-ghost-basic.png") == 0);
			CHECK(shot(1, 37, 15, L"practice-ghost-q.png") == 0);
			CHECK(shot(5, 13, 5, L"practice-ghost-r.png") == 0);
			CHECK(shot(6, 33, 18, L"practice-ghost-a.png") == 0);
			CHECK(shot(7, 42, 10, L"practice-ghost-s.png") == 0);
			CHECK(shot(8, 24, 7, L"practice-ghost-d.png") == 0);

			// 연기와 검광도 같은 시트를 쓴다. 실제 제출한 UV가 원귀 본체의 칸인지 확인한다.
			const auto spirit = [&](const std::string& strSlot)
			{
				const auto book =
					json::parse(std::ifstream("Resource/Effect/GhostBlade/" + strSlot + ".json"));
				const auto texture = "effect/rep/ghostblade." + strSlot + ".0";
				const auto sheets = training.m_Assets->Get_Textures();
				CHECK(sheets->contains(texture));

				const auto view = sheets->at(texture)->Get_ResourceView(0);
				CHECK(view);

				ComPtr<ID3D11Resource> resource;
				view->GetResource(&resource);

				ComPtr<ID3D11Texture2D> page;
				CHECK(SUCCEEDED(resource.As(&page)));

				D3D11_TEXTURE2D_DESC sheet{};
				page->GetDesc(&sheet);

				for (size_t i = 0; i < training.m_Used; ++i)
				{
					for (const auto& layer : training.m_Sprites.at(i)->Get_Layers())
					{
						if (layer.strTexture != texture || layer.ePass != VTXTEX_PASS::REPLAY_ALPHA ||
							layer.vColor.w <= 0.f)
						{
							continue;
						}

						const auto& uv = layer.vUV;
						const int x = int(std::round((uv.x + std::min(0.f, uv.z)) * f32_t(sheet.Width)));
						const int y = int(std::round((uv.y + std::min(0.f, uv.w)) * f32_t(sheet.Height)));

						for (const auto& cell : book.at("cells"))
						{
							const auto& rect = cell.at("region");

							if (cell.at("img") == "bladespiritdot/vengeancespirit" && rect.at(0) == 0 &&
								rect.at(1) == x && rect.at(2) == y)
							{
								return 0;
							}
						}
					}
				}

				return 1;
			};

			CHECK(shot(3, 30, 16, L"practice-ghost-w.png") == 0 && spirit("w") == 0);
			CHECK(shot(2, ghostTicks[2], 42, L"practice-ghost-ctrl.png") == 0);
			CHECK(shot(4, 22, 12, L"practice-ghost-e.png") == 0 && spirit("e") == 0);
			CHECK(shot(9, 27, 8, L"practice-ghost-f.png") == 0);
			CHECK(shot(13, 51, 46, L"practice-ghost-y.png") == 0 && spirit("y") == 0);

			// 신풍이 지난 자리의 회전 검흔과 두 칸 앞에서 긴 검을 내린 원귀를 함께 본다.
			state.enemies.front().x = hero.x - 2;
			CHECK(shot(12, 51, 44, L"practice-ghost-t.png") == 0 && spirit("t") == 0);
			state.enemies.front().x = 7;
			CHECK(shot(10, 23, 9, L"practice-g.png") == 0);
			CHECK(shot(14, 33, 16, L"practice-h.png") == 0);
			CHECK(shot(11, 64, 16, L"practice-cross.png") == 0);
			CHECK(shot(11, 64, 20, L"practice-whirl.png") == 0);
			CHECK(shot(11, 64, 51, L"practice-finish.png") == 0);
		}

		return 0;
	}

	int Check_Dungeon(const std::array<Shared::S2C_STATE, 2>& swordTrials)
	{
		const auto& live = CNetworkManager::Get().Get_Replication();
		CHECK(live.Get_State() && Get_WorldLevel(*live.Get_State()) == LEVEL::DUNGEON);

		const auto received = *live.Get_State();
		CHECK(received.paradox && received.paradox->gate == 1 && received.phase == "battle");
		CHECK(received.enemies.size() == 1 && received.enemies.front().kind == "warden");
		CHECK(received.enemies.front().name == "정예 바니타스 대원");

		auto* dungeon = dynamic_cast<CLevelDungeon*>(CGameInstance::Get().m_pLevelManager->m_Current.get());
		CHECK(dungeon);
		CUIInputRouter::Get().Reset();
		CHECK(Render(*dungeon, L"흐릿한 경계", L"dungeon-1-live.png") == 0);
		CHECK(Check_DungeonIdle(*dungeon, received) == 0);

		// 이후 관문은 첫 관문의 배우와 남은 시간을 빌린 지형 미리보기다.
		// 소켓을 열지 않은 별도 세션에만 복사하고 서버 진행도나 실제 수신 상태는 건드리지 않는다.
		CNetworkManager preview;
		preview.m_Replication = live;

		if (Check_CastPreviews(*dungeon, received, preview, swordTrials) != 0)
		{
			return 1;
		}

		if (Check_ResultPreview(*dungeon, received, live) != 0)
		{
			return 1;
		}

		if (Check_GatePreviews(*dungeon, received, preview) != 0)
		{
			return 1;
		}

		if (Check_Florian(*dungeon, received, preview) != 0)
		{
			return 1;
		}

		if (Check_VanitasPreview(*dungeon, received, preview) != 0)
		{
			return 1;
		}

		CHECK(
			live.Get_State() && live.Get_State()->paradox == received.paradox && live.Get_State()->map == received.map);

		// 서버의 일반 마을 복귀가 확정되면 미궁을 떠난 채널의 몰락의 다리에서 시작한다.
		auto& game = CGameInstance::Get();
		auto& net = CNetworkManager::Get();
		CHECK(net.Send(Shared::C2S_RETURN_TOWN{}));
		const auto deadline = GetTickCount64() + 7000;
		while (live.Get_State() && live.Get_State()->phase != "town" && GetTickCount64() < deadline)
		{
			net.Tick();
			Sleep(4);
		}
		CHECK(live.Get_State() && live.Get_State()->phase == "town");
		static_cast<CLevelWorld&>(*dungeon).On_StateRoute(*live.Get_State());
		game.m_pRenderer->Clear();
		auto& levels = *game.m_pLevelManager;
		CHECK(levels.Has_PendingLevel() && levels.Get_PendingLevelIndex() == To_Index(LEVEL::VILLAGE));
		// 이 검사는 Begin_Frame 없이 전환하므로 앞서 남긴 마을의 객체와 원형을 먼저 비운다.
		game.m_pObjectManager->Clear(To_Index(LEVEL::VILLAGE));
		game.m_pPrototypeManager->Clear(To_Index(LEVEL::VILLAGE));
		CHECK(levels.Apply_PendingLevel() == S_OK);
		auto* returned = dynamic_cast<CLevelVillage*>(levels.m_Current.get());
		CHECK(returned && returned->m_strWindowKey == "paradox-channel");
		CHECK(Render(*returned, L"ch88. 역설의 미궁", L"paradox-return.png") == 0);
		return 0;
	}

private:
	static bool Point_Frame(const SPRITE_LAYER& layer, float4_t uv)
	{
		return layer.ePass == VTXTEX_PASS::POINT_SPRITE && layer.vUV.x == uv.x && layer.vUV.y == uv.y &&
			   layer.vUV.z == uv.z && layer.vUV.w == uv.w;
	}

	int Check_BridgeFrames(CLevelWorld& field, const Shared::S2C_STATE& state)
	{
		static constexpr const char* jobs[]{"pilot", "diver", "keeper"};
		static constexpr const wchar_t* walkFiles[]{
			L"paradox-bridge-walk.png", L"paradox-bridge-weaponmaster-walk.png", L"paradox-bridge-ghostblade-walk.png"};
		static constexpr const wchar_t* idleFiles[]{
			L"paradox-bridge-idle.png", L"paradox-bridge-weaponmaster-idle.png", L"paradox-bridge-ghostblade-idle.png"};
		CHECK(state.job < std::size(jobs));
		const bool pilot = state.job == 0;
		const auto& motion = field.m_Assets->Motion(jobs[state.job]);
		const auto& walk = motion.Clips.at(pilot ? "walk" : "townWalk");
		CHECK(walk.size() == 8);

		const auto player = std::find_if(state.players.begin(), state.players.end(),
			[&](const auto& actor) { return actor.id == state.me; });
		CHECK(player != state.players.end() && player->name && !player->name->empty());
		const auto name = CSpriteAsset::To_Wide(*player->name);
		const auto& hair = state.profile.hair;
		const std::vector<std::string> parts = pilot
			? std::vector<std::string>{"base", motion.Parts.contains(hair) ? hair : "default",
									   CImperialKnight::Get_AnchorPart(state.profile.weapon)}
			: std::vector<std::string>{"body"};

		CUIWorldMap bridge(field);
		bridge.m_vFeet = {340, 500};
		const float2_t feet{510, 425};
		std::array<uint64_t, 2> walkPixels{}, idlePixels{};
		const auto find = [&](const std::string& key) -> const SPRITE_LAYER*
		{
			for (size_t i = 0; i < field.m_UsedOverlays; ++i)
			{
				const auto& item = field.m_Overlays.at(i);
				if (!item->Is_Text() && item->m_Quad.strTexture == key)
				{
					return &item->m_Quad;
				}
			}

			return nullptr;
		};

		// 제목이 사라진 뒤의 시각을 넣는다. 마지막 표본은 오른쪽으로 돌아서서 첫 자세를 반복한다.
		for (const bool moving : {true, false})
		{
			const unsigned last = moving ? 8 : pilot ? 16 : 4;
			for (unsigned step = 0; step <= last; ++step)
			{
				const unsigned ms = moving ? 2632 + 65 * step : 3150 + 155 * step;
				const bool left = step != last;
				CGameInstance::Get().m_pRenderer->Clear();
				field.m_UsedOverlays = 0;
				bridge.m_Buttons.clear();
				bridge.m_Layer = 10000;
				bridge.m_bMoving = moving;
				bridge.m_bLeft = left;
				bridge.Draw_Bridge(ms);
				CHECK(bridge.m_Notice.empty());

				const auto* noa = find("window/Paradox/Entrance/bridge/noa" + std::to_string(ms / 150 % 15) + ".png");
				CHECK(noa && Point_Frame(*noa, {0, 0, 1, 1}) && noa->Rect.x == 162 && noa->Rect.y == 140);
				bool named = false;
				for (size_t i = 0; i < field.m_UsedOverlays; ++i)
				{
					const auto& text = field.m_Overlays.at(i);
					named |= text->Is_Text() && text->m_Text == name && text->m_Point.x == feet.x &&
							 text->m_Point.y > 0 && text->m_Point.y < feet.y;
				}
				CHECK(named);

				for (const auto& id : parts)
				{
					if (moving)
					{
						const auto index = walk[step % 8];
						CHECK(motion.SourceFrames.at(index) == (pilot ? 10u : 98u) + step % 8);
						const auto& part = motion.Parts.at(id);
						const auto& frame = part.Frames.at(index);
						const auto* layer = find(part.strTexture);
						CHECK(layer && Point_Frame(*layer, CSprite::Atlas_UV(frame.Source, part.vSheetSize, left)));
						const auto rect = CSprite::Frame_Rect(frame, feet, 1.5f, left);
						CHECK(layer->Rect.x == rect.x && layer->Rect.y == rect.y && layer->Rect.w == rect.w &&
							  layer->Rect.h == rect.h);
					}
					else
					{
						const auto suffix = std::to_string(step % 4);
						const auto key = pilot ? "appearance/" + id + suffix :
							std::string(jobs[state.job]) + (step % 4 ? "_" + suffix : "");
						const auto* layer = find("window/" + key);
						const float4_t uv = left ? float4_t{1, 0, -1, 1} : float4_t{0, 0, 1, 1};
						CHECK(layer && Point_Frame(*layer, uv));

						if (state.job == 2)
						{
							// keeper.png는 다른 몸이다. 검귀의 네 자세는 keeper_idle 계열에 있다.
							CHECK(bridge.Asset_Path(key) == "Actor/keeper_idle" + key.substr(6) + ".png");
						}
					}
				}

				if (moving && step == 3)
				{
					CHECK(Save_Render(walkFiles[state.job], &walkPixels) == 0);
				}
				else if (!moving && step == 0)
				{
					CHECK(Save_Render(idleFiles[state.job], &idlePixels) == 0);
					CHECK(walkPixels[1] != idlePixels[1]);
				}
				else if (pilot && !moving && step == 2)
				{
					std::array<uint64_t, 2> later{};
					CHECK(Save_Render(L"paradox-bridge-idle-2.png", &later) == 0);
					CHECK(later[0] != idlePixels[0] && later[1] != idlePixels[1]);
				}
			}
		}

		return 0;
	}

	// 전투 진입 직후의 실제 배우가 마을의 정지 PNG로 남지 않고 원본 4~9번을 순환해야 한다.
	int Check_DungeonIdle(CLevelDungeon& dungeon, const Shared::S2C_STATE& state)
	{
		CHECK(state.job == 0 && !state.players.empty() && state.players.front().id == state.me);
		const auto& actor = dungeon.m_Actors.at(state.me);
		const auto& motion = dungeon.m_Assets->Motion("pilot");
		CHECK(motion.Clips.contains("idle") && motion.Clips.at("idle").size() == 6);
		const auto& idle = motion.Clips.at("idle");
		const auto& hair = state.profile.hair;
		const std::array<std::string, 3> parts{
			"base", motion.Parts.contains(hair) ? hair : "default", CImperialKnight::Get_AnchorPart(state.profile.weapon)};

		for (unsigned step = 0; step <= 6; ++step)
		{
			const auto index = idle[step % 6];
			CHECK(index == step % 6 && motion.SourceFrames.at(index) == 4 + step % 6);
			actor->Compose(state, 62. + 125. * step, 0.f);
			const auto layers = actor->Get_Layers();
			for (const auto& id : parts)
			{
				const auto& part = motion.Parts.at(id);
				const auto uv = CSprite::Atlas_UV(
					part.Frames.at(index).Source, part.vSheetSize, state.players.front().facing < 0);
				CHECK(std::any_of(layers.begin(), layers.end(), [&](const auto& layer)
				{
					return layer.strTexture == part.strTexture && Point_Frame(layer, uv);
				}));
			}
		}

		return 0;
	}

	// 필드와 HUD는 실제 레벨을 통과한다. 복사한 시전에만 표본 시각을 지정한다.
	int Check_CastPreviews(
		CLevelDungeon& Dungeon,
		const Shared::S2C_STATE& received,
		CNetworkManager& preview,
		const std::array<Shared::S2C_STATE, 2>& swordTrials)
	{
		struct CAST_PREVIEW final
		{
			uint8_t iSlot;
			const char* pEffect;
			int iTotal;
			int iAge;
			const wchar_t* pFile;
			bool bWarning = false;
		};
		const CAST_PREVIEW previews[] = {
			{1, "q", 59, 29, L"breaker-q.png"},
			{10, "g", 68, 34, L"breaker-g.png"},
			{14, "h", 88, 15, L"breaker-h.png"},
			{5, "r", 36, 16, L"breaker-r.png"},
			{12, "t", 37, 16, L"breaker-t.png"},
			{8, "d", 43, 23, L"breaker-dragon.png"},
			{2, "awakening", Shared::BREAKER_CTRL_TICKS, 32, L"breaker-ctrl.png"},
			{11, "neo", Shared::BREAKER_ALT_TICKS, 6, L"breaker-alt-opening.png"},
			{11, "neo", Shared::BREAKER_ALT_TICKS, 21, L"breaker-alt-water.png"},
			{11, "neo", Shared::BREAKER_ALT_TICKS, 40, L"breaker-alt.png"},
			{11, "neo", Shared::BREAKER_ALT_TICKS, 67, L"breaker-alt-ship.png"},
			{11, "neo", Shared::BREAKER_ALT_TICKS, 105, L"breaker-alt-sun.png"},
			{11, "neo", Shared::BREAKER_ALT_TICKS, 124, L"breaker-alt-end.png"},
			{11, "neo", Shared::BREAKER_ALT_TICKS, 40, L"breaker-alt-warning.png", true}};

		CHECK(received.job == 0 && !received.players.empty());

		// 서로 다른 시전을 같은 전투 틱으로 보내면 이동 중 추가 위치 표본으로 처리된다.
		// 각 장면은 새 시전으로 구분하고 해당 장면의 경과 틱을 사용한다.
		auto iPreviewTick = received.tick;

		for (const auto& shot : previews)
		{
			auto state = received;
			iPreviewTick += 80;
			state.tick = iPreviewTick + shot.iAge;
			state.casts.clear();
			state.warnings.clear();
			state.bossCues.clear();

			if (shot.bWarning)
			{
				state.warnings.push_back({10, 7, 2.0, 5, 20});
			}

			auto& cast = state.casts.emplace_back();
			cast.id = state.me;
			cast.facing = 1;
			cast.originX = state.players.front().x;
			cast.originY = state.players.front().y;
			cast.x = 8;
			cast.y = 7;
			cast.skill = shot.iSlot;
			cast.effectId = shot.pEffect;
			cast.total = shot.iTotal;
			cast.left = shot.iTotal - shot.iAge;

			Shared::TCP_MESSAGE message = state;
			CHECK(preview.m_Replication.Apply(message));
			IGameSession::Set_Local(&preview);

			const int result = Render(Dungeon, L"흐릿한 경계", shot.pFile);
			IGameSession::Set_Local(nullptr);
			CHECK(result == 0);
		}

		// 실제 수련장에서 받은 두 직업의 키와 장비를 같은 배경에 놓는다. 컷인과 월드 판정은 구분한다.
		constexpr const wchar_t* samples[2][8] = {
			{L"weapon-idle.png",
			 L"weapon-q.png",
			 L"weapon-h.png",
			 L"weapon-ctrl.png",
			 L"weapon-alt.png",
			 L"weapon-w.png"},
			{L"ghost-idle.png",
			 L"ghost-q.png",
			 L"ghost-h.png",
			 L"ghost-ctrl.png",
			 L"ghost-alt.png",
			 L"ghost-w.png",
			 L"ghost-ctrl-end.png",
			 L"ghost-alt-field.png"}};

		for (size_t i = 0; i < swordTrials.size(); ++i)
		{
			const auto& trial = swordTrials[i];
			CHECK(trial.job == i + 1 && trial.skills.size() == 15);

			auto state = received;
			state.job = trial.job;
			state.skills = trial.skills;
			state.profile = trial.profile;
			state.players.front().slot = trial.job;
			state.players.front().weapon = trial.profile.weapon;
			state.players.front().hair = trial.profile.hair;

			for (size_t frame = 0; frame < std::size(samples[i]) && samples[i][frame]; ++frame)
			{
				constexpr uint8_t slots[]{0, 1, 14, 2, 11, 3, 2, 11};
				const int ages[]{0, 3, 4, trial.job == 1 ? 90 : 43, 6, 3, trial.job == 1 ? 106 : 63, 44};
				iPreviewTick += 160;
				state.tick = iPreviewTick + ages[frame];
				state.casts.clear();

				if (frame)
				{
					auto& cast = state.casts.emplace_back();
					cast.id = state.me;
					cast.job = trial.job;
					cast.skill = slots[frame];
					cast.effectId = trial.skills.at(cast.skill).effectId;
					cast.facing = 1;
					cast.originX = state.players.front().x;
					cast.originY = state.players.front().y;
					cast.x = 8;
					cast.y = 7;
					cast.total = trial.job == 1 ? weaponTicks[cast.skill] : ghostTicks[cast.skill];
					cast.left = cast.total - ages[frame];
				}

				Shared::TCP_MESSAGE message = state;
				CHECK(preview.m_Replication.Apply(message));
				IGameSession::Set_Local(&preview);

				const int result = Render(Dungeon, L"흐릿한 경계", samples[i][frame]);
				IGameSession::Set_Local(nullptr);
				CHECK(result == 0);
			}
		}

		return 0;
	}

	// 입장 확인, 카드 수령, 장비 변경 요청을 수집한다. 실제 소켓과 캐릭터 가방은 쓰지 않는다.
	struct CParadoxSession final : IGameSession
	{
		CReplication replica;
		std::vector<Shared::TCP_MESSAGE> requests;
		std::wstring error;

		~CParadoxSession() override
		{
			IGameSession::Set_Local(nullptr);
		}

		const CReplication& Get_Replication() const override
		{
			return replica;
		}

		bool Send(const Shared::TCP_MESSAGE& packet) override
		{
			requests.push_back(packet);

			return true;
		}

		bool Send_Move(int, int) override
		{
			return false;
		}

		STATUS Get_Status() const override
		{
			return STATUS::ONLINE;
		}

		bool Is_WaitingForLogin() const override
		{
			return false;
		}

		const std::wstring& Get_Error() const override
		{
			return error;
		}

		bool Connect_Default() override
		{
			return false;
		}
	};

	int Check_EntryPrompt(CLevelWorld& field, CParadoxSession& session, Shared::S2C_STATE sample)
	{
		constexpr uint8_t gate = 250;
		auto* window = dynamic_cast<CUIWorldMap*>(field.m_Window.get());
		CHECK(window && window->m_iGate == gate && window->m_bDetail && sample.paradox);
		CHECK(!Shared::Can_EnterParadox(gate, sample.paradox->cleared));
		window->Command(Client::WINDOW_ACTION::PARADOX_ENTER, 0);
		CHECK(window->m_bConfirmEntry && session.requests.empty());
		CHECK(Render(field, L"골드 x1을 소모해서 입장하시겠습니까?", L"gate-250-prompt.png") == 0);

		// 확인창 아래의 문, 구역 이동, 진입 버튼을 눌러도 진입 대상과 승인 상태가 바뀌지 않는다.
		CHECK(window->m_Buttons.size() == 3);
		for (const auto& button : window->m_Buttons)
		{
			CHECK((button.action == Client::WINDOW_ACTION::PARADOX_ENTER && button.index == 1) ||
				  (button.action == Client::WINDOW_ACTION::PARADOX_BACK && (button.index == 1 || button.index == 2)));
		}
		window->Command(Client::WINDOW_ACTION::PARADOX_ENTER, 0);
		window->Command(Client::WINDOW_ACTION::PARADOX_SELECT, 246);
		window->Wheel(120);
		CHECK(window->Key(VK_HOME) && !window->m_iPendingGate && window->m_iGate == gate);
		window->Command(Client::WINDOW_ACTION::PARADOX_BACK, 1);
		CHECK(!window->m_bConfirmEntry && window->m_bDetail && session.requests.empty());
		CHECK(window->Key(VK_RETURN) && window->m_bConfirmEntry);
		window->Command(Client::WINDOW_ACTION::PARADOX_BACK, 2);
		CHECK(!window->m_bConfirmEntry && window->m_bDetail && session.requests.empty());

		// 확인창을 연 뒤 잔액이 바뀌어도 전송 직전에 다시 검사한다.
		CHECK(window->Key(VK_RETURN) && window->m_bConfirmEntry);
		sample.profile.gold = 0;
		Shared::TCP_MESSAGE packet = sample;
		CHECK(session.replica.Apply(packet));
		CHECK(window->Key(VK_RETURN) && !window->m_bConfirmEntry && !window->Next_Window());
		CHECK(session.requests.empty() && window->m_Notice == L"골드가 부족합니다.");
		CHECK(Render(field, L"골드가 부족합니다.", L"gate-no-gold.png", gate) == 0);
		window->m_NoticeUntil = 0;

		sample.profile.gold = 1;
		packet = sample;
		CHECK(session.replica.Apply(packet));
		window->Command(Client::WINDOW_ACTION::PARADOX_ENTER, 0);
		window->Command(Client::WINDOW_ACTION::PARADOX_ENTER, 1);
		window->Command(Client::WINDOW_ACTION::PARADOX_ENTER, 1);
		CHECK(window->Next_Window() && window->Next_Window()->empty() && !window->m_bConfirmEntry);
		CHECK(session.requests.size() == 1 && std::get<Shared::C2S_ENTER>(session.requests.back()) == Shared::Paradox_Enter(gate));
		CHECK(session.replica.Get_State()->profile.gold == 1);
		window->m_Next.reset();

		// 249번 관문을 건너뛰고 250번을 완료한 계정이다. 잔고가 0이어도 확인창 없이 들어간다.
		sample.profile.gold = 0;
		sample.paradox->cleared.individual[(gate - 1) / 8] = 1u << ((gate - 1) % 8);
		CHECK(!Shared::Is_ParadoxCleared(gate - 1, sample.paradox->cleared));
		packet = sample;
		CHECK(session.replica.Apply(packet));
		CHECK(Render(field, L"무료 재입장", L"gate-250-free.png", gate) == 0);
		CHECK(window->Key(VK_RETURN) && !window->m_bConfirmEntry && window->Next_Window());
		CHECK(session.requests.size() == 2 && std::get<Shared::C2S_ENTER>(session.requests.back()) == Shared::Paradox_Enter(gate));
		window->m_Next.reset();
		return 0;
	}

	int Check_ResultPreview(CLevelDungeon& Dungeon, const Shared::S2C_STATE& received, const CReplication& live)
	{
		CParadoxSession session;

		session.replica = live;
		IGameSession::Set_Local(&session);

		auto& field = static_cast<CLevelWorld&>(Dungeon);
		auto& combat = static_cast<CLevelCombat&>(Dungeon);
		const auto apply = [&](Shared::TCP_MESSAGE packet)
		{
			if (!session.replica.Apply(packet))
			{
				return false;
			}

			field.On_StateRoute(*session.replica.Get_State());

			return true;
		};
		const auto press = [&](BYTE scan)
		{
			auto& input = *CGameInstance::Get().m_pInputDevice;
			input.m_Keys.fill(0);
			input.m_LastKeys.fill(0);
			input.m_Keys[scan] = 0x80;
			combat.Handle_CombatKeys(*session.replica.Get_State());
			input.m_Keys.fill(0);
		};
		auto cleared = received;
		cleared.phase = "victory";
		cleared.paradox->cleared = 1;
		cleared.clearWeapon = Shared::PARADOX_BOX;
		cleared.profile.items = {{Shared::PARADOX_BOX, 4}, {"potion", 12}};
		cleared.drops.clear();

		// 현재 전투는 단일 보스다. 여러 드롭의 재시도·합산 검사는 별도 가방에 네 건을 준비한다.
		const auto& enemy = received.enemies.front();

		for (int i = 0; i < 4; ++i)
		{
			cleared.drops.push_back({"test" + std::to_string(i), "shell", 1, 24, enemy.x, enemy.y});
		}

		cleared.enemies.clear();
		CHECK(apply(cleared));
		CHECK(Render(Dungeon, nullptr, L"result-preview.png") == 0);

		auto& ui = CUIInputRouter::Get();
		ui.Begin_Frame({242, 320}, true, true, false);
		ui.Begin_Frame({506, 320}, true, false, true);
		CHECK(!ui.Peek_Click());
		press(DIK_F10);
		press(DIK_F12);
		CHECK(session.requests.empty());
		ui.Begin_Frame({242, 320}, true, true, false);
		ui.Begin_Frame({242, 320}, true, false, true);
		combat.Handle_WorldInput(cleared);
		press(DIK_2);
		press(DIK_1);
		CHECK(session.requests.size() == 1);
		CHECK(apply(Shared::S2C_NOTICE{"전리품 저장을 다시 시도해 주세요."}));
		press(DIK_F12);
		press(DIK_ESCAPE);
		press(DIK_4);
		CHECK(session.requests.size() == 1);
		press(DIK_1);
		CHECK(session.requests.size() == 2 && std::get<Shared::C2S_PICKUP>(session.requests.front()).dropId == "test0");
		session.replica.Clear_Notice();

		for (int i = 0; i < 4; ++i)
		{
			CHECK(session.requests.size() == size_t(i + 2));

			const auto* pickup = std::get_if<Shared::C2S_PICKUP>(&session.requests.back());
			CHECK(pickup && pickup->dropId == cleared.drops.front().id);
			cleared.profile.gold += cleared.drops.front().gold;

			auto& items = cleared.profile.items;
			auto found = std::find_if(
				items.begin(),
				items.end(),
				[](const auto& item)
				{
					return item.item == "shell";
				});

			if (found == items.end())
			{
				items.push_back({"shell", 1});
			}
			else
			{
				++found->quantity;
			}

			cleared.drops.erase(cleared.drops.begin());
			CHECK(apply(cleared));
		}

		CHECK(Render(Dungeon, L"노블 페어리 반지 ×4", L"result-revealed.png") == 0);

		// 가방 누적량과 이번 층의 자동 지급량을 구분한다. 카드 수령 재시도로 상자가 늘어나면 안 된다.
		for (const auto* pText : {L"미궁 레전더리 무기 상자 ×1", L"HP 회복 포션 ×3"})
		{
			size_t iRows{};

			for (size_t i = 0; i < field.m_UsedOverlays; ++i)
			{
				const auto& Item = field.m_Overlays[i];

				if (Item->Is_Text() && Item->m_Text == pText)
				{
					++iRows;
				}
			}

			CHECK(iRows == 1);
		}

		press(DIK_3);
		press(DIK_RETURN);
		CHECK(Render(Dungeon, L"마을로 돌아가기", L"result-continue.png") == 0);
		press(DIK_F10);
		press(DIK_F10);
		press(DIK_F12);
		CHECK(session.requests.size() == 6 && std::holds_alternative<Shared::C2S_RETURN_TOWN>(session.requests.back()));

		auto town = cleared;
		town.phase = "town";
		town.map = "dock";
		town.paradox->gate = 0;
		CHECK(apply(town));
		CHECK(
			session.requests.size() == 7 &&
			std::get<Shared::C2S_ENTER>(session.requests.back()) == Shared::Paradox_Enter(1));
		CHECK(apply(received));
		CHECK(apply(cleared));
		press(DIK_NUMPAD4);
		press(DIK_RETURN);
		press(DIK_F12);
		press(DIK_F12);
		CHECK(session.requests.size() == 8 && std::holds_alternative<Shared::C2S_RETURN_TOWN>(session.requests.back()));
		CHECK(apply(received));

		// ID만 사라지고 수량·골드는 그대로면 공개 완료나 재도전으로 넘어가지 않는다.
		cleared.drops.push_back({"late", "shell", 1, 24, 4, 6});
		CHECK(apply(cleared));
		press(DIK_3);
		CHECK(session.requests.size() == 9 && std::get<Shared::C2S_PICKUP>(session.requests.back()).dropId == "late");
		cleared.drops.clear();
		CHECK(apply(cleared));
		press(DIK_3);
		press(DIK_RETURN);
		press(DIK_F10);
		CHECK(session.requests.size() == 9);
		CHECK(apply(received));

		// 돌파 기록이 없으면 F10으로 입장료를 묻지 않고 재도전할 수 없다.
		cleared.paradox->gate = 5;
		CHECK(apply(cleared));
		press(DIK_2);
		press(DIK_RETURN);
		press(DIK_F10);
		CHECK(session.requests.size() == 9);
		CHECK(apply(received));

		// 선행 관문을 건너뛰고 마지막 관문만 깼어도 마을 응답 후 무료 재도전은 한 번만 전송한다.
		cleared.paradox->gate = 250;
		cleared.paradox->cleared = {};
		cleared.paradox->cleared.individual[(250 - 1) / 8] = 1u << ((250 - 1) % 8);
		CHECK(!Shared::Can_EnterParadox(250, cleared.paradox->cleared));
		CHECK(apply(cleared));
		press(DIK_2);
		press(DIK_RETURN);
		press(DIK_F10);
		CHECK(
			session.requests.size() == 10 && std::holds_alternative<Shared::C2S_RETURN_TOWN>(session.requests.back()));
		town.paradox->cleared = cleared.paradox->cleared;
		CHECK(apply(town));
		CHECK(
			session.requests.size() == 11 &&
			std::get<Shared::C2S_ENTER>(session.requests.back()) == Shared::Paradox_Enter(250));
		CHECK(apply(received));

		// 마을 복귀 후 서버 상태에 돌파 기록이 없으면 유료 입장 요청을 보내지 않는다.
		CHECK(apply(cleared));
		press(DIK_2);
		press(DIK_RETURN);
		press(DIK_F10);
		CHECK(session.requests.size() == 12 && std::holds_alternative<Shared::C2S_RETURN_TOWN>(session.requests.back()));
		town.paradox->cleared = {};
		CHECK(apply(town));
		CHECK(session.requests.size() == 12);
		CHECK(apply(received));

		return 0;
	}

	// 플로리안의 첫 전조는 브레이커의 Q 도중에도 보간 없이 시작한다.
	int Check_Florian(CLevelDungeon& Dungeon, const Shared::S2C_STATE& received, CNetworkManager& preview)
	{
		auto sample = received;
		sample.tick = 8444;
		sample.paradox->gate = Shared::Paradox_Id(1, 2);
		CHECK(SUCCEEDED(Dungeon.m_Assets->Load_ParadoxActors(sample.paradox->gate)));
		CHECK(SUCCEEDED(CEffect_Paradox::Ready(*Dungeon.m_Assets, sample.paradox->gate)));
		auto& boss = sample.enemies.front();
		boss.x = 8;
		boss.y = 6;
		boss.facing = 1;
		boss.name = "스러지는 플로리안";
		auto& player = sample.players.front();
		player.x = 12;
		player.y = 6;
		sample.warnings.clear();
		sample.casts.clear();
		auto& cast = sample.casts.emplace_back();
		cast.id = sample.me;
		cast.skill = 1;
		cast.effectId = "q";
		cast.facing = -1;
		cast.originX = player.x;
		cast.originY = player.y;
		cast.x = boss.x;
		cast.y = boss.y;
		cast.total = 59;
		cast.left = 30;

		const auto* spear = Shared::Find_ParadoxPattern("paradox.florian.spear");
		CHECK(spear);
		sample.bossCues = Shared::Paradox_Cues(*spear, boss.x, boss.y, boss.facing, player.x, player.y, sample.tick, "test");
		CHECK(sample.bossCues.size() == 1);
		Shared::TCP_MESSAGE message = sample;
		CHECK(preview.m_Replication.Apply(message));
		IGameSession::Set_Local(&preview);
		const int result = Render(Dungeon, L"Lv145 보스- 스러지는 플로리안", L"florian-spear-start.png");
		IGameSession::Set_Local(nullptr);
		CHECK(result == 0);
		std::puts("PASS ruins Florian spear start + Breaker Q");
		return Check_ParadoxFrames(sample);
	}

	// 보간이 없을 때와 다음 패킷보다 앞서 마지막 잔광까지 소진했을 때를 함께 검사한다.
	int Check_ParadoxFrames(Shared::S2C_STATE& sample)
	{
		std::vector<FIELD_VISUAL> draws;
		for (const auto& pattern : Shared::ParadoxPatterns)
		{
			sample.paradox->gate = Shared::Paradox_Id(1, pattern.floor);
			for (const int facing : {-1, 1})
			{
				sample.enemies.front().facing = facing;
				const auto cues = Shared::Paradox_Cues(pattern, 8, 6, facing, 12, 6, 8444, "test");
				CHECK(!cues.empty());
				for (const auto& cue : cues)
				{
					sample.bossCues = {cue};
					for (sample.tick = cue.startTick; sample.tick < cue.endTick; ++sample.tick)
					{
						if (sample.tick == cue.hitTick)
						{
							sample.bossCues.front().stage = "impact";
							sample.bossCues.front().effectId = cue.patternId + ".impact";
						}

						for (const f32_t extra : {0.f, .5f, 1.99f})
						{
							draws.clear();
							CEffect_Paradox::Evaluate(sample, extra, draws);
							CHECK(extra >= 1.f || !draws.empty());
							for (const auto& draw : draws)
							{
								CHECK(draw.rect.w > 0.f && draw.rect.h > 0.f);
							}
						}
					}
				}
			}
		}

		std::printf("PASS %zu Paradox patterns, both directions, telegraph through impact\n", std::size(Shared::ParadoxPatterns));
		return 0;
	}

	// 3층은 HP 80% 경계 양쪽에서 외형과 HUD 이름을 같은 보스 표로 고르는지 확인한다.
	int Check_GatePreviews(CLevelDungeon& Dungeon, const Shared::S2C_STATE& received, CNetworkManager& preview)
	{
		struct PREVIEW
		{
			uint8_t gate;
			int hp;
			const wchar_t* name;
			const wchar_t* file;
		};
		constexpr PREVIEW previewsByGate[] = {
			{2, 100, L"스러지는 플로리안", L"dungeon-2-preview.png"},
			{3, 81, L"디소 & 난티아", L"dungeon-3-preview.png"},
			{3, 80, L"난티아", L"dungeon-3-nantia.png"},
			{4, 100, L"저주받은 피우", L"dungeon-4-preview.png"},
			{9, 100, L"확신의 바구스", L"dungeon-5-preview.png"},
			{250, 100, L"확신의 바구스", L"dungeon-250-preview.png"}};

		for (const auto& frame : previewsByGate)
		{
			auto sample = received;
			CHECK(SUCCEEDED(Dungeon.m_Assets->Load_ParadoxActors(frame.gate)));
			sample.paradox->gate = frame.gate;
			sample.map = Shared::Paradox_Floor(frame.gate) <= 2 ? "ruins" : "reef";
			sample.paradox->cleared = {255, true, 249};
			sample.enemies.front().hp = frame.hp;
			sample.enemies.front().maxHp = 100;
			sample.bossCues.clear();
			sample.warnings.clear();

			const auto& look = Dungeon.m_Assets->Paradox_Look(frame.gate);
			const auto index = look.BossIndex(frame.hp, 100);
			CHECK(look.BossNames.at(index) == frame.name);

			const auto* actor = Dungeon.m_Assets->Paradox_Actor(frame.gate, frame.hp, 100);
			CHECK(actor && actor->title == frame.name);

			Shared::TCP_MESSAGE message = std::move(sample);
			CHECK(preview.m_Replication.Apply(message));
			IGameSession::Set_Local(&preview);

			const auto name = std::wstring(L"Lv145 보스- ") + frame.name;
			const auto result = Render(Dungeon, name.c_str(), frame.file);
			IGameSession::Set_Local(nullptr);
			CHECK(result == 0);

			bool portrait = false, label = false;
			const auto position = std::to_wstring(Shared::Paradox_Page(frame.gate)) + L"구역  " +
								  std::to_wstring(Shared::Paradox_Floor(frame.gate)) + L"층";

			for (size_t i = 0; i < Dungeon.m_UsedOverlays; ++i)
			{
				const auto& item = Dungeon.m_Overlays.at(i);
				portrait |= !item->Is_Text() && item->m_Quad.strTexture == look.RecordedPortraits.at(index);
				label |= item->Is_Text() && item->m_Text == position;
			}

			CHECK(portrait && label);
		}

		return 0;
	}

	// 5관문에 들어온 표본 순서대로 대원, 타격 숫자, 전조와 섬광을 확인한다.
	int Check_VanitasPreview(CLevelDungeon& Dungeon, const Shared::S2C_STATE& received, CNetworkManager& preview)
	{
		auto sample = received;
		sample.paradox->gate = 5;
		sample.paradox->cleared = {15, true, 0};
		sample.enemies.resize(1);

		auto& Boss = sample.enemies.front();
		Boss.id = "check-vanitas";
		Boss.kind = "warden";
		Boss.name = "정예 바니타스 대원";
		Boss.facing = 1;
		Boss.x = 9;
		Boss.y = 7;
		Boss.hp = Boss.maxHp = 3000;
		sample.tick += 100;
		sample.bossCues.clear();
		sample.warnings.clear();

		auto& Cue = sample.bossCues.emplace_back();
		Cue.stage = "telegraph";
		Cue.x = Boss.x;
		Cue.y = Boss.y;
		Cue.radius = 6.8;
		Cue.effectId = "vanitas.front.telegraph";
		Cue.patternId = Cue.sequenceId = "vanitas.front";
		Cue.occurrenceId = "preview";
		Cue.startTick = sample.tick;
		Cue.hitTick = sample.tick + 70;
		Cue.endTick = sample.tick + 82;

		// 1구역과 2구역의 첫 층은 바니타스 전용 시트와 음원을 공유한다.
		CHECK(SUCCEEDED(Dungeon.m_Assets->Load_ParadoxActors(5)));

		const wchar_t* vanitas[] =
			{L"vanitas-ready.png", L"vanitas-fill.png", L"vanitas-impact.png", L"vanitas-scatter.png"};

		for (int i = 0; i < 4; ++i)
		{
			if (i == 1)
			{
				sample.tick += 49;
				Boss.hp -= 838;
			}
			else if (i == 2)
			{
				sample.tick = Cue.hitTick + 1;
				Cue.stage = "impact";
				Cue.effectId = "vanitas.front.impact";
			}
			else if (i == 3)
			{
				Cue.startTick = Cue.endTick + 1;
				Cue.hitTick = Cue.startTick + 42;
				Cue.endTick = Cue.hitTick + 12;
				Cue.patternId = Cue.sequenceId = "vanitas.scatter";
				Cue.occurrenceId = "preview-scatter";
				Cue.stage = "telegraph";
				Cue.effectId = "vanitas.scatter.telegraph";
				Cue.radius = 1.55;
				Cue.x = 14;
				sample.tick = Cue.startTick + 23;
			}

			Shared::TCP_MESSAGE message = sample;
			CHECK(preview.m_Replication.Apply(message));
			IGameSession::Set_Local(&preview);

			const auto result = Render(Dungeon, L"흐릿한 경계", vanitas[i]);
			IGameSession::Set_Local(nullptr);
			CHECK(result == 0);

			if (i == 1)
			{
				std::string digits;

				for (size_t j = 0; j < Dungeon.m_UsedOverlays; ++j)
				{
					const auto& item = Dungeon.m_Overlays.at(j);
					const auto& key = item->m_Quad.strTexture;

					if (!item->Is_Text() && key.starts_with("Paradox/Board/digit/1"))
					{
						digits += key.at(key.size() - 5);
					}
				}

				CHECK(digits == "838");
			}
		}

		return 0;
	}

	// 요청한 경우에만 새 임시 폴더에 1280×720 PNG를 남긴다.
	int Save_Frame(const wchar_t* file, const D3D11_MAPPED_SUBRESOURCE& pixels)
	{
		wchar_t folder[32768]{};
		const auto length = GetEnvironmentVariableW(L"SELECTIONFLOW_SCREENSHOTS", folder, 32768);

		if (!length)
		{
			return 0;
		}

		CHECK(length < 32768);

		const auto path = std::filesystem::path(folder) / file;
		CHECK(!std::filesystem::exists(path));

		ComPtr<IWICImagingFactory> factory;
		ComPtr<IWICStream> stream;
		ComPtr<IWICBitmapEncoder> encoder;
		ComPtr<IWICBitmapFrameEncode> frame;
		ComPtr<IWICBitmap> bitmap;
		ComPtr<IWICBitmapSource> rgb;
		CHECK(SUCCEEDED(
			CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))));
		CHECK(SUCCEEDED(factory->CreateBitmapFromMemory(
			1280,
			720,
			GUID_WICPixelFormat32bppBGR,
			pixels.RowPitch,
			pixels.RowPitch * 720,
			static_cast<BYTE*>(pixels.pData),
			&bitmap)));
		CHECK(SUCCEEDED(WICConvertBitmapSource(GUID_WICPixelFormat24bppBGR, bitmap.Get(), &rgb)));
		CHECK(SUCCEEDED(factory->CreateStream(&stream)));
		CHECK(SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)));
		CHECK(SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)));
		CHECK(SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)));
		CHECK(SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)));
		CHECK(SUCCEEDED(frame->WriteSource(rgb.Get(), nullptr)));
		CHECK(SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()));

		return 0;
	}

	ComPtr<ID3D11Texture2D> m_Target, m_Read;
	int m_iSky{}, m_iSea{};
	unsigned checks{};
};

NS_BEGIN(Engine)

struct CHeadlessClientFixture
{
	static void Key(CGameInstance& game, BYTE key)
	{
		auto& input = *game.m_pInputDevice;
		input.m_Keys.fill(0);
		input.m_LastKeys.fill(0);

		if (key)
		{
			input.m_Keys[key] = 0x80;
		}
	}

	static void Initialize(CGameInstance& game)
	{
		game.m_pInputDevice = std::make_unique<CInputDevice>();
		game.m_vCanvasSize = {1280, 720};
		game.m_pPrototypeManager = std::make_unique<CPrototypeManager>(To_Index(LEVEL::END));
		game.m_pObjectManager = std::make_unique<CObjectManager>(To_Index(LEVEL::END));
	}
};

NS_END

NS_BEGIN(Client)

// 제품의 필드 입력으로 진입해 DirectInput 표본과 서버 위상을 함께 확인한다.
const char* Read_FieldWindowShortcut(const Shared::S2C_STATE& state);

// 서버에서 수신한 체험·마을 상태에서 실제 창 생성과 닫기까지 확인한다.
class CFieldKeyFixture final : public CLevelWorld
{
public:
	CFieldKeyFixture(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context)
		: CLevelWorld(device, context, LEVEL::VILLAGE)
	{
	}

	bool Dispatch(BYTE scan)
	{
		Engine::CHeadlessClientFixture::Key(Engine::CGameInstance::Get(), scan);

		const bool consumed = Handle_UIWindows();
		Engine::CHeadlessClientFixture::Key(Engine::CGameInstance::Get(), 0);

		return consumed;
	}

	std::string_view Window() const
	{
		if (const auto* bag = dynamic_cast<CUIInventory*>(m_Window.get()))
		{
			return bag->avatar ? "avatar" : "inventory";
		}

		if (dynamic_cast<CUIMenu*>(m_Window.get()))
		{
			return "menu";
		}

		if (dynamic_cast<CUISkillTree*>(m_Window.get()))
		{
			return "tree";
		}

		if (dynamic_cast<CUIDuel*>(m_Window.get()))
		{
			return "duel";
		}

		if (dynamic_cast<CUIWorldMap*>(m_Window.get()))
		{
			return "worldmap";
		}

		return m_Window ? "other" : "";
	}

private:
	HRESULT Ready_World() override
	{
		return S_OK;
	}

	void Compose_World(const Shared::S2C_STATE&, double) override
	{
	}
};

struct CHeadlessClientFixture
{
	static int Run(int argc, char** argv);
};

int CHeadlessClientFixture::Run(int argc, char** argv)
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);

	unsigned checks{};

	if (argc < 2 || argc > 3)
	{
		return 2;
	}

	auto& net = CNetworkManager::Get();
	const auto port = static_cast<uint16_t>(std::stoi(argv[1]));
	const bool vanitas = argc == 3 && std::string_view(argv[2]) == "vanitas";

	if (argc == 3 && !vanitas)
	{
		CHECK(net.Connect("127.0.0.1", port) && Wait(0));
		CHECK(net.Send(Shared::C2S_SLOT_LIST{"p1", "cain"}) && net.Is_WaitingForLogin());
		CHECK(!net.Send(Shared::C2S_SLOT_LIST{"p1", "cain"}));

		const auto start = GetTickCount64();

		while (net.Get_Status() == CNetworkManager::STATUS::ONLINE && GetTickCount64() - start < 8500)
		{
			net.Tick();
			Sleep(1);
		}

		const auto duration = GetTickCount64() - start;
		CHECK(duration >= 5990 && duration < 8500 && net.Get_Status() == CNetworkManager::STATUS::FAILED);
		CHECK(!net.Is_WaitingForLogin() && !net.Get_Replication().Get_Slots() && !net.Get_Error().empty());
		std::printf("silent peer elapsed=%llu ms, checks=%u\n", duration, checks);

		return 0;
	}

	auto& ui = CUIInputRouter::Get();
	const UI_COMMAND low{UI_ACTION::SERVER_ROW, 1}, high{UI_ACTION::CONNECT, 0};
	ui.Register(low, {0, 0, 60, 60}, 1);
	ui.Register(high, {15, 15, 30, 30}, 4);
	ui.End_Frame();
	ui.Begin_Frame({20, 20}, true, true, false);
	CHECK(ui.Is_Hovered(high));
	ui.Register(low, {0, 0, 60, 60}, 1);
	ui.Register(high, {15, 15, 30, 30}, 4);
	ui.End_Frame();
	ui.Begin_Frame({20, 20}, true, false, true);
	CHECK(ui.Pop_Click() == high && !ui.Pop_Click());
	ui.Begin_Frame({20, 20}, false, true, true);
	CHECK(!ui.Pop_Click() && !ui.Has_PointerOwner());
	ui.Enable_Text(true);
	ui.On_Char(L'한');
	ui.On_Char(L'글');
	ui.On_Char(L'\b');
	ui.On_Char(L'국');
	CHECK(ui.Get_Text() == L"한국");
	ui.On_Char(L'\r');
	CHECK(ui.Take_Submit() && !ui.Take_Submit());
	ui.Reset();

	CKeyBindings keys;
	keys.Reset();

	const int before = keys.Get_Keys()[1];
	CHECK(keys.Try_Bind(0, before) && keys.Get_Keys()[0] == before && keys.Get_Keys()[1] == VK_LEFT);
	CHECK(!keys.Try_Bind(0, 'I'));
	CHECK(net.Connect("127.0.0.1", port) && Wait(0));
	CHECK(net.Send(Shared::C2S_SERVER_LIST{"p1"}) && Wait(1));
	CHECK(net.Send(Shared::C2S_SLOT_LIST{"p1", "cain"}) && Wait(2));
	CHECK(!net.Get_Replication().Get_Slots()->slots.front().created);

	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
	CHECK(SUCCEEDED(D3D11CreateDevice(
		nullptr,
		D3D_DRIVER_TYPE_WARP,
		nullptr,
		D3D11_CREATE_DEVICE_BGRA_SUPPORT,
		nullptr,
		0,
		D3D11_SDK_VERSION,
		&device,
		nullptr,
		&context)));

	// 접속과 슬롯 구성은 실제 구현을 부른다. 창을 열지 않고 원형·Layer 저장소와 WARP 장치만 준비한다.
	auto& game = CGameInstance::Get();
	Engine::CHeadlessClientFixture::Initialize(game);

	CWindowFlowFixture capture;
	CHECK(capture.Initialize(device, context) == 0);
	struct SHORTCUT_CASE
	{
		const char* phase;
		bool trial;
		bool practice;
		uint8_t job;
		std::array<const char*, 4> windows;
	};
	const SHORTCUT_CASE phases[] = {
		{"town", false, false, 0, {"inventory", "avatar", "tree", "menu"}},
		{"town", false, false, 1, {"inventory", "avatar", "tree", "menu"}},
		{"town", false, false, 2, {"inventory", "avatar", "tree", "menu"}},
		{"battle", false, false, 0, {"inventory", "avatar", "", "menu"}},
		{"battle", false, true, 0, {"inventory", "avatar", "tree", "menu"}},
		{"battle", false, true, 2, {"inventory", "avatar", "tree", "menu"}},
		{"battle", false, false, 2, {"inventory", "avatar", "", "menu"}},
		{"battle", true, true, 0, {"", "", "tree", "menu"}},
		{"battle", true, true, 1, {"", "", "tree", "menu"}},
		{"loading", true, true, 0, {"", "", "", "settings"}},
		{"queue", false, false, 0, {"inventory", "avatar", "", "settings"}},
		{"roomClear", false, false, 0, {"inventory", "avatar", "", "settings"}},
		{"defeat", false, false, 0, {"inventory", "avatar", "", "settings"}},
		{"victory", false, false, 0, {"inventory", "avatar", "", "settings"}}};
	const BYTE shortcuts[] = {DIK_I, DIK_U, DIK_K, DIK_ESCAPE};

	for (const auto& test : phases)
	{
		Shared::S2C_STATE snapshot{};
		snapshot.phase = test.phase;
		snapshot.trial = test.trial;
		snapshot.practice = test.practice;
		snapshot.job = test.job;

		for (size_t index = 0; index < std::size(shortcuts); ++index)
		{
			Engine::CHeadlessClientFixture::Key(game, shortcuts[index]);

			const char* key = Read_FieldWindowShortcut(snapshot);
			CHECK(std::string_view(key ? key : "") == test.windows[index]);
		}
	}

	Engine::CHeadlessClientFixture::Key(game, 0);
	CHECK(
		SUCCEEDED(game.Add_Prototype(0, L"Prototype_Component_VIBuffer_Rect", CVIBufferRect::Create(device, context))));
	CHECK(SUCCEEDED(game.Add_Prototype(
		0,
		L"Prototype_Component_Shader_VtxTex",
		CShader::Create(device, context, L"Shader_VtxTex", VTXTEX::Elements))));
	CHECK(SUCCEEDED(game.Add_Prototype(
		g_iStaticLevelIndex,
		L"Prototype_Component_Sprite",
		CSpriteAsset::Create_SpritePrototype(device, context))));
	CHECK(SUCCEEDED(game.Add_Prototype(0, L"Prototype_GameObject_BackGround", CBackGround::Create(device, context))));
	CHECK(SUCCEEDED(game.Add_Prototype(0, L"Prototype_GameObject_Text", CUIText::Create(device, context))));
	CHECK(SetEnvironmentVariableA("VOYAGE_TCP_PORT", argv[1]) && SetEnvironmentVariableA("VOYAGE_HOST", "127.0.0.1"));
	CHECK(SUCCEEDED(game.Add_Prototype(
		To_Index(LEVEL::LOBBY),
		L"Prototype_Texture_Lobby",
		CTexture::Create(device, context, L"Resource/UI/Lobby/ServerBackground.png", 1))));

	CLobbyScreen lobby;
	CHECK(SUCCEEDED(lobby.Initialize(device, context, To_Index(LEVEL::LOBBY))));

	auto lobbyFrame = [&](BYTE key)
	{
		Engine::CHeadlessClientFixture::Key(game, key);
		ui.Begin_Frame({}, false, false, false);
		lobby.Update(.016f);
		ui.End_Frame();
		Engine::CHeadlessClientFixture::Key(game, 0);
	};

	lobbyFrame(DIK_ESCAPE);
	lobbyFrame(DIK_RETURN);
	CHECK(!net.Is_WaitingForLogin());
	lobbyFrame(DIK_ESCAPE);
	CHECK(capture.Render_Lobby() == 0);
	lobbyFrame(DIK_RETURN);
	CHECK(Wait(0));
	lobbyFrame(0);
	CHECK(net.Is_WaitingForLogin() && Wait(2) && !net.Is_WaitingForLogin());

	CCharacterSelectScreen stage;
	CHECK(SUCCEEDED(stage.Initialize(device, context)));
	CHECK(stage.m_Profiles.size() == 25 && stage.m_Cards.size() == 50 && stage.m_PageTabs.size() == 12);

	CSlotViewport scroll;
	scroll.On_Wheel(-120, 25);
	scroll.Update(.18f);
	CHECK(scroll.Get_Position() == 1 && scroll.Get_Card(0).y == 591 && scroll.Get_Clip().h == 398);
	scroll.Go_ToRow(3, 25);
	scroll.Update(1);
	CHECK(scroll.First_VisibleRow() == 2);

	auto click = [&](float x, float y)
	{
		ui.Begin_Frame({x, y}, true, false, false);
		stage.Update(.016f);
		ui.End_Frame();
		ui.Begin_Frame({x, y}, true, true, false);
		stage.Update(.016f);
		ui.End_Frame();
		ui.Begin_Frame({x, y}, true, false, true);
		stage.Update(.016f);
		ui.End_Frame();
	};
	auto key = [&](BYTE scan)
	{
		Engine::CHeadlessClientFixture::Key(game, scan);
		ui.Begin_Frame({}, false, false, false);
		stage.Update(.016f);
		ui.End_Frame();
		Engine::CHeadlessClientFixture::Key(game, 0);
	};
	auto advance = [&](float elapsed)
	{
		ui.Begin_Frame({}, false, false, false);
		stage.Update(elapsed);
		ui.End_Frame();
	};

	// 서버의 빈 슬롯은 그대로 두고 목록에 표시할 카드만 세 직업의 한글·영문 표본으로 바꿔 본다.
	{
		auto original = stage.m_Cards;
		const char* names[]{"winter77", "가나다라마바사아자차", "winter773", "WWWWWWWWWW", "검성연습"};

		for (auto& card : stage.m_Cards)
		{
			if (static_cast<size_t>(card.index) >= std::size(names) || card.focus)
			{
				continue;
			}

			auto profile = stage.m_Profiles.at(card.index);
			profile.created = true;
			profile.job = static_cast<uint8_t>(card.index % 3);
			profile.name = names[card.index];
			card.parts.clear();
			CHECK(SUCCEEDED(stage.Ready_Card(card, profile)));
		}

		const auto members = stage.m_Members->text;
		stage.m_Members->text = L"5/25";
		stage.m_Viewport.Go_ToRow(0, 25);
		advance(.2f);
		ui.Begin_Frame({980.f, 502.f}, true, false, false);
		stage.Update(.016f);
		ui.End_Frame();
		CHECK(ui.Is_Hovered({UI_ACTION::SLOT, 5}));
		CHECK(capture.Render_Classes(L"character-slots.png") == 0);

		for (auto& card : stage.m_Cards)
		{
			for (auto& part : card.parts)
			{
				part.view->visible = false;
			}
		}

		stage.m_Cards = std::move(original);
		stage.m_Members->text = members;
		stage.m_Viewport.Reset();
		advance(.2f);
	}

	click(1220, 23);
	CHECK(stage.m_Settings.Is_Open());
	click(932, 255);
	CHECK(capture.Render_Classes(L"settings-resolutions.png") == 0);
	key(DIK_ESCAPE);
	CHECK(stage.m_Settings.Is_Open());
	click(349, 676);
	click(554, 150);
	CHECK(CClientSettings::Get().Get_Binding() == 0);
	key(DIK_ESCAPE);
	CHECK(stage.m_Settings.Is_Open() && CClientSettings::Get().Get_Binding() < 0);
	key(DIK_ESCAPE);
	CHECK(stage.m_Settings.Is_Open());
	key(DIK_ESCAPE);
	CHECK(!stage.m_Settings.Is_Open());
	key(DIK_ESCAPE);
	CHECK(stage.m_Settings.Is_Open());
	click(980, 38);
	CHECK(!stage.m_Settings.Is_Open());
	key(DIK_SPACE);
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::CLASSES);
	CHECK(std::count_if(stage.m_Items.begin(), stage.m_Items.end(), [](const auto& item)
	{
		return item.page == CCharacterSelectScreen::PAGE::CLASSES && item.view->visible && item.view->text == L"추천";
	}) == 2);
	CHECK(capture.Render_Classes(L"classes-knight.png") == 0);
	key(DIK_RETURN);
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::ADVANCEMENT);
	CHECK(!stage.m_Slide.empty() && stage.m_Preview->rect.x > 1280.f);

	// 24F에는 패널이 아직 화면 밖이다. 30F에서 캔버스 진입을 확인한다.
	advance(.5f);

	const auto panelX = stage.m_Preview->rect.x;
	CHECK(panelX > 775.f && panelX < 1280.f);
	key(DIK_RETURN);
	CHECK(!stage.m_Waiting && stage.m_Preview->rect.x < panelX);
	advance(.16f);

	// 그림은 40프레임, 영상과 버튼은 46프레임에 정착한다.
	bool artSettled = false;

	for (const auto& part : stage.m_Slide)
	{
		if (part.bPortrait && part.ePage == CCharacterSelectScreen::PAGE::ADVANCEMENT)
		{
			artSettled = part.pView->rect.x == part.fX;
		}
	}

	CHECK(artSettled && stage.m_Preview->rect.x > 775.f);
	CHECK(capture.Render_Classes(L"advancement-slide.png") == 0);
	advance(.11f);
	CHECK(stage.m_Slide.empty() && stage.m_Preview->rect.x == 775.f);

	// 새 전직마다 다른 첫 프레임을 기다린다. 확대는 같은 SRV를 쓰며 뒤의 생성 버튼을 누르지 않는다.
	ComPtr<ID3D11ShaderResourceView> previousPreview;
	const auto checkPreview = [&](int portraits, bool closeByClick, const wchar_t* file = nullptr)
	{
		const auto until = GetTickCount64() + 4500;

		while (!stage.m_Preview->movieView && stage.m_Movie.Has_LocalSource() && GetTickCount64() < until)
		{
			net.Tick();
			advance(1.f / 60.f);
			Sleep(3);
		}

		CHECK(stage.m_Preview->visible && stage.m_ZoomIcon->visible && stage.m_Preview->movieView);
		CHECK(!stage.m_PreviewNotice->visible && stage.m_Preview->movieView.Get() != previousPreview.Get());
		previousPreview = stage.m_Preview->movieView;

		const auto faces = std::count_if(
			stage.m_Items.begin(),
			stage.m_Items.end(),
			[](const auto& item)
			{
				const auto& view = *item.view;

				return view.visible && view.rect.y == 52.f && view.rect.w == 76.f && view.uv.z > 0 && view.uv.z < 1;
			});

		CHECK(faces == portraits);
		click(1049, 379);
		CHECK(
			stage.m_bPreviewZoom && stage.m_ZoomMovie->visible &&
			stage.m_ZoomMovie->movieView.Get() == stage.m_Preview->movieView.Get());

		if (file)
		{
			CHECK(capture.Render_Classes(file) == 0);
		}

		if (closeByClick)
		{
			click(925, 677);
		}
		else
		{
			key(DIK_ESCAPE);
		}

		CHECK(
			!stage.m_bPreviewZoom && !stage.m_ZoomMovie->movieView && !stage.m_Waiting &&
			stage.m_Page == CCharacterSelectScreen::PAGE::ADVANCEMENT && !CCharacterSelection::Get().createAfterTrial);

		return 0;
	};

	CHECK(checkPreview(3, false, L"advancement-breaker-zoom.png") == 0);
	CHECK(capture.Render_Classes(L"advancement-breaker.png") == 0);

	for (int tier = 0; tier < 2; ++tier)
	{
		click(831.f + 87.f * tier, 92);
		CHECK(stage.m_Tier == tier && stage.m_iPreviewJob == 0 && checkPreview(3, true) == 0);
	}

	key(DIK_ESCAPE);
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::CLASSES);
	click(130, 66);
	CHECK(CCharacterSelection::Get().job == 1);
	CHECK(capture.Render_Classes(L"classes-sword.png") == 0);
	click(306, 660);
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::ADVANCEMENT);
	click(925, 677);
	CHECK(!stage.m_Slide.empty() && !stage.m_Waiting && !CCharacterSelection::Get().createAfterTrial);

	for (int frame = 0; frame < 48; ++frame)
	{
		advance(1.f / 60.f);
	}

	CHECK(stage.m_Slide.empty());
	CHECK(checkPreview(5, true, L"advancement-weapon-zoom.png") == 0);
	CHECK(capture.Render_Classes(L"advancement-weapon.png") == 0);
	click(760, 500);
	CHECK(stage.m_Tier == 0 && capture.Render_Classes(L"advancement-weapon-50.png") == 0);
	click(922, 500);
	CHECK(stage.m_Tier == 1 && capture.Render_Classes(L"advancement-weapon-75.png") == 0);

	// 미지원 탭을 미리 보더라도 마지막 서버 직업으로 잘못 체험·생성하지 않는다.
	for (int i = 0; i < 3; ++i)
	{
		click(830.f + 87.f * i, 92);
		CHECK(stage.m_iPreviewJob == 3 + i && stage.m_Tier == 2);
		CHECK(checkPreview(5, false) == 0);
		key(DIK_RETURN);
		click(925, 677);
		CHECK(CCharacterSelection::Get().job == 1 && !stage.m_Waiting && !CCharacterSelection::Get().createAfterTrial);
	}

	click(1091, 91);
	CHECK(CCharacterSelection::Get().job == 2);
	CHECK(checkPreview(5, true) == 0);
	previousPreview.Reset();
	CHECK(capture.Render_Classes(L"advancement-ghost.png") == 0);
	click(1200, 24);
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::CLASSES);
	click(390, 320);
	CHECK(CCharacterSelection::Get().job == 0);
	click(306, 660);
	advance(1.f);
	click(730, 505);
	CHECK(stage.m_Tier == 0);
	click(925, 677);
	CHECK(stage.m_Waiting && CCharacterSelection::Get().createAfterTrial && Wait(3));
	key(DIK_ESCAPE);
	CHECK(stage.m_Waiting && stage.m_Page == CCharacterSelectScreen::PAGE::ADVANCEMENT);

	// 빈 메모리 DB의 실제 훈련장이다. 쿨타임과 전 시전이 끝난 시점부터 다른 위상에서 여덟 번 보낸다.
	// 키보드 스캔이나 화면 표시 시간을 포함하지 않는 송신 → 서버 시전 상태 수신 구간이다.
	for (int attempt = 0; attempt < 8; ++attempt)
	{
		const auto& rep = net.Get_Replication();
		const auto until = GetTickCount64() + 3500;

		for (;;)
		{
			net.Tick();

			const auto* idle = rep.Get_State();
			CHECK(idle && idle->trial && idle->phase == "battle" && !idle->cooldowns.empty());

			if (idle->casts.empty() && !idle->cooldowns.front())
			{
				break;
			}

			CHECK(GetTickCount64() < until);
			Sleep(2);
		}

		Sleep((attempt * 13) % 50);

		const auto started = std::chrono::steady_clock::now();
		CHECK(net.Send(Shared::C2S_ATTACK{0}));
		net.Flush_Input();

		do
		{
			Sleep(1);
			net.Tick();
			CHECK(rep.Get_State() && GetTickCount64() < until);
		} while (rep.Get_State()->casts.empty());

		const auto& cast = rep.Get_State()->casts.front();
		CHECK(cast.id == rep.Get_State()->me && cast.skill == 0 && cast.total == 8);
		CHECK(cast.left == cast.total);

		const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - started;
		std::printf("Input to first authoritative cast %d = %.2f ms\n", attempt, elapsed.count());
	}

	{
		// 생성 버튼이 예약한 이름 입력은 캡처 직후 서버의 실제 생성 단계에 돌려준다.
		auto& selection = CCharacterSelection::Get();
		CHECK(selection.createAfterTrial);
		selection.createAfterTrial = false;
		capture.Clear_Training();

		auto training = CLevelTraining::Create(device, context);
		CHECK(training && SUCCEEDED(training->Initialize()));
		training->Update_Priority(0.f);
		CHECK(capture.Check_Practice(*training, *net.Get_Replication().Get_State()) == 0);
		selection.createAfterTrial = true;
	}

	// 인벤토리가 필드의 아이템 목록을 빌리므로 실제 레벨과 같은 순서로 자원을 준비한다.
	CFieldKeyFixture keyField(device, context);
	CHECK(SUCCEEDED(keyField.Initialize()));
	CHECK(!keyField.Dispatch(DIK_I) && !keyField.Dispatch(DIK_U) && keyField.Window().empty());
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Window() == "menu");
	keyField.Open_UIWindow({});
	stage.Show_Authenticated(*net.Get_Replication().Get_State());
	CHECK(ui.Accepts_Text() && stage.m_Page == CCharacterSelectScreen::PAGE::TRIAL);
	ui.On_Char(L'가');
	ui.On_Char(L'나');
	ui.On_Char(L'다');
	ui.On_Char(L'\r');
	stage.Update(.016f);
	CHECK(Wait(4));
	stage.Show_Authenticated(*net.Get_Replication().Get_State());
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::TOWN && !ui.Accepts_Text());
	CPlayerController::Get().Select_Profile(1);
	CHECK(keyField.Dispatch(DIK_K) && keyField.Window() == "tree");

	const auto beforeSkills = CVIBuffer::Get_Statistics();
	CHECK(capture.Render(keyField, L"스킬 트리", L"skills.png") == 0);

	const auto afterSkills = CVIBuffer::Get_Statistics();
	CHECK(afterSkills.iDraws > beforeSkills.iDraws);
	CHECK(afterSkills.iVertices - beforeSkills.iVertices == 4 * (afterSkills.iDraws - beforeSkills.iDraws));
	std::printf(
		"skills VI buffer draws=%llu vertices=%llu\n",
		afterSkills.iDraws - beforeSkills.iDraws,
		afterSkills.iVertices - beforeSkills.iVertices);
	CHECK(keyField.Dispatch(DIK_K) && keyField.Window().empty());
	CHECK(keyField.Dispatch(DIK_I) && keyField.Window() == "inventory");
	CHECK(capture.Render(keyField, L"사용", L"inventory.png") == 0);
	CHECK(capture.Check_WeaponBag(keyField) == 0);
	CHECK(capture.Check_WeaponRightClick(keyField) == 0);
	CHECK(keyField.Dispatch(DIK_U) && keyField.Window() == "avatar");
	CHECK(capture.Render(keyField, L"아바타 인벤토리", L"bag-avatar.png") == 0);
	CHECK(keyField.Dispatch(DIK_U) && keyField.Window().empty());
	CHECK(keyField.Dispatch(DIK_M));
	CHECK(capture.Render(keyField, L"장비 점수", L"my-info.png") == 0);
	CHECK(keyField.Dispatch(DIK_M) && keyField.Window().empty());
	CHECK(keyField.Dispatch(DIK_B));
	CHECK(capture.Render(keyField, L"장착 아이템", L"auction.png") == 0);
	keyField.Open_UIWindow("shop-magic");
	CHECK(capture.Render(keyField, L"구입", L"npc-shop.png") == 0);
	CHECK(capture.Check_Shop(keyField) == 0);
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Window().empty());
	net.Close();

	// 캐릭터를 생성하지 않고 두 빈 슬롯의 실제 체험 스냅샷으로 조회 전용 K를 연다.
	std::array<Shared::S2C_STATE, 2> swordTrials{};

	for (uint8_t job = 1; job <= 2; ++job)
	{
		CHECK(net.Connect("127.0.0.1", port) && Wait(0));

		// 생성이 아닌 체험 버튼도 같은 전환을 거치며 이름 입력 예약을 남기지 않는다.
		const auto selection = CCharacterSelection::Get();
		auto& chosen = CCharacterSelection::Get();
		chosen.account = job == 1 ? "p2" : "p3";
		chosen.slot = job;
		chosen.job = job;
		stage.Change_Page(CCharacterSelectScreen::PAGE::CLASSES);
		key(DIK_RETURN);
		advance(.8f);
		click(914, 421);
		CHECK(stage.m_Waiting && !chosen.createAfterTrial && Wait(3));
		stage.Show_Authenticated(*net.Get_Replication().Get_State());
		CHECK(!ui.Accepts_Text());
		chosen = selection;
		CHECK(net.Get_Replication().Get_State()->job == job);
		swordTrials[job - 1] = *net.Get_Replication().Get_State();

		{
			capture.Clear_Training();

			auto training = CLevelTraining::Create(device, context);
			CHECK(training && SUCCEEDED(training->Initialize()));
			training->Update_Priority(0.f);

			if (job == 1)
			{
				Sleep(240);
				CHECK(capture.Render(*training, L"깨달음의 시간", L"trial-portrait.png") == 0);
			}

			CHECK(capture.Check_Practice(*training, swordTrials[job - 1]) == 0);
		}

		const auto& Loan = net.Get_Replication().Get_State()->profile;
		CHECK(Loan.weapon == (job == 1 ? "epic_beam" : "epic_katana"));
		CHECK(Loan.items.size() == 1 && Loan.items.front().enhancement == 12);
		CHECK(keyField.Dispatch(DIK_K) && keyField.Window() == "tree");
		CHECK(
			capture.Render(
				keyField,
				job == 1 ? L"웨펀마스터" : L"검귀",
				job == 1 ? L"weaponmaster.png" : L"ghostblade.png") == 0);
		CHECK(keyField.Dispatch(DIK_K) && keyField.Window().empty());
		net.Close();
	}

	CHECK(net.Connect("127.0.0.1", port) && Wait(0));
	CHECK(net.Send(Shared::C2S_LOGIN{"p1", "cain", 0}) && Wait(4));
	CHECK(net.Get_Replication().Get_State()->phase == "town");

	// 같은 P가 창 밖에서는 결투장, 월드맵 안에서는 미궁 조회로 전달된다.
	CHECK(keyField.Dispatch(DIK_P) && keyField.Window() == "duel");
	CHECK(capture.Render(keyField, L"결투장", L"duel.png") == 0);
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Window().empty());
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Window() == "menu");
	CHECK(capture.Render(keyField, L"월드맵", L"menu.png") == 0);
	CHECK(capture.Select_Channel(keyField) == 0);
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Window().empty());
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Window() == "menu");
	CHECK(capture.Select_Map(keyField) == 0);
	CHECK(keyField.Dispatch(DIK_RETURN) && keyField.Window() == "worldmap");
	CHECK(capture.Render(keyField, L"선택한 지역으로 이동하시겠습니까?", L"venus-prompt.png") == 0);
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Window() == "worldmap");
	CHECK(keyField.Dispatch(DIK_N) && keyField.Window().empty());
	CHECK(keyField.Dispatch(DIK_N) && keyField.Window() == "worldmap");
	CHECK(capture.Render(keyField, L"월드맵(N)", L"worldmap.png") == 0);

	// 서버 측 완료비트는 실제 피어에서 받는다. 그림 전환과 이동도 제품의 입력 경로를 이용한다.
	CHECK(keyField.Dispatch(DIK_P) && keyField.Window() == "worldmap");
	CHECK(capture.Render(keyField, L"채널선택", L"paradox-channel.png") == 0);
	CHECK(keyField.Dispatch(DIK_RETURN));
	CHECK(capture.Render(keyField, L"몰락의 다리", L"paradox-bridge.png") == 0);
	CHECK(capture.Check_Bridge(keyField, swordTrials) == 0);

	for (int i = 0; i < 24; ++i)
	{
		Sleep(100);
		CHECK(keyField.Dispatch(DIK_LEFT));
		net.Tick();
	}

	CHECK(capture.At_Portal(keyField) && Wait(5));
	const auto goldBefore = net.Get_Replication().Get_State()->profile.gold;
	CHECK(goldBefore >= 1);

	if (vanitas)
	{
		CHECK(net.Get_Replication().Get_State()->paradox->cleared == Shared::PARADOX_PROGRESS(15, true, 0));
		CHECK(capture.Render(keyField, L"역설의 미궁 : 제 2구역", L"area-live.png") == 0);
		CHECK(keyField.Dispatch(DIK_1));
		CHECK(capture.Render(keyField, L"흐릿한 경계", L"gate-live.png") == 0);
		CHECK(keyField.Dispatch(DIK_RETURN) && keyField.Window() == "worldmap");
		CHECK(capture.Render(keyField, L"골드 x1을 소모해서 입장하시겠습니까?", L"gate-live-prompt.png") == 0);
		CHECK(keyField.Dispatch(DIK_RETURN) && keyField.Window().empty());
		CHECK(capture.Enter_Dungeon(device, context, 7) == 0);
		CHECK(net.Get_Replication().Get_State()->profile.gold == goldBefore - 1);
		CHECK(capture.Check_Vanitas() == 0);
		net.Close();

		return 0;
	}

	CHECK(net.Get_Replication().Get_State()->paradox->cleared == 0);
	CHECK(capture.Render(keyField, L"역설의 미궁 : 제 1구역", L"area-1.png") == 0);
	CHECK(keyField.Dispatch(DIK_DOWN));
	Sleep(244);
	CHECK(capture.Render(keyField, L"역설의 미궁 : 제 1구역", L"mist.png") == 0);
	CHECK(keyField.Dispatch(DIK_RETURN) && keyField.Window() == "worldmap");
	Sleep(1000);
	CHECK(capture.Render(keyField, L"역설의 미궁 : 제 2구역", L"area-2.png") == 0);
	CHECK(capture.Preview_Area(keyField) == 0);
	CHECK(keyField.Dispatch(DIK_2));
	CHECK(capture.Render(keyField, L"스러지는 플로리안", L"paradox-6.png", 6) == 0);
	CHECK(keyField.Dispatch(DIK_RETURN) && keyField.Window() == "worldmap");
	CHECK(capture.Render(keyField, L"골드 x1을 소모해서 입장하시겠습니까?", L"paradox-6-prompt.png") == 0);
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Window() == "worldmap");
	CHECK(capture.Render(keyField, L"스러지는 플로리안", L"paradox-6-cancel.png", 6) == 0);
	net.Tick();
	CHECK(net.Get_Replication().Get_State()->phase == "town" && net.Get_Replication().Get_State()->profile.gold == goldBefore);
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Dispatch(DIK_3));
	CHECK(capture.Render(keyField, L"디소 & 난티아 → 난티아", L"paradox-7.png", 7) == 0);
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Dispatch(DIK_1));
	CHECK(capture.Render(keyField, L"정예 바니타스 대원", L"paradox-5.png", 5) == 0);
	CHECK(keyField.Dispatch(DIK_ESCAPE) && keyField.Dispatch(DIK_PRIOR));
	Sleep(1270);
	CHECK(capture.Render(keyField, L"역설의 미궁 : 제 1구역", L"area-back.png") == 0);
	CHECK(keyField.Dispatch(DIK_1));
	CHECK(capture.Render(keyField, L"입장 비용", L"paradox-1.png", 1) == 0);
	CHECK(keyField.Dispatch(DIK_RETURN) && keyField.Window() == "worldmap");
	CHECK(capture.Render(keyField, L"골드 x1을 소모해서 입장하시겠습니까?", L"paradox-1-prompt.png") == 0);
	CHECK(net.Get_Replication().Get_State()->profile.gold == goldBefore);
	CHECK(keyField.Dispatch(DIK_RETURN) && keyField.Window().empty());
	CHECK(capture.Enter_Dungeon(device, context, 6) == 0);

	const auto* entry = net.Get_Replication().Get_State();
	CHECK(entry->map == "ruins" && entry->players.size() == 1 && entry->paradox->cleared == 0);
	CHECK(entry->profile.gold == goldBefore - 1);
	CHECK(entry->paradox->ticksLeft > 0 && entry->paradox->ticksLeft <= Shared::PARADOX_TICKS);
	std::printf(
		"PASS K, P duel, channel, bridge, mist, cancel, skip, free retry, gate 1 battle (-1 gold). Gate=%u, ticks=%u\n",
		unsigned(entry->paradox->gate),
		unsigned(entry->paradox->ticksLeft));
	CHECK(capture.Check_Dungeon(swordTrials) == 0);
	net.Close();

	auto shader = CShader::Create(device, context, L"Shader_VtxTex", VTXTEX::Elements);
	auto tex = CTexture::Create(device, context, L"Resource/UI/Lobby/ServerConnect.png", 1);
	auto rect = CVIBufferRect::Create(device, context);
	auto trans = CTransform::Create(device, context);
	CHECK(shader && tex && rect && trans);

	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = 340;
	desc.Height = 94;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET;

	ComPtr<ID3D11Texture2D> output, read;
	ComPtr<ID3D11RenderTargetView> rtv;
	CHECK(
		SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &output)) &&
		SUCCEEDED(device->CreateRenderTargetView(output.Get(), nullptr, &rtv)));
	context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);

	D3D11_VIEWPORT vp{0, 0, 340, 94, 0, 1};
	context->RSSetViewports(1, &vp);

	const float black[4]{};
	context->ClearRenderTargetView(rtv.Get(), black);

	float4x4_t view, projection;
	XMStoreFloat4x4(&view, XMMatrixIdentity());
	XMStoreFloat4x4(&projection, XMMatrixOrthographicLH(340, 94, 0, 1));
	trans->Scale(340, 94, 1);

	const float4_t white{1, 1, 1, 1}, uv{0, 0, 1, 1};
	CHECK(
		SUCCEEDED(trans->Bind_ShaderResource(shader.get(), "g_WorldMatrix")) &&
		SUCCEEDED(shader->Bind_Matrix("g_ViewMatrix", &view)) &&
		SUCCEEDED(shader->Bind_Matrix("g_ProjMatrix", &projection)) &&
		SUCCEEDED(shader->Bind_Vector("g_vColor", &white)) && SUCCEEDED(shader->Bind_Vector("g_vUVRect", &uv)) &&
		SUCCEEDED(tex->Bind_ShaderResource(shader.get(), "g_Texture", 0)) && SUCCEEDED(rect->Bind_Resources()) &&
		SUCCEEDED(shader->Begin(To_Index(VTXTEX_PASS::ALPHA_BLEND))) && SUCCEEDED(rect->Render()));
	desc.BindFlags = 0;
	desc.Usage = D3D11_USAGE_STAGING;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &read)));
	context->CopyResource(read.Get(), output.Get());

	D3D11_MAPPED_SUBRESOURCE mapped{};
	CHECK(SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped)));

	const auto* pixel = static_cast<const BYTE*>(mapped.pData) + 47 * mapped.RowPitch + 170 * 4;
	std::printf("button center RGBA=%u,%u,%u,%u\n", pixel[0], pixel[1], pixel[2], pixel[3]);
	CHECK(pixel[0] == 28 && pixel[1] == 46 && pixel[2] == 83 && pixel[3] == 255);
	context->Unmap(read.Get(), 0);
	game.Release_Engine();
	CoUninitialize();
	std::printf("checks=%u\n", checks);

	return 0;
}

NS_END

// verify.py가 만든 빈 작업 폴더에서만 저장을 검사한다. 게임 창과 입력 장치는 사용하지 않는다.
static int Check_WindowSizes()
{
	unsigned checks{};
	CHECK(std::filesystem::is_empty(std::filesystem::current_path()));
	CHECK(SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2));
	CPlayerController::Get().Select_Profile(4);

	auto& settings = CClientSettings::Get();
	auto readProfile = []()
	{
		std::ifstream input("Save/Window-p4.json");

		return input ? json::parse(input, nullptr, false) : json{};
	};

	g_hInstance = GetModuleHandleW(nullptr);

	WNDCLASSW wc{};
	wc.hInstance = g_hInstance;
	wc.lpfnWndProc = DefWindowProcW;
	wc.lpszClassName = L"DNFWindowPresetTest";
	CHECK(RegisterClassW(&wc));

	std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)> window(nullptr, DestroyWindow);
	auto create = [&](DWORD style, const RECT& frame)
	{
		window.reset(CreateWindowExW(
			0,
			wc.lpszClassName,
			L"",
			style,
			frame.left,
			frame.top,
			frame.right - frame.left,
			frame.bottom - frame.top,
			nullptr,
			nullptr,
			g_hInstance,
			nullptr));
		g_hWnd = window.get();

		return g_hWnd && !IsWindowVisible(g_hWnd);
	};

	CHECK(create(WS_OVERLAPPEDWINDOW, {0, 0, 480, 320}));

	MONITORINFO monitor{sizeof(monitor)};
	CHECK(GetMonitorInfoW(MonitorFromWindow(g_hWnd, MONITOR_DEFAULTTONEAREST), &monitor));

	const UINT dpi = GetDpiForWindow(g_hWnd);
	RECT border{};
	CHECK(AdjustWindowRectExForDpi(&border, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi));

	const LONG maxWidth = monitor.rcWork.right - monitor.rcWork.left - (border.right - border.left);
	const LONG maxHeight = monitor.rcWork.bottom - monitor.rcWork.top - (border.bottom - border.top);

	auto native = [&](const WINDOW_PRESET& preset)
	{
		return preset.width == monitor.rcMonitor.right - monitor.rcMonitor.left &&
			   preset.height == monitor.rcMonitor.bottom - monitor.rcMonitor.top;
	};
	auto matches = [&](int index)
	{
		RECT client{}, frame{};

		if (IsWindowVisible(g_hWnd) || !GetClientRect(g_hWnd, &client) || !GetWindowRect(g_hWnd, &frame) ||
			(g_WindowPresets[index].width && settings.Current_WindowSize() != index))
		{
			return false;
		}

		const auto& preset = g_WindowPresets[index];
		const bool popup = (GetWindowLongPtrW(g_hWnd, GWL_STYLE) & WS_POPUP) != 0;

		if (!preset.width || native(preset))
		{
			return popup && EqualRect(&frame, &monitor.rcMonitor);
		}

		const bool borderless = preset.width > maxWidth || preset.height > maxHeight;

		return popup == borderless && client.right == preset.width && client.bottom == preset.height &&
			   frame.left >= monitor.rcWork.left && frame.top >= monitor.rcWork.top &&
			   frame.right <= monitor.rcWork.right && frame.bottom <= monitor.rcWork.bottom;
	};

	// 모든 해상도와 전체 화면을 왕복한다. 저장값은 창의 테두리를 제외한 픽셀 또는 전체 화면의 0×0이다.
	const int count = static_cast<int>(std::size(g_WindowPresets));
	CHECK(count > 4 && !g_WindowPresets[4].width && !g_WindowPresets[4].height);

	int applied{};
	CHECK(std::size(g_DisplayChoices) == 3);
	CHECK(g_WindowPresets[g_DisplayChoices[0]].width == 1600 && g_WindowPresets[g_DisplayChoices[0]].height == 900);
	CHECK(g_WindowPresets[g_DisplayChoices[1]].width == 1920 && g_WindowPresets[g_DisplayChoices[1]].height == 1080);
	CHECK(g_WindowPresets[g_DisplayChoices[2]].width == 2560 && g_WindowPresets[g_DisplayChoices[2]].height == 1600);

	// 저장 버튼에 도달하기 전에는 실제 창과 디스크를 바꾸지 않는다.
	CSettingsPanel panel;
	CHECK(SUCCEEDED(panel.Initialize()));

	const auto click = [&](UI_COMMAND command)
	{
		for (const auto& entry : panel.Get_Buttons())
		{
			if (entry.Command == command && panel.Is_Active(entry))
			{
				const bool handled = panel.Command(command);
				panel.Update(std::nullopt);

				return handled;
			}
		}

		return false;
	};

	for (const int index : g_DisplayChoices)
	{
		if (!settings.Can_ApplyWindowSize(index))
		{
			continue;
		}

		const int original = settings.Current_WindowSize();
		const auto saved = readProfile();

		for (const auto action : {CSettingsPanel::CANCEL, CSettingsPanel::SAVE})
		{
			panel.Open();
			CHECK(click({UI_ACTION::SETTINGS_OPTION, CSettingsPanel::EXPAND}));
			CHECK(click({UI_ACTION::SETTINGS_WINDOW_SIZE, index}));
			CHECK(settings.Current_WindowSize() == original && readProfile() == saved);
			CHECK(click({UI_ACTION::SETTINGS_OPTION, action}));
		}

		CHECK(matches(index));
		CHECK(
			readProfile().at("width") == g_WindowPresets[index].width &&
			readProfile().at("height") == g_WindowPresets[index].height);
		panel.Close();
	}

	for (int index = 0; index < count; ++index)
	{
		const auto& preset = g_WindowPresets[index];
		const bool fits = !preset.width || native(preset) ||
						  (preset.width <= monitor.rcWork.right - monitor.rcWork.left &&
						   preset.height <= monitor.rcWork.bottom - monitor.rcWork.top);

		CHECK(settings.Can_ApplyWindowSize(index) == fits);

		const auto before = readProfile();
		const int previous = settings.Current_WindowSize();
		std::wstring status;
		CHECK(settings.Try_ApplyWindowSize(index, status) == fits);

		if (!fits)
		{
			CHECK(!status.empty() && settings.Current_WindowSize() == previous && readProfile() == before);
			continue;
		}

		CHECK(matches(index));

		const auto saved = readProfile();
		CHECK(saved.at("width") == preset.width && saved.at("height") == preset.height);

		DWORD style = WS_OVERLAPPEDWINDOW;
		RECT frame = monitor.rcWork;
		CHECK(settings.Load_WindowSize(monitor, style, frame, dpi));
		CHECK(create(style, frame) && matches(index));

		if (preset.width)
		{
			// 다른 DPI의 큰 작업 영역을 가정해 안쪽 픽셀은 고정되고 테두리만 달라지는지 확인한다.
			const UINT otherDpi = dpi == 96 ? 144 : 96;
			MONITORINFO other{sizeof(other), {-4096, 0, 0, 2304}, {-4096, 0, 0, 2240}};
			RECT expected{0, 0, preset.width, preset.height};
			CHECK(AdjustWindowRectExForDpi(&expected, WS_OVERLAPPEDWINDOW, FALSE, 0, otherDpi));
			CHECK(settings.Fit_SelectedWindowSize(other, otherDpi, frame));
			CHECK(
				frame.right - frame.left == expected.right - expected.left &&
				frame.bottom - frame.top == expected.bottom - expected.top && frame.right <= 0);

			if (preset.width == 1920 && preset.height == 1080)
			{
				MONITORINFO external{sizeof(external), {-1920, 0, 0, 1200}, {-1920, 0, 0, 1160}};
				CHECK(settings.Fit_SelectedWindowSize(external, 96, frame, &style));
				CHECK(style == WS_POPUP && frame.left == -1920 && frame.top == 40 && frame.bottom == 1120);
			}
		}

		++applied;
	}

	// 다른 프로필의 저장 경로가 디렉터리이면 파일 교체가 실패해야 한다.
	const auto saved = readProfile();
	const int previous = settings.Current_WindowSize();
	RECT before{}, after{};
	CHECK(GetWindowRect(g_hWnd, &before));
	CPlayerController::Get().Select_Profile(3);
	CHECK(std::filesystem::create_directory("Save/Window-p3.json"));

	std::wstring status;
	CHECK(!settings.Try_ApplyWindowSize(4, status) && !status.empty() && readProfile() == saved);
	CHECK(GetWindowRect(g_hWnd, &after) && EqualRect(&before, &after) && matches(previous));
	std::printf("PASS window presets: %d/%d applied and restored, %u DPI, save failure checked\n", applied, count, dpi);

	return 0;
}

int main(int argc, char** argv)
{
	if (argc == 2 && std::string_view(argv[1]) == "--window-sizes")
	{
		return Check_WindowSizes();
	}

	return Client::CHeadlessClientFixture::Run(argc, argv);
}
