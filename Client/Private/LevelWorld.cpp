#include "LevelWorld.h"
#include "ImperialKnight.h"
#include "Slayer.h"
#include "Monster.h"
#include "DuelFrames.h"
#include "HarborAreas.h"
#include "UIWindow.h"
#include "UITrade.h"
#include "GameInstance.h"
#include "LevelLoading.h"
#include "PlayerController.h"
#include "UIInputRouter.h"
#include <dinput.h>

NS_BEGIN(Client)

CLevelWorld::CLevelWorld(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context, LEVEL level)
	: CLevel(device, context), m_Level(level), m_Camera({1280, 720})
{
}

void CLevelWorld::Update_Priority(f32_t)
{
	m_Used = m_UsedOverlays = 0;

	const auto& replication = IGameSession::Get().Get_Replication();

	const auto* state = replication.Get_State();

	if (!state)
	{
		return;
	}

	// 입장 응답은 레벨 교체보다 한 프레임 먼저 올 수 있다. 새 배우는 전용 자원을 준비한 레벨에서만 만든다.
	if (Get_WorldLevel(*state) != m_Level)
	{
		Draw_Background();
		return;
	}

	auto& game = CGameInstance::Get();

	const f64_t now = CActorMotion::Clock_Ms();

	if (m_StateRevision != replication.Get_StateRevision())
	{
		Sync_Actors(*state, now);
		m_StateRevision = replication.Get_StateRevision();
	}

	auto& settings = CClientSettings::Get();

	if (Accepts_GameInput() && !UIWindow_Open())
	{
		if (game.Is_KeyDown(DIK_F2))
		{
			settings.Toggle_Grid();
		}

		if (game.Is_KeyDown(DIK_F3))
		{
			settings.Toggle_PartyHealth();
		}

		if (game.Is_KeyDown(DIK_F4))
		{
			settings.Toggle_CameraZoom();
		}

		if (game.Is_KeyDown(DIK_F8))
		{
			settings.Toggle_BC7();
		}
	}

	// 베누스 전투도 대기 마을의 F4 배율을 유지한다. 관문 컷신의 확대는 연출 안에서만 적용한다.
	const bool_t bHarbor = state->map == "harbor";
	const bool_t bDeck = state->venus.harborLobby;
	const f32_t fZoom = settings.Camera_Zoom();
	m_Camera.Set_Zoom(bHarbor ? (fZoom > 1.f ? 1.55f : 1.25f) : bDeck ? max(1.25f, fZoom) : fZoom);

	auto local = m_Actors.find(state->me);

	if (local != m_Actors.end())
	{
		const auto pose = local->second->Sample(now);

		if (bDeck)
		{
			// 갑판의 세로 시점은 고정한다. 발과 포털, 클릭 역변환은 같은 서버 격자를 쓴다.
			m_Camera.Follow(Cell_ToWorld(pose.x, pose.y), {560, 505}, {40, 505, 1240, 505});
		}
		else
		{
			m_Camera.Follow(Cell_ToWorld(pose.x, pose.y), {640, bHarbor ? 480.f : 430.f}, {40, 250, 1240, 610});
		}
	}

	m_Camera.Update_Priority();

	const string map = World_Background(*state);

	if (map != m_Background && FAILED(Ready_Background(map)))
	{
		return;
	}

	Draw_Background();
	Draw_Obstacles(*state);

	if (settings.Shows_Grid())
	{
		for (unsigned x = 0; x <= 24; ++x)
		{
			Queue_Sprite(RENDERGROUP::PRIORITY, 0, {40.f + 50 * x, 250, 1, 360}, {}, {0, 0, 1, 1},
						 {.35f, .47f, .52f, 1}, VTXTEX_PASS::COLOR);
		}

		for (unsigned y = 0; y <= 12; ++y)
		{
			Queue_Sprite(RENDERGROUP::PRIORITY, 0, {40, 250.f + 30 * y, 1200, 1}, {}, {0, 0, 1, 1},
						 {.35f, .47f, .52f, 1}, VTXTEX_PASS::COLOR);
		}
	}

	Compose_World(*state, now);
	Draw_Actors(*state, now);

	if (state->destination)
	{
		auto dest = Cell_ToWorld(f32_t(state->destination->x), f32_t(state->destination->y));

		Queue_Sprite(RENDERGROUP::EFFECT, 0, {dest.x - 16, dest.y - 8, 32, 16}, {}, {0, 0, 1, 1}, {1, .855f, .522f, 1},
					 VTXTEX_PASS::ELLIPSE, 2);
	}

	Compose_UIWindows();

	if (m_Level == LEVEL::VILLAGE && state->phase == "town" && !state->trial && state->profile.created &&
		(!m_Window || (m_Window->Allows_Chat() && (m_strWindowKey == "worldmap" || m_strWindowKey == "paradox-channel"))))
	{
		Draw_TownChat(*state);
	}
}

