#include "LevelVillage.h"
#include "GameInstance.h"

NS_BEGIN(Client)

static constexpr Engine::float4_t Gold{1.f, .84f, .49f, 1.f}, Pale{.95f, .92f, .97f, 1.f};
static constexpr Engine::float4_t Dark{.055f, .038f, .082f, .94f}, Border{.61f, .43f, .22f, 1.f};
static constexpr Engine::SPRITE_RECT Portal{630, 94, 228, 225};
static constexpr Engine::SPRITE_RECT RewardButton{1233, 28, 44, 42};
static constexpr Engine::SPRITE_RECT Channel{1056, 2, 221, 25};

static bool_t Hover(const Engine::SPRITE_RECT& r)
{
	const auto p = Engine::CGameInstance::Get().Get_MouseCanvasPos();

	return p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h;
}

void CLevelVillage::Draw_Party(const Shared::S2C_STATE& state)
{
	// 마을 전체 인원과 가입한 파티는 다르다. 결성 전에는 자기 상태만 표시한다.
	const auto& party = state.venus;
	int row = 0;

	for (const auto& actor : state.players)
	{
		if (party.members.empty() ? actor.id != state.me :
			find(party.members.begin(), party.members.end(), actor.id) == party.members.end())
		{
			continue;
		}

		const f32_t y = 5.f + row++ * 44.f;
		const Engine::SPRITE_RECT rect{7, y, 197, 41};
		const bool_t invite = !party.inviteFrom.empty();

		Fill(rect, invite || Hover(rect) ? Gold : Border, 101);
		Fill({8, y + 1, 195, 39}, Dark, 102);
		Queue_CanvasSprite(103, {10, y + 2, 37, 37}, "venus.job" + to_string(actor.slot.value_or(0)));
		Queue_CanvasLabel(103, {49, y + 2}, CSpriteAsset::To_Wide(actor.name.value_or(actor.id)), 12,
						  actor.id == state.me ? Engine::float4_t{.4f, .96f, 1, 1} : Pale, TEXT_ALIGN::LEFT);

		const auto label = invite ? L"초대 도착" : party.leader.empty() ? L"파티 +" :
						   actor.id == party.leader ? L"파티장" : L"파티원";

		Queue_CanvasLabel(104, {198, y + 3}, label, 11, Gold, TEXT_ALIGN::RIGHT);

		const f32_t hp = actor.maxHp > 0 ? clamp(f32_t(actor.hp) / actor.maxHp, 0.f, 1.f) : 0.f;

		Fill({49, y + 22, 150, 7}, {.19f, .08f, .1f, 1}, 103);
		Fill({49, y + 22, 150 * hp, 7}, {.86f, .12f, .16f, 1}, 104);
		Fill({49, y + 31, 150, 5}, {.09f, .49f, .91f, 1}, 104);

		if (!UIWindow_Open() && state.phase == "town" && !state.trial)
		{
			Register({UI_ACTION::TOWN_PARTY}, rect, 105);
		}
	}
}

void CLevelVillage::Draw_Harbor(const Shared::S2C_STATE& State)
{
	// 마을의 모든 플레이어를 월드 레벨이 한 번씩 그린다. 여기서는 포털과 고정 안내만 추가한다.
	const auto vGate = Cell_ToWorld(21, 8);
	const int iFrame = int(GetTickCount64() / 60 % 50);
	Queue_Sprite(RENDERGROUP::WORLD, vGate.y - 1, {vGate.x - 46, vGate.y - 16, 92, 32},
				 "Paradox/Entrance/bridge/ring" + to_string(iFrame) + ".png", {0, 0, 1, 1}, {1, 1, 1, 1}, VTXTEX_PASS::ADDITIVE);
	Queue_Sprite(RENDERGROUP::WORLD, vGate.y - 1, {vGate.x - 41, vGate.y - 176, 82, 176},
				 "Paradox/Entrance/bridge/flame" + to_string(iFrame % 25) + ".png", {0, 0, 1, 1}, {1, 1, 1, 1}, VTXTEX_PASS::ADDITIVE);
	// 화면 밖 포털은 이름만 잘려 보이지 않게 한다. 진입한 플레이어의 이름과 높이도 분리한다.
	if (World_ToCanvas(vGate).x <= 1180.f)
	{
		Queue_Label(vGate.y, {vGate.x, vGate.y - 235}, L"디레지에 레이드", 15, Gold);
	}

	Fill({1007, 8, 265, 99}, Border, 100);
	Fill({1008, 9, 263, 97}, Dark, 101);
	Label(L"CH. " + to_wstring(State.channel) + L"  항구 · 디레지에 레이드", {1009, 13, 261, 30}, 15, 102, Gold);
	Button({1018, 52, 100, 40}, L"지도 [N]", {COMBAT_ACTION::WINDOW, 0, "worldmap"}, 103);
	Button({1125, 52, 135, 40}, L"입장 [Space]", {COMBAT_ACTION::WINDOW, 0,
		   State.venus.inviteFrom.empty() ? "harbor-boarding" : "party"}, 103);

	if (!UIWindow_Open())
	{
		const auto vTop = World_ToCanvas({vGate.x - 57, vGate.y - 196});
		const auto fZoom = m_Camera.Get_Zoom();
		Register({UI_ACTION::TOWN_RAID}, {vTop.x, vTop.y, 114 * fZoom, 216 * fZoom}, 92);
		Register({UI_ACTION::TOWN_CHANNEL}, {1009, 13, 261, 30}, 103);
	}
}

