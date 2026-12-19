#include "GameRoom.h"
#include "World.h"
#include "ParadoxAreas.h"

NS_BEGIN(Server)

void CGameRoom::Update_Vanitas()
{
	Json& Boss = m_Enemies.front();
	auto* pTarget = Nearest_Player(Boss);

	if (!pTarget || Boss.at("hp") <= 0)
	{
		m_ParadoxCues.clear();
		return;
	}

	const auto iNow = static_cast<uint64_t>(m_World.tick);

	erase_if(m_ParadoxCues, [iNow](const auto& Cue) { return Cue.endTick <= iNow; });

	const auto Origin = Cell_Of(Boss);
	const auto Target = Cell_Of(*pTarget);

	// 전조 중에 뒤로 넘어가도 공격 방향이나 중심을 바꾸지 않는다.
	if (m_ParadoxCues.empty() && Target.x != Origin.x)
	{
		Boss["facing"] = Target.x > Origin.x ? 1 : -1;
	}

	const int iFacing = Boss.at("facing");

	for (const auto& Pattern : m_World.Catalog.Vanitas)
	{
		if (m_Age % Pattern.iPeriod != Pattern.iStart)
		{
			continue;
		}

		m_ParadoxHit.clear();

		const string strOccurrence = m_Id + "/" + to_string(m_Age) + "/" + Pattern.strID;
		const auto Add = [&](MapCell Center, int32_t iDelay)
		{
			if (!m_Navigation.Walkable(Center))
			{
				return;
			}

			Shared::STATE_BOSS_CUE Cue;
			Cue.x = Center.x;
			Cue.y = Center.y;
			Cue.radius = Pattern.dRadius;
			Cue.patternId = Cue.sequenceId = Pattern.strID;
			Cue.occurrenceId = strOccurrence;
			Cue.circleIndex = static_cast<uint32_t>(m_ParadoxCues.size());
			Cue.startTick = iNow;
			Cue.hitTick = iNow + Pattern.iWindup + iDelay;
			Cue.endTick = Cue.hitTick + Pattern.iTail;
			m_ParadoxCues.push_back(move(Cue));
		};

		if (Pattern.Landings.empty())
		{
			Add(Origin, 0);
		}

		for (const auto& Point : Pattern.Landings)
		{
			Add({Origin.x + Point.iX * iFacing, Origin.y + Point.iY}, Point.iDelay);
		}
	}

	if (m_ParadoxCues.empty())
	{
		if (Distance(Origin, Target) > 2 && m_Age % Step_Ticks(Boss) == 0)
		{
			Chase(Boss, *pTarget);
		}

		return;
	}

	for (auto& Cue : m_ParadoxCues)
	{
		Cue.stage = iNow < Cue.hitTick ? "telegraph" : "impact";
		Cue.effectId = Cue.patternId + "." + Cue.stage;

		if (iNow != Cue.hitTick)
		{
			continue;
		}

		const bool bFront = Cue.patternId == "vanitas.front";
		const auto& Pattern = m_World.Catalog.Vanitas[bFront ? 1 : 0];

		// 이동이 끝난 현재 좌표로만 판정한다. 같은 연쇄에 여러 원이 닿아도 한 사람은 한 번만 맞는다.
		for (Json* pPlayer : m_Players)
		{
			const auto Cell = Cell_Of(*pPlayer);
			const bool bInside = bFront ? (Cell.x - Cue.x) * iFacing >= 0 && abs(Cell.y - Cue.y) <= Cue.radius
			                           : Distance(Cell, {Cue.x, Cue.y}) <= Cue.radius;

			if (bInside && pPlayer->at("hp") > 0 && m_ParadoxHit.insert(pPlayer->at("id").get<string>()).second)
			{
				Hit_Player(*pPlayer, Pattern.iDamage, Shared::STAT::MAGIC_DEFENSE);
			}
		}
	}
}

// 실시간 이동은 소수 칸을 유지한다. 전조를 연 뒤에는 표적과 보스가 움직여도 범위를 다시 잡지 않는다.
static bool In_ParadoxArea(const Shared::STATE_BOSS_CUE& Cue, Shared::PARADOX_SHAPE eShape,
	const Json& Player, int iFacing)
{
	const double dx = Player.at("x").get<double>() - Cue.x;
	const double dy = Player.at("y").get<double>() - Cue.y;

	switch (eShape)
	{
	case Shared::PARADOX_SHAPE::FRONT:
	case Shared::PARADOX_SHAPE::DASH:
		return dx * iFacing >= 0. && abs(dy) <= Cue.radius;
	case Shared::PARADOX_SHAPE::CROSS:
		return abs(abs(dx) - abs(dy)) <= Cue.radius;
	case Shared::PARADOX_SHAPE::CIRCLE:
		return hypot(dx, dy) <= Cue.radius;
	}

	return false;
}