void CLevelWorld::Update(f32_t)
{
	const auto* state = IGameSession::Get().Get_Replication().Get_State();

	if (!state)
	{
		auto loading = CLevelLoading::Create(m_pDevice, m_pContext, LEVEL::LOBBY);

		if (loading)
		{
			CGameInstance::Get().Request_ChangeLevel(Engine::To_Index(LEVEL::LOADING), move(loading));
		}

		return;
	}

	On_StateRoute(*state);

	// F10 재도전은 마을 응답을 받아야 이어진다. 전환 처리를 마친 뒤 이전 화면의 입력을 막는다.
	if (Get_WorldLevel(*state) != m_Level)
	{
		CUIInputRouter::Get().Cancel_Pointer();
		return;
	}

	if (state->phase == "town")
	{
		m_Purchase.Update();
	}

	// 판단 1. 입력창에 포커스가 있어도 방의 시간과 스냅샷은 진행한다. 이동하던 중이면 아래에서 정지를 한 번 보낸다.
	auto& Input = CUIInputRouter::Get();

	// 팝업을 먼저 클릭하면 포커스가 옮겨진 다음에 입력칸을 누르게 된다. 이때도 필드의 현재 허용 조건을 알려 준다.
	const bool_t bChatPhase = !state->trial && state->profile.created &&
							(state->phase == "town" || state->phase == "battle");
	const auto Click = Input.Peek_Click();
	const bool_t bChatClick = Click && Click->action == UI_ACTION::ROOM_CHAT;

	if (bChatClick)
	{
		Input.Pop_Click();

		if (bChatPhase && state->phase == "town" && (!m_Window || m_Window->Allows_Chat()))
		{
			Input.Request_Chat();
		}
	}

	if (!bChatClick && !Input.Is_ChatFocused() && !Handle_UIWindows() && !UIWindow_Open())
	{
		Handle_WorldInput(*state);
	}
	else if ((m_LastDx || m_LastDy) && IGameSession::Get().Send_Move(0, 0))
	{
		m_LastDx = m_LastDy = 0;
	}

	// 결과 화면의 Enter는 다음 방 이동에 쓰인다. 메뉴나 이름 입력도 현재 화면에 우선권이 있다.
	Input.Allow_Chat(bChatPhase && (!m_Window || m_Window->Allows_Chat()) && Accepts_GameInput());
}

const vector<string>& CLevelWorld::Get_MapRows(const string& strMap) const
{
	return m_Assets->Rows(strMap);
}

void CLevelWorld::Handle_WorldInput(const Shared::S2C_STATE& state)
{
	if (state.phase != "battle" && state.phase != "town")
	{
		return;
	}

	auto& game = CGameInstance::Get();

	auto& network = IGameSession::Get();

	const bool_t active = Accepts_GameInput();
	const auto move = active ? CPlayerController::Get().Read_Movement() : Engine::float2_t{};

	const int dx = int(move.x), dy = int(move.y);
	const f64_t now = CActorMotion::Clock_Ms();

	// 비차단 UDP 송신 실패 시 이전 방향을 남겨 다음 프레임에 즉시 재시도한다.
	if ((dx != m_LastDx || dy != m_LastDy || now - m_LastMoveMs >= 100.) && network.Send_Move(dx, dy))
	{
		m_LastMoveMs = now;
		m_LastDx = dx;
		m_LastDy = dy;
	}

	if (!active || CUIInputRouter::Get().Has_PointerOwner() || !game.Is_MouseInCanvas() ||
		!game.Is_MouseDown(Engine::MOUSE_BUTTON::RB))
	{
		return;
	}

	const auto cursor = game.Get_MouseCanvasPos();

	if (state.phase == "town" && !state.trial && !m_strHoveredPlayer.empty())
	{
		Open_UIWindow("trade");
		if (auto* pTrade = dynamic_cast<CUITrade*>(m_Window.get()))
		{
			pTrade->Select_Player(m_strHoveredPlayer, cursor);
		}
		return;
	}

	if (state.phase != "town" && (cursor.y < 78 || cursor.y >= 617))
	{
		return;
	}

	int x, y;

	if (Pick_Cell(m_Camera.Canvas_ToWorld(cursor), x, y))
	{
		network.Send(Shared::C2S_WALK{x, y});
	}
}

bool_t CLevelWorld::Accepts_GameInput() const
{
	return true;
}