bool_t CLevelVillage::Is_InsideRaidPortal(const Shared::S2C_STATE& State) const
{
	if ((!State.venus.lobby && !State.venus.harborLobby) || State.phase != "town" || State.trial)
	{
		return false;
	}

	// 클릭은 화면, 진입은 서버가 확정한 발 위치를 쓴다. 줌에 따라 입구 판정이 달라지지 않는다.
	for (const auto& Player : State.players)
	{
		if (Player.id == State.me)
		{
			const auto vFeet = Cell_ToWorld(f32_t(Player.World_X()), f32_t(Player.World_Y()));

			if (State.venus.harborLobby)
			{
				const auto vGate = Cell_ToWorld(21, 8);
				return abs(vFeet.x - vGate.x) <= 50 && abs(vFeet.y - vGate.y) <= 30;
			}

			return vFeet.x >= Portal.x && vFeet.x < Portal.x + Portal.w &&
				   vFeet.y >= Portal.y && vFeet.y < Portal.y + Portal.h;
		}
	}

	return false;
}

void CLevelVillage::Open_RaidPortal(const Shared::S2C_STATE& State)
{
	// 초대가 남아 있는 동안에는 결성 요청을 보내지 않는다.
	Open_UIWindow(!State.venus.inviteFrom.empty() ? "party" : State.venus.harborLobby ? "harbor-boarding" : "venus");
}

void CLevelVillage::Draw_Venus(const Shared::S2C_STATE& state)
{
	// 안내자는 월드 좌표에 서고 파티 명단과 보상은 화면에 고정한다.
	constexpr Engine::SPRITE_RECT guide{142, 352, 105, 198};

	Queue_Sprite(Engine::RENDERGROUP::WORLD, 549, {157, 536, 79, 16}, {}, {0, 0, 1, 1},
				 {0, 0, 0, .38f}, Engine::VTXTEX_PASS::ELLIPSE);
	Queue_Sprite(Engine::RENDERGROUP::WORLD, 550, guide, "venus.guide");
	Queue_Label(550, {194, 329}, L"요격대 테아스", 16, Gold);

	if (!UIWindow_Open())
	{
		const auto point = World_ToCanvas({guide.x, guide.y});

		Register({UI_ACTION::TOWN_PARTY}, {point.x, point.y, guide.w * m_Camera.Get_Zoom(),
										  guide.h * m_Camera.Get_Zoom()}, 83);
	}

	Queue_CanvasSprite(100, Channel, "winter.channel");
	Queue_CanvasLabel(101, {1080, 5}, L"ch0" + to_wstring(state.channel) + L".미의 여신 베누스",
					  13, Gold, TEXT_ALIGN::LEFT);
	Queue_CanvasSprite(100, {1056, 29, 177, 37}, "venus.gates");
	Fill(RewardButton, Border, 100);
	Fill({1234, 29, 42, 40}, Dark, 101);
	Queue_CanvasSprite(102, {1243, 29, 24, 24}, "venus.book");
	Queue_CanvasLabel(103, {1255, 51}, m_bRewards ? L"닫기" : L"보상", 11, Pale);

	if (m_bRewards)
	{
		Draw_Rewards(state);
	}

	// 포탈은 배경에 그려져 있다. 별도 안내판 없이 발이 들어오거나 문을 직접 누르면 창을 연다.
	if (!UIWindow_Open())
	{
		const auto world = World_ToCanvas({Portal.x, Portal.y});
		const f32_t fZoom = m_Camera.Get_Zoom();
		const Engine::SPRITE_RECT gate{world.x, world.y, Portal.w * fZoom, Portal.h * fZoom};

		Register({UI_ACTION::TOWN_CHANNEL}, Channel, 103);
		Register({UI_ACTION::VENUS_REWARDS}, RewardButton, 104);
		Register({UI_ACTION::VENUS_PORTAL}, gate, 100);
	}
}

