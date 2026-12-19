#include "GameRoom.h"
#include "ServerPackets.h"
#include "World.h"

NS_BEGIN(Server)

// 적과 플레이어가 함께 쓰는 위치와 체력을 먼저 채운다. 장비를 가졌을 때만 해당 ID를 전송한다.
// DB 소유 키, 이동 명령, 아직 처리하지 않은 입력은 방 밖으로 내보내지 않는다.
static Shared::STATE_ACTOR Get_ActorState(const Json& Actor)
{
	Shared::STATE_ACTOR State;

	Actor.at("id").get_to(State.id);

	const MapCell Cell = Cell_Of(Actor);

	State.x = Cell.x;
	State.y = Cell.y;
	State.offsetX = Actor.at("x").get<double>() - Cell.x;
	State.offsetY = Actor.at("y").get<double>() - Cell.y;
	Actor.at("hp").get_to(State.hp);
	Actor.at("maxHp").get_to(State.maxHp);
	State.facing = Actor.value("facing", 1);
	State.stepTicks = Actor.value("stepTicks", Step_Ticks(Actor));

	if (Actor.contains("kind"))
	{
		State.kind = Actor.at("kind").get<string>();
	}

	if (Actor.contains("slot"))
	{
		State.slot = Actor.at("slot").get<uint8_t>();
	}

	if (Actor.contains("name"))
	{
		State.name = Actor.at("name").get<string>();
	}

	if (Actor.contains("weapon") && !Actor.at("weapon").is_null())
	{
		State.weapon = Actor.at("weapon").get<string>();
	}

	if (Actor.contains("hair") && !Actor.at("hair").is_null())
	{
		State.hair = Actor.at("hair").get<string>();
	}

	return State;
}

// 방의 같은 틱이라도 수신자마다 가방과 전리품이 다르다. 포인터를 담지 않은 값으로 완성한 뒤
// Session::Send_Message가 Shared의 메시지 형식에 따라 직렬화한다.
Shared::S2C_STATE CGameRoom::Snapshot(const Session& Player) const
{
	Shared::S2C_STATE State;

	Read_GameRecord(Player.profile, State.profile);

	if (const auto Weapon = m_ClearWeapons.find(Player.owner); Weapon != m_ClearWeapons.end())
	{
		State.clearWeapon = Weapon->second;
	}

	const bool bQueued = m_World.Queued(Player);

	State.phase = bQueued ? "queue" : phase;
	State.trial = Player.trial;
	State.tick = m_World.tick;
	State.map = map;
	State.channel = Player.iChannel;

	if (m_iParadoxGate || (Player.ParadoxProgress && !bQueued && !Is_VenusLobby() && !Is_HarborLobby() && State.phase == "town"))
	{
		auto Progress = Player.ParadoxProgress.value_or(Shared::PARADOX_PROGRESS{});

		if (!Player.bParadoxRoute)
		{
			Progress = Shared::PARADOX_PROGRESS{Progress.legacy};
		}

		State.paradox = Shared::PARADOX_STATE{m_iParadoxGate, Progress, m_iParadoxTicks};
	}

	State.stats = Get_Stats(Player, Player.BaseStats);
	State.me = Player.account;
	State.job = Player.actor.at("slot").get<uint8_t>();
	State.slot = State.job;
	State.level = 115;
	State.skills = Get_Skills(Player);
	State.practice = practice;

	const bool bDuelQueued = m_World.Duel_Queued(Player);

	if ((practice || State.job == 0) && !Is_Duel() && !bDuelQueued)
	{
		// 마을의 기술 창과 실제 PvE 전투가 같은 이름·아이콘을 읽는다.
		// 결투와 편집한 효과에 쓸 카탈로그 원본 및 시전 비교에 쓰는 이펙트 ID는 유지한다.
		for (size_t i = 0; i < State.skills.size(); ++i)
		{
			auto& Skill = State.skills[i];
			Skill.cooldown = Get_Cooldown(State.job, i, Skill);

			const std::string_view strEffect = Skill.effectId ? std::string_view(*Skill.effectId) : std::string_view{};

			if (const auto* pSkill = Shared::Find_BreakerPractice(State.job, i, strEffect))
			{
				Skill.name = pSkill->pName;
				Skill.iconId = pSkill->pIcon;
			}
		}
	}

	Player.actor.at("cooldowns").get_to(State.cooldowns);
	Player.actor.at("recovery").get_to(State.recoveryTicks);
	State.party = static_cast<uint16_t>(bQueued ? m_World.QueueSize(Player) : m_Players.size());

	if (Is_VenusLobby() || Is_HarborLobby() || Is_VenusBattle() || m_iHarborGate)
	{
		Write_VenusState(Player, State);
	}

	if (bDuelQueued)
	{
		// 실제 매칭 전에는 마을을 유지한다. 다른 서버나 4인 파티 대기자는 인원에 포함하지 않는다.
		State.phase = "duel_queue";
		State.party = 1;
		State.duel.emplace();
	}

	if (!Player.destination.is_null())
	{
		const MapCell Goal = Cell_Of(Player.destination);

		State.destination = Shared::CELL_POSITION{Goal.x, Goal.y};
	}

	// 체험 중인 직업은 State.job에만 있다. 캐릭터 생성 전에는 저장한 전직이 없다.
	if (!State.profile.created)
	{
		State.profile.job.reset();
	}

	// 이계에서는 자신의 자일만 표적이다. 본래 방에서 감금된 사람의 위치와 시전도 보이지 않는다.
	const auto* pPrison = m_Boss ? m_Boss->Prison_Target(Player.account) : nullptr;
	const auto Visible = [&](const Json& Actor)
	{
		const auto& ID = Actor.at("id").get_ref<const string&>();
		return !m_Boss || ID == Player.account || (!pPrison && !m_Boss->Prison_Target(ID));
	};

	for (const Json* pActor : m_Players)
	{
		if (Visible(*pActor))
		{
			State.players.push_back(Get_ActorState(*pActor));
		}
	}

	if (Is_Duel())
	{
		Write_DuelState(Player, State);

		return State;
	}

	if (pPrison)
	{
		State.enemies.push_back(Get_ActorState(*pPrison));
	}
	else
	{
		for (const Json& Enemy : m_Enemies)
		{
			if (Enemy.at("hp") > 0)
			{
				State.enemies.push_back(Get_ActorState(Enemy));
			}
		}
	}

	for (const Json& Drop : m_Drops)
	{
		if (Drop.at("owner") != Player.owner)
		{
			continue;
		}

		auto& Item = State.drops.emplace_back();

		Drop.at("id").get_to(Item.id);
		Drop.at("item").get_to(Item.item);
		Drop.at("qty").get_to(Item.qty);
		Drop.at("gold").get_to(Item.gold);
		Drop.at("x").get_to(Item.x);
		Drop.at("y").get_to(Item.y);
	}

	// 넓은 장판 32개가 한 번에 여러 대상을 맞혀도 배우와 가방을 보낼 공간을 남긴다.
	// 피해와 콤보는 모두 확정돼 있다. 전송용 표본만 최신순으로 고른 후 클라이언트가 읽는 ID 순으로 돌린다.
	size_t iBudget = Shared::MAX_S2C_PACKET_SIZE / 2;
	for (auto it = m_Hits.rbegin(); it != m_Hits.rend(); ++it)
	{
		const auto& Hit = *it;
		if (State.tick - Hit.tick >= Shared::PVE_HIT_TICKS)
		{
			break;
		}
		if (Hit.source == Player.account || (!pPrison && (!m_Boss || !m_Boss->Prison_Target(Hit.source))))
		{
			// STATE_HIT의 고정 필드 31바이트와 문자열 길이 두 개(각 2바이트).
			const size_t iBytes = 35 + Hit.source.size() + Hit.target.size();
			if (iBytes > iBudget)
			{
				break;
			}
			iBudget -= iBytes;
			State.hits.push_back(Hit);
		}
	}
	reverse(State.hits.begin(), State.hits.end());

	for (const ACTIVE_CAST& Cast : m_Casts)
	{
		if (Visible(*Cast.pActor))
		{
			State.casts.push_back(Get_CastState(Cast));
		}
	}

	if (m_Boss)
	{
		m_Boss->Write_Snapshot(m_World.tick, State);
	}

	if (m_iParadoxGate && phase == "battle")
	{
		Write_ParadoxBoss(State);
	}

	if (m_iHarborGate && phase == "battle")
	{
		Write_HarborBoss(State);
	}

	return State;
}

