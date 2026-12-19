#include "LevelCombat.h"
#include "DropItem.h"
#include "DuelPresentation.h"
#include "Effect_Venus.h"
#include "Effect_Vanitas.h"
#include "Effect_Paradox.h"
#include "Effect_Harbor.h"
#include "HarborAreas.h"
#include "Monster.h"
#include "PlayerJob.h"

NS_BEGIN(Client)

CLevelCombat::CLevelCombat(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext, LEVEL eLevel)
	: CLevelWorld(pDevice, pContext, eLevel)
{
}

CLevelCombat::~CLevelCombat()
{
	m_Effects.Stop();
}

void CLevelCombat::On_Snapshot(const Shared::S2C_STATE& State, f64_t fNowMs)
{
	// 맵을 공유해도 관문이 다르면 같은 배우 ID의 이전 피해와 전조를 이어받지 않는다.
	const uint8_t iParadoxGate = State.paradox ? State.paradox->gate : 0;
	const auto iHarborGate = Shared::Harbor_Gate(State);

	if (m_Map != State.map || m_iVenusGate != State.venus.gate || m_iParadoxGate != iParadoxGate ||
		m_iHarborGate != iHarborGate || m_strHitOwner != State.me || State.tick < m_iHitSnapshotTick)
	{
		m_Map = State.map;
		m_strHitOwner = State.me;
		m_iVenusGate = State.venus.gate;
		m_iParadoxGate = iParadoxGate;
		m_iHarborGate = iHarborGate;
		m_LastEnemies.clear();
		m_LastPlayers.clear();
		m_Hits.clear();
		m_iLastHitID = 0;
		m_iCombo = 0;
		m_CriticalTimes.clear();
		m_Effects.Stop();
	}

	m_iHitSnapshotTick = State.tick;
	if (m_Level != LEVEL::DUEL)
	{
		Collect_PveHits(State, fNowMs);
	}

	// 적중 기록이 없는 편집기 표본과 결투장은 이전처럼 체력 차이로 피해만 표시한다.
	if (m_Level == LEVEL::DUEL || (!m_iLastHitID && State.hits.empty()))
	{
		Collect_Hits(m_LastEnemies, State.enemies, State, true, fNowMs);
	}
	Collect_Hits(m_LastPlayers, State.players, State, false, fNowMs);
	m_LastEnemies = State.enemies;
	m_LastPlayers = State.players;
}

