#include "GameRoom.h"
#include "World.h"
#include "ParadoxBalance.h"
#include "PlayerStore.h"

NS_BEGIN(Server)

bool CGameRoom::Is_Bound(const Session& Player) const
{
	if (m_iHarborGate)
	{
		const auto It = m_HarborBoundUntil.find(Player.account);
		return It != m_HarborBoundUntil.end() && It->second > static_cast<uint64_t>(m_World.tick);
	}

	return Is_VenusBattle() && m_Boss && m_Boss->Is_Bound(Player.account);
}

bool CGameRoom::Update_Movement(bool bServerTick, bool bContentTick)
{
	bool bMoved{};
	const bool bDuel = Is_Duel();

	for (Session* session : clients)
	{
		Json& actor = session->actor;

		if (actor.at("hp") <= 0 || Is_Bound(*session))
		{
			session->destination = nullptr;
			continue;
		}

		const int cadence = Step_Ticks(actor);
		const bool bClick = !session->destination.is_null();
		const bool bContinuous = !bDuel && (!bClick || practice);

		if (!(bContinuous ? bServerTick : bContentTick))
		{
			continue;
		}

		// cadence는 게시본 기준 한 칸을 걷는 틱 수다. 서버 갱신 횟수가 늘어도 초당 거리는 보존한다.
		const double distance = double(Shared::CONTENT_TICKS_PER_SECOND) / cadence / Shared::SERVER_TICKS_PER_SECOND;
		// 방향키는 직전 걸음의 남은 대기를 물려받지 않는다. 수련장은 우클릭도 발 위치에서 직진한다.
		const bool bWaiting = bDuel ? m_World.tick % cadence != 0 :
			!bContinuous && m_World.tick < session->iNextStepTick;

		if (bWaiting || m_World.Queued(*session))
		{
			continue;
		}

		const double x = actor.at("x"), y = actor.at("y");

		if (bClick && practice)
		{
			const MapCell goal = Cell_Of(session->destination);

			m_Navigation.Move(actor, goal.x - x, goal.y - y, distance);

			if (actor.at("x") == goal.x && actor.at("y") == goal.y)
			{
				session->destination = nullptr;
			}
		}
		else if (bClick)
		{
			const MapCell goal = Cell_Of(session->destination);
			const auto next = m_Navigation.Next(Cell_Of(actor), goal);

			if (next)
			{
				actor["x"] = next->x;
				actor["y"] = next->y;
			}

			if (!next || *next == goal)
			{
				session->destination = nullptr;
			}
		}
		else
		{
			Json& move = actor.at("move");

			if (!move.is_null() && m_World.Frame() - move.at("frame").get<uint64_t>() <= Session::g_iMoveLifetimeFrames)
			{
				if (bDuel)
				{
					m_Navigation.Move_Duel(actor, move.at("dx"), move.at("dy"), m_World.tick / cadence);
				}
				else
				{
					m_Navigation.Move(actor, move.at("dx"), move.at("dy"), distance);
				}

				move["first"] = false;

				if (move.value("once", false))
				{
					// 누르고 뗀 짧은 입력은 벽에 막혀도 한 번만 시도한다.
					move = nullptr;
				}
			}
		}

		// 같은 칸 안에서 움직여도 새 위치를 즉시 전송한다. stepTicks는 이번 구간의 표시 시간이다.
		const double nextX = actor.at("x"), nextY = actor.at("y");

		if ((x != nextX || y != nextY) && !bDuel)
		{
			actor["stepTicks"] = bContinuous ? 1 : cadence;
			session->iNextStepTick = m_World.tick + cadence;
			bMoved = true;
		}

		if (nextX != x)
		{
			actor["facing"] = nextX > x ? 1 : -1;
		}
	}

	return bMoved;
}

