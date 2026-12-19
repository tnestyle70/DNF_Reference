#include "LevelCombat.h"
#include "LevelTraining.h"
#include "LevelDungeon.h"
#include "LevelRaid.h"
#include "LevelDuel.h"
#include "LevelVillage.h"
#include "GameInstance.h"

NS_BEGIN(Client)

LEVEL Get_WorldLevel(const Shared::S2C_STATE& State)
{
	// 판단 1. 결투 대기 중에도 duel 정보가 있다. 상대가 확정되어 arena 방에 입장할 때까지 마을을 유지한다.
	if (State.phase == "town" || State.phase == "duel_queue")
	{
		return LEVEL::VILLAGE;
	}

	if (State.map == "arena")
	{
		return LEVEL::DUEL;
	}

	if (State.trial || State.practice)
	{
		return LEVEL::TRAINING;
	}

	// 판단 2. 레이드 매칭 중에는 아직 마을 맵이므로 phase도 확인한다.
	if (State.phase == "queue" || State.map == "vault" || State.map == "harbor")
	{
		return LEVEL::RAID;
	}

	return LEVEL::DUNGEON;
}

// 레벨 관리자가 전환 시점에 Initialize를 한 번 호출한다. 여기서는 대상 레벨에 장치만 전달한다.
unique_ptr<Engine::CLevel> Create_CombatLevel(LEVEL eLevel, ComPtr<ID3D11Device> pDevice,
											  ComPtr<ID3D11DeviceContext> pContext)
{
	switch (eLevel)
	{
	case LEVEL::TRAINING:
		return CLevelTraining::Create(pDevice, pContext);
	case LEVEL::DUNGEON:
		return CLevelDungeon::Create(pDevice, pContext);
	case LEVEL::RAID:
		return CLevelRaid::Create(pDevice, pContext);
	case LEVEL::DUEL:
		return CLevelDuel::Create(pDevice, pContext);
	default:
		return nullptr;
	}
}

void CLevelCombat::On_StateRoute(const Shared::S2C_STATE& State)
{
	const LEVEL eNext = Get_WorldLevel(State);

	if (m_Changing || eNext == m_Level)
	{
		return;
	}

	if (eNext == LEVEL::VILLAGE)
	{
		Request_Level(eNext, CLevelVillage::Create(m_pDevice, m_pContext));
		return;
	}

	Request_Level(eNext, Create_CombatLevel(eNext, m_pDevice, m_pContext));
}

void CLevelCombat::Request_Level(LEVEL eLevel, unique_ptr<Engine::CLevel> pLevel)
{
	if (pLevel && SUCCEEDED(Engine::CGameInstance::Get().Request_ChangeLevel(Engine::To_Index(eLevel), move(pLevel))))
	{
		m_Changing = true;
	}
}

NS_END