void CLevelCombat::Compose_World(const Shared::S2C_STATE& State, f64_t fNowMs)
{
	m_Visuals.clear();

	// CLevelWorld가 이 프레임의 줌과 추적을 결정한 뒤다. 화면 양 끝을 한 번만 월드 좌표로
	// 되돌려 모든 효과가 공유한다. 가장자리의 픽셀 반올림 오차는 한 픽셀 여유로 흡수한다.
	const auto Top = m_Camera.Canvas_ToWorld({-1.f, -1.f});
	const auto Bottom = m_Camera.Canvas_ToWorld({g_iCanvasSizeX + 1.f, g_iCanvasSizeY + 1.f});
	const Engine::SPRITE_RECT WorldBounds{Top.x, Top.y, Bottom.x - Top.x, Bottom.y - Top.y};
	constexpr Engine::SPRITE_RECT CanvasBounds{0, 0, g_iCanvasSizeX, g_iCanvasSizeY};
	const f32_t fExtraTicks = Elapsed_Ticks(fNowMs);

	if (State.venus.gate)
	{
		optional<float2_t> vFeet;
		if (State.venus.gate == 3)
		{
			// 서버의 정수 칸 대신 그 프레임의 플레이어와 같은 보간 위치로 머리 위 별자리를 움직인다.
			for (const auto& Player : State.players)
			{
				if (Player.id == State.me && Player.hp > 0)
				{
					vFeet = Sample_ActorFeet(Player, fNowMs);
					break;
				}
			}
		}
		CEffect_Venus::Evaluate(State, fExtraTicks, *m_Assets, m_Effects, m_Visuals, vFeet);
	}

	if (CEffect_Vanitas::Is_Active(State))
	{
		CEffect_Vanitas::Evaluate(State, fExtraTicks, m_Visuals);
	}

	if (State.paradox && State.paradox->gate)
	{
		CEffect_Paradox::Evaluate(State, fExtraTicks, m_Visuals);
	}

	if (State.map == "harbor")
	{
		CEffect_Harbor::Evaluate(State, fExtraTicks, m_Visuals);
	}

	m_Effects.Evaluate(State, fExtraTicks, m_Visuals);

	for (const auto& Player : State.players)
	{
		if (Player.slot == static_cast<uint8_t>(PLAYER_JOB::WEAPON_MASTER))
		{
			auto vFeet = Sample_ActorFeet(Player, fNowMs);
			vFeet.y -= CEffect_Venus::Get_BindLift(State, Player.id, fExtraTicks);
			m_Effects.Draw_HandlingSwords(m_Visuals, State, Player, vFeet, fExtraTicks);
		}
	}

	Draw_Hits(fNowMs, WorldBounds);
	int layer = 50;

	for (auto& visual : m_Visuals)
	{
		// 목록 순서를 유지한 채 보이는 요청만 제출한다. 고정 컷인은 카메라 확대의 영향을 받지 않으며
		// 가려진 컷인도 원래 층 번호를 소비해야 뒤따르는 HUD와의 순서가 유지된다.
		if (visual.canvas && visual.ground)
		{
			// 각성 배경은 시야 전체를 채우되 인물 아래에 그린다. 카메라 추적과 확대를 한 번만 상쇄한다.
			const auto& Rect = visual.rect;
			const auto vOrigin = m_Camera.Canvas_ToWorld({Rect.x, Rect.y});
			const auto fScale = 1.f / m_Camera.Get_Zoom();

			Queue_Sprite(RENDERGROUP::PRIORITY, 0, {vOrigin.x, vOrigin.y, Rect.w * fScale, Rect.h * fScale},
						 move(visual.key), visual.uv, visual.color, visual.pass, visual.stroke, visual.rotation);
		}
		else if (visual.canvas)
		{
			if (CEffect::Is_Visible(visual.rect, CanvasBounds, visual.rotation))
			{
				// Draw_Warnings에서 실제 제출한 컷인을 구분할 때까지 캔버스의 키를 보관한다.
				Queue_CanvasSprite(min(layer, 66), visual.rect, visual.key, visual.uv, visual.color, visual.pass, visual.stroke,
								   visual.rotation);
			}

			// 66층 이후에도 stable_sort가 제출 순서를 유지한다. 전조(67·68)와 피해 숫자(69)는 항상 위다.
			++layer;
		}
		else if (CEffect::Is_Visible(visual.rect, WorldBounds, visual.rotation))
		{
			Queue_Sprite(visual.ground ? RENDERGROUP::PRIORITY : RENDERGROUP::EFFECT, 0, visual.rect, move(visual.key),
						 visual.uv, visual.color, visual.pass, visual.stroke, visual.rotation);
		}
	}

	// 결투장에서는 같은 효과와 타격 표본을 쓰지만 PvE 전조와 전리품의 클릭 영역은 등록하지 않는다.
	if (m_Level != LEVEL::DUEL)
	{
		Draw_Warnings(State, fExtraTicks, WorldBounds);
		Draw_Drops(State);
		if (State.phase == "battle")
		{
			Draw_Combo(fNowMs);
		}
	}

	Draw_CombatHUD(State, fNowMs);

	// 일반 파티 전투에서는 남은 파티원이 싸우는 동안 결과창이 뜨지 않는다.
	if (State.phase == "battle" && !State.venus.gate && State.map != "harbor" && Shared::Can_Revive(State))
	{
		Draw_DeathMenu(State);
	}
}

const wstring& CLevelCombat::Get_ItemName(const string& strID) const
{
	return m_Items.at(strID);
}

void CLevelCombat::Collect_Hits(const vector<Shared::STATE_ACTOR>& Before, const vector<Shared::STATE_ACTOR>& After,
								const Shared::S2C_STATE& State, bool_t bEnemy, f64_t fNowMs)
{
	for (const auto& actor : After)
	{
		for (const auto& previous : Before)
		{
			if (previous.id == actor.id && actor.hp < previous.hp)
			{
				COMBAT_HIT Hit{actor.id, f32_t(actor.World_X()), f32_t(actor.World_Y()), previous.hp - actor.hp, fNowMs, bEnemy};

				// 피해 숫자는 적중 지점에 남는다. 다음 표본에서 상대가 내려와도 이전 피해를 따라 움직이지 않는다.
				if (const auto* pFighter = Find_DuelFighter(State, actor.id))
				{
					Hit.enemy = actor.id != State.me;
					Hit.height = f32_t(pFighter->height);
				}

				m_Hits.push_back(move(Hit));
				break;
			}
		}
	}
}