void CGameRoom::Update_Casts()
{
	for (auto it = m_Casts.begin(); it != m_Casts.end();)
	{
		const int64_t iElapsed = m_Age - it->iStartTick;

		if (it->pActor->at("hp") <= 0 || iElapsed >= it->Timing.iDuration)
		{
			it = m_Casts.erase(it);
			continue;
		}

		// 지연 판정은 정확히 한 틱에서만 적용한다. 먼저 죽은 적에게 새 표적이나 보상을 부여하지 않는다.
		if (!it->bUsesHitBoxes && it->pTarget && it->Timing.iHitDelay > 0 && iElapsed == it->Timing.iHitDelay)
		{
			const MapCell Target = Cell_Of(*it->pTarget);

			it->dTargetX = Target.x;
			it->dTargetY = Target.y;

			if (it->pTarget->at("hp") > 0)
			{
				Hit(*it, *it->pTarget, it->iDamage);
			}
		}

		++it;
	}

	// 시전 연출이 끝나거나 같은 슬롯이 갱신돼도 지면에 남은 박스는 저작한 종료 틱까지 판정한다.
	for (auto it = m_PlayerAttacks.begin(); it != m_PlayerAttacks.end();)
	{
		if (Update_HitBoxes(*it))
		{
			++it;
		}
		else
		{
			it = m_PlayerAttacks.erase(it);
		}
	}
}

// 한 틱은 50ms다. 별도 시연 시간이 없는 일반기는 즉시, 각성과 진 각성은 각각 18틱, 44틱 뒤에 판정한다.
// 첫 값은 판정까지의 틱 수, 둘째 값은 Client에 동작이 남는 전체 틱 수다.
CGameRoom::CAST_TIMING CGameRoom::Get_CastTiming(int32_t iSkill)
{
	constexpr int32_t g_iAwakeningSlot = 2;
	constexpr int32_t g_iNeoAwakeningSlot = 11;

	switch (iSkill)
	{
	case g_iAwakeningSlot:
		return {18, 30};
	case g_iNeoAwakeningSlot:
		return {44, 64};
	default:
		return {0, 8};
	}
}

Shared::CHARACTER_STATS CGameRoom::Get_Stats(const Session& Player, const Shared::CHARACTER_STATS& Base) const
{
	Shared::WEAPON_INFO Weapon{};
	const int32_t iPower = m_World.store.Get_EquipmentPower(Player.profile, &Weapon);
	auto Stats = Shared::Calculate_Stats(Base, iPower,
		Player.actor.at("hp").get<int32_t>(), Player.actor.at("maxHp").get<int32_t>());
	Stats[Shared::STAT::FAME] += Weapon.iFame;

	return Stats;
}

// 즉시 타격과 지연 타격 모두 시전 순간에 같은 스냅샷 기준으로 피해를 확정한다.
void CGameRoom::Set_AttackDamage(ACTIVE_CAST& Cast, const Session& Player, int32_t iSkillDamage) const
{
	const auto Stats = Get_Stats(Player, Player.BaseStats);
	Cast.iCriticalRate = clamp(Stats[Shared::STAT::PHYSICAL_CRITICAL], 0, 10000);
	Cast.iDamage = Shared::Pve_Damage(
		Stats,
		Player.actor.at("slot").get<uint8_t>(),
		Player.profile.at("weapon").get_ref<const string&>(),
		iSkillDamage);
}

// 방어력은 공격과 반대로 기준값을 현재값으로 나눈다.
void CGameRoom::Hit_Player(Json& Actor, int32_t iDamage, Shared::STAT eDefense) const
{
	// 미궁의 평타와 바니타스 전조 모두 방어 계산 전에 구역별 공격력 증가를 한 번 적용한다.
	iDamage = Scale_Paradox(iDamage, PARADOX_DAMAGE_PER_PAGE);

	// 베누스 난이도 I / II / III는 근접과 전조의 피해를 각각 100 / 115 / 130%로 적용한다.
	if (Is_VenusBattle())
	{
		iDamage = (iDamage * (100 + 15 * (m_iVenusDifficulty - 1)) + 99) / 100;
	}

	for (const auto* pPlayer : clients)
	{
		if (&pPlayer->actor != &Actor)
		{
			continue;
		}

		const auto iJob = Actor.at("slot").get<uint8_t>();
		const auto Current = Get_Stats(*pPlayer, pPlayer->BaseStats);
		const auto Standard = Get_Stats(*pPlayer, Shared::Base_Stats(iJob));
		const double dRatio = (10000. + max(0, Standard[eDefense])) / (10000. + max(0, Current[eDefense]));

		iDamage = static_cast<int32_t>(clamp(ceil(iDamage * dRatio), 0., static_cast<double>(INT32_MAX)));
		break;
	}

	Actor["hp"] = max(m_iPracticeVenusPhase ? 1 : 0, Actor.at("hp").get<int32_t>() - iDamage);
}

