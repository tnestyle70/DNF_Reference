#include "GameRoom.h"
#include "DuelFrames.h"
#include "World.h"

NS_BEGIN(Server)

static constexpr uint16_t g_iDownFrames = 12;
static constexpr uint16_t g_iRiseFrames = 18;

bool CGameRoom::Advance_Duel()
{
	if (phase != "loading" && phase != "battle")
	{
		return false;
	}

	auto& State = m_Duel->State;

	++State.frame;
	--State.remaining;

	if (phase == "loading")
	{
		if (State.remaining == 0)
		{
			phase = "battle";
			State.frame = 0;
			State.remaining = 90 * Shared::DUEL_FPS;

			return true;
		}

		return State.frame % 2 == 0;
	}

	// 판단 1. 이동은 기존 20Hz 기준으로 한 번만 반영한다. 피격·시전 시작 때 이전 이동은 취소된다.
	if (State.frame % Shared::DUEL_FRAMES_PER_TICK == 0)
	{
		Update_Movement(false, true);
	}

	bool bSend = State.frame % 2 == 0;

	for (size_t i = 0; i < clients.size(); ++i)
	{
		if (Update_DuelReaction(i))
		{
			bSend = true;
		}

		if (Update_DuelAction(i))
		{
			bSend = true;
		}
	}

	// 판단 2. 두 공격의 접촉 여부를 먼저 확정한다. 맞으면 시전이 끊기므로 먼저 피해를 주면
	// 같은 프레임에 양쪽이 적중했을 때 입장 순서만으로 한쪽의 타격이 사라진다.
	const auto LeftHit = Check_DuelHit(0);
	const auto RightHit = Check_DuelHit(1);

	if (LeftHit)
	{
		Apply_DuelHit(0, *LeftHit);
	}

	if (RightHit)
	{
		Apply_DuelHit(1, *RightHit);
	}

	// 판단 3. 마지막 프레임의 피해도 승패에 포함한다. 최대 HP가 같으므로 남은 HP를 바로 비교한다.
	const int32_t iLeftHP = clients[0]->actor.at("hp");
	const int32_t iRightHP = clients[1]->actor.at("hp");

	if (iLeftHP == 0 || iRightHP == 0 || State.remaining == 0)
	{
		string strWinner;

		if (iLeftHP != iRightHP)
		{
			strWinner = clients[iLeftHP > iRightHP ? 0 : 1]->account;
		}

		Finish_Duel(strWinner, false);

		return true;
	}

	return bSend || LeftHit || RightHit;
}

// 이동과 시전은 같은 잠금을 검사한다. 공격을 이미 접수했다면 다음 판정 전에 온 이동도 저장하지 않는다.
bool CGameRoom::Can_DuelAct(const Session& Player) const
{
	if (!m_Duel || phase != "battle" || !Contains(Player) || !Player.actor.at("input").is_null())
	{
		return false;
	}

	const size_t iPlayer = clients.front() == &Player ? 0 : 1;

	return !m_Duel->Actions[iPlayer].Cast && m_Duel->State.fighters[iPlayer].reaction == Shared::DUEL_REACTION::FREE;
}

void CGameRoom::Queue_DuelAttack(Session& Player, uint8_t iSkill)
{
	if (!Can_DuelAct(Player))
	{
		return;
	}

	const size_t iPlayer = clients.front() == &Player ? 0 : 1;
	const auto& Cooldowns = m_Duel->Actions[iPlayer].CooldownFrames;

	if (iSkill >= Cooldowns.size() || Cooldowns[iSkill] != 0)
	{
		return;
	}

	// 소켓이 먼저 읽힌 쪽이 먼저 때리지 않도록 입력만 남긴다. 두 사람의 동작은 같은 프레임에서 시작한다.
	Player.destination = nullptr;
	Player.actor["move"] = nullptr;
	Player.actor["input"] = iSkill;
}