void CLevelCombat::Collect_PveHits(const Shared::S2C_STATE& State, f64_t fNowMs)
{
	const auto Flight = State.hits.empty() ? nullopt : Sample_VenusFlight(State, *m_Assets, 0.f);
	for (const auto& Hit : State.hits)
	{
		if (Hit.id <= m_iLastHitID || Hit.tick > State.tick || Hit.damage <= 0)
		{
			continue;
		}

		// 늦게 도착한 첫 표본도 실제 적중 틱부터 남은 시간만 그린다.
		m_iLastHitID = Hit.id;
		const auto iAge = State.tick - Hit.tick;
		const f64_t fWhen = fNowMs - f64_t(iAge) * 1000. / Shared::TICKS_PER_SECOND;
		if (Hit.source == State.me)
		{
			if (Hit.combo == 1)
			{
				m_CriticalTimes.clear();
			}
			m_iCombo = Hit.combo;
			m_iComboTick = Hit.tick;
			m_fComboMs = fWhen;
			if (Hit.critical)
			{
				if (m_CriticalTimes.size() == 4)
				{
					m_CriticalTimes.erase(m_CriticalTimes.begin());
				}
				m_CriticalTimes.push_back(fWhen);
			}
		}

		if (fNowMs - fWhen >= m_HitDuration)
		{
			continue;
		}
		const int iDamage = static_cast<int>(min<int64_t>(9'999'999, Shared::Pve_CombatValue(Hit.damage)));
		COMBAT_HIT Number{Hit.target, f32_t(Hit.x), f32_t(Hit.y), iDamage, fWhen, true};
		Number.critical = Hit.critical;
		if (Flight && any_of(State.enemies.begin(), State.enemies.end(), [&](const auto& Enemy)
			{ return Enemy.id == Hit.target && Enemy.kind == "warden"; }))
		{
			Number.height = Venus_FlightHeight(Flight->fElapsedTicks - f32_t(iAge), Flight->fDurationTicks);
		}

		// 앞선 숫자는 이미 위로 떠오르고 있다. 새 판정은 맨 아래에 두고 앞선 행을 위로 민다.
		for (auto& Previous : m_Hits)
		{
			if (Previous.id == Hit.target && fWhen - Previous.time < m_HitDuration && Previous.row < 8)
			{
				++Previous.row;
			}
		}
		m_Hits.push_back(move(Number));
	}

	if (State.phase != "battle" || (m_iCombo && State.tick - m_iComboTick >= Shared::PVE_COMBO_TICKS))
	{
		m_iCombo = 0;
		m_CriticalTimes.clear();
	}
}