void CGameRoom::Update_ParadoxBoss()
{
	auto& Boss = m_Enemies.front();
	const auto* pTarget = Nearest_Player(Boss);
	const auto iFloor = Shared::Paradox_Floor(m_iParadoxGate);
	const auto iNow = static_cast<uint64_t>(m_World.tick);
	m_strParadoxAction = "idle";

	if (!pTarget || Boss.at("hp") <= 0)
	{
		m_ParadoxCues.clear();
		return;
	}

	erase_if(m_ParadoxCues, [iNow](const auto& Cue) { return iNow >= Cue.endTick; });
	const auto Origin = Cell_Of(Boss);
	const auto Target = Cell_Of(*pTarget);
	const string strOccurrence = m_Id + "/" + to_string(m_Age) + "/";

	// 체력 하나를 공유한다. 디소의 남은 전조는 교대 때 취소하고, 피해 없는 교대가 끝나야 난티아의 시계를 연다.
	if (iFloor == 3 && !m_iNantiaStart && Boss.at("hp").get<int64_t>() * 100 <= Boss.at("maxHp").get<int64_t>() * 80)
	{
		m_iNantiaStart = m_Age + 36;
		Boss["name"] = "난티아";
		m_ParadoxCues.clear();
		auto& Cue = m_ParadoxCues.emplace_back();
		Cue.x = Origin.x;
		Cue.y = Origin.y;
		Cue.patternId = Cue.sequenceId = "paradox.nantia.change";
		Cue.occurrenceId = strOccurrence + Cue.patternId;
		Cue.startTick = iNow;
		Cue.hitTick = iNow + 20;
		Cue.endTick = iNow + 36;
	}

	if (m_ParadoxCues.empty())
	{
		if (Origin.x != Target.x)
		{
			Boss["facing"] = Target.x > Origin.x ? 1 : -1;
		}

		for (const auto& Pattern : Shared::ParadoxPatterns)
		{
			if (iFloor != Pattern.floor || (m_Age - m_iNantiaStart) % Pattern.period != Pattern.start ||
				(iFloor == 3 && (string_view(Pattern.actor) == "nantia") != (m_iNantiaStart != 0)))
			{
				continue;
			}

			m_ParadoxHit.clear();
			m_ParadoxCues = Shared::Paradox_Cues(Pattern, Origin.x, Origin.y, Boss.at("facing").get<int>(),
				Target.x, Target.y, iNow, strOccurrence + Pattern.id);
			break;
		}
	}

	if (m_ParadoxCues.empty())
	{
		// 기존 추적과 평타의 이동·방어·난이도 계산을 그대로 사용한다. 정기 표본은 두 틱에 한 번 보낸다.
		Update_Enemies();
		const auto iNext = Boss.at("nextHit").get<int64_t>();
		if (iNext >= m_Age + 29)
		{
			m_strParadoxAction = "strike";
		}
		else if (Distance(Cell_Of(Boss), Target) > 1.)
		{
			m_strParadoxAction = "chase";
		}

		return;
	}

	const int iFacing = Boss.at("facing").get<int>();
	for (auto& Cue : m_ParadoxCues)
	{
		Cue.stage = iNow < Cue.hitTick ? "telegraph" : "impact";
		Cue.effectId = Cue.patternId + "." + Cue.stage;

		if (iNow != Cue.hitTick)
		{
			continue;
		}

		const auto* pPattern = Shared::Find_ParadoxPattern(Cue.patternId);
		if (!pPattern)
		{
			// 교대 연출의 hitTick은 자세가 바뀌는 시점이다.
			continue;
		}

		if (pPattern->shape == Shared::PARADOX_SHAPE::DASH)
		{
			Boss["x"] = clamp(Cue.x + iFacing * 6, 0, m_Navigation.Width() - 1);
			Boss["stepTicks"] = 4;
		}

		for (auto* pActor : m_Players)
		{
			if (pActor->at("hp") > 0 && In_ParadoxArea(Cue, pPattern->shape, *pActor, iFacing) &&
				m_ParadoxHit.insert(pActor->at("id").get<string>()).second)
			{
				Hit_Player(*pActor, pPattern->damage, Shared::STAT::MAGIC_DEFENSE);
			}
		}
	}
}

void CGameRoom::Write_ParadoxBoss(Shared::S2C_STATE& State) const
{
	State.bossCues = m_ParadoxCues;
	State.bossAction = m_strParadoxAction;

	if (!State.bossCues.empty())
	{
		State.bossAction = State.bossCues.front().stage == "impact" ? "strike" : "cast";
	}
}

NS_END
