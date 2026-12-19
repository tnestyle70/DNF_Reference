#include "ServerData.h"
#include "../../Test_Defines.h"

NS_BEGIN(Harness)

static constexpr int WeaponTicks[]{8, 15, 120, 92, 37, 38, 32, 18, 36, 23, 28, 64, 37, 58, 8};
static constexpr int GhostTicks[]{8, 37, 74, 30, 22, 13, 33, 42, 24, 27, 23, 64, 51, 51, 33};

// 정지한 수련장 표적에 시전한다. 서버가 2틱마다 보내는 상태와 개별 적중 시각을 함께 대조한다.
static void Check_CookedHits(CPeer& Peer, const json& Rows, std::uint8_t iSlot, std::string_view strKey)
{
	Peer.Request(C2S_PRACTICE_RESET{});
	const auto Before = Peer.Request(C2S_PRACTICE_TARGETS{true});
	const auto& Skill = Before.skills.at(iSlot);
	const int iDamage = Pve_Damage(Before.stats, Before.job, Before.profile.weapon, Skill.damage);

	Peer.Attack(iSlot);
	auto State = Peer.Advance(2);
	const auto Cast = State.casts.at(0);
	CHECK(Cast.skill == iSlot && !Cast.targetId.empty());
	const auto iStart = State.tick - (Cast.total - Cast.left);
	const auto& Target = Actor(Before.enemies, Cast.targetId);

	const auto Matches = [&](const json& Box)
	{
		return Box.at("job") == Before.job && Box.at("effectId").get_ref<const std::string&>() == strKey;
	};
	int iPercent = 0, iBoxes = 0;
	for (const auto& Box : Rows)
	{
		if (Matches(Box))
		{
			iPercent += Box.at("percent").get<int>();
			++iBoxes;
		}
	}

	// 같은 타격이 여러 표본에 남는다. ID로 중복 수신을 구별하고 시각과 피해량을 각각 검사한다.
	std::vector<std::pair<int, int>> Expected, Actual;
	int64_t iAccumulated = 0, iPrevious = 0;
	const bool bShared = iPercent == 100 && iDamage >= iBoxes;
	for (const auto& Box : Rows)
	{
		if (!Matches(Box))
		{
			continue;
		}
		// 배율 합계가 100%이면 누적 피해 반올림의 차액을 각 박스에 배분한다. 빗나간 몫도 뒤로 넘기지 않는다.
		const auto iScaled = int64_t(iDamage) * Box.at("percent").get<int>();
		auto iPart = (iScaled + 50) / 100;
		if (bShared)
		{
			iAccumulated += iScaled;
			--iBoxes;
			const auto iCumulative = std::clamp<int64_t>((iAccumulated + 50) / 100, iPrevious + 1, iDamage - iBoxes);
			iPart = iCumulative - iPrevious;
			iPrevious = iCumulative;
		}

		const bool bTarget = Box.at("anchor") == "target";
		const double x = (bTarget ? Cast.x : Cast.originX) + Cast.facing * Box.at("dx").get<double>();
		const double y = (bTarget ? Cast.y : Cast.originY) + Box.at("dy").get<double>();
		if (std::abs(Target.x - x) <= Box.at("width").get<double>() / 2 &&
			std::abs(Target.y - y) <= Box.at("height").get<double>() / 2)
		{
			Expected.emplace_back(Box.at("start").get<int>(), int(std::clamp<int64_t>(iPart, 1, INT32_MAX)));
		}
	}
	CHECK(!Expected.empty());
	std::sort(Expected.begin(), Expected.end());
	std::set<uint64_t> Seen;
	int hp = Target.hp;
	for (;;)
	{
		for (const auto& Hit : State.hits)
		{
			if (Hit.target == Cast.targetId && Seen.insert(Hit.id).second)
			{
				CHECK(Hit.source == State.me && Hit.tick >= iStart);
				Actual.emplace_back(int(Hit.tick - iStart), Hit.damage);
				hp = Hit.damage >= hp ? Target.maxHp : hp - Hit.damage;
			}
		}
		CHECK(Actor(State.enemies, Cast.targetId).hp == hp);
		if (State.tick >= iStart + std::max(Cast.total, Expected.back().first + 1))
		{
			break;
		}
		const auto Tick = State.tick;
		State = Peer.Advance(2);
		CHECK(State.tick > Tick);
	}
	std::sort(Actual.begin(), Actual.end());
	CHECK(Actual == Expected);
	std::cout << strKey << " hits OK";
	for (const auto& [tick, damage] : Actual)
	{
		std::cout << ' ' << tick << "t/" << damage;
	}
	std::cout << '\n';
}

static void Check_CookedSkills(const fs::path& exe, const fs::path& file, const json& Rows)
{
	CServer Server(exe, file);
	for (std::uint8_t job = 0; job < 3; ++job)
	{
		CPeer Peer(Server);
		Peer.Trial("p" + std::to_string(job + 1), job, job);
		const auto Trial = Peer.Advance(16);
		CHECK(Trial.skills.size() == 15);

		// 시각 효과를 교체할 수 있는 브레이커 W~G만 시전 슬롯 ID를 쓴다.
		for (std::uint8_t slot = 0; slot < Trial.skills.size(); ++slot)
		{
			const auto& Skill = Trial.skills.at(slot);
			const auto& Key = job == 0 && slot >= 3 && slot <= 10 ? Skill.id : Skill.effectId;
			CHECK(Key.has_value());
			Check_CookedHits(Peer, Rows, slot, *Key);
		}
	}
	Server.Stop();
}