void CLevelWorld::Queue_Sprite(RENDERGROUP group, f32_t depth, Engine::SPRITE_RECT rect, string texture,
							   Engine::float4_t uv, Engine::float4_t color, VTXTEX_PASS pass, f32_t stroke, f32_t rotation)
{
	auto sprite = Acquire_Sprite();
	sprite->Begin_Sprite(depth);
	sprite->Add_Quad({rect, move(texture), uv, color, pass, stroke, rotation});
	CGameInstance::Get().Add_RenderObject(group, move(sprite));
}

void CLevelWorld::Queue_Label(f32_t depth, Engine::float2_t world, wstring text, int fontSize, Engine::float4_t color,
							  bool_t shadow)
{
	if (text.empty())
	{
		return;
	}

	const auto font = m_Assets->Font(fontSize, m_Camera.Get_Zoom() > 1.f);

	if (shadow)
	{
		auto item = Acquire_Sprite();
		item->Begin_Sprite(depth);
		item->Set_Label(World_ToCanvas({world.x + 1, world.y + 1}), text, font, {.082f, .063f, .051f, 1});
		CGameInstance::Get().Add_RenderObject(RENDERGROUP::WORLD, move(item));
	}

	auto item = Acquire_Sprite();
	item->Begin_Sprite(depth);
	item->Set_Label(World_ToCanvas(world), move(text), font, color);
	CGameInstance::Get().Add_RenderObject(RENDERGROUP::WORLD, move(item));
}

void CLevelWorld::Queue_CanvasSprite(int layer, Engine::SPRITE_RECT rect, string texture, Engine::float4_t uv,
									 Engine::float4_t color, VTXTEX_PASS pass, f32_t stroke, f32_t rotation)
{
	auto item = Acquire_Overlay();
	item->Set_Sprite(layer, {rect, move(texture), uv, color, pass, stroke, rotation});
	CGameInstance::Get().Add_RenderObject(RENDERGROUP::UI, move(item));
}

void CLevelWorld::Queue_CanvasLabel(int layer, Engine::float2_t point, wstring text, int size, Engine::float4_t color,
									Engine::TEXT_ALIGN align)
{
	auto item = Acquire_Overlay();
	item->Set_Label(layer, point, move(text), m_Assets->Font(size, false), color, align);
	CGameInstance::Get().Add_RenderObject(RENDERGROUP::UI, move(item));
}

// 결투장과 연습장은 훈련장 배경을 공유한다. 맵 ID는 매칭·판정에 쓰이므로 화면을 위해 바꾸지 않는다.
string CLevelWorld::World_Background(const Shared::S2C_STATE& State) const
{
	if (const auto iGate = Shared::Harbor_Gate(State))
	{
		return iGate == 1 ? "Harbor/rubra/map" : "Harbor/selgeiper/map";
	}

	if (State.venus.harborLobby)
	{
		return "harbor-deck";
	}

	if (State.venus.lobby)
	{
		return m_Assets->Venus_Background(0);
	}

	if (State.venus.gate)
	{
		const auto iGate = State.venus.gate;
		if (iGate == 1)
		{
			const bool_t bPrison = any_of(State.bossCues.begin(), State.bossCues.end(), [&](const auto& Cue)
			{
				return Cue.sequenceId == "venus.1.1.sink" && Cue.stage == "impact" && Cue.effectId != "venus.shatter" &&
					   State.tick >= Cue.hitTick && State.tick < Cue.endTick;
			});
			return m_Assets->Venus_Background(iGate, 1, bPrison);
		}

		if (iGate == 3)
		{
			for (const auto& Boss : State.enemies)
			{
				if (Boss.kind == "warden")
				{
					const auto iPhase = CSpriteAsset::Venus_PhaseIndex(Boss.hp, Boss.maxHp, 4);
					return m_Assets->Venus_Background(iGate, static_cast<uint8_t>(iPhase + 1));
				}
			}

			// 클리어 표본에서 보스가 먼저 제거돼도 보상창은 마지막 광장에 남는다.
			if (State.phase == "victory")
			{
				return m_Assets->Venus_Background(iGate, 4);
			}
		}

		return m_Assets->Venus_Background(iGate);
	}

	if (State.paradox && State.paradox->gate)
	{
		return "paradox-" + m_Assets->Paradox_Look(State.paradox->gate).strEnvironment;
	}

	return State.practice || State.map == "arena" ? "training-room" : State.map;
}