bool CGameRoom::Can_Attack(const Json& Actor, int32_t iSkill) const
{
	if (Actor.at("hp") <= 0 || Actor.at("cooldowns").at(iSkill) != 0 || Actor.at("recovery") != 0)
	{
		return false;
	}

	// 지연 판정이 남아 있으면 다른 동작을 시작하지 않는다. 판정이 끝난 잔여 연출은 허용한다.
	for (const ACTIVE_CAST& Cast : m_Casts)
	{
		if (Cast.pActor == &Actor && m_Age < Cast.iStartTick + Cast.Timing.iHitDelay)
		{
			return false;
		}
	}

	return true;
}

static bool Is_BreakerAwakening(int32_t iSkill, const string& strEffectID)
{
	return (iSkill == 2 && strEffectID == "awakening") || (iSkill == 11 && strEffectID == "neo");
}

bool CGameRoom::Attack(Session& Player, int32_t iSkill)
{
	Json& Actor = Player.actor;

	if (!Can_Attack(Actor, iSkill))
	{
		return false;
	}

	// Client가 고른 슬롯 번호로 서버의 직업·분기별 정의를 찾는다. 장비 피해도 시전 시작 때 확정한다.
	const auto& Skill = Get_Skills(Player).at(iSkill);

	const auto iJob = Actor.at("slot").get<uint8_t>();
	ACTIVE_CAST Cast;
	Cast.pActor = &Actor;
	Cast.iSkill = iSkill;
	Cast.strTree = Player.profile.at("tree").get<string>();
	Cast.strEffectID = Skill.effectId.value_or("");
	Cast.iStartTick = m_Age;
	Cast.Timing = Get_CastTiming(iSkill);

	// PvE는 20Hz 시연 표를 쓴다. 결투의 60Hz 판정과 편집한 이펙트의 기본 시간은 유지한다.
	if (iJob == 0 && !Is_Duel())
	{
		if (Is_BreakerAwakening(iSkill, Cast.strEffectID))
		{
			// 두 각성의 화면 연출은 재사용 대기 60틱보다 길다. 적중 뒤 일반 공격은 허용하되
			// 이전 컷인이 끝나기 전에 같은 배우가 새 컷인으로 덮거나 시전을 지우지 않게 한다.
			for (const auto& Active : m_Casts)
			{
				if (Active.pActor == &Actor && Is_BreakerAwakening(Active.iSkill, Active.strEffectID))
				{
					return false;
				}
			}

			// 씨 베인은 643~6600ms 중 4999ms의 베기, 해신낙연은 723~7430ms 중
			// 5012ms의 선체 충격을 기준으로 삼는다. 시작을 뺀 뒤 가장 가까운 50ms 틱에 맞춘다.
			Cast.Timing = iSkill == 2 ? CAST_TIMING{87, Shared::BREAKER_CTRL_TICKS}
									 : CAST_TIMING{86, Shared::BREAKER_ALT_TICKS};
		}
		else if (const auto* pSkill = Shared::Find_BreakerPractice(iJob, iSkill, Cast.strEffectID))
		{
			Cast.Timing = {pSkill->iHitDelay, pSkill->iDuration};
		}
	}
	else if (!Is_Duel() && iSkill == 2 &&
			 ((iJob == 1 && Cast.strEffectID == "weaponmaster.ctrl") ||
			  (iJob == 2 && Cast.strEffectID == "ghostblade.ctrl")))
	{
		// 60틱 쿨다운 뒤에도 막타와 잔광이 남는다. 같은 Ctrl을 다시 눌러 끝부분을 자르지 않는다.
		for (const auto& Active : m_Casts)
		{
			if (Active.pActor == &Actor && Active.iSkill == iSkill && Active.strEffectID == Cast.strEffectID)
			{
				return false;
			}
		}

		// 천제극섬은 916~6925ms 중 6204ms, 참살은 1016~4733ms 중 4049ms에 마지막 피격음이 난다.
		// 편집한 판정이 없는 기존 문서만 아래의 마지막 타격 한 번을 사용한다.
		Cast.Timing = iJob == 1 ? CAST_TIMING{106, Shared::WEAPON_MASTER_CTRL_TICKS}
								: CAST_TIMING{61, Shared::GHOST_BLADE_CTRL_TICKS};
	}
	else if ((iJob == 1 || iJob == 2) && !Is_Duel())
	{
		if (const auto* pSkill = Shared::Find_SwordPlayback(iJob, iSkill, Cast.strEffectID))
		{
			Cast.Timing.iDuration = pSkill->iDuration;
		}
	}

	Set_AttackDamage(Cast, Player, Skill.damage);
	const auto& Hits = m_World.Catalog.Jobs.at(iJob).HitsByEffect;
	const auto Boxes = Hits.find(JOB_DATA::Hit_Key(iJob, iSkill, Skill));
	Cast.bUsesHitBoxes = !Is_Duel() && Boxes != Hits.end() && !Boxes->second.empty();

	Cast.Origin = Cell_Of(Actor);
	Cast.iFacing = Actor.at("facing");
	Cast.pTarget = Nearest_Enemy(Actor, Skill.range, true);

	if (Cast.pTarget)
	{
		const MapCell Target = Cell_Of(*Cast.pTarget);

		Cast.dTargetX = Target.x;
		Cast.dTargetY = Target.y;

		if (Target.x != Cast.Origin.x)
		{
			Cast.iFacing = Target.x > Cast.Origin.x ? 1 : -1;
			Actor["facing"] = Cast.iFacing;
		}
	}
	else
	{
		// 빈 곳에서 사용해도 동작은 재생한다. 표시 지점만 전방 두 칸 이내로 정하고 피해 대상은 비워 둔다.
		const double dForward = Cast.Origin.x + Cast.iFacing * min(2.0, Skill.range);

		Cast.dTargetX = clamp(dForward, 0.0, static_cast<double>(m_Navigation.Width() - 1));
		Cast.dTargetY = Cast.Origin.y;
	}

	// 기본 공격은 재사용 시간이 연출보다 짧다. 같은 슬롯을 다시 사용하면 이전 동작의 남은 부분을 지운다.
	for (auto it = m_Casts.begin(); it != m_Casts.end();)
	{
		if (it->pActor == &Actor && it->iSkill == iSkill)
		{
			// 수련장 검술은 3틱마다 현재 위치와 표적으로 즉시 타격한다. 시연이 끝나기 전에
			// 다시 누르면 첫 검격의 시작 틱을 물려받아 두 번째·세 번째 검격까지 이어진다.
			if (practice && iSkill == 7 && it->strEffectID == Cast.strEffectID &&
			    ((iJob == 1 && Cast.strEffectID == "weaponmaster.s") ||
			     (iJob == 2 && Cast.strEffectID == "ghostblade.s")))
			{
				Cast.iStartTick = it->iStartTick;
			}

			it = m_Casts.erase(it);
		}
		else
		{
			++it;
		}
	}

	const auto& Started = m_Casts.emplace_back(move(Cast));

	if (Started.bUsesHitBoxes)
	{
		// 연속 검격의 시각 연출은 첫 동작의 시작 시간을 공유한다. 판정은 매 입력마다 0틱에서 시작한다.
		PLAYER_ATTACK Pending{Started, &Boxes->second, {}};
		Pending.Cast.iStartTick = m_Age;
		Pending.Cast.pTarget = nullptr;
		if (Update_HitBoxes(Pending))
		{
			m_PlayerAttacks.push_back(move(Pending));
		}
	}
	else if (Started.pTarget && Started.Timing.iHitDelay == 0)
	{
		Hit(Started, *Started.pTarget, Started.iDamage);
	}

	Actor.at("cooldowns").at(iSkill) = Get_Cooldown(iJob, iSkill, Skill);
	Actor["recovery"] = 3;

	return true;
}