bool CGameRoom::Update_DuelReaction(size_t iPlayer)
{
	auto& Fighters = m_Duel->State.fighters;
	auto& Target = Fighters[iPlayer];

	if (Target.reaction == Shared::DUEL_REACTION::FREE)
	{
		return false;
	}

	// 구간은 [0, reactionTotal)이다. 다음 구간으로 넘어가는 바로 그 프레임부터 새 판정이 적용된다.
	if (++Target.reactionFrame < Target.reactionTotal)
	{
		if (Target.reaction == Shared::DUEL_REACTION::AIR)
		{
			const double dHeight = Shared::Duel_Height(Target.reactionFrame, Target.reactionTotal, Target.peak);

			Target.height = static_cast<uint16_t>(lround(dHeight));
		}

		return false;
	}

	Target.reactionFrame = 0;
	Target.height = 0;
	Target.peak = 0;

	if (Target.reaction == Shared::DUEL_REACTION::AIR)
	{
		Target.reaction = Shared::DUEL_REACTION::DOWN;
		Target.reactionTotal = g_iDownFrames;
	}
	else if (Target.reaction == Shared::DUEL_REACTION::DOWN)
	{
		Target.reaction = Shared::DUEL_REACTION::RISE;
		Target.reactionTotal = g_iRiseFrames;
	}
	else
	{
		// 지상 경직 또는 기상이 끝나 상대가 조작권을 돌려받으면 다음 공격은 첫 타로 계산한다.
		Target.reaction = Shared::DUEL_REACTION::FREE;
		Target.reactionTotal = 0;

		auto& Attacker = Fighters[1 - iPlayer];
		Attacker.combo = 0;
		Attacker.comboDamage = 0;
	}

	return true;
}

bool CGameRoom::Update_DuelAction(size_t iPlayer)
{
	auto& Action = m_Duel->Actions[iPlayer];

	for (auto& iFrames : Action.CooldownFrames)
	{
		if (iFrames > 0)
		{
			--iFrames;
		}
	}

	if (Action.Cast)
	{
		if (--Action.Cast->left == 0)
		{
			Action.Cast.reset();
			return true;
		}

		return false;
	}

	auto& Player = *clients[iPlayer];
	auto& Actor = Player.actor;

	if (Actor.at("input").is_null())
	{
		return false;
	}

	// 클라이언트는 슬롯만 보낸다. 서버가 시작 지점과 바라보는 방향을 고정하므로 상대가
	// 준비 동작 중 뒤로 빠지거나 등을 넘어가도 시전이 자동으로 추적하지 않는다.
	auto& Cast = Action.Cast.emplace();
	Cast.id = Player.account;
	Cast.job = Actor.at("slot").get<uint8_t>();
	Cast.skill = Actor.at("input").get<uint8_t>();
	Actor["input"] = nullptr;

	const auto& Skill = Shared::Get_DuelSkill(Cast.job, Cast.skill);

	const auto Origin = Cell_Of(Actor);
	const auto Target = Cell_Of(clients[1 - iPlayer]->actor);

	if (Target.x != Origin.x)
	{
		Actor["facing"] = Target.x > Origin.x ? 1 : -1;
	}

	Cast.facing = Actor.at("facing");
	Cast.originX = Origin.x;
	Cast.originY = Origin.y;
	Cast.x = clamp(Origin.x + Cast.facing * Skill.reach, 0, m_Navigation.Width() - 1);
	Cast.y = Origin.y;
	Cast.total = Skill.Duration();
	Cast.left = Cast.total;
	Cast.node = Player.profile.at("tree").get<string>();
	Cast.effectId = Get_Skills(Player).at(Cast.skill).effectId;
	Action.CooldownFrames[Cast.skill] = Skill.cooldown * Shared::DUEL_FRAMES_PER_TICK;
	Action.bHit = false;

	return true;
}

