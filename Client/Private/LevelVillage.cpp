#include "PotionQuick.h"
#include "LevelCombat.h"
#include "LevelVillage.h"
#include "LevelDungeon.h"
#include "UIWorldMap.h"
#include "ChatCommand.h"
#include "CharacterSelection.h"
#include "GameInstance.h"
#include <dinput.h>

NS_BEGIN(Client)

static constexpr Engine::float4_t Gold{.95f, .77f, .40f, 1}, Paper{.95f, .94f, .87f, 1}, Ink{.12f, .10f, .08f, 1};

CLevelVillage::CLevelVillage(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CLevelWorld(pDevice, pContext, LEVEL::VILLAGE)
{
}

// 별도 채팅창을 모니터 옆에 펼칠 수 없는 경우에도 게임 화면에 서버가 승인한 대화가 남는다.
// 몰락의 다리는 로컬 대기 장면이므로 채팅 상대는 접속 중인 마을의 실제 서버와 채널로 표시한다.
void CLevelWorld::Draw_TownChat(const Shared::S2C_STATE& State)
{
	const auto& Replication = IGameSession::Get().Get_Replication();

	const auto* pSlots = Replication.Get_Slots();
	const string strServer = pSlots ? pSlots->server : string{};
	const auto strName = CCharacterSelection::Get_ServerName(strServer);
	const bool_t bBridge = UIWindow_Open();

	// 베누스의 왼쪽은 위쪽 파티 목록과 아래쪽 테아스 사이를 쓴다.
	const f32_t y = bBridge ? 504.f : (State.venus.lobby || State.venus.harborLobby) ? 190.f : 549.f;
	constexpr int iLayer = 15000;
	constexpr auto Left = Engine::TEXT_ALIGN::LEFT;
	auto& Input = CUIInputRouter::Get();

	const bool_t bShow = Input.Shows_ChatPreview();

	if (bShow)
	{
		Fill({9, y, 350, 96}, {.032f, .056f, .082f, .79f}, iLayer);
		Fill({9, y, 350, 26}, {.10f, .15f, .20f, .96f}, iLayer + 1);

		const wstring strRoom = State.venus.harborLobby ? L"항구" : State.venus.lobby ? L"베누스 대기실" : L"마을";

		Queue_CanvasLabel(iLayer + 2, {20, y + 4}, L"일반 채팅   ·   " + strName + L"  " + strRoom +
						  L"  CH." + to_wstring(State.channel), 14, Gold, Left);

		const auto& Messages = Replication.Get_ChatMessages();
		int iVisible{};

		for (auto It = Messages.rbegin(); It != Messages.rend() && iVisible < 3; ++It)
		{
			if (It->map != State.map || Shared::Read_ChatCommand(It->text).eScope != Shared::CHAT_SCOPE::ROOM)
			{
				continue;
			}

			wstring strLine = CSpriteAsset::To_Wide("[" + It->sender + "]  " + It->text);

			if (strLine.size() > 22)
			{
				// 줄임표는 미리 보기에만 적용한다. 전체 기록과 한글 입력은 채팅창이 소유한다.
				strLine.resize(IS_HIGH_SURROGATE(strLine[20]) ? 20 : 21);
				strLine += L"…";
			}

			constexpr Engine::float4_t Mine{.56f, .87f, 1.f, 1.f};

			Queue_CanvasLabel(iLayer + 2, {20, y + 72.f - 21.f * iVisible}, move(strLine), 14,
							  It->sender == State.profile.name ? Mine : Paper, Left);
			++iVisible;
		}

		if (!iVisible)
		{
			Queue_CanvasLabel(iLayer + 2, {20, y + 37}, L"같은 서버와 채널의 모험가에게 인사해 보세요.", 14, Paper, Left);
			Queue_CanvasLabel(iLayer + 2, {20, y + 61}, L"Enter로 대화    ·    /tr 캐릭터명으로 교환 요청", 13, Gold, Left);
		}

		Input.Register({UI_ACTION::ROOM_CHAT}, {9, y, 350, 96}, iLayer + 2);
	}

	// 마을에서는 보이는 대화 미리보기만 클릭을 받는다. 단독 입력 버튼은 몰락의 다리에서만 쓴다.
	if (!bBridge)
	{
		return;
	}

	const Engine::SPRITE_RECT InputBar{9, y + 97, 350, 30};
	const auto Mouse = Engine::CGameInstance::Get().Get_MouseCanvasPos();

	const UI_RECT Area{InputBar.x, InputBar.y, InputBar.w, InputBar.h};

	Fill(InputBar, Area.Contains(Mouse) ? Engine::float4_t{.19f, .29f, .38f, 1.f} :
		 Engine::float4_t{.075f, .12f, .17f, .97f}, iLayer + 1);
	Label(Input.Is_ChatFocused() ? L"대화 입력 중" : L"채팅  [Enter]", InputBar, 14, iLayer + 2, Paper);
	Input.Register({UI_ACTION::ROOM_CHAT}, Area, iLayer + 2);
}

void CLevelVillage::Compose_World(const Shared::S2C_STATE& state, f64_t)
{
	Draw_Party(state);

	if (state.venus.harborLobby)
	{
		Draw_Harbor(state);
		Draw_HUD(state);
		return;
	}

	if (state.venus.lobby)
	{
		Draw_Venus(state);
		Draw_HUD(state);
		return;
	}

	const auto& npcs = m_Assets->Town();

	// 11행 간판은 해당 행의 NPC 뒤에 등록한다. 같은 깊이의 플레이어는 시설과 간판 뒤에 제출한다.
	for (int pass = 0; pass < 2; ++pass)
	{
		for (size_t i = 0; i < npcs.size(); ++i)
		{
			const auto& actor = npcs[i];
			const bool_t sign = actor.action.empty();

			if (sign != (pass == 1))
			{
				continue;
			}

			const auto depth = 265.f + 30.f * actor.row;

			Queue_Sprite(RENDERGROUP::WORLD, depth, actor.rect, actor.texture);

			if (sign && (actor.texture == "UI/Town/pc-notice.png" || actor.texture == "UI/Town/windy.png" ||
						 actor.texture == "UI/Town/leuir.png" || actor.texture == "UI/Town/moye.png"))
			{
				// 원본 간판의 외곽과 말풍선 꼬리만 남긴다. 글자와 바탕은 간판과 같은 월드 깊이로 제출한다.
				const auto& r = actor.rect;
				const bool_t bNotice = actor.texture == "UI/Town/pc-notice.png";
				const f32_t x = r.x + r.w * .5f;
				Queue_Sprite(RENDERGROUP::WORLD, depth, {r.x + 4, r.y + 4, r.w - 8, r.h - (bNotice ? 15.f : 8.f)},
							 {}, {0, 0, 1, 1}, {.035f, .05f, .07f, 1}, VTXTEX_PASS::COLOR);

				if (bNotice)
				{
					static constexpr const wchar_t* Lines[]{
						L"추운 겨울엔 따뜻한 PC방에서", L"던파 플레이하고, 찬란한",
						L"그린/옐로우 엠블렘과 종결", L"하의&신발 보주, +11 장비",
						L"증폭권 챙겨가세요!"
					};
					for (size_t j = 0; j < size(Lines); ++j)
					{
						Queue_Label(depth, {x, r.y + 9 + 20 * f32_t(j)}, Lines[j], 12, Paper);
					}
				}
				else
				{
					const bool_t bWindy = actor.texture == "UI/Town/windy.png";
					const auto* pTitle = bWindy ? L"겨울을 따뜻하게 맞이하는 PC방" :
						actor.texture == "UI/Town/leuir.png" ? L"르이르와 수상한 랜턴" : L"모에와 함께 아라드 탐험!";
					Queue_Label(depth, {x, r.y + 6}, pTitle, 13, Paper);
					Queue_Label(depth, {x - 40, r.y + 25}, L"E", 12, {.28f, .85f, .18f, 1});
					Queue_Label(depth, {x + 7, r.y + 25}, bWindy ? L"11/12~12/17" : L"11/12~12/31", 12, Gold);
				}
			}

			if (!actor.name.empty())
			{
				Queue_Label(depth, {actor.rect.x + actor.rect.w * .5f, actor.rect.y - 20.f}, actor.name, 15, Gold);
			}

			if (!sign && actor.action != "none" && !UIWindow_Open() && state.phase == "town")
			{
				const auto tl = World_ToCanvas({actor.rect.x, actor.rect.y});

				Register({UI_ACTION::TOWN_SERVICE, int(i)},
						 {tl.x, tl.y, actor.rect.w * m_Camera.Get_Zoom(), actor.rect.h * m_Camera.Get_Zoom()},
						 actor.row);
			}
		}
	}

	Draw_Hud(state);
	Draw_HUD(state);
}

void CLevelVillage::Handle_WorldInput(const Shared::S2C_STATE& state)
{
	auto& router = CUIInputRouter::Get();

	const auto cmd = router.Peek_Click();
	const bool_t bInside = Is_InsideRaidPortal(state);
	const bool_t bEntered = bInside && !m_bAtPortal;

	m_bAtPortal = bInside;

	if (!cmd && (bEntered || ((bInside || state.venus.harborLobby) && CGameInstance::Get().Is_KeyDown(DIK_SPACE))))
	{
		IGameSession::Get().Send_Move(0, 0);
		Open_RaidPortal(state);
		return;
	}

	if (cmd && cmd->action == UI_ACTION::TOWN_PARTY)
	{
		router.Pop_Click();
		Open_UIWindow(state.venus.lobby || state.venus.harborLobby ? "party" : "worldmap");
		return;
	}

	if (cmd && state.venus.harborLobby && cmd->action == UI_ACTION::TOWN_RAID)
	{
		router.Pop_Click();
		Open_RaidPortal(state);
		return;
	}

	if (cmd && state.venus.lobby)
	{
		switch (cmd->action)
		{
		case UI_ACTION::VENUS_PORTAL:
			router.Pop_Click();
			Open_RaidPortal(state);
			return;
		case UI_ACTION::VENUS_REWARDS:
			router.Pop_Click();
			m_bRewards = !m_bRewards;
			return;
		default:
			break;
		}
	}

	if (cmd && cmd->action == UI_ACTION::COMBAT_HUD)
	{
		router.Pop_Click();

		if (cmd->index >= 0 && static_cast<size_t>(cmd->index) < m_Clicks.size())
		{
			const auto& hit = m_Clicks[cmd->index];

			if (hit.action == COMBAT_ACTION::WINDOW)
			{
				Open_UIWindow(hit.id);
			}
		}

		return;
	}

	if (cmd && cmd->action == UI_ACTION::TOWN_CHANNEL)
	{
		router.Pop_Click();
		Open_UIWindow("channel");
		return;
	}

	if (cmd && cmd->action == UI_ACTION::TOWN_MINIMAP)
	{
		router.Pop_Click();
		m_Minimap = !m_Minimap;
	}
	else if (cmd && cmd->action == UI_ACTION::TOWN_SERVICE)
	{
		router.Pop_Click();

		const int i = cmd->index;

		// 일반 마을에서는 화면에 그린 NPC에 대응하는 서비스만 연다.
		if (i >= 0 && size_t(i) < m_Assets->Town().size())
		{
			Open_Service(m_Assets->Town()[i].action);
		}
	}

	CLevelWorld::Handle_WorldInput(state);
}

void CLevelVillage::Remember_Bridge(int iChannel)
{
	m_iBridgeChannel = iChannel;
}

void CLevelVillage::On_StateRoute(const Shared::S2C_STATE& state)
{
	const auto next = Get_WorldLevel(state);

	if (next == LEVEL::VILLAGE)
	{
		return;
	}

	// 무료 재도전과 일반 던전은 기존 전환을 따른다. 실제 관문이 확인된 경우에만 복귀 위치를 전달한다.
	const bool_t bParadox = next == LEVEL::DUNGEON && state.paradox && state.paradox->gate;
	unique_ptr<Engine::CLevel> combat;
	if (bParadox)
	{
		combat = CLevelDungeon::Create(m_pDevice, m_pContext, m_iBridgeChannel);
	}
	else
	{
		combat = Create_CombatLevel(next, m_pDevice, m_pContext);
	}

	if (combat)
	{
		Engine::CGameInstance::Get().Request_ChangeLevel(Engine::To_Index(next), move(combat));
	}
}

void CLevelVillage::Draw_Hud(const Shared::S2C_STATE& state)
{
	Queue_CanvasSprite(100, {0, 54, 35, 45}, "winter.event-badge");
	Queue_CanvasSprite(100, {37, 52, 42, 49}, "winter.calendar-badge");
	// 겨울 달력 원화에 포함된 날짜는 테두리 안쪽에서만 다시 그린다.
	Queue_CanvasSprite(100, {51, 85, 15, 12}, {}, {0, 0, 1, 1}, {.045f, .055f, .065f, 1}, VTXTEX_PASS::COLOR);
	Queue_CanvasLabel(101, {58, 84}, L"9", 12, Gold);
	Draw_Channel(state);

	if (m_Minimap)
	{
		Draw_Minimap(state);
	}
}

void CLevelVillage::Draw_Channel(const Shared::S2C_STATE& state)
{
	const Engine::SPRITE_RECT header{1088, 2, 164, 24};

	Queue_CanvasSprite(100, header, "winter.channel");

	const auto cursor = Engine::CGameInstance::Get().Get_MouseCanvasPos();

	const bool_t bActive = state.phase == "town" && !state.trial && !UIWindow_Open();
	const bool_t bHover = bActive && cursor.x >= header.x && cursor.x < header.x + header.w &&
						cursor.y >= header.y && cursor.y < header.y + header.h;

	Queue_CanvasLabel(101, {1111, 5}, L"ch0" + to_wstring(state.channel) + L".중천", 13,
					  bHover ? Paper : Gold, Engine::TEXT_ALIGN::LEFT);

	if (bActive)
	{
		Register({UI_ACTION::TOWN_CHANNEL}, header, 101);

		if (bHover)
		{
			Queue_CanvasLabel(101, {1239, 6}, L"채널 선택", 11, Gold, Engine::TEXT_ALIGN::RIGHT);
		}
	}

	Queue_CanvasSprite(100, {1253, 2, 26, 26}, "winter.map-switch");

	if (!UIWindow_Open())
	{
		Register({UI_ACTION::TOWN_MINIMAP}, {1253, 2, 26, 26}, 101);
	}
}

void CLevelVillage::Draw_Minimap(const Shared::S2C_STATE& state)
{
	const Engine::SPRITE_RECT map{1088, 29, 187, 150};

	Queue_CanvasSprite(100, map, "winter.minimap");

	// 지명은 아이콘과 파티원의 점 아래에 놓고 지도와 함께 열고 닫는다.
	const auto Place = [&](Engine::SPRITE_RECT r, const wchar_t* pName)
	{
		Queue_CanvasSprite(100, r, {}, {0, 0, 1, 1}, {.07f, .065f, .06f, 1}, VTXTEX_PASS::COLOR);
		Queue_CanvasLabel(101, {r.x + r.w * .5f, r.y + 2}, pName, 11, Gold);
	};
	Place({1149, 31, 73, 16}, L"최후의 성지");
	Place({1090, 55, 71, 16}, L"별거북 대서고");
	Place({1090, 71, 62, 14}, L"115~115");
	Place({1182, 126, 62, 15}, L"최후의 성지");

	// 24×12 마을 셀을 미니맵 아래쪽 광장에 대응시킨다. 카메라의 줌과 스크롤은 적용하지 않는다.
	for (const auto& player : state.players)
	{
		const bool_t bSelf = player.id == state.me;
		const int iLayer = bSelf ? 103 : 101;
		const f32_t x = map.x + 84.f + 3.3f * f32_t(player.World_X());
		const f32_t y = map.y + 84.f + 3.f * f32_t(player.World_Y());

		Queue_CanvasSprite(iLayer, {x - 3.5f, y - 4, 7, 8}, {}, {0, 0, 1, 1},
						   bSelf ? Engine::float4_t{0, .34f, .75f, 1} : Ink, VTXTEX_PASS::ELLIPSE);
		Queue_CanvasSprite(iLayer + 1, {x - 1.5f, y - 3, 3, 4}, {}, {0, 0, 1, 1},
						   bSelf ? Engine::float4_t{.60f, .92f, 1, 1} : Gold, VTXTEX_PASS::ELLIPSE);
	}

	if (!UIWindow_Open())
	{
		Register({UI_ACTION::TOWN_SURFACE}, map, 100);
		Register({UI_ACTION::TOWN_MINIMAP}, {1254, 30, 20, 16}, 101);
	}
}

void CLevelVillage::Open_Service(const string& action)
{
	if (action == "practice")
	{
		IGameSession::Get().Send(Shared::C2S_ENTER{Shared::ROOM_MODE::PRACTICE});
		return;
	}

	Open_UIWindow(action);
}

void CLevelVillage::Register(UI_COMMAND command, Engine::SPRITE_RECT r, int layer) const
{
	CUIInputRouter::Get().Register(command, {r.x, r.y, r.w, r.h}, layer);
}

HRESULT CLevelVillage::Ready_World()
{
	const auto& replication = IGameSession::Get().Get_Replication();

	const auto* state = replication.Get_State();

	if (!state || (state->phase != "town" && state->phase != "queue" && state->phase != "duel_queue") ||
		FAILED(Ready_Background("dock")) || FAILED(m_Assets->Load_Town()) || FAILED(Load_HUD()))
	{
		return E_FAIL;
	}

	const auto* slots = replication.Get_Slots();

	m_Purchase.Select(*state, slots ? slots->server : "cain");
	CPotionQuick::Get().Select(*state, slots ? slots->server : "cain");

	if (FAILED(Ready_Venus()))
	{
		return E_FAIL;
	}

	for (const string name : {"channel", "map-switch", "minimap", "event-badge", "calendar-badge"})
	{
		const auto file = "UI/HUD/winter-" + name + ".png";

		if (FAILED(m_Assets->Load_Texture("winter." + name, CSpriteAsset::To_Wide(file))))
		{
			return E_FAIL;
		}
	}

	if (m_iBridgeChannel && state->phase == "town" && !state->trial && !state->venus.lobby && !state->venus.harborLobby)
	{
		Open_UIWindow("paradox-channel");
		if (auto* pMap = dynamic_cast<CUIWorldMap*>(m_Window.get()))
		{
			pMap->Return_ToBridge(m_iBridgeChannel);
		}
	}

	return S_OK;
}

unique_ptr<CLevelVillage> CLevelVillage::Create(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
												int iBridgeChannel)
{
	auto pVillage = unique_ptr<CLevelVillage>(new CLevelVillage(device, context));
	pVillage->m_iBridgeChannel = iBridgeChannel;
	return pVillage;
}

NS_END