// 이번 틱에 박스에 들어온 적마다 한 번씩 판정한다. 다음 틱에도 검사할 박스가 남았을 때만 참이다.
bool CGameRoom::Update_HitBoxes(PLAYER_ATTACK& Attack)
{
	const auto& Cast = Attack.Cast;
	if (Cast.pActor->at("hp") <= 0)
	{
		return false;
	}

	const int64_t iElapsed = m_Age - Cast.iStartTick;
	const MapCell Actor = Cell_Of(*Cast.pActor);
	auto* pPrison = Is_VenusBattle() && m_Boss
		? m_Boss->Prison_Target(Cast.pActor->at("id").get_ref<const string&>()) : nullptr;
	bool bPending{};
	// 100%를 나눠 때릴 때 각 박스를 독립적으로 올림하면 총 피해가 달라진다.
	// 앞선 박스를 빗맞혀도 해당 몫을 뒤의 타격에 이월하지 않도록 전체 배치 순서로 계산한다.
	int total = 0;
	for (const auto& box : *Attack.pBoxes)
	{
		total += box.iPercent;
	}
	int percent = 0;
	int64_t assigned = 0;
	for (size_t i = 0; i < Attack.pBoxes->size(); ++i)
	{
		const auto& Box = Attack.pBoxes->at(i);
		int64_t amount = (int64_t(Cast.iDamage) * Box.iPercent + 50) / 100;
		if (total == 100 && int64_t(Cast.iDamage) >= int64_t(Attack.pBoxes->size()))
		{
			percent += Box.iPercent;
			const auto sum = (int64_t(Cast.iDamage) * percent + 50) / 100;
			const auto remaining = int64_t(Attack.pBoxes->size() - i - 1);
			amount = clamp<int64_t>(sum - assigned, 1, Cast.iDamage - assigned - remaining);
			assigned += amount;
		}
		bPending |= iElapsed + 1 < Box.iEnd;
		if (iElapsed < Box.iStart || iElapsed >= Box.iEnd)
		{
			continue;
		}

		// 고정 장판의 시야는 시전 위치 기준이다. 추종형 박스는 시전자가 벽을 돌아가면 시야도 바뀐다.
		const MapCell Origin = Box.eAnchor == PLAYER_HIT_ANCHOR::ACTOR ? Actor : Cast.Origin;
		const bool bTarget = Box.eAnchor == PLAYER_HIT_ANCHOR::TARGET;
		const double dX = (bTarget ? Cast.dTargetX : Origin.x) + Cast.iFacing * Box.dX;
		const double dY = (bTarget ? Cast.dTargetY : Origin.y) + Box.dY;
		const uint32_t iMask = uint32_t{1} << i;
		const auto iDamage = static_cast<int32_t>(clamp<int64_t>(amount, 1, INT32_MAX));

		const auto Check = [&](Json& Enemy)
		{
			if (Enemy.at("hp") <= 0)
			{
				return;
			}
			const MapCell Cell = Cell_Of(Enemy);
			if (abs(Cell.x - dX) > Box.dWidth * .5 || abs(Cell.y - dY) > Box.dHeight * .5)
			{
				return;
			}

			auto& Mask = Attack.HitMasks[Enemy.at("id").get_ref<const string&>()];
			if (!(Mask & iMask) && m_Navigation.Visible(Origin, Cell) && Hit(Cast, Enemy, iDamage))
			{
				Mask |= iMask;
			}
		};

		if (pPrison)
		{
			Check(*pPrison);
		}
		else
		{
			for (auto& Enemy : m_Enemies)
			{
				Check(Enemy);
			}
		}
	}
	return bPending;
}