static void Check_SwordCtrl(CPeer& Peer, std::uint8_t iJob)
{
	const int iHit = iJob == 1 ? 106 : 61;
	const int iDuration = iJob == 1 ? WeaponTicks[2] : GhostTicks[2];
	Peer.Request(C2S_PRACTICE_RESET{});
	Peer.Attack(2);

	// 앞선 검격은 연출만 한다. 2틱마다 오는 정기 표본에서 막타 직전과 직후를 대조한다.
	const auto Before = Peer.Advance(iHit);
	const auto& Cast = Before.casts.at(0);
	CHECK(Cast.total == iDuration && Cast.total - Cast.left < iHit);
	CHECK(!Cast.targetId.empty() && Actor(Before.enemies, Cast.targetId).hp == 1000);

	// 막타와 같은 틱에 Ctrl을 눌러도 시전이 교체되거나 피해가 두 번 들어가지 않는다.
	Peer.Attack(2);
	const auto Impact = Peer.Advance(2);
	const int iHP = Actor(Impact.enemies, Cast.targetId).hp;
	CHECK(iHP < 1000 && Impact.casts.size() == 1 && Impact.cooldowns.at(2) == 0);
	CHECK(Impact.casts.front().left == Cast.left - 2 && iDuration - Impact.casts.front().left >= iHit);

	const auto Last = Peer.Advance(iDuration - iHit - 2);
	CHECK(Last.casts.at(0).left == 1 && Actor(Last.enemies, Cast.targetId).hp == iHP);
	Peer.Attack(2);
	const auto Next = Peer.Advance(2);
	CHECK(Next.casts.size() == 1 && Next.casts.front().left == iDuration - 1);
	CHECK(Actor(Next.enemies, Cast.targetId).hp == iHP);
}

