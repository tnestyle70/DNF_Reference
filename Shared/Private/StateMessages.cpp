#include "StateMessages.h"
#include "MessageFields.h"

NS_BEGIN(Shared)

// 파티에서는 한 명이 쓰러져도 전투가 계속된다. 전멸 여부와 별개로 본인의 체력을 확인한다.
bool Can_Revive(const S2C_STATE& State)
{
	if ((State.phase != "battle" && State.phase != "defeat") || State.duel || State.trial || State.practice ||
		State.venus.lobby || State.venus.harborLobby || State.enemies.empty() || (State.paradox && State.paradox->gate && !State.paradox->ticksLeft))
	{
		return false;
	}

	for (const auto& Player : State.players)
	{
		if (Player.id == State.me)
		{
			return Player.hp <= 0 && Player.maxHp > 0;
		}
	}

	return false;
}

void Write_Record(CPacketWriter& writer, const CELL_POSITION& msg)
{
	Wire::Write_Field(writer, msg.x);
	Wire::Write_Field(writer, msg.y);
}

bool Read_Record(CPacketReader& reader, CELL_POSITION& out)
{
	CELL_POSITION parsed{};

	if (!(Wire::Read_Field(reader, parsed.x) &&
		Wire::Read_Field(reader, parsed.y)))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Record(CPacketWriter& writer, const STATE_SKILL& msg)
{
	Wire::Write_Field(writer, msg.id);
	Wire::Write_Field(writer, msg.name, 240);
	Wire::Write_Field(writer, msg.damage);
	Wire::Write_Field(writer, msg.range);
	Wire::Write_Field(writer, msg.cooldown);
	Wire::Write_Field(writer, msg.iconId);
	Wire::Write_Field(writer, msg.effectId);
}

bool Read_Record(CPacketReader& reader, STATE_SKILL& out)
{
	STATE_SKILL parsed{};

	if (!(Wire::Read_Field(reader, parsed.id) &&
		Wire::Read_Field(reader, parsed.name, 240) &&
		Wire::Read_Field(reader, parsed.damage) &&
		Wire::Read_Field(reader, parsed.range) &&
		Wire::Read_Field(reader, parsed.cooldown) &&
		Wire::Read_Field(reader, parsed.iconId) &&
		Wire::Read_Field(reader, parsed.effectId)))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

double STATE_ACTOR::World_X() const
{
	return x + offsetX;
}

double STATE_ACTOR::World_Y() const
{
	return y + offsetY;
}

bool STATE_ACTOR::Has_ValidOffsets() const
{
	return offsetX >= -.5 && offsetX < .5 && offsetY >= -.5 && offsetY < .5;
}

void Write_Record(CPacketWriter& writer, const STATE_ACTOR& msg)
{
	if (!msg.Has_ValidOffsets())
	{
		writer.Fail();
		return;
	}

	Wire::Write_Field(writer, msg.id, 128);
	Wire::Write_Field(writer, msg.name);
	Wire::Write_Field(writer, msg.x);
	Wire::Write_Field(writer, msg.y);
	Wire::Write_Field(writer, msg.hp);
	Wire::Write_Field(writer, msg.maxHp);
	Wire::Write_Field(writer, msg.slot);
	Wire::Write_Field(writer, msg.kind);
	Wire::Write_Field(writer, msg.weapon);
	Wire::Write_Field(writer, msg.hair);
	Wire::Write_Field(writer, msg.facing);
	Wire::Write_Field(writer, msg.stepTicks);
	Wire::Write_Field(writer, msg.offsetX);
	Wire::Write_Field(writer, msg.offsetY);
}

bool Read_Record(CPacketReader& reader, STATE_ACTOR& out)
{
	STATE_ACTOR parsed{};

	if (!(Wire::Read_Field(reader, parsed.id, 128) &&
		Wire::Read_Field(reader, parsed.name) &&
		Wire::Read_Field(reader, parsed.x) &&
		Wire::Read_Field(reader, parsed.y) &&
		Wire::Read_Field(reader, parsed.hp) &&
		Wire::Read_Field(reader, parsed.maxHp) &&
		Wire::Read_Field(reader, parsed.slot) &&
		Wire::Read_Field(reader, parsed.kind) &&
		Wire::Read_Field(reader, parsed.weapon) &&
		Wire::Read_Field(reader, parsed.hair) &&
		Wire::Read_Field(reader, parsed.facing) &&
		Wire::Read_Field(reader, parsed.stepTicks) &&
		Wire::Read_Field(reader, parsed.offsetX) &&
		Wire::Read_Field(reader, parsed.offsetY) &&
		parsed.Has_ValidOffsets()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Record(CPacketWriter& writer, const STATE_DROP& msg)
{
	Wire::Write_Field(writer, msg.id, 128);
	Wire::Write_Field(writer, msg.item, 96);
	Wire::Write_Field(writer, msg.qty);
	Wire::Write_Field(writer, msg.gold);
	Wire::Write_Field(writer, msg.x);
	Wire::Write_Field(writer, msg.y);
}

bool Read_Record(CPacketReader& reader, STATE_DROP& out)
{
	STATE_DROP parsed{};

	if (!(Wire::Read_Field(reader, parsed.id, 128) &&
		Wire::Read_Field(reader, parsed.item, 96) &&
		Wire::Read_Field(reader, parsed.qty) &&
		Wire::Read_Field(reader, parsed.gold) &&
		Wire::Read_Field(reader, parsed.x) &&
		Wire::Read_Field(reader, parsed.y)))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Record(CPacketWriter& writer, const STATE_HIT& msg)
{
	if (!msg.id || msg.damage <= 0 || !msg.combo || msg.source.empty() || msg.target.empty())
	{
		writer.Fail();
		return;
	}

	Wire::Write_Field(writer, msg.id);
	Wire::Write_Field(writer, msg.source, 128);
	Wire::Write_Field(writer, msg.target, 256);
	Wire::Write_Field(writer, msg.damage);
	Wire::Write_Field(writer, msg.critical);
	Wire::Write_Field(writer, msg.combo);
	Wire::Write_Field(writer, msg.x);
	Wire::Write_Field(writer, msg.y);
	Wire::Write_Field(writer, msg.tick);
}

bool Read_Record(CPacketReader& reader, STATE_HIT& out)
{
	STATE_HIT Hit{};
	if (!Wire::Read_Field(reader, Hit.id) || !Hit.id ||
		!Wire::Read_Field(reader, Hit.source, 128) || Hit.source.empty() ||
		!Wire::Read_Field(reader, Hit.target, 256) || Hit.target.empty() ||
		!Wire::Read_Field(reader, Hit.damage) || Hit.damage <= 0 ||
		!Wire::Read_Field(reader, Hit.critical) || !Wire::Read_Field(reader, Hit.combo) || !Hit.combo ||
		!Wire::Read_Field(reader, Hit.x) || !Wire::Read_Field(reader, Hit.y) || !Wire::Read_Field(reader, Hit.tick))
	{
		return false;
	}

	out = move(Hit);
	return true;
}

void Write_Record(CPacketWriter& writer, const STATE_CAST& msg)
{
	Wire::Write_Field(writer, msg.id, 128);
	Wire::Write_Field(writer, msg.job);
	Wire::Write_Field(writer, msg.facing);
	Wire::Write_Field(writer, msg.originX);
	Wire::Write_Field(writer, msg.originY);
	Wire::Write_Field(writer, msg.skill);
	Wire::Write_Field(writer, msg.total);
	Wire::Write_Field(writer, msg.left);
	Wire::Write_Field(writer, msg.node, 96);
	Wire::Write_Field(writer, msg.targetId, 256);
	Wire::Write_Field(writer, msg.x);
	Wire::Write_Field(writer, msg.y);
	Wire::Write_Field(writer, msg.effectId);
}

bool Read_Record(CPacketReader& reader, STATE_CAST& out)
{
	STATE_CAST parsed{};

	if (!(Wire::Read_Field(reader, parsed.id, 128) &&
		Wire::Read_Field(reader, parsed.job) &&
		Wire::Read_Field(reader, parsed.facing) &&
		Wire::Read_Field(reader, parsed.originX) &&
		Wire::Read_Field(reader, parsed.originY) &&
		Wire::Read_Field(reader, parsed.skill) &&
		Wire::Read_Field(reader, parsed.total) &&
		Wire::Read_Field(reader, parsed.left) &&
		Wire::Read_Field(reader, parsed.node, 96) &&
		Wire::Read_Field(reader, parsed.targetId, 256) &&
		Wire::Read_Field(reader, parsed.x) &&
		Wire::Read_Field(reader, parsed.y) &&
		Wire::Read_Field(reader, parsed.effectId)))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Record(CPacketWriter& writer, const STATE_WARNING& msg)
{
	Wire::Write_Field(writer, msg.x);
	Wire::Write_Field(writer, msg.y);
	Wire::Write_Field(writer, msg.radius);
	Wire::Write_Field(writer, msg.left);
	Wire::Write_Field(writer, msg.total);
}

bool Read_Record(CPacketReader& reader, STATE_WARNING& out)
{
	STATE_WARNING parsed{};

	if (!(Wire::Read_Field(reader, parsed.x) &&
		Wire::Read_Field(reader, parsed.y) &&
		Wire::Read_Field(reader, parsed.radius) &&
		Wire::Read_Field(reader, parsed.left) &&
		Wire::Read_Field(reader, parsed.total)))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Record(CPacketWriter& writer, const STATE_BOSS_CUE& msg)
{
	Wire::Write_Field(writer, msg.x);
	Wire::Write_Field(writer, msg.y);
	Wire::Write_Field(writer, msg.radius);
	Wire::Write_Field(writer, msg.patternId, 256);
	Wire::Write_Field(writer, msg.sequenceId, 256);
	Wire::Write_Field(writer, msg.occurrenceId, 256);
	Wire::Write_Field(writer, msg.circleIndex);
	Wire::Write_Field(writer, msg.stage, 256);
	Wire::Write_Field(writer, msg.effectId, 256);
	Wire::Write_Field(writer, msg.startTick);
	Wire::Write_Field(writer, msg.hitTick);
	Wire::Write_Field(writer, msg.endTick);
}

bool Read_Record(CPacketReader& reader, STATE_BOSS_CUE& out)
{
	STATE_BOSS_CUE parsed{};

	if (!(Wire::Read_Field(reader, parsed.x) &&
		Wire::Read_Field(reader, parsed.y) &&
		Wire::Read_Field(reader, parsed.radius) &&
		Wire::Read_Field(reader, parsed.patternId, 256) &&
		Wire::Read_Field(reader, parsed.sequenceId, 256) &&
		Wire::Read_Field(reader, parsed.occurrenceId, 256) &&
		Wire::Read_Field(reader, parsed.circleIndex) &&
		Wire::Read_Field(reader, parsed.stage, 256) &&
		Wire::Read_Field(reader, parsed.effectId, 256) &&
		Wire::Read_Field(reader, parsed.startTick) &&
		Wire::Read_Field(reader, parsed.hitTick) &&
		Wire::Read_Field(reader, parsed.endTick)))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Record(CPacketWriter& writer, const DUEL_FIGHTER& msg)
{
	if (msg.id.empty() || msg.reaction > DUEL_REACTION::RISE)
	{
		writer.Fail();
		return;
	}

	Wire::Write_Field(writer, msg.id, 128);
	writer.Write_U8(static_cast<uint8_t>(msg.reaction));
	Wire::Write_Field(writer, msg.reactionFrame);
	Wire::Write_Field(writer, msg.reactionTotal);
	Wire::Write_Field(writer, msg.height);
	Wire::Write_Field(writer, msg.peak);
	Wire::Write_Field(writer, msg.combo);
	Wire::Write_Field(writer, msg.comboDamage);
}

bool Read_Record(CPacketReader& reader, DUEL_FIGHTER& out)
{
	DUEL_FIGHTER parsed{};
	uint8_t reaction{};

	if (!Wire::Read_Field(reader, parsed.id, 128) || parsed.id.empty() ||
		!reader.Read_U8(reaction) || reaction > static_cast<uint8_t>(DUEL_REACTION::RISE) ||
		!Wire::Read_Field(reader, parsed.reactionFrame) ||
		!Wire::Read_Field(reader, parsed.reactionTotal) ||
		!Wire::Read_Field(reader, parsed.height) ||
		!Wire::Read_Field(reader, parsed.peak) ||
		!Wire::Read_Field(reader, parsed.combo) ||
		!Wire::Read_Field(reader, parsed.comboDamage))
	{
		return false;
	}

	parsed.reaction = static_cast<DUEL_REACTION>(reaction);
	out = move(parsed);

	return true;
}

// 화면은 ID로 참가자의 위치와 피격 상태를 연결한다. 같은 ID가 두 칸을 차지하면 어느 쪽에
// 반응을 적용할지 결정할 수 없으므로 송수신 모두에서 거절한다.
static bool Valid_Fighters(const vector<DUEL_FIGHTER>& fighters)
{
	return fighters.size() <= 2 && (fighters.size() < 2 || fighters[0].id != fighters[1].id);
}

void Write_Record(CPacketWriter& writer, const DUEL_STATE& msg)
{
	if (!Valid_Fighters(msg.fighters))
	{
		writer.Fail();
		return;
	}

	Wire::Write_Field(writer, msg.frame);
	Wire::Write_Field(writer, msg.remaining);
	Wire::Write_Field(writer, msg.fighters);
	Wire::Write_Field(writer, msg.forfeit);
}

bool Read_Record(CPacketReader& reader, DUEL_STATE& out)
{
	// 일반 목록보다 한도가 작으므로 메모리를 준비하기 전에 1대1 인원 제한을 먼저 확인한다.
	DUEL_STATE parsed{};
	uint16_t count{};

	if (!Wire::Read_Field(reader, parsed.frame) || !Wire::Read_Field(reader, parsed.remaining) ||
		!reader.Read_U16(count) || count > 2)
	{
		return false;
	}

	parsed.fighters.resize(count);

	for (auto& fighter : parsed.fighters)
	{
		if (!Read_Record(reader, fighter))
		{
			return false;
		}
	}

	if (!Valid_Fighters(parsed.fighters) || !Wire::Read_Field(reader, parsed.forfeit))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

// 공통 본문에 이어 결투 정보를 읽을지 위상과 맵으로 결정한다.
static bool Has_DuelPayload(const S2C_STATE& state)
{
	return state.phase == "duel_queue" || state.map == "arena";
}

// 일반 마을에서는 존재 여부 한 바이트만 보낸다. 인원수를 확인한 뒤에만 목록을 할당한다.
static void Write_Venus(CPacketWriter& writer, const VENUS_STATE& v)
{
	const bool active = v != VENUS_STATE{};

	Wire::Write_Field(writer, active);

	if (!active)
	{
		return;
	}

	if (v.members.size() > 4 || v.gate > 3 || v.difficulty > 3 || (v.harborLobby && (v.lobby || v.gate || v.difficulty)))
	{
		writer.Fail();
		return;
	}

	// 기존 0(전투), 1(베누스)의 위치에 2(항구)를 추가하여 두 마을이 동시에 선택되지 않게 한다.
	writer.Write_U8(v.harborLobby ? 2 : v.lobby ? 1 : 0);
	writer.Write_U8(v.gate);
	writer.Write_U8(v.difficulty);
	writer.Write_String(v.leader, 64);
	writer.Write_U8(static_cast<uint8_t>(v.members.size()));

	for (const auto& id : v.members)
	{
		writer.Write_String(id, 64);
	}

	writer.Write_String(v.inviteFrom, 64);
	Wire::Write_Field(writer, v.rewarded);
}

static bool Read_Venus(CPacketReader& reader, VENUS_STATE& v)
{
	bool active{};

	if (!Wire::Read_Field(reader, active))
	{
		return false;
	}

	if (!active)
	{
		return true;
	}

	uint8_t count{}, lobby{};

	if (!reader.Read_U8(lobby) || lobby > 2 || !reader.Read_U8(v.gate) || v.gate > 3 ||
	    !reader.Read_U8(v.difficulty) || v.difficulty > 3 || !Wire::Read_Field(reader, v.leader, 64) ||
	    !reader.Read_U8(count) || count > 4)
	{
		return false;
	}

	v.lobby = lobby == 1;
	v.harborLobby = lobby == 2;
	if (v.harborLobby && (v.gate || v.difficulty))
	{
		return false;
	}

	v.members.resize(count);

	for (auto& id : v.members)
	{
		if (!Wire::Read_Field(reader, id, 64))
		{
			return false;
		}
	}

	return Wire::Read_Field(reader, v.inviteFrom, 64) && Wire::Read_Field(reader, v.rewarded);
}

static constexpr uint8_t PARADOX_TAG = 0xF1;
static constexpr uint8_t PARADOX_ROUTE_TAG = 0xF2;
static constexpr uint8_t PARADOX_INDIVIDUAL_TAG = 0xF3;

// 기존 순차 진도의 바이트 배열은 그대로 둔다. 건너뛴 관문에 입장했거나 개별 완료가 있을 때만 확장한다.
static bool Needs_Individual(const PARADOX_STATE& Gate)
{
	return Gate.cleared.Has_Individual() || (Gate.gate && !Can_EnterParadox(Gate.gate, Gate.cleared));
}

static bool Valid_Paradox(const S2C_STATE& State)
{
	if (!State.paradox)
	{
		return true;
	}

	const auto& Gate = *State.paradox;

	if (State.duel || State.venus.lobby || State.venus.harborLobby || State.venus.gate || State.practice || State.trial ||
		!Valid_ParadoxProgress(Gate.cleared))
	{
		return false;
	}

	if (!Gate.gate)
	{
		return State.map == "dock" && State.phase == "town" && !Gate.ticksLeft;
	}

	return (State.map == "ruins" || State.map == "reef") && State.party == 1 &&
		(State.phase == "loading" || State.phase == "battle" || State.phase == "victory" || State.phase == "defeat") &&
		Gate.gate <= PARADOX_GATE_COUNT && Gate.ticksLeft <= PARADOX_TICKS;
}

void Write_Message(CPacketWriter& writer, const S2C_STATE& msg)
{
	if (Has_DuelPayload(msg) != msg.duel.has_value() || msg.channel == 0 || msg.channel > CHANNEL_COUNT ||
	    msg.stats.epicMask > ALL_EPICS || !Valid_Paradox(msg))
	{
		writer.Fail();
		return;
	}

	Wire::Write_Field(writer, msg.profile);
	Wire::Write_Field(writer, msg.phase, 256);
	Wire::Write_Field(writer, msg.trial);
	Wire::Write_Field(writer, msg.destination);
	Wire::Write_Field(writer, msg.tick);
	Wire::Write_Field(writer, msg.map, 256);
	Wire::Write_Field(writer, msg.me, 256);
	Wire::Write_Field(writer, msg.job);
	Wire::Write_Field(writer, msg.slot);
	Wire::Write_Field(writer, msg.level);
	Wire::Write_Field(writer, msg.skills);
	Wire::Write_Field(writer, msg.practice);
	Wire::Write_Field(writer, msg.cooldowns);
	Wire::Write_Field(writer, msg.recoveryTicks);
	Wire::Write_Field(writer, msg.party);
	Wire::Write_Field(writer, msg.players);
	Wire::Write_Field(writer, msg.enemies);
	Wire::Write_Field(writer, msg.drops);
	Wire::Write_Field(writer, msg.casts);
	Wire::Write_Field(writer, msg.bossAction);
	Wire::Write_Field(writer, msg.warnings);
	Wire::Write_Field(writer, msg.bossCues);
	Wire::Write_Field(writer, msg.clearWeapon, 96);
	// 내 정보는 이 상태를 받는 당사자 한 명만 보낸다. 다른 플레이어 수에 비례하지 않는다.
	writer.Write_U8(msg.channel);
	writer.Write_U16(msg.stats.epicMask);

	for (int32_t value : msg.stats.values)
	{
		writer.Write_I32(value);
	}

	Write_Venus(writer, msg.venus);
	Wire::Write_Field(writer, msg.hits);

	if (msg.duel)
	{
		Write_Record(writer, *msg.duel);
	}

	if (msg.paradox)
	{
		const auto& Gate = *msg.paradox;
		const auto& Cleared = Gate.cleared;

		const bool bIndividual = Needs_Individual(Gate);
		const bool bExtended = bIndividual || Gate.gate > 8 || Cleared != PARADOX_PROGRESS{Cleared.legacy};

		Wire::Write_Field(writer, bIndividual ? PARADOX_INDIVIDUAL_TAG : bExtended ? PARADOX_ROUTE_TAG : PARADOX_TAG);
		Wire::Write_Field(writer, Gate.gate);
		Wire::Write_Field(writer, Cleared.legacy);
		Wire::Write_Field(writer, Gate.ticksLeft);

		if (bExtended)
		{
			Wire::Write_Field(writer, Cleared.fifth);
			Wire::Write_Field(writer, Cleared.last);
			Wire::Write_Field(writer, Cleared.legacyRules);
		}

		if (bIndividual)
		{
			for (const auto iByte : Cleared.individual)
			{
				writer.Write_U8(iByte);
			}
		}
	}
}

bool Read_Message(CPacketReader& reader, S2C_STATE& out)
{
	S2C_STATE parsed{};

	if (!(Wire::Read_Field(reader, parsed.profile) &&
		Wire::Read_Field(reader, parsed.phase, 256) &&
		Wire::Read_Field(reader, parsed.trial) &&
		Wire::Read_Field(reader, parsed.destination) &&
		Wire::Read_Field(reader, parsed.tick) &&
		Wire::Read_Field(reader, parsed.map, 256) &&
		Wire::Read_Field(reader, parsed.me, 256) &&
		Wire::Read_Field(reader, parsed.job) &&
		Wire::Read_Field(reader, parsed.slot) &&
		Wire::Read_Field(reader, parsed.level) &&
		Wire::Read_Field(reader, parsed.skills) &&
		Wire::Read_Field(reader, parsed.practice) &&
		Wire::Read_Field(reader, parsed.cooldowns) &&
		Wire::Read_Field(reader, parsed.recoveryTicks) &&
		Wire::Read_Field(reader, parsed.party) &&
		Wire::Read_Field(reader, parsed.players) &&
		Wire::Read_Field(reader, parsed.enemies) &&
		Wire::Read_Field(reader, parsed.drops) &&
		Wire::Read_Field(reader, parsed.casts) &&
		Wire::Read_Field(reader, parsed.bossAction) &&
		Wire::Read_Field(reader, parsed.warnings) &&
		Wire::Read_Field(reader, parsed.bossCues) &&
		Wire::Read_Field(reader, parsed.clearWeapon, 96)))
	{
		return false;
	}

	if (!reader.Read_U8(parsed.channel) || parsed.channel == 0 || parsed.channel > CHANNEL_COUNT ||
	    !reader.Read_U16(parsed.stats.epicMask) || parsed.stats.epicMask > ALL_EPICS)
	{
		return false;
	}

	for (int32_t& value : parsed.stats.values)
	{
		if (!reader.Read_I32(value))
		{
			return false;
		}
	}

	if (!Read_Venus(reader, parsed.venus) || !Wire::Read_Field(reader, parsed.hits))
	{
		return false;
	}

	if (Has_DuelPayload(parsed) && !Read_Record(reader, parsed.duel.emplace()))
	{
		return false;
	}

	if (!reader.Is_Complete())
	{
		uint8_t iTag{};
		auto& Gate = parsed.paradox.emplace();
		auto& Cleared = Gate.cleared;

		if (!Wire::Read_Field(reader, iTag) ||
			(iTag != PARADOX_TAG && iTag != PARADOX_ROUTE_TAG && iTag != PARADOX_INDIVIDUAL_TAG) ||
			!Wire::Read_Field(reader, Gate.gate) || !Wire::Read_Field(reader, Cleared.legacy) ||
			!Wire::Read_Field(reader, Gate.ticksLeft))
		{
			return false;
		}

		if (iTag != PARADOX_TAG)
		{
			if (!Wire::Read_Field(reader, Cleared.fifth) || !Wire::Read_Field(reader, Cleared.last) ||
				!Wire::Read_Field(reader, Cleared.legacyRules))
			{
				return false;
			}
		}
		else
		{
			if (Gate.gate > 8)
			{
				return false;
			}

			Cleared = PARADOX_PROGRESS{Cleared.legacy};
		}

		if (iTag == PARADOX_INDIVIDUAL_TAG)
		{
			for (auto& iByte : Cleared.individual)
			{
				if (!reader.Read_U8(iByte))
				{
					return false;
				}
			}
		}

		if (!reader.Is_Complete() || !Valid_Paradox(parsed) ||
			Needs_Individual(Gate) != (iTag == PARADOX_INDIVIDUAL_TAG))
		{
			return false;
		}
	}

	out = move(parsed);

	return true;
}

NS_END