void CLevelVillage::Draw_Rewards(const Shared::S2C_STATE&)
{
	const Engine::SPRITE_RECT panel{1071, 72, 205, 210};

	Queue_CanvasSprite(101, {1071, 72, 205, 112}, "venus.relics");
	Fill({1071, 183, 205, 99}, Border, 102);
	Fill({1072, 184, 203, 97}, Dark, 103);
	Queue_CanvasLabel(104, {1174, 189}, L"최종 관문 보상 미리보기", 13, Gold);
	Queue_CanvasSprite(104, {1081, 213, 32, 32}, "venus.silk");
	Queue_CanvasSprite(104, {1120, 213, 32, 32}, "venus.potion");
	Queue_CanvasSprite(104, {1159, 213, 32, 32}, "venus.box");
	Queue_CanvasLabel(105, {1207, 219}, L"→", 15, Gold);

	if (!m_BoxWeapon.strID.empty())
	{
		Queue_CanvasSprite(104, {1228, 213, 32, 32}, "venus." + m_BoxWeapon.strID);
	}

	Queue_CanvasLabel(105, {1174, 252}, L"상자 개봉 시 직업 에픽 1개", 12, Pale);

	if (!UIWindow_Open())
	{
		Register({UI_ACTION::TOWN_SURFACE}, panel, 103);

		if (Hover(panel))
		{
			Fill({790, 198, 277, 135}, Border, 105);
			Fill({791, 199, 275, 133}, Dark, 106);
			Queue_CanvasLabel(107, {957, 204}, L"조각난 찬사의 비단 1개", 14, Gold);
			Queue_CanvasLabel(107, {957, 228}, L"HP 회복 포션 " + to_wstring(Shared::VENUS_POTIONS) + L"개", 14, Gold);
			Queue_CanvasLabel(107, {957, 252}, L"베누스 에픽 무기 상자 1개", 14, Gold);
			Queue_CanvasSprite(107, {805, 203, 22, 22}, "venus.silk");
			Queue_CanvasSprite(107, {805, 227, 22, 22}, "venus.potion");
			Queue_CanvasSprite(107, {805, 251, 22, 22}, "venus.box");
			Queue_CanvasLabel(107, {929, 278}, L"마을에서 상자 우클릭으로 획득", 13, Pale);

			if (!m_BoxWeapon.strID.empty())
			{
				Queue_CanvasLabel(107, {929, 302}, m_BoxWeapon.strName, 13, Gold);
			}
		}
	}
}

HRESULT CLevelVillage::Ready_Venus()
{
	const auto load = [&](const string& key, const string& path)
	{
		return m_Assets->Load_Texture("venus." + key, CSpriteAsset::To_Wide(path));
	};

	if (FAILED(load("guide", "Actor/VenusGuide.png")) ||
		FAILED(load("relics", "UI/Venus/Relics.png")) || FAILED(load("gates", "UI/Venus/Gates.png")) ||
		FAILED(load("box", "Item/venus_epic_box.png")) ||
		FAILED(load("book", "UI/Venus/RewardBook.png")) ||
		FAILED(load("potion", "Item/potion.png")) ||
		FAILED(load("silk", "Item/venus_silk.png")))
	{
		return E_FAIL;
	}

	for (int i = 0; i < 3; ++i)
	{
		const auto key = "job" + to_string(i);

		if (FAILED(load(key, "UI/Classes/" + key + ".png")))
		{
			return E_FAIL;
		}
	}

	const auto& catalog = m_Assets->Catalog();
	const auto* state = IGameSession::Get().Get_Replication().Get_State();

	if (!state)
	{
		return E_FAIL;
	}

	m_BoxWeapon = Read_VenusWeapon(catalog, state->job);

	if (!m_BoxWeapon.strID.empty() && FAILED(load(m_BoxWeapon.strID, "Item/" + m_BoxWeapon.strID + ".png")))
	{
		return E_FAIL;
	}

	return S_OK;
}

NS_END