optional<uint8_t> CGameRoom::Check_DuelHit(size_t iAttacker)
{
	auto& Action = m_Duel->Actions[iAttacker];

	if (!Action.Cast || Action.bHit)
	{
		return nullopt;
	}

	auto& Cast = *Action.Cast;
	const auto& Skill = Shared::Get_DuelSkill(Cast.job, Cast.skill);
	const auto& Target = m_Duel->State.fighters[1 - iAttacker];

	if (!Skill.Is_Active(Cast.total - Cast.left) || Target.reaction == Shared::DUEL_REACTION::DOWN ||
		Target.reaction == Shared::DUEL_REACTION::RISE)
	{
		return nullopt;
	}

	// 매 유효 프레임에서 전방 거리와 깊이는 맵 칸, 높이는 캔버스 픽셀로 비교한다.
	// 첫 프레임에 빗나가도 다음 프레임에 내려오는 상대는 맞을 수 있다.
	const MapCell Cell = Cell_Of(clients[1 - iAttacker]->actor);
	const int32_t iForward = (Cell.x - Cast.originX) * Cast.facing;

	if (iForward < 0 || iForward > Skill.reach || abs(Cell.y - Cast.originY) > Skill.lane ||
		Target.height > Skill.hitHeight)
	{
		return nullopt;
	}

	Action.bHit = true;
	Cast.targetId = Target.id;
	Cast.x = Cell.x;
	Cast.y = Cell.y;

	return Cast.skill;
}

// 공중 후속타에서 frame을 0으로 돌리면 맞은 순간 바닥으로 떨어진다. 현재 높이와 맞는
// 새 포물선의 상승 구간을 찾아 재시작한다. h = 4 * peak * t * (1 - t)에서 t <= 0.5인 해다.
static void Launch_DuelTarget(Shared::DUEL_FIGHTER& Target, const Shared::DUEL_SKILL& Skill)
{
	Target.reaction = Shared::DUEL_REACTION::AIR;
	Target.reactionTotal = Skill.airFrames ? Skill.airFrames : 34;

	const uint16_t iPeak = Skill.peak ? Skill.peak : 92;

	Target.peak = max(iPeak, Target.height);

	const double dHeightRatio = static_cast<double>(Target.height) / Target.peak;
	const double t = (1.0 - sqrt(1.0 - dHeightRatio)) * 0.5;

	Target.reactionFrame = static_cast<uint16_t>(lround(t * Target.reactionTotal));

	const double dHeight = Shared::Duel_Height(Target.reactionFrame, Target.reactionTotal, Target.peak);

	Target.height = static_cast<uint16_t>(lround(dHeight));
}

void CGameRoom::Apply_DuelHit(size_t iAttacker, uint8_t iSkill)
{
	auto& Attacker = m_Duel->State.fighters[iAttacker];

	const size_t iTarget = 1 - iAttacker;
	auto& Victim = *clients[iTarget];
	auto& Target = m_Duel->State.fighters[iTarget];

	const auto iJob = clients[iAttacker]->actor.at("slot").get<size_t>();
	const auto& Skill = Shared::Get_DuelSkill(iJob, iSkill);

	// 첫 타는 표의 피해를 그대로 적용한다. 연속 적중한 횟수마다 10%p씩 낮추되 절반은 보장한다.
	// 승패와 콤보 표시는 같은 실피해를 쓴다. 장비 공격력과 처치 드롭은 이 경로에서 읽지 않는다.
	const int32_t iRate = max(50, 100 - 10 * Attacker.combo);
	const int32_t iHP = Victim.actor.at("hp");
	const int32_t iDamage = min(iHP, Skill.damage * iRate / 100);

	Victim.actor["hp"] = iHP - iDamage;
	++Attacker.combo;
	Attacker.comboDamage += iDamage;

	Victim.destination = nullptr;
	Victim.actor["move"] = nullptr;
	Victim.actor["input"] = nullptr;
	m_Duel->Actions[iTarget].Cast.reset();

	// 공중에서는 일반기도 연계할 수 있지만 6타 이후에는 중력을 다시 초기화하지 않는다.
	// 기상 무적까지 도달해야 한쪽이 조작권을 무한정 잃지 않는다.
	if (Target.reaction == Shared::DUEL_REACTION::AIR || Skill.airFrames != 0)
	{
		if (Attacker.combo <= 6)
		{
			Launch_DuelTarget(Target, Skill);
		}

		return;
	}

	Target.reaction = Shared::DUEL_REACTION::HIT;
	Target.reactionFrame = 0;
	Target.reactionTotal = Skill.hitStun;
}