static void Check_Skills(const fs::path& exe, const fs::path& file, std::uint8_t job)
{
	CServer server(exe, file);
	CPeer peer(server);
	peer.Trial("p1", job, job);

	const auto trial = peer.Advance(16);
	CHECK(trial.level == 115 && trial.skills.size() == 15);

	if (job != 0)
	{
		const std::string Expected = job == 1 ? "epic_beam" : "epic_katana";
		CHECK(!trial.profile.created && trial.profile.weapon == Expected && Hero(trial).weapon == Expected);
		CHECK(
			trial.profile.items.size() == 1 && trial.profile.items.front().item == Expected &&
			trial.profile.items.front().quantity == 1 && trial.profile.items.front().enhancement == 12);
	}

	const std::string_view prefixes[]{"", "weaponmaster.", "ghostblade."};
	constexpr std::uint8_t swordSlot = 7;
	const bool swordJob = job == 1 || job == 2;
	std::set<std::string> icons;

	for (std::size_t i = 0; i < trial.skills.size(); ++i)
	{
		const auto& skill = trial.skills[i];
		CHECK(skill.effectId && skill.effectId->starts_with(prefixes[job]));

		if (const auto* pSkill = Shared::Find_BreakerPractice(job, i, {}))
		{
			CHECK(skill.effectId == pSkill->pKey && skill.name == pSkill->pName && skill.iconId == pSkill->pIcon);
		}

		CHECK(i == 0 || skill.cooldown == (swordJob && i == swordSlot ? 0u : 60u));
		icons.insert(skill.iconId.value());
	}

	CHECK(icons.size() == 15);
	peer.Denied(C2S_ATTACK{15});
	peer.Request(C2S_PRACTICE_TARGETS{false});

	for (std::uint8_t i = 0; i < trial.skills.size(); ++i)
	{
		peer.Request(C2S_PRACTICE_RESET{});
		peer.Attack(i);

		const auto state = peer.Advance(2);
		CHECK(state.casts.size() == 1 && state.cooldowns.size() == trial.skills.size());

		unsigned active = 0;

		for (const auto remaining : state.cooldowns)
		{
			active += remaining > 0;
		}

		const auto& cast = state.casts.front();
		CHECK(cast.skill == i && cast.effectId == trial.skills[i].effectId && cast.targetId.empty());

		int duration = i == 2 ? 119 : i == 11 ? 134 : 8;

		if (job == 2)
		{
			duration = GhostTicks[i];
		}
		else if (job == 1)
		{
			duration = WeaponTicks[i];
		}
		else if (const auto* pSkill = Shared::Find_BreakerPractice(job, i, {}))
		{
			duration = pSkill->iDuration;
		}

		CHECK(cast.total == duration && cast.left == duration - 1);
		CHECK(cast.originX == Hero(state).x && cast.originY == Hero(state).y);

		if (swordJob && i == swordSlot)
		{
			CHECK(active == 0 && state.recoveryTicks == 2);
			peer.Attack(i);

			const auto next = peer.Advance(2);
			CHECK(next.cooldowns.at(i) == 0 && next.recoveryTicks == 3);
			CHECK(next.casts.size() == 1 && next.casts.front().skill == i && next.casts.front().left == duration - 3);
			continue;
		}

		CHECK(active == 1);
		CHECK(state.cooldowns[i] == trial.skills[i].cooldown - 1);
		peer.Attack(i);
		CHECK(peer.Advance(2).cooldowns.at(i) == trial.skills[i].cooldown - 3);
	}

	const auto restored = peer.Request(C2S_PRACTICE_TARGETS{true});
	CHECK(restored.enemies.size() == trial.enemies.size());

	for (std::size_t i = 0; i < restored.enemies.size(); ++i)
	{
		CHECK(restored.enemies[i].x == trial.enemies[i].x && restored.enemies[i].y == trial.enemies[i].y);
		CHECK(restored.enemies[i].hp == 1000);
	}

	CHECK(restored.casts.empty() && restored.drops.empty());

	if (job == 0)
	{
		// 교룡아는 25틱에 한 번만 맞는다. 원래 서버 이펙트 ID는 D로 유지한다.
		CHECK(restored.skills.at(8).name == "교룡아" && restored.skills.at(8).iconId == "pilot.practice.d");
		peer.Request(C2S_PRACTICE_RESET{});
		peer.Attack(8);

		const auto before = peer.Advance(24);
		const auto& cast = before.casts.at(0);
		CHECK(cast.total == 43 && cast.left == 20 && cast.effectId == "d" && !cast.targetId.empty());
		CHECK(Actor(before.enemies, cast.targetId).hp == 1000);

		const auto hit = peer.Advance(2);
		const int hp = 1000 - restored.skills.at(8).damage;
		CHECK(hit.casts.at(0).left == 18 && Actor(hit.enemies, cast.targetId).hp == hp);
		CHECK(Actor(peer.Advance(2).enemies, cast.targetId).hp == hp);

		// 같은 수련장의 Q라도 다른 이펙트를 갖는 집광 분기는 원래 이름과 재생 시간을 쓴다.
		peer.Request(C2S_PRACTICE_RESET{});

		const auto focus = peer.Request(C2S_SKILL_TREE{"focus"});
		CHECK(focus.skills.at(1).effectId == "focus" && focus.skills.at(1).iconId == "focus");
		peer.Attack(1);

		const auto branch = peer.Advance(2);
		CHECK(branch.casts.at(0).effectId == "focus" && branch.casts.at(0).total == 8);

		const auto town = peer.Request(C2S_CREATE_CHARACTER{"교룡아검증"});
		CHECK(!town.practice && town.skills == focus.skills);

		const auto dungeon = peer.Enter(ROOM_MODE::DUNGEON);
		CHECK(!dungeon.practice && dungeon.skills == town.skills);
		peer.Attack(1);

		const auto focused = peer.Advance(2);
		CHECK(focused.casts.at(0).effectId == "focus" && focused.casts.at(0).total == 8);
		CHECK(peer.Advance(8).casts.empty());
		peer.Attack(8);

		const auto attack = peer.Advance(2);
		CHECK(attack.casts.at(0).effectId == "d" && attack.casts.at(0).total == 43);
	}
	else
	{
		Check_SwordCtrl(peer, job);
		const auto Town = peer.Request(C2S_CREATE_CHARACTER{"대여반납"});
		const auto Starter = Shared::Starter_Weapon(job);
		CHECK(Town.profile.created && !Town.trial && Town.profile.weapon == Starter);
		CHECK(Hero(Town).weapon == Starter && Town.profile.items.size() == 2);
		CHECK(Count(Town.profile, Starter) == 1 && Count(Town.profile, "potion") == 10);
		for (const auto& Item : Town.profile.items)
		{
			CHECK(Item.enhancement == 0);
		}
		CHECK(!Town.practice && Town.skills.at(swordSlot).cooldown == 60);

		// 생성한 캐릭터도 수련장에서만 같은 검술을 쓴다. 후딜 중 받은 두 번째 입력은 3틱째 한 번 맞는다.
		const auto practice = peer.Enter(ROOM_MODE::PRACTICE);
		CHECK(practice.practice && !practice.trial && practice.skills.at(swordSlot).cooldown == 0);
		peer.Attack(swordSlot);

		const auto first = peer.Advance(1);
		CHECK(first.recoveryTicks == 3 && first.cooldowns.at(swordSlot) == 0 && first.casts.size() == 1);

		const auto& target = first.casts.front().targetId;
		const int hp = Actor(first.enemies, target).hp;
		const int damage = Actor(practice.enemies, target).hp - hp;
		CHECK(damage > 0);
		peer.Attack(swordSlot);

		const auto waiting = peer.Advance(1);
		CHECK(waiting.recoveryTicks == 2 && Actor(waiting.enemies, target).hp == hp);

		const auto second = peer.Advance(2);
		CHECK(second.tick == first.tick + 3 && second.recoveryTicks == 3 && second.cooldowns.at(swordSlot) == 0);
		CHECK(Actor(second.enemies, target).hp == hp - damage);

		const int duration = job == 2 ? GhostTicks[swordSlot] : WeaponTicks[swordSlot];

		{
			// 3틱마다 피해를 갱신해도 시전은 한 개다. 연속 동작이 끝나면 처음부터 다시 시작한다.
			CHECK(second.casts.size() == 1 && second.casts.front().left == duration - 3);

			for (int elapsed = 6; elapsed <= duration; elapsed += 3)
			{
				peer.Attack(swordSlot);

				const auto chain = peer.Advance(3);
				CHECK(chain.casts.size() == 1 && chain.casts.front().skill == swordSlot);
				CHECK(chain.casts.front().left == (elapsed < duration ? duration - elapsed : duration));
				CHECK(Actor(chain.enemies, target).hp == hp - damage * (elapsed / 3));
			}
		}
	}

	server.Stop();
}