void CLevelCombat::Draw_Hits(f64_t fNowMs, const Engine::SPRITE_RECT& WorldBounds)
{
	for (auto it = m_Hits.begin(); it != m_Hits.end();)
	{
		const f32_t t = f32_t(fNowMs - it->time) / m_HitDuration;

		if (t >= 1)
		{
			it = m_Hits.erase(it);
			continue;
		}

		const f32_t x = 65.f + it->x * 50, y = 225.f + it->y * 30 - it->height, r = 38.f * m_HitScale * (.65f + t);
		auto color = it->enemy ? m_HitColor : Engine::float4_t{1, .33f, .26f, 1};
		color.w = 1 - t;

		// 펄스에는 별도의 이동·회전·크기가 적용된다. 피격 원이 화면 밖이어도 펄스는 최종 위치에서 가시성을 판정한다.
		const Engine::SPRITE_RECT Rect{x - r, y - r, 2 * r, 2 * r};

		m_Effects.Clip(m_Visuals, "pulse", Rect, 1 - t, t * m_HitDuration * Shared::TICKS_PER_SECOND / 1000.f);

		if (CEffect::Is_Visible(Rect, WorldBounds))
		{
			Queue_Sprite(RENDERGROUP::EFFECT, 0, Rect, {}, {0, 0, 1, 1}, color, VTXTEX_PASS::ELLIPSE, 3);
		}

		// damagefont00의 10~19는 적에게 준 피해, 40~49는 받은 피해의 숫자다.
		const auto Digits = to_string(it->amount);
		const auto vHit = World_ToCanvas({x, y - 42 * t - 64});
		const f32_t fScale = (it->critical ? 1.15f : 1.f) * (1.f + .35f * max(0.f, 1.f - 5.f * t));
		const f32_t fAdvance = (it->enemy ? (m_iLastHitID ? 18.f : 15.f) : 14.f) * fScale;
		const f32_t fWidth = (it->enemy ? 24.f : 20.f) * fScale;
		const f32_t fHeight = (it->enemy ? 23.f : 18.f) * fScale;
		f32_t fLeft = vHit.x - (fWidth + (Digits.size() - 1) * fAdvance) * .5f;
		const f32_t fTop = vHit.y - fHeight - 30.f * it->row;

		for (const auto Digit : Digits)
		{
			const int iFrame = (it->enemy ? 10 : 40) + Digit - '0';
			const auto Key = "Paradox/Board/digit/" + to_string(iFrame) + ".png";

			if (SUCCEEDED(m_Assets->Load_Texture(Key, CSpriteAsset::To_Wide(Key))))
			{
				Image(Key, {round(fLeft), round(fTop), fWidth, fHeight}, 69, min(1.f, 3.f * (1.f - t)));
			}

			fLeft += fAdvance;
		}

		++it;
	}
}

void CLevelCombat::Draw_Combo(f64_t fNowMs)
{
	constexpr f64_t fDuration = 1000. * Shared::PVE_COMBO_TICKS / Shared::TICKS_PER_SECOND;
	const f64_t fRemaining = fDuration - (fNowMs - m_fComboMs);
	if (!m_iCombo || fRemaining <= 0.)
	{
		return;
	}

	const auto Draw = [&](const string& strName, SPRITE_RECT Rect, f32_t fAlpha)
	{
		const auto Key = "Raid/Hud/" + strName + ".png";
		if (SUCCEEDED(m_Assets->Load_Texture(Key, Key)))
		{
			Image(Key, Rect, 69, fAlpha);
		}
	};
	if (m_iCombo >= 2)
	{
		const f32_t fAlpha = min(1.f, f32_t(fRemaining / 220.));
		const auto Digits = to_string(m_iCombo);
		f32_t x = 1184.f - f32_t(Digits.size()) * 14.f;
		for (char Digit : Digits)
		{
			Draw(string("combo-") + Digit, {x, 355.f, 17.f, 20.f}, fAlpha);
			x += 14.f;
		}
		Draw("combo", {1190.f, 355.f, 70.f, 20.f}, fAlpha);
	}
	f32_t y = 375.f;
	for (auto It = m_CriticalTimes.rbegin(); It != m_CriticalTimes.rend(); ++It)
	{
		const f64_t fLeft = 1400. - (fNowMs - *It);
		if (fLeft <= 0.)
		{
			break;
		}
		Draw("critical", {1175.f, y, 85.f, 20.f}, min(1.f, f32_t(fLeft / 260.)));
		y += 20.f;
	}
}