// 전환 중에도 Ready_Background가 마지막으로 준비한 배경과 타일만 함께 제출한다.
void CLevelWorld::Draw_Background()
{
	if (m_Background.empty())
	{
		return;
	}

	if (m_Background == "harbor-deck")
	{
		Draw_HarborDeck();
		return;
	}

	if (m_Background.starts_with("Harbor/"))
	{
		// 1568×840 원화의 지면을 24×12칸에 맞춘다. 배우와 같은 카메라를 사용해 스크롤·피킹을 일치시킨다.
		Queue_Sprite(RENDERGROUP::PRIORITY, 0, {-144, -95, 1568, 840}, m_Background + ".png",
			{0, 0, 1, 1}, {1, 1, 1, 1}, VTXTEX_PASS::DEFAULT);
		return;
	}

	const string key = Use_BC7() && m_HasBC7 ? "BC7/" + m_Background + ".dds" : "Map/" + m_Background + ".png";

	Queue_Sprite(RENDERGROUP::PRIORITY, 0, {0, 0, 1280, 720}, key, {0, 0, 1, 1}, {1, 1, 1, 1}, VTXTEX_PASS::DEFAULT);

	if (m_Background.starts_with("paradox-"))
	{
		Draw_Paradox(m_Background.substr(8));
	}
}

void CLevelWorld::Draw_HarborDeck()
{
	const string strFolder = "Harbor/entrance/";
	const auto vOffset = m_Camera.Canvas_ToWorld({0, 0});

	// 하늘과 배만 시차를 적용한다. 갑판의 1390px 지점을 21열 포털의 발과 일치시킨다.
	Queue_Sprite(RENDERGROUP::PRIORITY, 0, {0, 0, 1280, 720}, {}, {0, 0, 1, 1},
				 {.20f, .13f, .20f, 1}, VTXTEX_PASS::COLOR);
	Queue_Sprite(RENDERGROUP::PRIORITY, 0, {vOffset.x * .80f - 125, -125, 1536, 1088}, strFolder + "sky2.png");
	Queue_Sprite(RENDERGROUP::PRIORITY, 0, {vOffset.x * .69f - 168, 3, 1640, 1040}, strFolder + "sky3.png");
	Queue_Sprite(RENDERGROUP::PRIORITY, 0, {vOffset.x * .36f - 413, -10, 2140, 436}, strFolder + "ship1.png");
	const auto vGate = Cell_ToWorld(21.f, 8.f);
	for (int i = 0; i < 7; ++i)
	{
		const f32_t x = vGate.x - 1390.f + i * 224.f;
		const f32_t y = vGate.y - 500.f;
		Queue_Sprite(RENDERGROUP::PRIORITY, 0, {x, y, 224, 600}, strFolder + "deck" + to_string(i) + ".png");
		Queue_Sprite(RENDERGROUP::PRIORITY, 0, {x, y + 600, 224, 120}, strFolder + "floor" + to_string(i) + ".png");
	}
}

// 원본의 224×600 조각은 모두 같은 캔버스다. 정수 경계를 공유해 확대해도 이음새가 벌어지지 않는다.
void CLevelWorld::Draw_Paradox(const string& strEnvironment)
{
	const string Folder = "Paradox/" + strEnvironment + "/";
	const bool_t bGlass = strEnvironment == "glasssepulchre";

	if (strEnvironment == "stillplaza")
	{
		// 202.25초의 계단 하단과 오른쪽 꽃을 기준으로 1280×720에 맞춘다.
		// 600행 본체와 120행 확장 타일의 좌우 경계가 이어지는 순서는 서로 다르다.
		constexpr int32_t Body[] = {5, 0, 1, 2, 3, 4};
		constexpr f32_t x = -488.f;
		constexpr f32_t y = -240.f;
		constexpr f32_t w = 336.f;
		constexpr f32_t h = 800.f;
		const auto Draw = [&](const string& Key, const Engine::SPRITE_RECT& Rect)
		{
			Queue_Sprite(RENDERGROUP::PRIORITY, 0, Rect, Key, {0, 0, 1, 1}, {1, 1, 1, 1}, VTXTEX_PASS::ALPHA_BLEND);
		};

		Draw(Folder + "middle.png", {x, y, 6 * w, 631});

		for (int i = 0; i < 6; ++i)
		{
			Draw(Folder + to_string(Body[i]) + ".png", {x + i * w, y, w, h});
			Draw("Paradox/Board/floor/" + to_string(i) + ".png", {x + i * w, y + h, w, 160});
		}

		return;
	}

	if (bGlass)
	{
		Queue_Sprite(RENDERGROUP::PRIORITY, 0, {0, 0, 1280, 440}, Folder + "middle.png",
			{0, 0, 1, 1}, {1, 1, 1, 1}, VTXTEX_PASS::ALPHA_BLEND);
	}

	const int32_t iCount = bGlass ? 7 : 6;

	for (int32_t i = 0; i < iCount; ++i)
	{
		const f32_t fLeft = static_cast<f32_t>(1280 * i / iCount);
		const f32_t fRight = static_cast<f32_t>(1280 * (i + 1) / iCount);

		Queue_Sprite(RENDERGROUP::PRIORITY, 0, {fLeft, 0, fRight - fLeft, 720}, Folder + to_string(i) + ".png",
			{0, .22f, 1, .78f}, {1, 1, 1, 1}, VTXTEX_PASS::ALPHA_BLEND);
	}
}