static void Check_GhostPvE(const fs::path& exe, json data)
{
	CTempDirectory dir;

	// 전체 시전을 보기 전에 방이 끝나지 않도록 각 방에 체력이 충분한 표적을 둔다.
	data["maps"]["reef"]["spawns"] = {{{"kind", "crab"}, {"x", 4}, {"y", 6}}};
	data["monsters"]["crab"]["hp"] = 2400;
	data["maps"]["vault"]["spawns"] = {{{"kind", "warden"}, {"x", 4}, {"y", 6}}};

	CServer server(exe, WriteCatalog(dir, data));
	CPeer peer(server);
	const auto town = peer.Create("p1", 0, 2);

	for (const auto room : {ROOM_MODE::DUNGEON, ROOM_MODE::RAID})
	{
		const auto start = peer.Enter(room);
		CHECK(!start.practice && start.skills == town.skills && start.skills.at(7).cooldown == 60);

		constexpr std::uint8_t slots[]{7, 1, 3, 4, 5, 6, 8, 9, 10, 12, 13, 14};

		for (const auto slot : slots)
		{
			const int hp = peer.latest.enemies.at(0).hp;
			peer.Attack(slot);

			const auto state = peer.Advance(2);
			CHECK(!state.casts.empty() && state.enemies.at(0).hp < hp);

			const auto& cast = state.casts.back();
			CHECK(cast.skill == slot && cast.effectId == start.skills.at(slot).effectId);
			CHECK(cast.total == GhostTicks[slot] && cast.left == cast.total - 1);

			if (slot == 7)
			{
				// 수련장 밖에서는 S의 42틱 시연 도중에 다시 입력해도 추가 타격이 나가지 않는다.
				peer.Attack(slot);
			}

			const auto next = peer.Advance(2);
			CHECK(next.enemies.at(0).hp == state.enemies.at(0).hp && next.cooldowns.at(slot) == 57);
		}

		CHECK(peer.Request(C2S_RETURN_TOWN{}).phase == "town");
	}

	server.Stop();
}

static void Check_BreakerRaid(const fs::path& exe, json data)
{
	CTempDirectory dir;
	data["classes"][0]["skills"][2]["effectId"] = "test.custom.ctrl";
	data["neoAwakening"]["effectId"] = "test.custom.alt";
	data["skillEffects"]["w"]["asset"] = "test.custom.w";
	data["classes"][1]["skills"][2]["effectId"] = "ghostblade.ctrl";
	data["classes"][2]["skills"][2]["effectId"] = "weaponmaster.ctrl";
	data["classes"][2]["skills"][3]["effectId"] = "ghostblade.q";
	data["maps"]["vault"]["spawns"] = {{{"kind", "warden"}, {"x", 4}, {"y", 6}}};

	CServer server(exe, WriteCatalog(dir, data));
	CPeer peer(server);
	const auto town = peer.Create();
	const auto raid = peer.Enter(ROOM_MODE::RAID);
	CHECK(!raid.practice && raid.skills == town.skills && raid.skills.at(1).iconId == "pilot.practice.q");

	// 편집한 W에는 기본 판정과 게시본의 이름·아이콘을 유지한다.
	const auto& custom = raid.skills.at(3);
	CHECK(custom.name == data.at("extraSkills").at(0).at("name").get<std::string>());
	CHECK(custom.iconId == "w" && custom.effectId == "test.custom.w");
	peer.Attack(3);

	const auto strike = peer.Advance(2);
	CHECK(strike.casts.at(0).effectId == custom.effectId && strike.casts.at(0).total == 8);

	const auto& target = strike.casts.at(0).targetId;
	const int hp = Actor(strike.enemies, target).hp;
	const int power = Actor(raid.enemies, target).hp - hp - custom.damage;
	CHECK(power >= 0 && peer.Advance(8).casts.empty());

	// 마을에서 확인한 D를 레이드에서 사용한다. 지연 판정 전까지는 HP가 그대로다.
	CHECK(raid.skills.at(8).name == "교룡아" && raid.skills.at(8).iconId == "pilot.practice.d");
	peer.Attack(8);

	const auto before = peer.Advance(24);
	CHECK(before.casts.at(0).targetId == target && before.casts.at(0).total == 43);
	CHECK(Actor(before.enemies, target).hp == hp);

	const auto hit = peer.Advance(2);
	CHECK(hit.casts.at(0).left == 18 && Actor(hit.enemies, target).hp == hp - raid.skills.at(8).damage - power);

	// 기본 각성기와 슬롯만 같은 편집본에는 공통 시전 시간을 적용한다.
	peer.Attack(2);
	const auto ctrl = peer.Advance(2).casts.back();
	CHECK(ctrl.effectId == "test.custom.ctrl" && ctrl.total == 30 && ctrl.left == 29);
	peer.Advance(18);
	peer.Attack(11);
	const auto alt = peer.Advance(2).casts.back();
	CHECK(alt.effectId == "test.custom.alt" && alt.total == 64 && alt.left == 63);

	// 검귀의 W에 다른 슬롯의 원본 그림을 지정한 편집본도 8틱을 유지한다.
	CPeer ghost(server);
	ghost.Trial("p2", 0, 2);
	ghost.Advance(16);
	ghost.Attack(3);

	const auto edited = ghost.Advance(2);
	CHECK(edited.casts.at(0).effectId == "ghostblade.q" && edited.casts.at(0).total == 8);

	// 다른 직업의 Ctrl 그림을 지정해도 해당 직업의 시연 시간까지 가져오지 않는다.
	ghost.Advance(8);
	ghost.Attack(2);
	const auto ghostCtrl = ghost.Advance(2).casts.at(0);
	CHECK(ghostCtrl.effectId == "weaponmaster.ctrl" && ghostCtrl.total == 30);

	CPeer weapon(server);
	weapon.Trial("p3", 0, 1);
	weapon.Advance(16);
	weapon.Attack(2);
	const auto weaponCtrl = weapon.Advance(2).casts.at(0);
	CHECK(weaponCtrl.effectId == "ghostblade.ctrl" && weaponCtrl.total == 30);
	server.Stop();
}