void CLevelCombat::Draw_Warnings(const Shared::S2C_STATE& State, f32_t fExtraTicks,
								 const Engine::SPRITE_RECT& WorldBounds)
{
	if (State.warnings.empty())
	{
		return;
	}

	// 로컬 해신낙연이 실제로 표시되는 동안에만 경고 원을 컷인 위, 피해 숫자(69) 아래에 놓는다.
	// 시작이 늦춰진 트랙, 타인의 시전, 화면 밖으로 옮긴 컷인은 기존 월드 경로를 유지한다.
	const bool_t bOverCutIn = any_of(m_Visuals.begin(), m_Visuals.end(), [](const FIELD_VISUAL& Visual)
	{
		return Visual.canvas && (Visual.key == "effect/neo" || Visual.key.starts_with("effect/rep/neo")) &&
			   Visual.color.w > 0.f &&
			   CEffect::Is_Visible(Visual.rect, {0, 0, g_iCanvasSizeX, g_iCanvasSizeY}, Visual.rotation);
	});
	const auto Draw_Warning = [&](RENDERGROUP eGroup, Engine::SPRITE_RECT Rect, float4_t vColor, f32_t fStroke = 0.f)
	{
		if (!bOverCutIn)
		{
			Queue_Sprite(eGroup, 0, Rect, {}, {0, 0, 1, 1}, vColor, VTXTEX_PASS::ELLIPSE, fStroke);
			return;
		}

		const auto vTop = World_ToCanvas({Rect.x, Rect.y});
		const f32_t fZoom = m_Camera.Get_Zoom();
		const Engine::SPRITE_RECT Canvas{vTop.x, vTop.y, Rect.w * fZoom, Rect.h * fZoom};

		Queue_CanvasSprite(eGroup == RENDERGROUP::PRIORITY ? 67 : 68, Canvas, {}, {0, 0, 1, 1}, vColor,
						   VTXTEX_PASS::ELLIPSE, fStroke * fZoom);
	};

	for (const auto& w : State.warnings)
	{
		if (w.total <= 0)
		{
			continue;
		}

		const auto center = Cell_ToWorld(f32_t(w.x), f32_t(w.y));
		const f32_t rx = 50.f * f32_t(w.radius), ry = 30.f * f32_t(w.radius);
		Engine::SPRITE_RECT rect{center.x - rx, center.y - ry, 2 * rx, 2 * ry};

		// 진행 원은 바깥 테두리보다 커지지 않는다. 모두 화면 밖일 때만 세 번의 제출을 함께 건너뛴다.
		if (!CEffect::Is_Visible(rect, WorldBounds))
		{
			continue;
		}

		const f32_t t = clamp((w.total - w.left + fExtraTicks) / w.total, 0.f, 1.f);

		// 베누스의 흰 외곽은 실제 판정 반경, 안쪽 붉은 면은 남은 전조 시간을 나타낸다.
		if (State.venus.gate)
		{
			// 전용 반구와 테두리가 표시된 원에만 공통 경고를 생략한다. 컷인 위 판정선은 유지한다.
			if (State.venus.gate == 3 && !bOverCutIn && any_of(State.bossCues.begin(), State.bossCues.end(),
				[&](const auto& Cue)
				{
					if (Cue.stage != "telegraph" || Cue.x != w.x || Cue.y != w.y || Cue.radius != w.radius ||
						State.tick < Cue.startTick || State.tick >= Cue.hitTick)
					{
						return false;
					}
					const auto* pRow = CEffect_Venus::Find_Branch(*m_Assets, Cue, State.venus.gate);
					return pRow && (pRow->at("formation") == "constellation" || pRow->at("formation") == "gemini");
				}))
			{
				continue;
			}
			Draw_Warning(RENDERGROUP::PRIORITY, rect, {.75f, .02f, .18f, .28f});
			Draw_Warning(RENDERGROUP::EFFECT, rect, {1, .92f, 1, 1}, 2);

			if (t > 0)
			{
				const Engine::SPRITE_RECT fill{center.x - rx * t, center.y - ry * t, 2 * rx * t, 2 * ry * t};

				Draw_Warning(RENDERGROUP::PRIORITY, fill, {1, .01f, .12f, .51f});
				Draw_Warning(RENDERGROUP::EFFECT, fill, {1, .77f, .88f, .98f}, 1.5f);
			}

			continue;
		}

		Draw_Warning(RENDERGROUP::PRIORITY, rect, {1, .28f, .19f, .29f});
		Draw_Warning(RENDERGROUP::EFFECT, rect, {1, .44f, .36f, 1}, 3);

		if (t > 0)
		{
			Draw_Warning(RENDERGROUP::EFFECT, {center.x - rx * t, center.y - ry * t, 2 * rx * t, 2 * ry * t},
						 {1, .86f, .53f, .9f}, 2);
		}
	}
}