Engine::float2_t CLevelWorld::World_ToCanvas(Engine::float2_t value) const
{
	return m_Camera.World_ToCanvas(value);
}

Engine::float2_t CLevelWorld::Cell_ToWorld(f32_t x, f32_t y)
{
	return {65.f + 50.f * x, 265.f + 30.f * y};
}

bool_t CLevelWorld::Pick_Cell(Engine::float2_t world, int& column, int& row)
{
	column = static_cast<int>(floor((world.x - 40.f) / 50.f));
	row = static_cast<int>(floor((world.y - 250.f) / 30.f));

	return column >= 0 && column < 24 && row >= 0 && row < 12;
}

bool_t CLevelWorld::Use_BC7() const
{
	return CClientSettings::Get().Uses_BC7();
}

f32_t CLevelWorld::Elapsed_Ticks(f64_t displayMs) const
{
	return static_cast<f32_t>(clamp((displayMs - m_SampleMs) * Shared::TICKS_PER_SECOND / 1000., 0., 1.99));
}

f64_t CLevelWorld::Sample_Time() const
{
	return m_SampleMs;
}

shared_ptr<CSpriteObject> CLevelWorld::Acquire_Sprite()
{
	if (m_Used == m_Sprites.size())
	{
		CSprite::SPRITE_DESC Desc{ m_Assets->Get_Textures() };
		auto clone = CGameInstance::Get().Clone_Prototype(
			To_Index(m_Level), L"Prototype_GameObject_SpriteObject", &Desc);

		auto sprite = dynamic_pointer_cast<CSpriteObject>(clone);

		if (!sprite)
		{
			throw runtime_error("필드 그림 원형 복제 실패");
		}

		m_Sprites.push_back(move(sprite));
	}

	return m_Sprites[m_Used++];
}

shared_ptr<CFieldOverlay> CLevelWorld::Acquire_Overlay()
{
	if (m_UsedOverlays == m_Overlays.size())
	{
		CSprite::SPRITE_DESC Desc{ m_Assets->Get_Textures() };
		auto clone = CGameInstance::Get().Clone_Prototype(
			To_Index(m_Level), L"Prototype_GameObject_FieldOverlay", &Desc);

		auto sprite = dynamic_pointer_cast<CFieldOverlay>(clone);

		if (!sprite)
		{
			throw runtime_error("필드 HUD 원형 복제 실패");
		}

		m_Overlays.push_back(move(sprite));
	}

	return m_Overlays[m_UsedOverlays++];
}

Engine::float2_t CLevelWorld::Sample_ActorFeet(const Shared::STATE_ACTOR& Actor, f64_t fNowMs) const
{
	const auto It = m_Actors.find(Actor.id);

	if (It == m_Actors.end())
	{
		return Cell_ToWorld(f32_t(Actor.World_X()), f32_t(Actor.World_Y()));
	}

	const auto Pose = It->second->Sample(fNowMs);

	return Cell_ToWorld(Pose.x, Pose.y);
}