static void Check_Awakening(const fs::path& exe, const fs::path& file, const json& catalog)
{
	CServer server(exe, file);
	CPeer peer(server);
	peer.Trial();
	peer.Advance(16);
	peer.Attack(2);

	// 0틱부터 시작하므로 86번 진행한 정기 표본은 경과 85틱, 다음 표본은 87틱이다.
	auto state = peer.Advance(86);
	const auto cast = state.casts.at(0);
	CHECK(cast.effectId == "awakening" && cast.total == 119 && cast.left == 34);
	CHECK(!cast.targetId.empty() && Actor(state.enemies, cast.targetId).hp == 1000);

	const int health = 1000 - catalog.at("classes").at(0).at("skills").at(2).at("damage").get<int>();
	state = peer.Advance(2);
	CHECK(state.casts.at(0).left == 32 && Actor(state.enemies, cast.targetId).hp == health);

	// 재사용 대기가 끝나도 마지막 물보라가 사라지기 전에는 같은 각성과 다음 각성 모두 기다린다.
	peer.Attack(2);
	state = peer.Advance(2);
	CHECK(state.cooldowns.at(2) == 0 && state.casts.size() == 1 && state.casts.front().left == 30);
	peer.Attack(11);
	state = peer.Advance(2);
	CHECK(state.cooldowns.at(11) == 0 && state.casts.size() == 1 && state.casts.front().left == 28);
	CHECK(Actor(state.enemies, cast.targetId).hp == health);

	// 시전 시작부터 119틱이 된 바로 그 틱에는 새 컷인이 시작된다.
	peer.Advance(27);
	peer.Attack(11);
	state = peer.Advance(1);
	CHECK(state.casts.size() == 1 && state.casts.front().effectId == "neo");
	CHECK(state.casts.front().total == 134 && state.casts.front().left == 134);
	CHECK(state.casts.front().targetId == cast.targetId);
	CHECK(Actor(peer.Advance(84).enemies, cast.targetId).hp == health);

	const int remaining = health - catalog.at("neoAwakening").at("damage").get<int>();
	state = peer.Advance(2);
	CHECK(state.casts.at(0).left == 48 && Actor(state.enemies, cast.targetId).hp == remaining);
	peer.Attack(2);
	state = peer.Advance(2);
	CHECK(state.casts.size() == 1 && state.casts.front().left == 46 && state.cooldowns.at(2) == 0);
	CHECK(Actor(state.enemies, cast.targetId).hp == remaining);

	// 선체 충격 뒤에는 남은 폭발과 일반 기술이 함께 진행된다.
	peer.Attack(7);
	state = peer.Advance(2);
	CHECK(state.casts.size() == 2 && state.casts.front().left == 44 && state.casts.back().skill == 7);
	CHECK(peer.Advance(44).casts.empty());

	for (auto cooldown : peer.Request(C2S_PRACTICE_RESET{}).cooldowns)
	{
		CHECK(cooldown == 0);
	}

	// 타이드 피어서의 타격 틱과 공통 후딜이 모두 끝나는 3틱째에 각성이 이어진다.
	peer.Attack(7);
	peer.Advance(2);
	peer.Attack(2);
	state = peer.Advance(2);
	CHECK(state.cooldowns.at(2) == 60);

	const auto empty = peer.Request(C2S_PRACTICE_TARGETS{false});
	CHECK(empty.casts.empty() && empty.cooldowns.at(2) == state.cooldowns.at(2));
	CHECK(peer.Request(C2S_PRACTICE_TARGETS{true}).enemies.size() == 3);
	server.Stop();
}