// 저장 재시도가 뒤늦게 끝난 경우 이미 다른 방에 있을 수 있다. 마을로 이동하거나 재입장한 뒤에는
// 가방 수량만 갱신하고 새 결과창에 과거의 추첨 결과를 복사하지 않는다.
void CGameRoom::Record_ClearWeapon(const Session& Player, const string& strRoomID, const string& strItem)
{
	if (phase == "victory" && m_Id == strRoomID && Contains(Player))
	{
		m_ClearWeapons.emplace(Player.owner, strItem);
	}
}

Shared::STATE_CAST CGameRoom::Get_CastState(const ACTIVE_CAST& Cast) const
{
	Shared::STATE_CAST State;

	Cast.pActor->at("id").get_to(State.id);
	Cast.pActor->at("slot").get_to(State.job);
	State.facing = Cast.iFacing;
	State.originX = Cast.Origin.x;
	State.originY = Cast.Origin.y;
	State.skill = static_cast<uint8_t>(Cast.iSkill);
	State.node = Cast.strTree;
	State.total = Cast.Timing.iDuration;

	// Tick이 m_Age를 한 번 올린 뒤 상태를 보낸다. 첫 표본은 경과 0틱이므로 left와 total이 같다.
	const int64_t iElapsed = m_Age - Cast.iStartTick - 1;

	State.left = State.total - static_cast<int32_t>(iElapsed);
	State.x = Cast.dTargetX;
	State.y = Cast.dTargetY;

	if (Cast.pTarget)
	{
		State.targetId = Cast.pTarget->at("id").get<string>();

		if (!Cast.bUsesHitBoxes && iElapsed < Cast.Timing.iHitDelay)
		{
			// 판정 전에는 대상을 따라가고 판정 후에는 Update_Casts가 기록한 지점을 계속 표시한다.
			const MapCell Target = Cell_Of(*Cast.pTarget);

			State.x = Target.x;
			State.y = Target.y;
		}
	}

	if (!Cast.strEffectID.empty())
	{
		State.effectId = Cast.strEffectID;
	}

	return State;
}

NS_END
