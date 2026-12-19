#include "GameRoom.h"
#include "HarborAreas.h"
#include "World.h"

NS_BEGIN(Server)

void CGameRoom::Next_HarborGate(Session& Player)
{
	if (m_iHarborGate != 1 || phase != "roomClear" || clients.empty() || clients.front() != &Player)
	{
		return Player.Notice("파티장만 다음 관문으로 이동할 수 있습니다.");
	}

	m_iHarborGate = 2;
	Start("harbor");
	Publish_VenusState();
}

void CGameRoom::Update_HarborBoss()
{
	auto& Boss = m_Enemies.front();
	const auto* pTarget = Nearest_Player(Boss);
	m_strHarborAction = "idle";
	if (Boss.at("hp") <= 0 || !pTarget)
	{
		m_HarborCues.clear();
		return;
	}

	const auto iNow = static_cast<uint64_t>(m_World.tick);
	erase_if(m_HarborCues, [iNow](const auto& Cue) { return iNow >= Cue.endTick; });
	const auto Origin = Cell_Of(Boss);
	const auto Target = Cell_Of(*pTarget);
	const auto& Patterns = m_World.Catalog.HarborPatterns;

	// 방의 경과 틱으로 다음 동작을 선택한다. 패킷에는 모든 참여자가 읽는 월드 틱으로 고정한다.
	if (m_HarborCues.empty())
	{
		if (Target.x != Origin.x)
		{
			Boss["facing"] = Target.x > Origin.x ? 1 : -1;
		}

		for (const auto& Pattern : Patterns)
		{
			if (Pattern.gate != m_iHarborGate || m_Age % Pattern.period != Pattern.start)
			{
				continue;
			}

			const string strOccurrence = m_Id + "/" + to_string(m_Age) + "/" + Pattern.id;
			m_HarborCues = Shared::Harbor_Cues(Pattern, Origin.x, Origin.y, Boss.at("facing").get<int>(),
				Target.x, Target.y, iNow, strOccurrence);
			m_HarborHit.clear();
			break;
		}
	}

	// 검선과 강습 사이에는 표적 쪽으로 걷되 안팎 파도가 끝나면 거리를 벌린다.
	// 전조 도중의 보스 위치와 방향은 잠근다. 강습만 타격 틱에 처음 표시한 원으로 이동한다.
	if (m_HarborCues.empty())
	{
		const int iStep = m_iHarborGate == 1 ? 5 : 6;
		const auto iLocal = m_Age % Patterns.front().period;
		const bool bRetreat = any_of(Patterns.begin(), Patterns.end(), [&](const auto& Pattern)
		{
			const string_view ID = Pattern.id;
			return Pattern.gate == m_iHarborGate && (ID == "harbor.rubra.donut" || ID == "harbor.selgeiper.abyss") &&
				iLocal >= Pattern.start && iLocal < Pattern.start + Pattern.windup + Shared::Harbor_Delay(Pattern) + Pattern.tail + 30;
		});
		if (bRetreat || Distance(Origin, Target) > 1.)
		{
			m_strHarborAction = "walk";
			Boss["stepTicks"] = iStep;
			if (m_Age && m_Age % iStep == 0)
			{
				if (bRetreat)
				{
					const int iDir = Target.x < Origin.x || (Target.x == Origin.x && Origin.x < 12) ? 1 : -1;
					Boss["x"] = clamp(Origin.x + iDir, 0, Shared::g_iMapWidth - 1);
				}
				else
				{
					Chase(Boss, *pTarget);
				}
			}
		}
		return;
	}

	const auto& strID = m_HarborCues.front().patternId;
	const auto& Pattern = Patterns[Shared::Find_HarborPattern(strID) - Shared::HarborPatterns];
	m_strHarborAction = "cast";
	for (auto& Cue : m_HarborCues)
	{
		if (iNow < Cue.hitTick)
		{
			continue;
		}

		m_strHarborAction = "strike";
		if (iNow != Cue.hitTick)
		{
			continue;
		}

		Cue.stage = "impact";
		Cue.effectId = strID + ".impact";
		if (strID == "harbor.rubra.dive")
		{
			Boss["x"] = Cue.x;
			Boss["y"] = Cue.y;
			Boss["stepTicks"] = 2;
		}

		// 겹친 구체와 연쇄 낙하는 한 번만 맞는다. 안쪽과 바깥쪽은 피해야 하는 시점이 각각 다르다.
		if (Shared::Harbor_Shape(Pattern, Cue.circleIndex) == Shared::HARBOR_SHAPE::OUTSIDE)
		{
			m_HarborHit.clear();
		}
		for (auto* pMember : clients)
		{
			auto& Hero = pMember->actor;
			if (Hero.at("hp") <= 0 || m_HarborHit.contains(pMember->account) ||
				!Shared::In_HarborArea(Pattern, Cue, Hero.at("x").get<double>(), Hero.at("y").get<double>()))
			{
				continue;
			}

			m_HarborHit.insert(pMember->account);
			Hit_Player(Hero, Pattern.damage, Shared::STAT::MAGIC_DEFENSE);

			if (strID == "harbor.selgeiper.cage")
			{
				m_HarborBoundUntil[pMember->account] = Cue.endTick;
				pMember->destination = nullptr;
				Hero["move"] = nullptr;
				Hero["input"] = nullptr;
			}
		}
	}
}

void CGameRoom::Write_HarborBoss(Shared::S2C_STATE& State) const
{
	State.bossAction = m_strHarborAction;
	for (const auto& Cue : m_HarborCues)
	{
		if (Cue.startTick <= State.tick && State.tick < Cue.endTick)
		{
			State.bossCues.push_back(Cue);
		}
	}
}

NS_END
