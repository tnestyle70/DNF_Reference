#include "WindowFlowFixture.h"
#include "Character.h"
#include "LevelRaid.h"
#include "FieldOverlay.h"
#include "PlayerController.h"
#include "Renderer.h"
#include "SpriteObject.h"
#include "VenusReward.h"
#include "Effect_Venus.h"
#include "VenusAreas.h"
#include "../../Test_Defines.h"
#include <string_view>

using namespace Client;
using namespace Engine;

#define REQUIRE(expr)                                                                                                  \
	do                                                                                                                 \
	{                                                                                                                  \
		if (!(expr))                                                                                                   \
		{                                                                                                              \
			std::printf("Effect check failed at %d: %s\n", __LINE__, #expr);                                           \
			return false;                                                                                              \
		}                                                                                                              \
	} while (false)

// 실제 HUD와 몸이 읽는 외형을 확인한다. 경계의 바로 위와 경계를 함께 검사해야 반올림 오류를 찾을 수 있다.
static bool Check_VenusLooks(const CSpriteAsset& assets)
{
	REQUIRE(!assets.Venus_Look(0, 100, 100) && !assets.Venus_Look(4, 100, 100));

	const auto* first = assets.Venus_Look(1, 1, 100);
	const auto* second = assets.Venus_Look(2, 1, 100);
	REQUIRE(first && first->title == L"자조하는 세레이나" && first->scale == 1.25f && first->phase == 1);
	REQUIRE(second && second->title == L"자신이 넘치는 루디스" && second->scale == 1.25f && second->phase == 1);
	REQUIRE(
		first->portrait == "Raid/Hud/sereina.png" && first->iMaxLines == 2500 &&
		first->idle.sheet.strTexture == "Raid/sereina/idle.png");
	REQUIRE(
		second->portrait == "Raid/Hud/ludis.png" && second->iMaxLines == 2500 &&
		second->idle.sheet.strTexture == "Raid/ludis/idle.png");

	struct Sample
	{
		int hp, maxHp, phase;
		const char* folder;
	};
	constexpr Sample samples[] = {
		{100, 100, 1, "venus"},
		{76, 100, 1, "venus"},
		{75, 100, 2, "venus2"},
		{51, 100, 2, "venus2"},
		{50, 100, 3, "venus3"},
		{26, 100, 3, "venus3"},
		{25, 100, 4, "venus4"},
		{0, 100, 4, "venus4"},
		{0, 0, 1, "venus"},
		{76, 101, 1, "venus"},
		{75, 101, 2, "venus2"}};

	for (const auto& sample : samples)
	{
		const auto* look = assets.Venus_Look(3, sample.hp, sample.maxHp);
		constexpr const wchar_t* titles[] =
			{L"미의 여신 베누스", L"황금의 광채 베누스", L"욕망과 미의 여신 베누스", L"폭주하는 욕망의 현신"};

		REQUIRE(look && look->title == titles[sample.phase - 1] && look->scale == 1.f && look->phase == sample.phase);
		REQUIRE(look->portrait == std::string("Raid/Hud/") + sample.folder + ".png");
		REQUIRE(look->iMaxLines == 6325 && look->iLevel == 145);

		const std::string path = std::string("Raid/") + sample.folder + "/";
		REQUIRE(look->idle.sheet.strTexture == path + "idle.png");
		REQUIRE(look->attack.sheet.strTexture == path + "attack.png");
		REQUIRE(look->effect.sheet.strTexture == path + "effect.png");
	}

	return true;
}

bool CWindowFlowFixture::Check_Effects(CLevelCombat& raid, Shared::S2C_STATE state, const Capture& capture)
{
	// 대기 지역과 세 관문은 네 위치지만 1·2관문은 같은 배경을 쓴다. 서버 표본은 아래의 재생 검사에 남긴다.
	Shared::S2C_STATE stage{};
	stage.map = "dock";
	REQUIRE(raid.World_Background(stage) == "dock");
	stage.venus.lobby = true;
	REQUIRE(raid.World_Background(stage) == "venus-lobby");
	stage.venus.lobby = false;
	stage.map = "vault";
	REQUIRE(raid.World_Background(stage) == "vault");

	for (uint8_t gate = 1; gate <= 3; ++gate)
	{
		stage.venus.gate = gate;
		REQUIRE(raid.World_Background(stage) == (gate == 3 ? "venus-chapel" : "venus-hall"));
	}

	auto& stageBoss = stage.enemies.emplace_back();
	stageBoss.kind = "warden";
	stageBoss.maxHp = 10000;
	stageBoss.hp = 5001;
	REQUIRE(raid.World_Background(stage) == "venus-chapel");
	stageBoss.hp = 5000;
	REQUIRE(raid.World_Background(stage) == "venus-plaza");
	stage.enemies.clear();
	stage.phase = "victory";
	REQUIRE(raid.World_Background(stage) == "venus-plaza");
	stage.phase = "battle";
	stage.venus.gate = 1;
	auto& lock = stage.bossCues.emplace_back();
	lock.sequenceId = "venus.1.1.sink";
	lock.hitTick = 12;
	lock.endTick = 100;
	lock.stage = "telegraph";
	REQUIRE(raid.World_Background(stage) == "venus-hall");
	stage.tick = 12;
	lock.stage = "impact";
	REQUIRE(raid.World_Background(stage) == "venus-prison");
	lock.effectId = "venus.shatter";
	REQUIRE(raid.World_Background(stage) == "venus-hall");

	REQUIRE(Check_VenusLooks(*raid.m_Assets));

	auto* level = dynamic_cast<CLevelRaid*>(&raid);
	REQUIRE(level);
	REQUIRE(level->Update_HealthTrail(3, 1., 100.) == 1.);
	REQUIRE(level->Update_HealthTrail(3, .5, 150.) == 1.);
	REQUIRE(level->Update_HealthTrail(3, .5, 425.) == .75);
	REQUIRE(level->Update_HealthTrail(3, .5, 700.) == .5);
	REQUIRE(level->Update_HealthTrail(3, 0., 725.) == 0.);
	REQUIRE(level->Update_HealthTrail(2, 1., 750.) == 1.);

	// 입장할 때 받은 배우, 장비, 보스, 스킬 표를 그대로 쓴다. 비교할 두 그림의 발 위치만 고정한다.
	const auto owner = std::find_if(
		state.players.begin(),
		state.players.end(),
		[&](const auto& actor)
		{
			return actor.id == state.me;
		});
	const auto boss = std::find_if(
		state.enemies.begin(),
		state.enemies.end(),
		[](const auto& actor)
		{
			return actor.kind == "warden";
		});

	REQUIRE(owner != state.players.end() && owner->slot == 0 && owner->weapon == "odyssey");
	REQUIRE(boss != state.enemies.end() && boss->maxHp > 0 && state.skills.size() == CKeyBindings::g_iCombatSlots);
	state.players = {*owner};
	state.enemies = {*boss};

	auto& player = state.players.front();
	auto& warden = state.enemies.front();
	player.x = 9;
	warden.x = 14;
	player.y = warden.y = 6;
	player.facing = 1;
	warden.facing = -1;
	state.party = 1;
	state.venus.members = {state.me};
	state.destination.reset();
	state.drops.clear();
	state.bossAction = "idle";
	state.warnings.clear();
	state.bossCues.clear();
	state.casts.clear();

	auto& ui = CUIInputRouter::Get();
	ui.Reset();
	raid.m_Actors.clear();
	REQUIRE(raid.m_Camera.Set_Zoom(1.f));
	raid.m_Camera.Follow(raid.Cell_ToWorld(9, 6), {640, 430}, {40, 250, 1240, 610});
	raid.m_Camera.Update_Priority();
	// 느린 장치에서 직전 프레임이 이미 감금으로 전환됐을 수 있다. 이 표본은 감금 cue를 비운 뒤다.
	REQUIRE(SUCCEEDED(raid.Ready_Background(raid.World_Background(state))));
	REQUIRE(raid.World_Background(state) == raid.m_Background);

	const auto shot = [&](const wchar_t* file, double fraction, std::string_view strSheet = {}, int iCell = 0) -> bool
	{
		// 외형별 표본은 서로 다른 시점이다. 전환 중 프레임은 뒤의 연속 장면에서 따로 검사한다.
		level->m_bInChapel = false;
		level->m_iPlazaTick.reset();
		const auto map = raid.World_Background(state);
		const bool prison = std::any_of(state.bossCues.begin(), state.bossCues.end(), [&](const auto& cue)
		{
			return cue.sequenceId == "venus.1.1.sink" && cue.effectId != "venus.shatter" &&
				   cue.stage == "impact" && state.tick >= cue.hitTick && state.tick < cue.endTick;
		});
		REQUIRE(map == (state.venus.gate == 3 ? (warden.hp <= warden.maxHp / 2 ? "venus-plaza" : "venus-chapel") :
						state.venus.gate == 1 && prison ? "venus-prison" : "venus-hall"));
		REQUIRE(map == raid.m_Background || SUCCEEDED(raid.Ready_Background(map)));

		const auto background = raid.Use_BC7() && raid.m_HasBC7 ? "BC7/" + map + ".dds" : "Map/" + map + ".png";
		CNetworkManager::Get().Tick();

		constexpr double tickMs = 1000. / Shared::TICKS_PER_SECOND;
		const double sample = state.tick * tickMs;
		const double now = sample + fraction * tickMs;
		raid.Sync_Actors(state, sample);

		// 30Hz 이동 패킷이 같은 전투 틱에 도착해도 보스와 스킬의 재생 시간은 이어진다.
		raid.Sync_Actors(state, sample + 1000. / Shared::SERVER_TICKS_PER_SECOND);
		REQUIRE(raid.Sample_Time() == sample);
		if (state.hits.empty())
		{
			raid.m_Hits.clear();
		}
		else
		{
			raid.On_Snapshot(state, sample);
			raid.On_Snapshot(state, sample);
			REQUIRE(raid.m_Hits.size() == 4 && raid.m_CriticalTimes.size() == 4 && raid.m_iCombo == 15);
		}
		REQUIRE(raid.m_Actors.contains(player.id) && raid.m_Actors.contains(warden.id));

		for (const bool withEffect : {false, true})
		{
			ui.Begin_Frame();
			CGameInstance::Get().m_pRenderer->Clear();
			raid.m_Used = raid.m_UsedOverlays = 0;
			raid.Queue_Sprite(
				RENDERGROUP::PRIORITY,
				0,
				{0, 0, 1280, 720},
				background,
				{0, 0, 1, 1},
				{1, 1, 1, 1},
				VTXTEX_PASS::DEFAULT);
			raid.Draw_Obstacles(state);

			if (!strSheet.empty())
			{
				// 거울, 보석, 조명 같은 전용 연출이 시트를 대체하는 단계도 원본 시트를 따로 검증한다.
				const auto& cue = state.bossCues.front();
				const auto* row = CEffect_Venus::Find_Branch(*raid.m_Assets, cue, state.venus.gate);
				REQUIRE(row);
				const float t = (iCell + .5f) / 16.f;
				const float wind = row->at("windup");
				const float at = cue.stage == "impact" ? wind + t * 8.f : wind * t;
				raid.m_Visuals.clear();
				CEffect_Venus::Draw_Branch(*row, at, raid.Cell_ToWorld(float(cue.x), float(cue.y)),
										  raid.Cell_ToWorld(float(warden.x), float(warden.y)), 0, raid.m_Visuals);
				for (const auto& item : raid.m_Visuals)
				{
					raid.Queue_Sprite(RENDERGROUP::EFFECT, 0, item.rect, item.key, item.uv, item.color, item.pass);
				}
				raid.Draw_CombatHUD(state, now);
			}
			else if (withEffect)
			{
				raid.Compose_World(state, now);
			}
			else
			{
				// 비교용 프레임에도 같은 배우 동작과 경고 원을 둔다. 시전 이력을 바꾸는 Evaluate만 건너뛴다.
				raid.Draw_Warnings(state, raid.Elapsed_Ticks(now), {-1, -1, 1282, 722});
				raid.Draw_CombatHUD(state, now);
			}

			raid.Draw_Actors(state, now);
			ui.End_Frame();

			if (!strSheet.empty())
			{
				// 경고 원·보스·공통 타격광까지 같은 시각에 그린다. 비교 프레임에서는 전용 시트만
				// 투명하게 해서 공통 연출의 변화만으로 512픽셀 차이 검사가 통과하지 않도록 한다.
				int iSubmitted = 0;
				for (size_t i = 0; i < raid.m_Used; ++i)
				{
					for (auto& Quad : raid.m_Sprites[i]->m_Quads)
					{
						if (!Quad.strTexture.starts_with("Raid/") || Quad.strTexture.find("/fx-") == std::string::npos)
						{
							continue;
						}
						REQUIRE(Quad.strTexture == strSheet && Quad.vColor.w > 0.f);
						REQUIRE(Quad.ePass == VTXTEX_PASS::ALPHA_BLEND);
						REQUIRE(Quad.Rect.w > 0.f && Quad.Rect.w == Quad.Rect.h);
						REQUIRE(Quad.vUV.x == (iCell % 4) * .25f && Quad.vUV.y == (iCell / 4) * .25f);
						REQUIRE(Quad.vUV.z == .25f && Quad.vUV.w == .25f);
						++iSubmitted;
						if (!withEffect)
						{
							Quad.vColor.w = 0.f;
						}
					}
				}
				REQUIRE(iSubmitted == 1);
			}

			for (size_t i = 0; i < raid.m_UsedOverlays; ++i)
			{
				const auto& item = raid.m_Overlays[i];

				if (item->Is_Text())
				{
					REQUIRE(item->m_Text.find(L"대기 마을 귀환") == std::wstring::npos);
					REQUIRE(item->m_Text.find(L"찬사의 보석") == std::wstring::npos);
					REQUIRE(item->m_Text.find(L"표시된 원 밖") == std::wstring::npos);
				}
			}

			REQUIRE(capture(raid, withEffect ? file : nullptr, warden.id.starts_with("zile.") ? L"러블리 자일" : L"보스-", {170, 86, 1110, 594}));
		}

		const auto visible = std::count_if(
			raid.m_Visuals.begin(),
			raid.m_Visuals.end(),
			[](const auto& layer)
			{
				return layer.color.w > 0 && layer.rect.w > 0 && layer.rect.h > 0 &&
					   CEffect::Is_Visible(layer.rect, {0, 0, 1280, 720}, layer.rotation);
			});

		// 원본 레이어를 미리 합성한 기술은 한 장만 제출해도 된다. 지정한 시트가 실제로
		// 화면에 있고 다른 직업의 검기를 섞지 않았을 때만 한 번의 제출을 인정한다.
		if (!state.casts.empty())
		{
			constexpr const char* replays[] = {
				nullptr,
				"hookshot",
				nullptr,
				"thrust",
				"tide",
				"gale",
				"uppercut",
				"cannonkick",
				"pierce",
				"bisection",
				"deepwater",
				nullptr,
				"hull",
				"wave",
				"riptide"};
			static_assert(std::size(replays) == CKeyBindings::g_iCombatSlots);
			const auto& attack = state.casts.front();
			REQUIRE(attack.skill < std::size(replays));

			const auto* replay = replays[attack.skill];
			const std::string expected = replay ? std::string("effect/breaker.") + replay : "";

			// Compose_World에서 텍스처 키는 시각화 요청을 떠나 실제 제출한 쿼드로 이동한다.
			bool bSubmitted = false;

			for (size_t i = 0; i < raid.m_Used; ++i)
			{
				for (const auto& quad : raid.m_Sprites[i]->m_Quads)
				{
					REQUIRE(!quad.strTexture.starts_with("effect/weaponmaster."));
					REQUIRE(!quad.strTexture.starts_with("effect/ghostblade."));
					bSubmitted |=
						quad.strTexture == expected && quad.vColor.w > 0 && quad.Rect.w > 0 && quad.Rect.h > 0;
				}
			}

			if (replay && (attack.skill != 1 || attack.effectId == "q"))
			{
				REQUIRE(bSubmitted && visible >= 1);

				return true;
			}
		}

		REQUIRE(visible >= (strSheet.empty() ? 2 : 1));

		return true;
	};

	// 키마다 그림을 읽을 시점만 정한다. 슬롯은 현재 프로필의 실제 전투 바인딩에서 찾는다.
	struct SkillShot
	{
		int key;
		const wchar_t* file;
		double progress;
	};
	constexpr SkillShot skills[] = {
		{VK_SPACE, L"effect-basic.png", .43},
		{'Q', L"effect-q.png", .50},
		{'W', L"effect-w.png", .47},
		{'E', L"effect-e.png", .39},
		{'R', L"effect-r.png", .40},
		{'T', L"effect-t.png", .50},
		{'Y', L"effect-y.png", .37},
		{VK_CONTROL, L"effect-ctrl.png", .64},
		{'A', L"effect-a.png", .35},
		{'S', L"effect-s.png", .36},
		{'D', L"effect-d.png", .73},
		{'F', L"effect-f.png", .46},
		{'G', L"effect-g.png", .40},
		{'H', L"effect-h.png", .43},
		{VK_MENU, L"effect-alt.png", .73}};
	static_assert(std::size(skills) == CKeyBindings::g_iCombatSlots);
	const auto& keys = CPlayerController::Get().Get_Bindings().Get_Keys();
	const auto first = keys.begin() + CKeyBindings::g_iMovementKeys;
	auto& cast = state.casts.emplace_back();
	cast.id = player.id;
	cast.job = state.job;
	cast.facing = player.facing;
	cast.originX = player.x;
	cast.originY = player.y;
	cast.node = state.profile.tree;
	cast.targetId = warden.id;
	cast.x = warden.x;
	cast.y = warden.y;

	uint64_t start = 100;

	for (const auto& skill : skills)
	{
		const auto key = std::find(first, keys.end(), skill.key);
		REQUIRE(key != keys.end());
		cast.skill = static_cast<uint8_t>(key - first);
		cast.effectId = state.skills[cast.skill].effectId;
		cast.total = skill.key == VK_MENU ? Shared::BREAKER_ALT_TICKS :
					 skill.key == VK_CONTROL ? Shared::BREAKER_CTRL_TICKS : 8;

		const double elapsed = cast.total * skill.progress;
		const int whole = static_cast<int>(elapsed);
		cast.left = cast.total - whole;
		state.tick = start + whole;
		REQUIRE(shot(skill.file, elapsed - whole));

		// W 직후의 E는 나무통이 남은 상태에서 시전한다. 다른 장면은 충분한 시간 차를 둔다.
		start += skill.key == 'W' ? 12 : 160;
	}

	state.casts.clear();
	player.x = 8;
	raid.m_Actors.clear();
	struct BossShot
	{
		uint8_t gate;
		const char* pattern;
		int elapsed;
		const wchar_t* file;
	};
	constexpr BossShot patterns[] = {
		{1, "tide", 30, L"effect-venus-1-tide.png"},
		{1, "sink", 16, L"effect-venus-1-sink.png"},
		{2, "tide", 23, L"effect-venus-2-tide.png"},
		{2, "sink", 24, L"effect-venus-2-sink.png"},
		{3, "tide", 17, L"effect-venus-3-gem.png"},
		{3, "tide", 40, L"effect-venus-3-impact.png"},
		{3, "sink", 25, L"effect-venus-3-sink.png"}};

	for (const auto& pattern : patterns)
	{
		state.venus.gate = pattern.gate;
		state.tick = start + pattern.elapsed;
		state.warnings.clear();
		state.bossCues.clear();

		auto& cue = state.bossCues.emplace_back();
		cue.patternId = pattern.pattern;

		const bool tide = cue.patternId == "tide";
		const int windup = tide ? 38 : 30;
		cue.x = player.x;
		cue.y = player.y;
		cue.radius = tide ? 2 : 3;
		cue.sequenceId = "michaela." + cue.patternId;
		cue.occurrenceId = "vault/" + std::to_string(start) + "/" + cue.patternId;
		cue.startTick = start;
		cue.hitTick = start + windup;
		cue.endTick = cue.hitTick + 8;

		const bool warning = state.tick < cue.hitTick;
		cue.stage = warning ? "telegraph" : "impact";
		cue.effectId = warning ? (tide ? "boss.warning" : "boss.halo") : (tide ? "boss.impact" : "boss.wave");

		if (warning)
		{
			state.warnings.push_back({cue.x, cue.y, cue.radius, windup - pattern.elapsed, windup});
		}

		if (pattern.gate == 3 && tide)
		{
			const auto Document = json::parse(std::ifstream("VenusTide.json"));
			const auto Target = cue;

			for (const auto& Cell : Document.at("formation").at("cells"))
			{
				auto Gem = Target;
				Gem.x = Cell.at(0);
				Gem.y = Cell.at(1);
				Gem.circleIndex = static_cast<uint32_t>(state.bossCues.size());
				state.bossCues.push_back(Gem);

				if (warning)
				{
					state.warnings.push_back({Gem.x, Gem.y, Gem.radius, windup - pattern.elapsed, windup});
				}
			}
		}

		// 21-20-35 영상 73초의 HUD 표본. 서버에 없는 두 보조 막대는 비교용 사본에서만 공급한다.
		const bool reference = pattern.gate == 3 && tide;

		if (reference)
		{
			warden.maxHp = 10000;
			warden.hp = 7291;
			level->m_BossMeters = {.63f, .49f, 100};
		}
		else
		{
			warden.hp = pattern.gate == 3 ? warden.maxHp / 4 : warden.maxHp;
		}

		REQUIRE(shot(pattern.file, 0.));

		if (reference)
		{
			int iLineLabels = 0;
			bool face = false, orange = false, percent = false, title = false;

			for (size_t i = 0; i < raid.m_UsedOverlays; ++i)
			{
				const auto& overlay = *raid.m_Overlays[i];

				if (overlay.Is_Text())
				{
					if (overlay.m_Text == L"×4612")
					{
						REQUIRE(overlay.m_Font == raid.m_Assets->Font(14, false));
						REQUIRE(overlay.m_Align == TEXT_ALIGN::RIGHT && overlay.m_Point.x == 550 && overlay.m_Point.y == 31);
						++iLineLabels;
					}

					percent |= overlay.m_Text == L"72.91%";
					title |= overlay.m_Text == L"Lv145 보스- 황금의 광채 베누스";
					continue;
				}

				const auto& quad = overlay.m_Quad;

				REQUIRE(!quad.strTexture.starts_with("hud/digit") && quad.strTexture != "hud/times");
				face |= quad.strTexture == "Raid/Hud/venus2.png" && quad.Rect.w == 24 && quad.Rect.h == 24;
				orange |= quad.strTexture == "hud/orange" && quad.Rect.w > 0 && quad.Rect.w < 489;
			}

			REQUIRE(iLineLabels == 1 && face && orange && percent && title);
			level->m_BossMeters = {};
		}

		start += 150;
	}

	std::puts("PASS WARP effect pixel comparisons for basic attack, 14 bound skills, 6 Venus patterns and impact");

	// 위의 michaela.* 패킷은 기존 시연을 그대로 검사한다. 새 패킷은 관문·외형·패턴별로
	// 카탈로그의 시간을 읽어 첫 번째 표적 하나에서 전조와 충격 시트를 따로 대조한다.
	struct VenusForm
	{
		uint8_t gate, phase;
		const char* folder;
	};
	constexpr VenusForm Forms[] = {
		{1, 1, "sereina"}, {2, 1, "ludis"}, {3, 1, "venus"}, {3, 2, "venus2"}, {3, 3, "venus3"}, {3, 4, "venus4"}};
	const auto& Rows = raid.m_Assets->Catalog().at("venusPatterns");
	REQUIRE(Rows.is_array() && Rows.size() == std::size(Forms) * 2);
	for (const auto& Form : Forms)
	{
		state.venus.gate = Form.gate;
		warden.maxHp = 10000;
		warden.hp = warden.maxHp - (Form.phase - 1) * 2500;
		const auto* pLook = raid.m_Assets->Venus_Look(Form.gate, warden.hp, warden.maxHp);
		REQUIRE(pLook && pLook->phase == Form.phase);
		for (const std::string strPattern : {"tide", "sink"})
		{
			const auto Row = std::find_if(Rows.begin(), Rows.end(), [&](const auto& Entry)
			{
				return Entry.at("gate") == Form.gate && Entry.at("phase") == Form.phase && Entry.at("id") == strPattern;
			});
			REQUIRE(Row != Rows.end());
			const auto iWindup = Row->at("windup").get<int>();
			const auto iImpact = std::max(8, Row->value("logicDuration", 1));
			REQUIRE(iWindup > 0);
			state.bossCues.clear();
			auto& Cue = state.bossCues.emplace_back();
			Cue.x = player.x;
			Cue.y = player.y;
			Cue.radius = Row->at("radius").get<double>();
			Cue.patternId = strPattern;
			Cue.sequenceId = "venus." + std::to_string(Form.gate) + "." + std::to_string(Form.phase) + "." + strPattern;
			Cue.occurrenceId = "vault/" + std::to_string(start) + "/" + strPattern;
			Cue.startTick = start;
			Cue.hitTick = start + iWindup;
			Cue.endTick = Cue.hitTick + iImpact;

			for (const bool bReady : {true, false})
			{
				// 16칸 시트의 6번과 3번 셀 한가운데를 고른다. 서로 다른 전조 길이와
				// 정수 틱 사이의 보간을 포함하고 셀 전환점의 부동소수점 오차를 피한다.
				const int iCell = bReady ? 6 : 3;
				const double fElapsed = (iCell + .5) / 16. * (bReady ? iWindup : iImpact);
				const auto iElapsed = static_cast<int>(fElapsed);
				state.tick = (bReady ? Cue.startTick : Cue.hitTick) + iElapsed;
				Cue.stage = bReady ? "telegraph" : "impact";
				Cue.effectId = Row->at(bReady ? "telegraphEffect" : "impactEffect").get<std::string>();
				state.warnings.clear();
				if (bReady)
				{
					state.warnings.push_back({Cue.x, Cue.y, Cue.radius, iWindup - iElapsed, iWindup});
				}
				const auto strName = std::string("effect-venus-") + Form.folder + "-" + strPattern +
									 (bReady ? "-ready.png" : "-impact.png");
				const auto strSheet = std::string("Raid/") + Form.folder + "/fx-" + strPattern +
									  (bReady ? "-ready.png" : ".png");
				const std::wstring strFile(strName.begin(), strName.end());
				REQUIRE(shot(strFile.c_str(), fElapsed - iElapsed, strSheet, iCell));
			}
			// 첫 원이 사라진 뒤에도 서버는 뒤따르는 원의 판정이 끝날 때까지 strike를 보낸다.
			// 매 틱 같은 보스 사본을 조립하여 공격 자세가 다시 시작되지 않는지 확인한다.
			const auto& Body = raid.m_Actors.at(warden.id);
			int iStarts{};
			bool bPrevious{};
			for (int i = -iWindup; i < iImpact; ++i)
			{
				state.tick = start + iWindup + i;
				state.bossAction = i < 0 ? "idle" : "strike";
				Cue.circleIndex = i < 8 ? 0 : 1;
				Cue.stage = i < 0 ? "telegraph" : "impact";
				Cue.hitTick = start + iWindup + (i < 8 ? 0 : 8);
				Body->Compose(state, state.tick * 50., 0.f);
				const auto Layers = Body->Get_Layers();
				REQUIRE(Layers.size() >= 2);
				const bool bAttack = Layers[1].strTexture.ends_with("/attack.png");
				if (bAttack && !bPrevious)
				{
					++iStarts;
				}
				bPrevious = bAttack;
				REQUIRE(i || bAttack);
			}
			REQUIRE(iStarts == 1);
			state.bossAction = "idle";
			start += Row->at("period").get<uint64_t>();
		}
	}
	std::puts("PASS WARP 6 Venus forms x 2 patterns x ready/impact, isolated sheet pixel comparisons");
	std::puts("PASS Venus 12 single attacks, sustained strike and delayed circles");

	// 실제 서버와 같은 원 배치를 사용해서 시트 한 장 외에 전장 연출과 타격 단계도 검사한다.
	const auto oldID = warden.id;
	for (const auto& Row : Rows)
	{
		const auto form = Row.at("formation").get<std::string>();
		state.venus.gate = Row.at("gate").get<uint8_t>();
		const int phase = Row.at("phase");
		const int wind = Row.at("windup");
		const int duration = Row.at("logicDuration");
		warden.hp = warden.maxHp - (phase - 1) * 2500;
		warden.x = 12;
		warden.y = form == "spotlight" ? 4 : 6;
		player.x = 9;
		player.y = 7;
		const auto strPattern = Row.at("id").get<std::string>();
		const auto sequence = "venus." + std::to_string(state.venus.gate) + "." + std::to_string(phase) + "." + strPattern;
		auto areas = Shared::Venus_Areas(form);
		constexpr Shared::VENUS_AREA Hearts[]{{9, 7, 0, 8}, {6, 7, 12, 8}, {12, 7, 12, 8}};
		if (form == "hearts")
		{
			areas = Hearts;
		}
		REQUIRE(!areas.empty());
		if (form == "constellation")
		{
			// 4번의 이전 발 위치를 기록하고, 세로 열은 고정된 그리드 위에서 왼쪽부터 진행한다.
			constexpr Shared::VENUS_AREA Trail[]{{17, 5}, {12, 7}, {9, 9}, {7, 8}};
			static_assert(std::size(Trail) == Shared::VENUS_STAR_COUNT);
			REQUIRE(wind == Shared::VENUS_STAR_WINDUP && wind + duration == Shared::VENUS_STAR_TICKS);
			player.x = 4;
			player.y = 9;
			warden.x = 9;
			warden.y = 9;
			for (auto [elapsed, file] : std::initializer_list<std::pair<int, const wchar_t*>>{
				{15, L"effect-stage-constellation-3-ready.png"}, {26, L"effect-stage-constellation-3-impact.png"},
				{37, L"venus-stars-track.png"}, {70, L"venus-stars-line.png"}, {95, L"venus-stars-sweep.png"},
				{119, L"venus-stars-land.png"}})
			{
				state.tick = start + elapsed;
				state.bossCues.clear();
				state.warnings.clear();
				const auto Emit = [&](int x, int y, uint32_t index, int hit, int end, double radius)
				{
					auto& cue = state.bossCues.emplace_back();
					cue.sequenceId = sequence;
					cue.patternId = strPattern;
					cue.occurrenceId = "demo/" + std::to_string(start);
					cue.circleIndex = index;
					cue.x = x;
					cue.y = y;
					cue.radius = radius;
					cue.startTick = start;
					cue.hitTick = start + hit;
					cue.endTick = start + end;
					cue.stage = elapsed < hit ? "telegraph" : "impact";
					cue.effectId = Row.at(elapsed < hit ? "telegraphEffect" : "impactEffect").get<std::string>();
				};
				for (uint32_t i = 0; i < std::size(Trail); ++i)
				{
					const int record = int(i) * Shared::VENUS_STAR_STEP, hit = record + wind;
					if (elapsed >= record && elapsed < hit + Shared::VENUS_STAR_TAIL)
					{
						Emit(Trail[i].x, Trail[i].y, i, hit, hit + Shared::VENUS_STAR_TAIL, 2.);
					}
				}
				if (elapsed >= Shared::VENUS_STAR_LINE_READY)
				{
					uint32_t index = Shared::VENUS_STAR_LINE_INDEX;
					for (int y : Shared::VENUS_STAR_LINE_Y)
					{
						Emit(int(std::round(Shared::Venus_StarLineX(elapsed))), y, index++,
							 Shared::VENUS_STAR_LINE_HIT, Shared::VENUS_STAR_TICKS, 2. * Shared::VENUS_STAR_LINE_RADIUS_SCALE);
					}
				}

				REQUIRE(shot(file, .25));
				if (elapsed == 26 || elapsed == 95)
				{
					int lights = 0, shadows = 0;
					for (size_t i = 0; i < raid.m_Used; ++i)
					{
						for (const auto& q : raid.m_Sprites[i]->m_Quads)
						{
							if (q.strTexture.starts_with("Raid/venus3/stars/starboom"))
							{
								lights += q.ePass == VTXTEX_PASS::REPLAY_LIGHT;
								shadows += q.ePass == VTXTEX_PASS::ALPHA_BLEND;
							}
						}
					}
					REQUIRE(lights >= 4 && shadows >= 4);
				}
				if (elapsed == 37)
				{
					for (uint16_t i = 0; i < 4; ++i)
					{
						state.hits.push_back({uint64_t(12 + i), state.me, warden.id, i == 3 ? 290 : 40, true,
											 uint16_t(12 + i), warden.x, warden.y, state.tick - 6 + i * 2});
					}
					REQUIRE(shot(L"venus-combo.png", .25));
					state.hits.clear();
				}
			}
			start += Row.at("period").get<uint64_t>();
			continue;
		}
		for (const bool ready : {true, false})
		{
			const int elapsed = ready ? wind * 2 / 3 : wind + (form == "spotlight" ? 26 : 4);
			state.tick = start + elapsed;
			state.bossCues.clear();
			state.warnings.clear();
			warden.id = form == "prison" && !ready ? "zile." + player.id : oldID;
			if (form == "prison" && !ready)
			{
				warden.x = areas.front().x;
				warden.y = areas.front().y;
			}
			uint32_t index{};
			for (const auto& area : areas)
			{
				const int hit = wind + area.delay;
				const int end = area.duration ? std::min(wind + duration, hit + std::max(8, area.duration)) : wind + duration;
				const auto i = index++;
				if (end <= elapsed)
				{
					continue;
				}
				auto& cue = state.bossCues.emplace_back();
				cue.sequenceId = sequence;
				cue.patternId = strPattern;
				cue.occurrenceId = "demo/" + std::to_string(start);
				cue.circleIndex = i;
				cue.x = area.x;
				cue.y = area.y;
				cue.radius = Row.at("radius").get<double>();
				cue.startTick = start;
				cue.hitTick = start + hit;
				cue.endTick = start + end;
				cue.stage = elapsed < hit ? "telegraph" : "impact";
				cue.effectId = Row.at(elapsed < hit ? "telegraphEffect" : "impactEffect").get<std::string>();
				if (elapsed < hit && form != "spotlight" && form != "mirror" && form != "threads" &&
					form != "corridor" && form != "prison")
				{
					state.warnings.push_back({cue.x, cue.y, cue.radius, hit - elapsed, hit});
				}
			}
			if (!ready && form == "spotlight")
			{
				auto bind = state.bossCues.front();
				bind.occurrenceId = player.id;
				bind.effectId = "venus.bind";
				bind.x = player.x;
				bind.y = player.y;
				bind.startTick = bind.hitTick;
				bind.hitTick = bind.endTick - 14;
				state.bossCues.push_back(bind);
				REQUIRE(CEffect_Venus::Get_BindLift(state, player.id, 0) > 150.f);
				REQUIRE(CEffect_Venus::Get_BindLift(state, "other", 0) == 0);
			}
			const auto name = "effect-stage-" + form + "-" + std::to_string(phase) + (ready ? "-ready.png" : "-impact.png");
			REQUIRE(shot(std::wstring(name.begin(), name.end()).c_str(), .25));
			if (form == "prison" && !ready)
			{
				bool leather = false, rope = false;
				for (size_t i = 0; i < raid.m_Used; ++i)
				{
					for (const auto& item : raid.m_Sprites[i]->m_Quads)
					{
						leather |= item.strTexture == "Raid/sereina/prison-leather.png";
						rope |= item.strTexture == "Raid/sereina/prison-rope.png";
					}
				}
				REQUIRE(leather && rope);
				// 발 위치가 자일과 겹쳐도 가방과 자물쇠는 플레이어보다 먼저 그린다.
				std::vector<FIELD_VISUAL> layers;
				CEffect_Venus::Evaluate(state, .25f, *raid.m_Assets, raid.m_Effects, layers);
				REQUIRE(!layers.empty());
				for (const auto& part : layers)
				{
					REQUIRE(part.ground && !part.canvas);
				}
			}
			if (form == "constellation" || form == "gemini")
			{
				bool target = false;
				for (size_t i = 0; i < raid.m_UsedOverlays; ++i)
				{
					const auto& item = raid.m_Overlays[i];
					target |= item->Is_Text() && item->m_Text.find(L"보스- 수선화 별자리") != std::wstring::npos;
				}
				REQUIRE(target);
				// 원이 다섯 개여도 내 머리에 붙는 푸른 점은 한 벌이다.
				const auto points = std::count_if(raid.m_Visuals.begin(), raid.m_Visuals.end(), [](const auto& part)
				{
					return !part.ground && part.pass == VTXTEX_PASS::ELLIPSE &&
						   part.rect.w == 14.f && part.stroke == 2.4f;
				});
				REQUIRE(points == 4);
			}
			if (form == "mirror" && ready)
			{
				bool mirror = false;
				for (size_t i = 0; i < raid.m_Used; ++i)
				{
					for (const auto& item : raid.m_Sprites[i]->m_Quads)
					{
						mirror |= item.strTexture == "Raid/venus/mirror.png";
						REQUIRE(item.strTexture != "effect/boss.warning");
					}
				}
				REQUIRE(mirror && state.warnings.empty());
			}
		}
		warden.id = oldID;
		start += Row.at("period").get<uint64_t>();
	}
	std::puts("PASS WARP 12 Venus formations, mirror, spotlight and bound character");

	// 합성 확인용 네 사본이다. 네트워크의 파티 상태는 바꾸지 않고 같은 장비를 대기와 시전에 각각 그린다.
	Shared::S2C_STATE lineup{};
	lineup.map = state.map;
	lineup.venus.gate = 3;
	lineup.tick = start;

	const auto background = raid.World_Background(lineup);
	REQUIRE(background == "venus-chapel" && SUCCEEDED(raid.Ready_Background(background)));
	REQUIRE(background == raid.m_Background);
	struct Member
	{
		int x;
		uint8_t job;
		const char* weapon;
		const char* hair;
	};
	constexpr Member members[] = {
		{3, 0, "anchor", "default"},
		{9, 0, "odyssey", "pony_a"},
		{14, 1, "prime_beam", ""},
		{20, 2, "prime_katana", ""}};
	const auto& jobs = raid.m_Assets->Catalog().at("classes");

	for (const auto& member : members)
	{
		auto& actor = lineup.players.emplace_back();
		actor.id = member.weapon;
		actor.name = jobs.at(member.job).at("name").get<string>();
		actor.hp = 100;
		actor.slot = member.job;
		actor.weapon = member.weapon;
		actor.hair = member.hair;
		actor.x = member.x;
		actor.y = 8;
		actor.facing = member.x < 12 ? 1 : -1;
	}

	raid.Sync_Actors(lineup, 450.);
	REQUIRE(raid.m_Actors.size() == 4);

	for (const bool attacking : {false, true})
	{
		CGameInstance::Get().m_pRenderer->Clear();
		raid.m_Used = raid.m_UsedOverlays = 0;
		raid.Queue_Sprite(
			RENDERGROUP::PRIORITY,
			0,
			{0, 0, 1280, 720},
			"Map/" + background + ".png",
			{0, 0, 1, 1},
			{1, 1, 1, 1},
			VTXTEX_PASS::DEFAULT);

		for (const auto& actor : lineup.players)
		{
			if (attacking)
			{
				auto& action = lineup.casts.emplace_back();
				action.id = actor.id;
				action.job = actor.slot.value();
				action.facing = actor.facing;
				action.total = 8;
				action.left = 4;
			}

			const auto& weapon = actor.weapon.value();
			REQUIRE(raid.m_Items.contains(weapon));

			const auto feet = raid.Cell_ToWorld(float(actor.x), float(actor.y));
			raid.Fill({feet.x - 108, 565, 216, 52}, {.038f, .033f, .065f, .88f}, 10);
			raid.Image("item/" + weapon, {feet.x - 102, 571, 40, 40}, 11);
			raid.Queue_CanvasLabel(12, {feet.x + 22, 582}, raid.m_Items.at(weapon), 15, {1.f, .84f, .54f, 1.f});
		}

		raid.Draw_Actors(lineup, 450.);
		REQUIRE(capture(raid, attacking ? L"party-action.png" : L"party-idle.png", L"오디세이", {60, 260, 1220, 622}));
	}

	std::puts("PASS WARP four character equipment lineup in idle and attack");

	// 연출이 플레이어 시전과 섞이지 않도록 별도 사본에서 진입 시각과 전환 경계의 양쪽을 그린다.
	auto scene = state;
	scene.phase = "loading";
	scene.warnings.clear();
	scene.casts.clear();
	scene.bossCues.clear();
	scene.venus.gate = 2;
	scene.tick = start + 500;
	scene.enemies = {warden};
	auto& target = scene.enemies.front();
	target.hp = target.maxHp = 10000;
	target.id = "warden.entrance";
	const auto frame = [&](const wchar_t* file, std::string_view texture, const wchar_t* text = nullptr) -> bool
	{
		ui.Begin_Frame();
		CGameInstance::Get().m_pRenderer->Clear();
		raid.m_Used = raid.m_UsedOverlays = 0;
		REQUIRE(SUCCEEDED(raid.Ready_Background(raid.World_Background(scene))));
		raid.Draw_Background();
		const double now = scene.tick * (1000. / Shared::TICKS_PER_SECOND);
		raid.Sync_Actors(scene, now);
		raid.Compose_World(scene, now);
		raid.Draw_Actors(scene, now);
		ui.End_Frame();

		if (file)
		{
			bool submitted = false;
			for (size_t i = 0; i < raid.m_UsedOverlays; ++i)
			{
				const auto& overlay = *raid.m_Overlays[i];
				submitted |= !overlay.Is_Text() && overlay.m_Quad.strTexture == texture && overlay.m_Quad.vColor.w > 0;
				REQUIRE(text || !overlay.Is_Text());
			}
			REQUIRE(submitted && capture(raid, file, text, {0, 0, 1280, 720}));
		}
		return true;
	};

	REQUIRE(raid.m_Camera.Set_Zoom(1.4f));
	raid.m_Camera.Follow(raid.Cell_ToWorld(9, 6), {640, 480}, {40, 250, 1240, 610});
	raid.m_Camera.Update_Priority();
	REQUIRE(frame(nullptr, {}));
	scene.tick += 7;
	REQUIRE(frame(L"venus-ludis-cutin.png", "Raid/ludis/cutin.png"));
	REQUIRE(level->Draw_MonsterTransition(scene, target, 0.) && level->m_iLudisStart);
	scene.tick = *level->m_iLudisStart + Shared::VENUS_CUTIN_TICKS + 38;
	REQUIRE(frame(L"venus-ludis-entry.png", "Map/venus-actors.png"));
	REQUIRE(level->Draw_MonsterTransition(scene, target, 0.));
	scene.tick = *level->m_iLudisStart + Shared::VENUS_CUTIN_TICKS + Shared::LUDIS_ENTRY_TICKS;
	scene.phase = "battle";
	REQUIRE(frame(nullptr, {}));
	REQUIRE(!level->Draw_MonsterTransition(scene, target, 0.) && !level->m_bEntering && !level->m_iLudisStart);
	REQUIRE(capture(raid, L"venus-ludis-battle.png", L"보스-", {24, 8, 558, 72}));
	scene.venus.gate = 3;
	scene.tick += 100;
	REQUIRE(frame(nullptr, {}));
	scene.tick += 57;
	REQUIRE(frame(L"venus-throne-entry.png", "Map/venus-entry.png"));
	scene.tick += 32;
	REQUIRE(frame(L"venus-chapel-entry.png", "Map/venus-actors.png"));
	scene.tick += 12;
	target.hp = 5001;
	REQUIRE(frame(nullptr, {}));
	++scene.tick;
	target.hp = 5000;
	REQUIRE(frame(nullptr, {}));
	scene.tick += 14;
	REQUIRE(frame(L"venus-plaza-glass.png", "Map/venus-glass.png", L"보스-"));
	scene.venus.gate = 1;
	scene.tick += 100;
	auto& shatter = scene.bossCues.emplace_back();
	shatter.patternId = "sink";
	shatter.sequenceId = "venus.1.1.sink";
	shatter.occurrenceId = scene.me;
	shatter.effectId = "venus.shatter";
	shatter.startTick = shatter.hitTick = scene.tick;
	shatter.endTick = scene.tick + 18;
	shatter.stage = "impact";
	shatter.x = 9;
	shatter.y = 6;
	scene.tick += 9;
	REQUIRE(frame(L"venus-sereina-glass.png", "Map/venus-glass.png", L"보스-"));
	REQUIRE(raid.m_Camera.Set_Zoom(1.f));
	raid.m_Camera.Follow(raid.Cell_ToWorld(9, 6), {640, 430}, {40, 250, 1240, 610});
	raid.m_Camera.Update_Priority();
	std::puts("PASS WARP Venus hall, throne, chapel, plaza and prison transitions");

	// 전투 표본의 사본만 바꾼다. 이전에 보유한 상자가 있어도 이번 방의 지급 확정 전에는 보상이 보이면 안 된다.
	auto result = state;
	result.phase = "victory";
	result.venus.gate = 3;
	result.enemies.clear();
	result.warnings.clear();
	result.casts.clear();
	result.bossCues.clear();
	REQUIRE(raid.World_Background(result) == "venus-plaza");
	REQUIRE(SUCCEEDED(raid.Ready_Background(raid.World_Background(result))));

	constexpr const char* weapons[] = {"tide_anchor", "epic_beam", "epic_katana"};

	for (int job = 0; job < 3; ++job)
	{
		const auto preview = Read_VenusWeapon(raid.m_Assets->Catalog(), job);
		REQUIRE(preview.strID == weapons[job] && !preview.strName.empty());
		REQUIRE(Shared::Box_Weapon(Shared::VENUS_BOX, job) == weapons[job]);
	}

	const auto& weaponName = raid.m_Items.at(weapons[result.job]);
	result.clearWeapon = Shared::VENUS_BOX;
	result.profile.items = {{weapons[result.job], 4}, {"venus_silk", 7}, {"potion", 18}, {Shared::VENUS_BOX, 2}};

	const auto drawResult = [&]
	{
		ui.Begin_Frame();
		CGameInstance::Get().m_pRenderer->Clear();
		raid.m_Used = raid.m_UsedOverlays = 0;
		raid.m_Clicks.clear();
		raid.Draw_Background();
		raid.Sync_Actors(result, 0.);
		raid.Draw_CombatHUD(result, 0.);
		raid.Draw_Actors(result, 0.);
		ui.End_Frame();
	};
	const auto countLabel = [&](const std::wstring& text)
	{
		int count = 0;

		for (size_t i = 0; i < raid.m_UsedOverlays; ++i)
		{
			const auto& item = raid.m_Overlays[i];

			if (item->Is_Text() && item->m_Text == text)
			{
				++count;
			}
		}

		return count;
	};

	const auto clickResult = [&](float2_t point)
	{
		ui.Begin_Frame(point, true, true, false);
		ui.Begin_Frame(point, true, false, true);
		raid.Handle_WorldInput(result);
		drawResult();
	};

	result.venus.rewarded = false;
	drawResult();
	REQUIRE(countLabel(L"보상 지급 확인 중") == 1 && !countLabel(L"×1") && !countLabel(L"마을로 돌아가기"));
	REQUIRE(!countLabel(L"보상 내역") && !countLabel(L"베누스 에픽 무기 상자"));
	clickResult({506, 312});
	REQUIRE(!level->m_VenusCards.iCard);
	result.venus.rewarded = true;
	drawResult();
	REQUIRE(countLabel(L"보상을 선택해주세요. (단축키 1~4)") == 1 && !countLabel(L"마을로 돌아가기"));
	REQUIRE(capture(raid, L"venus-cards.png", L"보상을 선택해주세요", {118, 180, 1164, 398}));

	// 스냅샷이 반복돼도 같은 카드가 유지된다. 자동 지급품 수량은 가방 누적 수량과 다르다.
	clickResult({506, 312});
	REQUIRE(level->m_VenusCards.iCard == 2);
	const auto revealDeadline = level->m_VenusCards.iDeadlineMs;
	drawResult();
	REQUIRE(level->m_VenusCards.iDeadlineMs == revealDeadline);
	REQUIRE(countLabel(L"베누스 에픽 무기 상자 ×1") == 1 && countLabel(L"조각난 찬사의 비단 ×1") == 1);
	REQUIRE(countLabel(L"HP 회복 포션 ×5") == 1 && !countLabel(L"보상 내역") && !countLabel(L"마을로 돌아가기"));
	REQUIRE(capture(raid, L"venus-card-open.png", L"가방 지급 완료", {382, 48, 630, 598}));
	clickResult({506, 312});
	REQUIRE(countLabel(L"베누스 에픽 무기 상자") == 1 && countLabel(L"조각난 찬사의 비단") == 1);
	REQUIRE(countLabel(L"HP 회복 포션") == 1 && countLabel(L"×5") == 1 && countLabel(L"×1") == 2);
	REQUIRE(!countLabel(weaponName) && countLabel(L"마을로 돌아가기") == 1);
	REQUIRE(countLabel(L"Continue?") == 1 && countLabel(L"(F12)") == 1 && !countLabel(L"부활"));
	REQUIRE(countLabel(L"직업 무기 보기") == 1);
	// 각 기록 문구는 그림자와 본문이 한 쌍이다.
	REQUIRE(countLabel(L"계정 최고 기록") == 6 && !countLabel(L"NEW!!"));
	REQUIRE(capture(raid, L"venus-victory.png", L"베누스 에픽 무기 상자", {987, 63, 1270, 271}));

	// 검사용 사본에만 세 관문의 기록을 넣고 분 단위·초 단위 표기와 갱신 표시를 함께 본다.
	level->m_VenusBest = {2202, 979, 1508};
	level->m_VenusNew = {true, true, true};
	drawResult();
	REQUIRE(countLabel(L"NEW!!") == 6 && countLabel(L"01분 50초 10") == 2 &&
			countLabel(L"48초 95") == 2 && countLabel(L"01분 15초 40") == 2);
	REQUIRE(capture(raid, L"venus-records.png", L"계정 최고 기록", {310, 103, 970, 187}));
	level->m_VenusBest = {};
	level->m_VenusNew = {};

	// 실제 책 아이콘 위치에서 클릭한다. 열고 닫을 때마다 보상을 새로 받지 않는다.
	clickResult({1015, 130});
	REQUIRE(countLabel(L"직업 무기 닫기") == 1 && countLabel(weaponName + L" ×1") == 1);
	REQUIRE(capture(raid, L"venus-reward-book.png", L"마을에서 상자 우클릭 시 획득", {685, 135, 1270, 271}));
	clickResult({1015, 130});
	REQUIRE(countLabel(L"직업 무기 보기") == 1 && countLabel(L"×1") == 2 && countLabel(L"×5") == 1);
	result.profile.items.pop_back();
	drawResult();
	REQUIRE(countLabel(L"×1") == 1 && !countLabel(L"베누스 에픽 무기 상자"));
	result.clearWeapon.clear();
	drawResult();
	REQUIRE(countLabel(L"보상 지급 확인 중") == 1 && !countLabel(L"×1") && !countLabel(L"마을로 돌아가기"));

	// 다음 지급 시에는 다른 열을 선택할 수 있고 공개 시간이 끝나면 클릭 없이 책과 귀환 행으로 바뀐다.
	result.profile.items.push_back({Shared::VENUS_BOX, 3});
	result.clearWeapon = Shared::VENUS_BOX;
	drawResult();
	clickResult({1034, 312});
	REQUIRE(level->m_VenusCards.iCard == 4 && countLabel(L"가방 지급 완료") == 1);
	level->m_VenusCards.iDeadlineMs = 0;
	drawResult();
	REQUIRE(countLabel(L"보상 내역") == 1 && countLabel(L"마을로 돌아가기") == 1);
	result.clearWeapon.clear();

	// 죽은 캐릭터의 메뉴만 복제한다. 실제 클릭에 매핑된 명령을 읽되 라이브 파티로 요청을 보내지 않는다.
	const auto actionAt = [&](float2_t point, COMBAT_ACTION action)
	{
		ui.Begin_Frame(point, true, true, false);
		ui.Begin_Frame(point, true, false, true);
		const auto click = ui.Peek_Click();
		return click && click->action == UI_ACTION::COMBAT_HUD && click->index >= 0 &&
			static_cast<size_t>(click->index) < raid.m_Clicks.size() && raid.m_Clicks[click->index].action == action;
	};

	auto& self = result.players.front();
	REQUIRE(self.id == result.me && self.maxHp > 0);
	self.hp = 0;
	// 승리 사본에서 제거했던 보스를 복원한다. 몬스터가 없는 방에서는 부활할 수 없다.
	result.enemies = state.enemies;
	REQUIRE(!result.enemies.empty());
	result.phase = "defeat";
	result.venus.rewarded = false;
	drawResult();
	REQUIRE(Shared::Can_Revive(result) && countLabel(L"부활") == 1 && countLabel(L"마을로 돌아가기") == 1);
	REQUIRE(countLabel(L"Continue?") == 1 && countLabel(L"재도전") == 1 && countLabel(L"다른 던전 선택") == 1);
	REQUIRE(countLabel(L"(F10)") == 1 && countLabel(L"(F11)") == 1 && countLabel(L"(F12)") == 1);
	float2_t town{}, revive{};
	for (size_t i = 0; i < raid.m_UsedOverlays; ++i)
	{
		const auto& item = raid.m_Overlays[i];
		if (item->Is_Text() && item->m_Text == L"마을로 돌아가기")
		{
			town = item->m_Point;
		}
		else if (item->Is_Text() && item->m_Text == L"부활")
		{
			revive = item->m_Point;
		}
	}
	REQUIRE(town.x == revive.x && revive.y == town.y + 30.f);
	REQUIRE(actionAt({town.x, town.y - 60.f}, COMBAT_ACTION::SURFACE));
	REQUIRE(actionAt({town.x, town.y - 30.f}, COMBAT_ACTION::SURFACE));
	REQUIRE(actionAt(town, COMBAT_ACTION::TOWN) && actionAt(revive, COMBAT_ACTION::REVIVE));
	REQUIRE(capture(raid, L"venus-revive.png", L"부활", {995, 32, 1265, 202}));

	result.phase = "victory";
	drawResult();
	REQUIRE(!Shared::Can_Revive(result) && !countLabel(L"부활") && !actionAt(revive, COMBAT_ACTION::REVIVE));
	// 전투 중 생존 검사는 진입 연출로 HUD가 숨겨지지 않는 첫 관문에서 한다.
	result.phase = "battle";
	result.venus.gate = 1;
	result.bossCues.clear();
	self.hp = self.maxHp;
	drawResult();
	REQUIRE(!Shared::Can_Revive(result) && !countLabel(L"부활") && !actionAt(revive, COMBAT_ACTION::REVIVE));
	ui.Cancel_Pointer();
	CGameInstance::Get().m_pRenderer->Clear();
	std::puts("PASS Venus reward cards, reveal timeout, reward book, class weapon preview, confirmed rewards and revive row");

	return true;
}
