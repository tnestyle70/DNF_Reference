#include "GameRoom.h"
#include "World.h"
#include "PlayerStore.h"
#include "VenusAreas.h"

NS_BEGIN(Server)

// 서버 시계로 발 위치를 먼저 확정한다. m_Age와 쿨타임, 보스 전조는 게시된 시간 단위로만 진행한다.
bool CGameRoom::Tick(bool bServerTick, bool bContentTick, bool& bMoved)
{
	bMoved = false;

	if (phase == "loading")
	{
		// 실제 2관문은 컷인과 입장이 끝날 때까지 공격·이동·쿨타임을 시작하지 않는다.
		// 편집기의 단일 패턴 재생은 항상 시간표 처음부터 시작한다.
		const int32_t iEntryTicks = m_iVenusGate == 2 && !m_iPracticeVenusPhase ? Shared::LUDIS_ENTRY_TICKS : 0;
		const int32_t iLoadingTicks = m_iVenusGate ? Shared::VENUS_CUTIN_TICKS : 15;
		if (!bContentTick || ++m_Age < iLoadingTicks + iEntryTicks)
		{
			return false;
		}

		// 입장 시간을 다시 기다리지 않도록 같은 틱에 다음 전조의 시간표를 이어 간다.
		phase = "battle";
		m_Age = iEntryTicks;
	}

	if (phase != "battle" && phase != "town")
	{
		m_PlayerAttacks.clear();
		if (bContentTick && phase == "defeat")
		{
			// 전멸 대기 중 공격은 취소하되, 적의 다음 공격 시각과 남은 시간은 전투 틱에 맞춰 멈춘다.
			m_Casts.clear();
		}
		else if (bContentTick)
		{
			Update_CastTails();
		}

		return false;
	}

	bMoved = Update_Movement(bServerTick, bContentTick);

	if (!bContentTick || phase == "town")
	{
		return false;
	}

	// 배치 확인 중에도 이동은 허용한다. 추적·평타는 단일 패턴의 피해와 섞이지 않게 멈춘다.
	// 일반 전투는 기본값 -1을 유지하므로 패턴 외에 몬스터 추적과 평타를 처리한다.
	if (m_iPracticePatternTicks >= 0 && m_Boss)
	{
		bool bStarted{};
		if (m_iPracticeVenusPhase)
		{
			// 감금 표적은 연습에서도 직접 파괴한다. 본체 처치·승패·보상은 실행하지 않는다.
			Update_Cooldowns();
			Update_Casts();
			bStarted = Update_PlayerAttacks();
		}

		if (m_iPracticePatternTicks > 0)
		{
			m_Boss->Update_Sequence(*this);
			--m_iPracticePatternTicks;
		}
		else
		{
			m_Boss->Clear();
		}

		++m_Age;
		return bStarted;
	}

	// 이번 틱에 만료된 대기시간과 이미 시작한 각성의 피해를 먼저 반영한 뒤 새 공격을 받는다.
	Update_Cooldowns();
	Update_Casts();

	const bool bStartedCast = Update_PlayerAttacks();

	if (!practice)
	{
		// 수련장 표적은 반격하거나 승패를 만들지 않는다.
		if (m_bVanitas)
		{
			Update_Vanitas();
		}
		else if (Shared::Paradox_Floor(m_iParadoxGate) >= 2)
		{
			Update_ParadoxBoss();
		}
		else if (m_iHarborGate)
		{
			Update_HarborBoss();
		}
		else
		{
			Update_Enemies();
		}

		if (m_Boss)
		{
			m_Boss->Update_Sequence(*this);
		}

		if (m_iParadoxTicks)
		{
			--m_iParadoxTicks;
		}

		Update_BattleResult();
	}

	++m_Age;

	return bStartedCast;
}

// 결과 화면에서는 마지막 시전의 표시 시간만 진행한다. 새 피해나 전리품을 만들지 않는다.
void CGameRoom::Update_CastTails()
{
	++m_Age;

	for (auto it = m_Casts.begin(); it != m_Casts.end();)
	{
		if (m_Age > it->iStartTick + it->Timing.iDuration)
		{
			it = m_Casts.erase(it);
		}
		else
		{
			++it;
		}
	}
}