void CGameRoom::Finish_Duel(const string& strWinner, bool bForfeit)
{
	phase = "duel_end";
	m_Duel->strWinner = strWinner;
	m_Duel->State.forfeit = bForfeit;
	m_Duel->State.remaining = 0;

	for (size_t i = 0; i < clients.size(); ++i)
	{
		m_Duel->Actions[i].Cast.reset();
		clients[i]->destination = nullptr;
		clients[i]->actor["move"] = nullptr;
		clients[i]->actor["input"] = nullptr;
	}
}

void CGameRoom::Leave_Duel(Session& Player)
{
	const auto It = find(clients.begin(), clients.end(), &Player);

	if (It == clients.end())
	{
		return;
	}

	const auto iLeaving = It - clients.begin();
	auto& Fighters = m_Duel->State.fighters;
	Fighters.erase(Fighters.begin() + iLeaving);

	if (iLeaving == 0 && clients.size() == 2)
	{
		m_Duel->Actions[0] = move(m_Duel->Actions[1]);
	}

	erase(m_Players, &Player.actor);
	clients.erase(It);
	Player.room = nullptr;

	// 마을의 Reset_Actor는 maxHp를 기준으로 현재 체력을 채운다. 결투용 체력을 먼저 되돌린다.
	const auto iJob = Player.actor.at("slot").get<size_t>();

	Player.actor["maxHp"] = m_World.Catalog.Jobs.at(iJob).iMaxHP;

	if (!clients.empty() && phase != "duel_end")
	{
		// 경기 종료 뒤 먼저 나간 것은 기권이 아니다. 로딩 또는 경기 중에만 남은 사람의 승리로 끝낸다.
		auto& Winner = *clients.front();

		Finish_Duel(Winner.account, true);
		Winner.Send_Message(Snapshot(Winner));
	}
}

static uint32_t To_WorldTicks(uint32_t iFrames)
{
	return (iFrames + Shared::DUEL_FRAMES_PER_TICK - 1) / Shared::DUEL_FRAMES_PER_TICK;
}

void CGameRoom::Write_DuelState(const Session& Player, Shared::S2C_STATE& State) const
{
	State.duel = m_Duel->State;

	if (phase == "duel_end")
	{
		State.phase = m_Duel->strWinner.empty() ? "draw" : (m_Duel->strWinner == Player.account ? "win" : "lose");
	}

	// 모션·아이콘·이펙트 ID는 기존 직업 스킬을 재사용한다. 피해, 전방 거리와 쿨타임은 결투 표만 쓴다.
	const size_t iPlayer = clients.front() == &Player ? 0 : 1;
	const auto& Action = m_Duel->Actions[iPlayer];

	for (size_t i = 0; i < State.skills.size(); ++i)
	{
		const auto& Skill = Shared::Get_DuelSkill(State.job, i);

		State.skills[i].damage = Skill.damage;
		State.skills[i].range = Skill.reach;
		State.skills[i].cooldown = Skill.cooldown;
		State.cooldowns[i] = To_WorldTicks(Action.CooldownFrames[i]);
	}

	// HUD에는 자기 조작 잠금만 올림하여 보낸다. 애니메이션에는 양쪽의 원본 프레임을 그대로 보낸다.
	const auto& Fighter = State.duel->fighters[iPlayer];

	uint32_t iLock = Fighter.reactionTotal - Fighter.reactionFrame;

	if (Fighter.reaction == Shared::DUEL_REACTION::AIR)
	{
		iLock += g_iDownFrames + g_iRiseFrames;
	}

	if (Fighter.reaction == Shared::DUEL_REACTION::DOWN)
	{
		iLock += g_iRiseFrames;
	}

	if (Action.Cast)
	{
		iLock = Action.Cast->left;
	}

	State.recoveryTicks = To_WorldTicks(iLock);

	for (size_t i = 0; i < clients.size(); ++i)
	{
		const auto& Cast = m_Duel->Actions[i].Cast;

		if (Cast)
		{
			State.casts.push_back(*Cast);
		}
	}
}

NS_END