void CLevelWorld::Sync_Actors(const Shared::S2C_STATE& state, f64_t now)
{
	// 대전은 시작 시각이 월드 틱 경계와 다를 수 있다. 방이 이동을 갱신하는 프레임에 맞춰
	// 칸 이동 번호를 만든다. 같은 월드 틱에 두 표본이 와도 보행이 순간 이동으로 바뀌지 않는다.
	const auto iMovementTick =
		state.map == "arena" && state.duel ? state.duel->frame / Shared::DUEL_FRAMES_PER_TICK : state.tick;

	// 입장 전 지도 조회는 같은 마을이다. 반면 같은 격자를 공유하는 다른 채널·관문은 이동 이력을 끊는다.
	string strMotionMap = state.map + "/" + to_string(state.channel);

	if (state.venus.harborLobby)
	{
		strMotionMap += "/harbor-deck";
	}
	else if (state.venus.lobby || state.venus.gate)
	{
		strMotionMap += "/venus/" + to_string(state.venus.gate);
	}
	else if (state.paradox && state.paradox->gate)
	{
		strMotionMap += "/paradox/" + to_string(state.paradox->gate);
	}
	else if (const auto iGate = Shared::Harbor_Gate(state))
	{
		strMotionMap += "/" + to_string(iGate);
	}
	else if (state.practice)
	{
		strMotionMap += "/practice";
	}

	set<string> present;

	for (const auto* list : {&state.players, &state.enemies})
	{
		for (const auto& actor : *list)
		{
			if (state.practice && actor.kind)
			{
				continue;
			}

			const auto id = actor.id;
			auto iter = m_Actors.find(id);

			if (iter == m_Actors.end() || !iter->second->Matches(actor))
			{
				// 판단 2. 같은 ID로 전직이 바뀌어도 초기화에 성공한 사본만 공개한다.
				// 알 수 없는 직업을 앞서 표시한 다른 직업의 그림으로 대체하지 않는다.
				if (!actor.kind && actor.slot.value_or(0) > static_cast<uint8_t>(PLAYER_JOB::GHOST_BLADE))
				{
					continue;
				}

				auto pActor = Clone_Character(actor);

				if (!pActor)
				{
					throw runtime_error("캐릭터 원형 복제 실패");
				}

				iter = m_Actors.insert_or_assign(id, move(pActor)).first;
			}

			present.insert(id);
			auto& item = iter->second;

			// 결투장은 두 참가자의 기존 표시 시각을 유지한다.
			const bool_t bLocal = id == state.me && state.map != "arena";
			item->Accept(actor, iMovementTick, now, strMotionMap, bLocal);
		}
	}

	for (auto it = m_Actors.begin(); it != m_Actors.end();)
	{
		if (present.contains(it->first))
		{
			++it;
		}
		else
		{
			it = m_Actors.erase(it);
		}
	}

	// 같은 전투 틱에 위치가 두 번 도착해도 이펙트의 경과 시간을 0으로 되돌리지 않는다.
	// 결투는 별도의 60Hz 프레임으로 판정하므로 이전 수신 기준을 유지한다.
	if (state.duel || m_iContentTick != state.tick)
	{
		m_iContentTick = state.tick;
		m_SampleMs = now;
	}

	On_Snapshot(state, now);
}

void CLevelWorld::Draw_Obstacles(const Shared::S2C_STATE& State)
{
	// 연습·결투·미궁·베누스는 서버에서 빈 격자를 사용한다. 배경과 경로용 원본 맵의 장애물을 섞지 않는다.
	if (State.practice || State.map == "arena" || State.map == "harbor" || State.venus.harborLobby || State.venus.gate ||
		(State.map == "vault" && m_Background != State.map) || (State.paradox && State.paradox->gate))
	{
		return;
	}

	const auto& rows = m_Assets->Rows(State.map);

	for (unsigned y = 0; y < rows.size(); ++y)
	{
		for (unsigned x = 0; x < rows[y].size(); ++x)
		{
			if (rows[y][x] == '#')
			{
				Queue_Sprite(RENDERGROUP::WORLD, 265.f + 30 * y, {33.f + 50 * x, 232.f + 30 * y, 64, 48}, "block");
			}
		}
	}
}