void CGameRoom::Update_Cooldowns()
{
	for (Json* pActor : m_Players)
	{
		for (Json& Cooldown : pActor->at("cooldowns"))
		{
			Cooldown = max(0, Cooldown.get<int>() - 1);
		}

		auto& Recovery = pActor->at("recovery");
		Recovery = max(0, Recovery.get<int>() - 1);
	}
}

bool CGameRoom::Update_PlayerAttacks()
{
	bool bStartedCast{};

	for (Session* pPlayer : clients)
	{
		Json& Actor = pPlayer->actor;

		if (Actor.at("recovery") > 0 || Actor.at("input").is_null())
		{
			continue;
		}

		// 공통 대기 중에는 입력을 보관한다. 판정 가능한 틱에 한 번 꺼내면 실패해도 다음 틱에 반복하지 않는다.
		const int32_t iSkill = Actor.at("input");

		Actor["input"] = nullptr;

		// 한 명이 성공한 뒤에도 같은 틱의 다른 플레이어 입력을 모두 판정한다.
		if (Attack(*pPlayer, iSkill))
		{
			bStartedCast = true;
		}
	}

	return bStartedCast;
}

void CGameRoom::Update_BattleResult()
{
	bool bEnemyAlive{};
	bool bHumanAlive{};

	for (const Json& Enemy : m_Enemies)
	{
		if (Enemy.at("hp") > 0)
		{
			bEnemyAlive = true;
			break;
		}
	}

	for (const Session* pPlayer : clients)
	{
		if (pPlayer->actor.at("hp") > 0)
		{
			bHumanAlive = true;
			break;
		}
	}

	// 동시 처치라면 방 클리어를 우선한다.
	if (!bEnemyAlive)
	{
		const bool bNext = (map == "reef" && !m_iParadoxGate) || (Is_VenusBattle() && m_iVenusGate < 3) || m_iHarborGate == 1;
		phase = bNext ? "roomClear" : "victory";
	}
	else if (!bHumanAlive || (m_iParadoxGate && !m_iParadoxTicks))
	{
		phase = "defeat";
	}
	else
	{
		return;
	}

	if (m_Boss)
	{
		m_Boss->Clear(phase != "defeat");
	}

	for (Session* pPlayer : clients)
	{
		pPlayer->destination = nullptr;

		// 전투에서 승리로 넘어가는 한 틱만 이곳에 온다. 처치 드롭과 분리해 마지막 적까지 쓰러져야
		// 사람 참가자마다 한 번 지급한다. 미궁은 바탕 맵의 보상을 중복 지급하지 않는다.
		if (phase == "victory" && m_iParadoxGate)
		{
			// 진행도 저장이 실패하면 기존 방 중단 처리를 따른다. 커밋 전에는 카드나 장비를 보여주지 않는다.
			pPlayer->ParadoxProgress = m_World.store.Clear_Paradox(*pPlayer, m_iParadoxGate, "clear." + m_Id);
			pPlayer->profile = m_World.store.Load(pPlayer->owner);
			Record_ClearWeapon(*pPlayer, m_Id, Shared::PARADOX_BOX);
		}
		else if (phase == "victory" && !m_strRewardBoss.empty())
		{
			m_World.Grant_BossReward(*pPlayer, m_Id, m_strRewardBoss);
		}
	}
}

void CGameRoom::Set_PracticePattern(int32_t iPatternTicks)
{
	if (!m_World.store.Is_InMemory())
	{
		return;
	}

	// 전투 0틱에 시작하는 패턴도 첫 Tick에서 한 번 실행하도록 로딩만 생략한다.
	phase = "battle";
	m_iPracticePatternTicks = iPatternTicks;
}

void CGameRoom::Set_PracticeRewardBoss(const string& strBoss)
{
	if (m_World.store.Is_InMemory())
	{
		m_strRewardBoss = strBoss;
	}
}

NS_END