static void Check_Navigation(const fs::path& exe, const fs::path& file, const json& catalog)
{
	CServer server(exe, file);
	CPeer peer(server);
	peer.Trial();
	peer.Advance(16);

	// 수련장 시작점 (3, 6)에서 오른쪽으로 가면 일반 던전의 벽 자리까지 걸어갈 수 있다.
	const CELL_POSITION reefWall{15, 6};
	CHECK(peer.Request(C2S_WALK{reefWall.x, reefWall.y}).destination == reefWall);

	const auto reached = peer.Advance(12 * 4);
	CHECK(reached.practice && !reached.destination);
	CHECK(Hero(reached).x == reefWall.x && Hero(reached).y == reefWall.y);

	// 같은 reef를 사용하는 일반 던전은 벽 안의 목적지를 거부하고 다른 쪽으로 우회한다.
	CHECK(peer.Request(C2S_CREATE_CHARACTER{"길찾기"}).phase == "town");

	const auto dungeon = peer.Enter(ROOM_MODE::DUNGEON);
	CHECK(!dungeon.practice && dungeon.map == "reef");
	peer.Denied(C2S_WALK{reefWall.x, reefWall.y});

	for (int x : {6, 9})
	{
		const CELL_POSITION destination{x, 1};
		CHECK(peer.Request(C2S_WALK{x, 1}).destination == destination);

		bool crossed = false;

		for (int i = 0; i < 35 && peer.latest.destination; ++i)
		{
			auto state = peer.Advance(4);
			const auto& p = Hero(state);
			CHECK(catalog.at("maps").at("reef").at("rows").at(p.y).get<std::string>().at(p.x) == '.');
			crossed |= p.y == 0;
		}

		CHECK(Hero(peer.latest).x == x && Hero(peer.latest).y == 1);
		CHECK(x == 6 || crossed);
	}

	peer.Denied(C2S_WALK{7, 1});
	server.Stop();
}