bool CGameRoom::Hit(const ACTIVE_CAST& Cast, Json& enemy, int32_t damage)
{
	const int hp = enemy.at("hp");

	if (Is_VenusBattle() && &enemy == &m_Enemies.front())
	{
		if (m_iPracticeVenusPhase || (m_iVenusGate == 3 && m_Age < 100))
		{
			return false;
		}

		// 첫 연출과 첫 전조 사이에 체력이 크게 떨어져도 3관문 첫 패턴을 건너뛰지 않는다.
		const auto& Branches = m_World.Catalog.VenusPatterns;
		const auto First = Branches.find({3, 1});
		if (m_iVenusGate == 3 && First != Branches.end() &&
			none_of(First->second.begin(), First->second.end(), [&](const auto& Pattern)
			{
				return m_Age > Pattern.iStartTick;
			}))
		{
			const int iMinHP = int(int64_t(enemy.at("maxHp").get<int>()) * 3 / 4) + 1;
			damage = min(damage, max(0, hp - iMinHP));
		}
	}

	if (hp <= 0 || damage <= 0)
	{
		return false;
	}

	const auto iNow = static_cast<uint64_t>(m_World.tick);
	const auto& strActor = Cast.pActor->at("id").get_ref<const string&>();
	auto& Chain = m_HitChains[strActor];
	if (iNow - Chain.iLastTick >= Shared::PVE_COMBO_TICKS)
	{
		Chain.iCount = 0;
	}

	Chain.iLastTick = iNow;
	if (Chain.iCount < UINT16_MAX)
	{
		++Chain.iCount;
	}

	// 치명타 기댓값은 Pve_Damage에 포함된다. 실제 적중의 표시는 스탯의 누적 비율로 정하고
	// 체력에서 보너스를 두 번 빼지 않는다. 빗나간 공격과 무적 구간은 누적하지 않는다.
	Chain.iCriticalMeter += Cast.iCriticalRate;
	const bool bCritical = Chain.iCriticalMeter >= 10000;
	Chain.iCriticalMeter %= 10000;
	// 같은 틱에 여러 대상이 동시에 맞아도 지난 표본을 한 번만 정리한다.
	if (!m_Hits.empty() && iNow - m_Hits.front().tick >= Shared::PVE_HIT_TICKS)
	{
		std::erase_if(m_Hits, [iNow](const auto& Hit) { return iNow - Hit.tick >= Shared::PVE_HIT_TICKS; });
	}
	const auto Cell = Cell_Of(enemy);
	m_Hits.push_back({++m_iHitID, strActor, enemy.at("id").get<string>(), damage,
					  bCritical, Chain.iCount, Cell.x, Cell.y, iNow});

	if (practice)
	{
		enemy["hp"] = damage >= hp ? enemy.at("maxHp").get<int>() : hp - damage;
		return true;
	}

	if (hp <= damage)
	{
		Spawn_Drops(enemy);
	}

	enemy["hp"] = max(0, hp - damage);
	return true;
}