void CLevelCombat::Draw_Drops(const Shared::S2C_STATE& State)
{
	for (const auto& drop : State.drops)
	{
		const auto center = Cell_ToWorld(f32_t(drop.x), f32_t(drop.y));
		const auto x = center.x, y = center.y;

		Queue_Sprite(RENDERGROUP::WORLD, y, {x - 19, y - 6, 38, 12}, {}, {0, 0, 1, 1}, {1, .86f, .53f, .65f},
					 VTXTEX_PASS::ELLIPSE);
		Queue_Sprite(RENDERGROUP::WORLD, y, {x - 18, y - 37, 36, 36}, "item/" + drop.item);
		Queue_Label(y, {x, y + 8}, m_Items.at(drop.item), 12, {1, .86f, .53f, 1});

		const auto rect = CDropItem::Get_Rect(drop);
		const auto top = World_ToCanvas({rect.x, rect.y}), bottom = World_ToCanvas({rect.x + rect.w, rect.y + rect.h});

		Bind({top.x, top.y, bottom.x - top.x, bottom.y - top.y}, {COMBAT_ACTION::PICKUP, 0, drop.id}, 10);
	}
}

HRESULT CLevelCombat::Ready_World()
{
	try
	{
		const auto* pState = IGameSession::Get().Get_Replication().Get_State();

		if (!pState || FAILED(Ready_Background(World_Background(*pState))))
		{
			return E_FAIL;
		}

		const filesystem::path root = filesystem::current_path();

		if (FAILED(m_Effects.Load(root)) || FAILED(m_Effects.Prepare(*m_Assets, true, *pState)))
		{
			return E_FAIL;
		}

		ifstream input(root / L"Data/runtime.json");
		const auto data = json::parse(input);

		for (const auto& [id, Map] : data.at("maps").items())
		{
			m_Maps.emplace(id, CSpriteAsset::To_Wide(Map.at("name").get<string>()));
		}

		for (const auto& item : data.at("items"))
		{
			const auto key = item.at("id").get<string>();

			m_Items.emplace(key, CSpriteAsset::To_Wide(item.at("name").get<string>()));
		}

		// 판매 목록에 없는 자동 지급 재료는 해당 전투 레벨에서만 결과창에 쓸 이름과 그림을 준비한다.
		if (pState->paradox && pState->paradox->gate)
		{
			m_Items.emplace(Shared::PARADOX_BOX, L"미궁 레전더리 무기 상자");
		}

		if (m_Level == LEVEL::RAID)
		{
			m_Items.emplace(Shared::VENUS_BOX, L"베누스 에픽 무기 상자");
			m_Items.emplace("venus_silk", L"조각난 찬사의 비단");
		}

		for (const auto& [key, strName] : m_Items)
		{
			if (FAILED(m_Assets->Load_Texture("item/" + key, "Item/" + key + ".png")))
			{
				return E_FAIL;
			}
		}

		const auto& effect = data.at("effect");

		m_HitDuration = effect.at("duration").get<f32_t>() * 1000.f / Shared::TICKS_PER_SECOND;
		m_HitScale = effect.at("size");

		const auto rgb = stoul(effect.at("color").get<string>().substr(1), nullptr, 16);

		m_HitColor = {f32_t((rgb >> 16) & 255) / 255, f32_t((rgb >> 8) & 255) / 255, f32_t(rgb & 255) / 255, 1};

		if (m_HitDuration <= 0 || FAILED(Load_HUD()))
		{
			return E_FAIL;
		}

		// 공통 자원과 전용 자원이 모두 준비되어야 전환 후보를 사용할 수 있다.
		if (pState->paradox && pState->paradox->gate &&
			(FAILED(m_Assets->Load_ParadoxActors(pState->paradox->gate)) ||
			 FAILED(CEffect_Paradox::Ready(*m_Assets, pState->paradox->gate))))
		{
			return E_FAIL;
		}

		if (CEffect_Vanitas::Is_Active(*pState) &&
			(FAILED(CEffect_Vanitas::Ready(*m_Assets)) || FAILED(m_Effects.Load_VanitasSounds())))
		{
			return E_FAIL;
		}

		if (FAILED(Ready_Combat(*pState)))
		{
			return E_FAIL;
		}

		return S_OK;
	}
	catch (const exception&)
	{
		return E_FAIL;
	}
}

HRESULT CLevelCombat::Ready_Combat(const Shared::S2C_STATE&)
{
	return S_OK;
}

NS_END