void CLevelWorld::Draw_Actors(const Shared::S2C_STATE& state, f64_t now)
{
	m_strHoveredPlayer.clear();
	auto& Game = CGameInstance::Get();
	const bool_t bPick = state.phase == "town" && !state.trial && !m_Window && Game.Is_MouseInCanvas();
	const auto vCursor = m_Camera.Canvas_ToWorld(Game.Get_MouseCanvasPos());
	f32_t fFront = -FLT_MAX;

	// 같은 발 높이의 정렬은 적, 파티원, 본인이다. 각 이름도 해당 몸과 같은 깊이에 이어 그린다.
	for (int pass = 0; pass < 3; ++pass)
	{
		const auto& list = pass == 0 ? state.enemies : state.players;

		for (const auto& actor : list)
		{
			if (pass == 0 && Draw_MonsterTransition(state, actor, now))
			{
				continue;
			}

			if ((pass == 1 && actor.id == state.me) || (pass == 2 && actor.id != state.me))
			{
				continue;
			}

			auto it = m_Actors.find(actor.id);

			if (it == m_Actors.end())
			{
				continue;
			}

			auto& character = it->second;
			character->Compose(state, now, Elapsed_Ticks(now));
			On_ActorComposed(actor, *character);
			CGameInstance::Get().Add_RenderObject(RENDERGROUP::WORLD, character);

			// 그림과 같은 보간 좌표에서 이름표부터 발끝까지 잡는다. 겹친 상대 중 화면 앞쪽 한 명만 선택한다.
			if (bPick && pass == 1 && actor.name && !actor.name->empty())
			{
				const auto vLabel = character->Label_Position();
				const f32_t fFeet = character->Feet_Y();
				if (fFeet >= fFront && abs(vCursor.x - vLabel.x) <= 42.f && vCursor.y >= vLabel.y - 3.f &&
					vCursor.y <= fFeet + 4.f)
				{
					m_strHoveredPlayer = actor.id;
					fFront = fFeet;
				}
			}

			const bool_t bOpponent = pass == 0 || (pass == 1 && state.map == "arena");

			// 전용 보스 HUD가 있는 본체만 머리 위의 작은 체력 막대를 생략한다.
			const bool_t bBossHUD = pass == 0 && actor.kind == "warden" &&
				(state.venus.gate || state.map == "harbor" || (state.paradox && state.paradox->gate));
			const Engine::float4_t color = bBossHUD && (state.paradox || state.map == "harbor") ? Engine::float4_t{.95f, .12f, .88f, 1} :
				bOpponent ? Engine::float4_t{1, .467f, .388f, 1} : Engine::float4_t{.953f, .953f, .91f, 1};

			Queue_Label(character->Feet_Y(), character->Label_Position(), character->Name(), 13, color);

			if (!bBossHUD && !state.duel && state.phase != "town" && actor.maxHp > 0 &&
				(pass == 0 || CClientSettings::Get().Shows_PartyHealth()))
			{
				const auto label = character->Label_Position();
				Engine::SPRITE_RECT bar{label.x - 40.f, label.y + 21.f, 80.f, 4.f};

				Queue_Sprite(RENDERGROUP::WORLD, character->Feet_Y(), bar, {}, {0, 0, 1, 1}, {.02f, .063f, .114f, 1},
							 VTXTEX_PASS::COLOR);
				bar.w *= clamp(f32_t(actor.hp) / f32_t(actor.maxHp), 0.f, 1.f);

				const auto fill = pass == 0   ? Engine::float4_t{1, .467f, .388f, 1}
								  : pass == 2 ? Engine::float4_t{.447f, .914f, .816f, 1}
											  : Engine::float4_t{1, .820f, .514f, 1};

				if (bar.w > 0.f)
				{
					Queue_Sprite(RENDERGROUP::WORLD, character->Feet_Y(), bar, {}, {0, 0, 1, 1}, fill,
								 VTXTEX_PASS::COLOR);
				}
			}
		}
	}

	if (!m_strHoveredPlayer.empty())
	{
		const auto& Actor = *m_Actors.at(m_strHoveredPlayer);
		const auto vLabel = World_ToCanvas(Actor.Label_Position());
		Queue_CanvasLabel(69, {vLabel.x, vLabel.y - 18.f}, L"우클릭 · 아이템 교환", 12, {1.f, .85f, .49f, 1.f});
	}
}

HRESULT CLevelWorld::Initialize()
{
	m_Assets = make_shared<CSpriteAsset>(m_pDevice, m_pContext);

	if (FAILED(m_Assets->Initialize()) || FAILED(m_Assets->Load_VenusStages()) || FAILED(Ready_Prototypes()))
	{
		return E_FAIL;
	}

	return Ready_World();
}

const Engine::CCamera& CLevelWorld::Get_FieldCamera() const
{
	return m_Camera;
}

optional<float2_t> CLevelWorld::Get_ActorFeet(const string& strID) const
{
	const auto It = m_Actors.find(strID);

	if (It == m_Actors.end())
	{
		return nullopt;
	}

	return float2_t{It->second->Label_Position().x, It->second->Feet_Y()};
}

shared_ptr<CCharacter> CLevelWorld::Clone_Character(const Shared::STATE_ACTOR& Actor) const
{
	// 판단 1. 몬스터는 kind를 가진다. 플레이어의 slot은 전직 번호이며 생략된 0은 브레이커다.
	const wchar_t* pTag = L"Prototype_GameObject_Monster";

	if (!Actor.kind)
	{
		switch (static_cast<PLAYER_JOB>(Actor.slot.value_or(0)))
		{
		case PLAYER_JOB::BREAKER:
			pTag = L"Prototype_GameObject_ImperialKnight";
			break;
		case PLAYER_JOB::WEAPON_MASTER:
		case PLAYER_JOB::GHOST_BLADE:
			pTag = L"Prototype_GameObject_Slayer";
			break;
		default:
			return nullptr;
		}
	}

	auto pAssets = m_Assets;
	auto pClone = CGameInstance::Get().Clone_Prototype(Engine::To_Index(m_Level), pTag, &pAssets);

	return dynamic_pointer_cast<CCharacter>(pClone);
}