static void Check_PatternFields(const fs::path& exe, const json& Catalog)
{
	// 일부 값만 틀린 게시본으로 실제 서버를 실행한다. 포트를 열기 전 해당 키의 경로까지 알려야 한다.
	CTempDirectory Dir;
	auto Invalid = Catalog;
	Invalid["patterns"][0]["target"] = "frist";

	CServer Target(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[0].target");

	Invalid = Catalog;
	Invalid["patterns"][0]["at"] = 15.5;

	CServer Start(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[0].at");

	Invalid = Catalog;
	Invalid["patterns"][0]["logicDuration"] = 0;

	CServer Empty(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[0].logicDuration");

	Invalid["patterns"][0]["logicDuration"] = 1.5;

	CServer Fraction(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[0].logicDuration");

	Invalid["patterns"][0]["logicDuration"] = Catalog.at("period");

	CServer Overrun(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[0].logicDuration");

	Invalid = Catalog;
	Invalid["patterns"][0]["radius"] = 0;

	CServer Radius(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[0].radius");

	Invalid = Catalog;
	Invalid["patterns"][0]["damage"] = "16";

	CServer Damage(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[0].damage");

	Invalid = Catalog;
	Invalid["patterns"][0]["impactEffect"] = nullptr;

	CServer Impact(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[0].impactEffect");

	Invalid = Catalog;
	Invalid["patterns"][0]["telegraphEffect"] = "boss Warning";

	CServer Warning(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[0].telegraphEffect");

	Invalid = Catalog;
	Invalid["patterns"] = {Catalog.at("patterns").front(), Catalog.at("patterns").front()};

	CServer Duplicate(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "patterns[1].id");

	Invalid = Catalog;
	Invalid["classes"][0]["skills"][2]["effectId"] = "";

	CServer Skill(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "classes[0].skills[2].effectId");

	Invalid = Catalog;
	Invalid["skillEffects"]["w"]["asset"] = "bad asset";

	CServer Override(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "skillEffects.w.asset");

	Invalid = Catalog;
	Invalid.at("maps").erase("vault");

	CServer MissingMap(exe, WriteCatalog(Dir, Invalid), L":memory:", true, "maps.vault");
}

static void Check_Tide(const fs::path& exe, json Data)
{
	// 편집 중인 실제 게시본과 독립적으로 구형 파문 한 행만 남긴다. 이름과 효과 키를 생략한 경우다.
	Data["period"] = 150;
	Data["patterns"] = {{{"id", "tide"}, {"at", 15}, {"windup", 38}, {"radius", 2}, {"damage", 16}, {"target", "all"}}};

	CTempDirectory Dir;
	CServer Server(exe, WriteCatalog(Dir, Data));
	CPeer Peer(Server);
	Peer.Create();

	// Enter가 전투 0틱과 1틱을 처리했다. 방의 15틱을 패킷의 절대 tick과 구별해 확인한다.
	const auto Entered = Peer.Enter(ROOM_MODE::RAID);
	CHECK(Entered.bossCues.empty());

	const auto Warning = Peer.Advance(14);
	CHECK(Warning.players.size() == 1 && Warning.bossCues.size() == 1 && Warning.warnings.size() == 1);
	CHECK(Warning.warnings.front().total == 38 && Warning.warnings.front().left == 38);

	const auto& Cue = Warning.bossCues.front();
	CHECK(Cue.patternId == "tide" && Cue.stage == "telegraph" && Cue.effectId == "boss.warning");
	CHECK(Cue.startTick == Warning.tick && Cue.hitTick == Warning.tick + 38);

	// 상태 전송은 두 틱 간격이다. 51틱에는 아직 안전하고 53틱에는 생존자 한 명의 원이 한 번만 피해를 준다.
	const auto Before = Peer.Advance(36);
	CHECK(Hero(Before).hp == Hero(Warning).hp && Before.warnings.at(0).left == 2);

	const auto Impact = Peer.Advance(2);
	CHECK(Impact.tick == Cue.hitTick && Impact.warnings.empty());
	CHECK(Hero(Impact).hp == Hero(Before).hp - 16);

	const auto& Hit = Impact.bossCues.at(0);
	CHECK(Hit.occurrenceId == Cue.occurrenceId && Hit.stage == "impact" && Hit.effectId == "boss.impact");

	const auto End = Peer.Advance(8);
	CHECK(End.bossCues.empty() && Hero(End).hp == Hero(Impact).hp);
	Server.Stop();
}

// 입장 직후 월드 32틱(방 나이 1)에 x=3을 고정한다. 첫 이동 직전에 클릭을 보내
// 판정 시작인 36틱에 원을 벗어나고 40틱에 돌아온다. 같은 경로에서 로직 길이만 바꿔 경계를 비교한다.
static void Check_LogicWindow(const fs::path& exe, json Data, int duration, bool expectDamage)
{
	CTempDirectory Dir;
	Data["period"] = 150;
	Data["patterns"] = {
		{{"id", "tide"}, {"at", 1}, {"windup", 4}, {"radius", 0.5}, {"damage", 16}, {"target", "first"}}};

	if (duration > 0)
	{
		Data["patterns"].at(0)["logicDuration"] = duration;
	}

	CServer Server(exe, WriteCatalog(Dir, Data));
	CPeer Peer(Server);
	Peer.Create();

	const auto Warning = Peer.Enter(ROOM_MODE::RAID);
	CHECK(Warning.bossCues.size() == 1);

	const auto& Cue = Warning.bossCues.front();
	CHECK(Cue.x == 3 && Cue.y == 6 && Cue.hitTick == Warning.tick + 4);
	CHECK(Cue.endTick == Cue.hitTick + (duration > 8 ? duration : 8));

	const auto hp = Hero(Warning).hp;

	Peer.Advance(3);
	Peer.Request(C2S_WALK{4, 6});

	const auto Outside = Peer.Advance(1);
	CHECK(Outside.tick == Cue.hitTick && Hero(Outside).x == 4 && Hero(Outside).hp == hp);
	CHECK(Outside.bossCues.at(0).stage == "impact" && Outside.warnings.empty());

	Peer.Request(C2S_WALK{3, 6});

	const auto Inside = Peer.Advance(4);
	CHECK(Inside.tick == Cue.hitTick + 4 && Hero(Inside).x == 3);

	const auto expected = expectDamage ? hp - 16 : hp;
	CHECK(Hero(Inside).hp == expected);

	// 긴 로직은 원을 다시 나갔다가 돌아와도 같은 발생 ID로 한 번만 차감한다.
	if (duration > 12)
	{
		Peer.Request(C2S_WALK{4, 6});
		CHECK(Hero(Peer.Advance(4)).x == 4);
		Peer.Request(C2S_WALK{3, 6});

		const auto Returned = Peer.Advance(4);
		CHECK(Hero(Returned).x == 3 && Hero(Returned).hp == expected);
		CHECK(Returned.bossCues.at(0).occurrenceId == Cue.occurrenceId);
	}

	const auto End = Peer.Advance(4);
	CHECK(End.tick == Cue.endTick && End.bossCues.empty() && Hero(End).hp == expected);
	Server.Stop();
}

static void Check_Cues(const fs::path& exe, json data)
{
	CTempDirectory dir;
	data["period"] = 32;

	for (std::size_t i = 0; i < data.at("patterns").size(); ++i)
	{
		auto& p = data["patterns"][i];
		p.update(
			{{"at", 1},
			 {"windup", 4},
			 {"logicDuration", 1},
			 {"radius", 1},
			 {"damage", i ? 7 : 5},
			 {"target", i ? "first" : "all"}});
	}

	data["patterns"][0]["telegraphEffect"] = "boss.tool.warning";
	data["patterns"][1]["impactEffect"] = "boss.tool.impact";

	CServer server(exe, WriteCatalog(dir, data));
	CPeer peer(server);
	peer.Create();

	auto state = peer.Enter(ROOM_MODE::RAID);
	CHECK(state.bossAction == "chase");

	const auto start = state.bossCues;
	CHECK(start.size() > 1);

	for (const auto& cue : start)
	{
		CHECK(cue.stage == "telegraph");
	}

	CHECK(start.front().effectId == "boss.tool.warning" && start.front().radius == 1);
	CHECK(start.front().sequenceId == "michaela." + data.at("patterns")[0].at("id").get<std::string>());
	CHECK(
		start.front().hitTick - start.front().startTick == 4 &&
		start.front().occurrenceId != start.back().occurrenceId);

	const auto hp = Hero(state).hp;
	state = peer.Advance(4);
	CHECK(Hero(state).hp == hp - 12 && state.warnings.empty() && !state.bossCues.empty());

	for (const auto& cue : state.bossCues)
	{
		CHECK(cue.stage == "impact");
	}

	CHECK(
		state.bossCues.back().effectId == "boss.tool.impact" &&
		state.bossCues.front().occurrenceId == start.front().occurrenceId);
	CHECK(peer.Advance(8).bossCues.empty());

	for (int i = 0; i < 60 && peer.latest.phase == "battle"; ++i)
	{
		peer.Advance(32);
	}

	CHECK(peer.latest.phase == "defeat" && peer.latest.bossCues.empty());

	const auto& boss = peer.latest.enemies.at(0);
	CHECK(boss.hp == boss.maxHp);

	const auto town = peer.Request(C2S_RETURN_TOWN{});
	CHECK(!town.bossAction && Hero(town).hp == Hero(town).maxHp);
	server.Stop();
}

static void Check_Missed_Impact(const fs::path& exe, json data)
{
	CTempDirectory dir;
	data["maps"]["reef"]["spawns"] = {{{"kind", "crab"}, {"x", 6}, {"y", 6}}};
	data["classes"][0]["skills"][2]["range"] = 1;

	CServer server(exe, WriteCatalog(dir, data));
	CPeer peer(server);
	peer.Create();

	auto state = peer.Enter(ROOM_MODE::DUNGEON);
	CHECK(std::hypot(state.enemies.at(0).x - Hero(state).x, state.enemies.at(0).y - Hero(state).y) > 1);
	peer.Attack(2);
	state = peer.Advance(2);
	CHECK(state.casts.at(0).total == 119 && state.casts.at(0).targetId.empty());

	const int hp = state.enemies.at(0).hp;
	state = peer.Advance(86);
	CHECK(state.casts.at(0).targetId.empty() && state.enemies.at(0).hp == hp);
	server.Stop();
}

void Combat_Cases(const fs::path& exe, const fs::path& file)
{
	const auto catalog = Catalog(file);
	// 게시본으로 다단 히트를 검사한 뒤, 구형 문서도 단일 판정과 효과 교체를 계속 지원하는지 검사한다.
	CTempDirectory dir;
	auto legacy = catalog;
	if (catalog.contains("playerHits"))
	{
		Check_CookedSkills(exe, file, catalog.at("playerHits"));
		legacy.erase("playerHits");
	}
	const auto legacyFile = WriteCatalog(dir, legacy);

	for (std::uint8_t job = 0; job < 3; ++job)
	{
		Check_Skills(exe, legacyFile, job);
	}

	// 아래 세 검사는 즉시 단타, 지연 단타와 시전 시 표적이 없는 구형 문서의 동작을 고정한다.
	Check_GhostPvE(exe, legacy);
	Check_BreakerRaid(exe, legacy);
	Check_Awakening(exe, legacyFile, legacy);
	Check_Missed_Impact(exe, legacy);
	Check_Navigation(exe, file, catalog);
	Check_PatternFields(exe, catalog);
	Check_Tide(exe, catalog);
	Check_LogicWindow(exe, catalog, 0, false); // 길이가 없는 구형 게시본은 첫 틱만 판정한다.
	Check_LogicWindow(exe, catalog, 4, false); // 종료 틱의 진입은 늦었다.
	Check_LogicWindow(exe, catalog, 5, true);  // 마지막 유효 틱에 들어오면 맞는다.
	Check_LogicWindow(exe, catalog, 16, true); // 표시 연장과 재진입 중복 방지를 함께 검사한다.
	Check_Cues(exe, catalog);
}

int Run_StudioCook(const fs::path& exe, const fs::path& file, const STUDIO_EXPECTED& expected)
{
	CServer server(exe, file);
	CPeer peer(server);
	const auto town = peer.Create();
	CHECK(town.skills.at(3).effectId == expected.skillEffect);

	auto state = peer.Enter(ROOM_MODE::RAID);

	for (unsigned n = 0; n < expected.at && state.bossCues.empty(); ++n)
	{
		state = peer.Advance(2);
	}

	const STATE_BOSS_CUE* cue = nullptr;

	for (const auto& current : state.bossCues)
	{
		if (current.patternId == expected.pattern)
		{
			cue = &current;
			break;
		}
	}

	CHECK(
		cue && cue->stage == "telegraph" && cue->effectId == expected.telegraphEffect &&
		cue->radius == expected.radius);
	CHECK(cue->hitTick - cue->startTick == expected.windup && cue->hitTick >= state.tick);

	const auto count = cue->hitTick - state.tick + cue->hitTick % 2;
	CHECK(count > 0 && count <= UINT32_MAX);

	const auto hit = peer.Advance(static_cast<unsigned>(count));
	bool impact = false;

	for (const auto& current : hit.bossCues)
	{
		impact |= current.occurrenceId == cue->occurrenceId && current.stage == "impact" &&
				  current.effectId == expected.impactEffect && current.hitTick == cue->hitTick;
	}

	CHECK(impact);
	server.Stop();
	std::puts("studio-cook OK: skill effect, authored telegraph, radius, authoritative hit tick and impact");

	return 0;
}

NS_END