void CGameRoom::Chase(Json& actor, const Json& target)
{
	const MapCell from = Cell_Of(actor);

	if (auto next = m_Navigation.Next(from, Cell_Of(target)))
	{
		if (next->x != from.x)
		{
			actor["facing"] = next->x > from.x ? 1 : -1;
		}

		actor["x"] = next->x;
		actor["y"] = next->y;
	}
}

void CGameRoom::Update_Enemies()
{
	for (Json& enemy : m_Enemies)
	{
		if (enemy.at("hp") <= 0)
		{
			continue;
		}

		Json* target = Nearest_Player(enemy);
		const string kind = enemy.at("kind");

		// 미궁의 단일 보스는 warden의 기본 수치만 가져온다. 전용 패턴이 없는 층은 추적·평타만 한다.
		if (kind == "warden" && m_Boss)
		{
			m_Boss->Update_Action(*this, enemy, target);
			continue;
		}

		if (!target)
		{
			return;
		}

		const MapCell from = Cell_Of(enemy), to = Cell_Of(*target);
		const int range = kind == "wisp" ? 4 : 1;

		if (Distance(from, to) > range || !m_Navigation.Visible(from, to))
		{
			if (m_Age % Step_Ticks(enemy) == 0)
			{
				Chase(enemy, *target);
			}
		}
		else if (m_Age >= enemy.at("nextHit").get<int64_t>())
		{
			const int damage = m_World.Catalog.Monsters.at(kind).iDamage;

			Hit_Player(*target, damage, kind == "wisp" ? Shared::STAT::MAGIC_DEFENSE : Shared::STAT::PHYSICAL_DEFENSE);
			enemy["nextHit"] = m_Age + 30;
		}
	}
}

Json* CGameRoom::Nearest_Enemy(const Json& actor, double range, bool requireSight)
{
	Json* nearest = nullptr;
	double best = numeric_limits<double>::infinity();
	const MapCell origin = Cell_Of(actor);

	if (Is_VenusBattle() && m_Boss)
	{
		if (auto* pTarget = m_Boss->Prison_Target(actor.at("id").get_ref<const string&>()))
		{
			const auto Cell = Cell_Of(*pTarget);
			return pTarget->at("hp") > 0 && Distance(origin, Cell) <= range &&
				(!requireSight || m_Navigation.Visible(origin, Cell)) ? pTarget : nullptr;
		}
	}

	for (Json& enemy : m_Enemies)
	{
		if (enemy.at("hp") <= 0)
		{
			continue;
		}

		const MapCell cell = Cell_Of(enemy);
		const double distance = Distance(origin, cell);

		if (distance < best && distance <= range && (!requireSight || m_Navigation.Visible(origin, cell)))
		{
			nearest = &enemy;
			best = distance;
		}
	}

	return nearest;
}

Json* CGameRoom::Nearest_Player(const Json& actor)
{
	Json* nearest = nullptr;
	double best = numeric_limits<double>::infinity();

	for (Json* player : m_Players)
	{
		if (Is_VenusBattle() && m_Boss && m_Boss->Prison_Target(player->at("id").get_ref<const string&>()))
		{
			continue;
		}

		const double distance = Distance(Cell_Of(actor), Cell_Of(*player));

		if (player->at("hp") > 0 && distance < best)
		{
			nearest = player;
			best = distance;
		}
	}

	return nearest;
}

NS_END