// 같은 레벨의 모든 사본은 한 자원 표를 공유한다. 사본의 실제 타입은 서버 상태를 받을 때 선택한다.
HRESULT CLevelWorld::Ready_Prototypes()
{
	auto& Game = CGameInstance::Get();

	const auto iLevel = Engine::To_Index(m_Level);

	if (FAILED(Game.Add_Prototype(iLevel, L"Prototype_GameObject_SpriteObject",
								  CSpriteObject::Create(m_pDevice, m_pContext))))
	{
		return E_FAIL;
	}

	if (FAILED(Game.Add_Prototype(iLevel, L"Prototype_GameObject_FieldOverlay",
								  CFieldOverlay::Create(m_pDevice, m_pContext))))
	{
		return E_FAIL;
	}

	if (FAILED(Game.Add_Prototype(iLevel, L"Prototype_GameObject_ImperialKnight",
								  CImperialKnight::Create(m_pDevice, m_pContext))))
	{
		return E_FAIL;
	}

	if (FAILED(Game.Add_Prototype(iLevel, L"Prototype_GameObject_Slayer", CSlayer::Create(m_pDevice, m_pContext))))
	{
		return E_FAIL;
	}

	if (FAILED(Game.Add_Prototype(iLevel, L"Prototype_GameObject_Monster", Create_MonsterPrototype())))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CLevelWorld::Ready_HarborDeck()
{
	const auto Load = [&](const string& strPath)
	{
		return SUCCEEDED(m_Assets->Load_Texture(strPath, strPath));
	};
	for (const string strFile : {"sky2", "sky3", "ship1"})
	{
		if (!Load("Harbor/entrance/" + strFile + ".png"))
		{
			return E_FAIL;
		}
	}
	for (int i = 0; i < 7; ++i)
	{
		const auto strSuffix = to_string(i) + ".png";
		if (!Load("Harbor/entrance/deck" + strSuffix) || !Load("Harbor/entrance/floor" + strSuffix))
		{
			return E_FAIL;
		}
	}
	for (int i = 0; i < 50; ++i)
	{
		const auto strSuffix = to_string(i) + ".png";
		if (!Load("Paradox/Entrance/bridge/ring" + strSuffix) ||
			(i < 25 && !Load("Paradox/Entrance/bridge/flame" + strSuffix)))
		{
			return E_FAIL;
		}
	}
	return S_OK;
}

HRESULT CLevelWorld::Ready_Background(string id)
{
	if (id == "harbor-deck")
	{
		if (FAILED(Ready_HarborDeck()))
		{
			return E_FAIL;
		}
		m_HasBC7 = false;
		m_Background = move(id);
		return S_OK;
	}

	if (id.starts_with("Harbor/"))
	{
		const string path = id + ".png";
		if (FAILED(m_Assets->Load_Texture(path, path)))
		{
			return E_FAIL;
		}
		m_HasBC7 = false;
		m_Background = move(id);
		return S_OK;
	}

	auto png = "Map/" + id + ".png";
	auto dds = "BC7/" + id + ".dds";

	if (FAILED(m_Assets->Load_Texture(png, CSpriteAsset::To_Wide(png))))
	{
		return E_FAIL;
	}

	if (id.starts_with("paradox-"))
	{
		const string Key = id.substr(8);
		const string Folder = "Paradox/" + Key + "/";
		const auto Load = [&](const string& strPart)
		{
			const string Path = Folder + strPart + ".png";

			return SUCCEEDED(m_Assets->Load_Texture(Path, CSpriteAsset::To_Wide(Path)));
		};

		if ((Key == "glasssepulchre" || Key == "stillplaza") && !Load("middle"))
		{
			return E_FAIL;
		}

		const int32_t iCount = Key == "glasssepulchre" ? 7 : 6;

		for (int32_t i = 0; i < iCount; ++i)
		{
			if (Key == "stillplaza")
			{
				const string Floor = "Paradox/Board/floor/" + to_string(i) + ".png";

				if (FAILED(m_Assets->Load_Texture(Floor, CSpriteAsset::To_Wide(Floor))))
				{
					return E_FAIL;
				}
			}

			if (!Load(to_string(i)))
			{
				return E_FAIL;
			}
		}
	}

	m_HasBC7 = !id.starts_with("paradox-") && SUCCEEDED(m_Assets->Load_Texture(dds, CSpriteAsset::To_Wide(dds)));
	m_Background = move(id);

	return S_OK;
}

// 레벨마다 원형을 한 번만 등록한다. 같은 방 안의 몬스터는 이후 Clone으로 복제한다.
unique_ptr<CMonster> CLevelWorld::Create_MonsterPrototype()
{
	return CMonster::Create(m_pDevice, m_pContext);
}

NS_END
