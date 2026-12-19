#include "ServerData.h"
#include "../../Test_Defines.h"

NS_BEGIN(Harness)

static S2C_STATE Buy(CPeer& peer, std::string item, unsigned id, bool accepted = true)
{
	const auto receipt = peer.Request<S2C_RECEIPT>(C2S_BUY{RequestId(id), item});
	CHECK(receipt.ok == accepted && receipt.requestId == RequestId(id));

	return peer.Expect<S2C_STATE>();
}

static void Check_Restart(const fs::path& exe, const fs::path& file)
{
	CTempDirectory dir;
	const auto db = dir.path / "slots.sqlite";

	{
		CDatabase saved(db);
		saved.Exec(
			"CREATE TABLE character(owner TEXT PRIMARY KEY,gold INTEGER NOT NULL DEFAULT 500,"
			"equipped TEXT NOT NULL DEFAULT '',tree TEXT NOT NULL DEFAULT 'base') STRICT;"
			"CREATE TABLE bag(owner TEXT, item TEXT, qty INTEGER NOT NULL, PRIMARY KEY(owner,item)) STRICT;"
			"INSERT INTO bag VALUES ('p2/0','anchor',2),('p2/0','potion',4);"
			"CREATE TABLE receipt(account TEXT, id TEXT, owner TEXT, item TEXT, result TEXT, PRIMARY KEY(account,id)) STRICT;"
			"INSERT INTO character(owner,gold,equipped) VALUES ('p2/0',400,'lens'),('p2/1',500,''),('p2/2',420,'coil');");
	}

	const C2S_BUY order{RequestId(100), "lens"};
	S2C_RECEIPT receipt;

	{
		CServer server(exe, file, db);
		CPeer peer(server);
		const auto slots = peer.Request<S2C_SLOT_LIST>(C2S_SLOT_LIST{"p2", "cain"}).slots;
		CHECK(slots.size() == 25);
		CHECK(slots[0].created && slots[0].job == 0 && slots[0].gold == 400 && slots[0].equipped == "lens");
		CHECK(Count(slots[0], "anchor") == 2 && slots[0].items.front().enhancement == 0);
		CHECK(!slots[1].created && !slots[1].job && slots[1].gold == 0 && slots[1].equipped.empty());
		CHECK(slots[2].created && slots[2].job == 2 && slots[2].gold == 420 && slots[2].equipped == "coil");
		CHECK(Count(slots[0], "potion") == 14 && Count(slots[1], "potion") == 0 && Count(slots[2], "potion") == 10);

		const auto created = peer.Create("p1", 6);
		CHECK(created.profile.weapon == "anchor" && Count(created.profile, "anchor") == 1);
		CHECK(Count(created.profile, "potion") == 10);
		receipt = peer.Request<S2C_RECEIPT>(order);
		CHECK(receipt.ok && receipt.requestId == order.requestId);
		CHECK(peer.Expect<S2C_STATE>().profile.gold == 400);
		CHECK(Count(Buy(peer, "coil", 100, false).profile, "lens") == 1);
		peer.Denied(C2S_EQUIP{"prism"});
		peer.Request(C2S_EQUIP{"lens"});

		const auto skill = peer.Request(C2S_SKILL_TREE{"focus"}).skills.at(1);
		const auto expected = Catalog(file).at("tree").at("focus").at("skill");
		CHECK(
			skill.name == expected.at("name").get<std::string>() && skill.damage == expected.at("damage").get<int>() &&
			skill.range == expected.at("range").get<double>() &&
			skill.cooldown == expected.at("cooldown").get<unsigned>());
		CHECK(
			skill.iconId.value() == expected.at("iconId").get<std::string>() &&
			skill.effectId.value() == expected.at("effectId").get<std::string>());
		server.Stop();
	}

	// 기존 보유분은 유지하고 빈 슬롯은 건드리지 않는다. 모두 소모한 캐릭터도 재시작 후 재지급되지 않는다.
	{
		CDatabase saved(db);
		CHECK(saved.Number("SELECT COUNT(*) FROM bag WHERE owner='p2/1'") == 0);
		saved.Exec("DELETE FROM bag WHERE owner='p2/2' AND item='potion'");
	}

	CServer server(exe, file, db);
	CPeer peer(server);
	const auto slots = peer.Request<S2C_SLOT_LIST>(C2S_SLOT_LIST{"p2", "cain"}).slots;
	CHECK(Count(slots[0], "potion") == 14 && Count(slots[2], "potion") == 0);
	const auto state = peer.Login("p1", 6);
	CHECK(Count(state.profile, "potion") == 10);
	CHECK(
		state.job == 0 && state.profile.slotIndex == 6 && state.profile.gold == 400 &&
		state.profile.equipped == "lens" && state.profile.tree == "focus");
	CHECK(state.profile.weapon == "anchor" && Count(state.profile, "anchor") == 1);
	CHECK(peer.Request<S2C_RECEIPT>(order) == receipt && Count(peer.Expect<S2C_STATE>().profile, "lens") == 1);
	peer.Enter(ROOM_MODE::RAID);
	peer.Denied(C2S_SKILL_TREE{"surge"});
	peer.Denied(C2S_PRACTICE_RESET{});
	server.Stop();
}

static void Check_Pickup_Rollback(const fs::path& exe, json data)
{
	CTempDirectory dir;
	const auto db = dir.path / "loot.sqlite";

	for (const char* map : {"reef", "ruins"})
	{
		data["maps"][map]["spawns"] = {{{"kind", "crab"}, {"x", 4}, {"y", 6}}};
	}

	data["monsters"]["crab"]["hp"] = 1;

	const unsigned iBefore = Before_BreakerQ(data);
	const int iRemaining = 59 - (static_cast<int>(iBefore) + 1);
	CHECK(iRemaining > 0);

	const unsigned reward = data.at("monsters").at("crab").at("reward").get<unsigned>();
	CServer server(exe, WriteCatalog(dir, data), db);
	CPeer peer(server);
	peer.Create();
	peer.Enter(ROOM_MODE::DUNGEON);
	peer.Denied(C2S_PRACTICE_TARGETS{false});
	peer.Denied(C2S_PRACTICE_RESET{});

	CDatabase saved(db);

	for (unsigned i = 0; i < 2; ++i)
	{
		peer.Attack(1);

		if (iBefore > 0)
		{
			const auto before = peer.Advance(iBefore);
			CHECK(before.phase == "battle" && before.drops.empty() && before.casts.at(0).total == 59);
		}

		const auto state = peer.Advance(2);
		CHECK(state.phase == (i ? "victory" : "roomClear") && state.map == (i ? "ruins" : "reef"));
		CHECK(state.casts.at(0).skill == 1 && state.drops.size() == 1 && !state.drops[0].id.empty());

		const auto id = state.drops[0].id;
		const auto balance = state.profile.gold;
		CHECK(state.casts.at(0).left == iRemaining && peer.Advance(static_cast<unsigned>(iRemaining)).casts.empty());

		if (i == 0)
		{
			saved.Exec("CREATE TRIGGER fail_bag BEFORE INSERT ON bag BEGIN SELECT RAISE(ABORT,'fixture'); END;");
			peer.Denied(C2S_PICKUP{id});
			CHECK(saved.Number("SELECT COUNT(*) FROM reward") == 0);
			CHECK(saved.Number("SELECT gold FROM character WHERE owner='p1/0'") == static_cast<std::int64_t>(balance));
			CHECK(peer.Advance(2).drops.at(0).id == id);
			saved.Exec("DROP TRIGGER fail_bag");
		}

		auto paid = peer.Request(C2S_PICKUP{id});
		CHECK(paid.profile.gold == balance + reward && Count(paid.profile, "shell") == i + 1);
		peer.Denied(C2S_PICKUP{id});

		if (i == 0)
		{
			CHECK(peer.Request(C2S_NEXT_STAGE{}).phase == "loading");
			peer.Advance(16);
		}
	}

	CHECK(saved.Number("SELECT COUNT(*) FROM reward") == 2);
	server.Stop();
}

static void Check_Equipment(const fs::path& exe, const fs::path& file)
{
	CTempDirectory dir;
	const auto db = dir.path / "gear.sqlite";
	std::uint64_t gold = 0;

	{
		CServer server(exe, file, db);
		CPeer hero(server), observer(server);
		const auto created = hero.Create();
		CHECK(created.profile.weapon == "anchor" && Count(created.profile, "anchor") == 1);
		observer.Create("p2");
		hero.Sync();

		std::string items[]{"anchor", "odyssey", "pony_c", "lens", "potion"};
		S2C_STATE state;

		for (unsigned i = 0; i < 5; ++i)
		{
			state = Buy(hero, items[i], i + 1);
		}

		gold = state.profile.gold;
		CHECK(Count(state.profile, "anchor") == 2);
		CHECK(state.profile.sera == 6200 && Count(Buy(hero, "pony_c", 3).profile, "pony_c") == 1);
		CHECK(Buy(hero, "odyssey", 2).profile.gold == gold);

		for (const char* item : {"lens", "odyssey", "pony_c"})
		{
			state = hero.Request(C2S_EQUIP{item});
		}

		CHECK(state.profile.equipped == "lens" && state.profile.weapon == "odyssey" && state.profile.hair == "pony_c");
		hero.Denied(C2S_EQUIP{"potion"});

		const auto observed = observer.Advance(2);
		const auto& player = Actor(observed.players, "p1");
		CHECK(player.weapon == "odyssey" && player.hair == "pony_c");
		hero.Sync();
		hero.Denied(C2S_EQUIP{UNEQUIP_ACCESSORY + std::string("pony_c")});
		hero.Denied(C2S_EQUIP{UNEQUIP_HAIR + std::string("pony_a")});
		const auto noLens = hero.Request(C2S_EQUIP{UNEQUIP_ACCESSORY + state.profile.equipped});
		CHECK(noLens.profile.equipped.empty() && Count(noLens.profile, "lens") == 1);
		CHECK(noLens.stats != state.stats && noLens.profile.weapon == state.profile.weapon);
		hero.Denied(C2S_EQUIP{UNEQUIP_ACCESSORY + state.profile.equipped});
		const auto noHair = hero.Request(C2S_EQUIP{UNEQUIP_HAIR + state.profile.hair});
		CHECK(noHair.profile.hair.empty() && Count(noHair.profile, "pony_c") == 1);
		CHECK(Actor(observer.Advance(2).players, "p1").hair.value_or("").empty());
		hero.Sync();
		CHECK(hero.Request(C2S_EQUIP{"lens"}).profile.equipped == "lens");
		CHECK(hero.Request(C2S_EQUIP{"pony_c"}).profile.hair == "pony_c");
		CHECK(hero.Request(C2S_EQUIP{"anchor"}).profile.weapon == "anchor");
		server.Stop();
	}

	{
		CServer server(exe, file, db);
		CPeer peer(server);
		const auto state = peer.Create("p1", 0, 0, "바칼기사", "bakal");
		CHECK(state.profile.sera == 6200 && state.profile.gold == 500 && state.profile.weapon == "anchor");
		CHECK(Count(state.profile, "anchor") == 1 && Count(state.profile, "odyssey") == 0);
		CHECK(Buy(peer, "layer_a", 6).profile.sera == 0);
		CHECK(Count(Buy(peer, "layer_b", 7, false).profile, "layer_b") == 0);
		server.Stop();
	}

	CServer server(exe, file, db);
	CPeer peer(server);
	const auto entries = peer.Request<S2C_SERVER_LIST>(C2S_SERVER_LIST{"p1"}).servers;
	bool cain = false, bakal = false;

	for (const auto& entry : entries)
	{
		cain |= entry.id == "cain" && entry.count == 1;
		bakal |= entry.id == "bakal" && entry.count == 1;
	}

	CHECK(cain && bakal);

	const auto p = peer.Login().profile;
	CHECK(p.sera == 0 && p.gold == gold && p.weapon == "anchor" && p.hair == "pony_c" && Count(p, "odyssey") == 1);
	CHECK(Count(p, "anchor") == 2);
	server.Stop();
}

static unsigned Enhancement(const PLAYER_PROFILE& Profile, const std::string& strItem)
{
	for (const auto& Item : Profile.items)
	{
		if (Item.item == strItem)
		{
			return Item.enhancement;
		}
	}

	throw std::runtime_error("강화 검사 대상이 가방에 없습니다.");
}

static void Check_Enhancement(const fs::path& exe, json Data)
{
	CTempDirectory Dir;
	const auto DB = Dir.path / "enhancement.sqlite";

	// 난수에 기대지 않고 성공·실패와 누적 공격력을 각각 확인한다.
	Data["enhancement"] = {
		{{"cost", 30}, {"chance", 10000}, {"power", 2}},
		{{"cost", 40}, {"chance", 10000}, {"power", 5}},
		{{"cost", 10}, {"chance", 0}, {"power", 8}}};

	const auto File = WriteCatalog(Dir, Data);
	int iBasePower = -1;

	for (const auto& Item : Data.at("items"))
	{
		if (Item.at("id") == "anchor")
		{
			iBasePower = Item.at("power").get<int>();
		}
	}

	CHECK(iBasePower >= 0);

	const C2S_ENHANCE First{RequestId(21), "anchor"};
	const C2S_ENHANCE Second{RequestId(22), "anchor"};
	const C2S_ENHANCE Failed{RequestId(23), "anchor"};
	S2C_RECEIPT Failure;

	{
		CServer Server(exe, File, DB);
		CPeer Peer(Server);
		const auto Created = Peer.Create();
		CHECK(Created.profile.weapon == "anchor" && Count(Created.profile, "anchor") == 1);

		const auto Initial = Buy(Peer, "anchor", 20);
		CHECK(Count(Initial.profile, "anchor") == 2 && Enhancement(Initial.profile, "anchor") == 0);

		// 다른 작업에 쓴 ID, 미보유 무기, 장신구, 타 직업과 전리품은 비용을 차감하지 않는다.
		for (const auto& Request :
			 {C2S_ENHANCE{RequestId(20), "anchor"},
			  C2S_ENHANCE{RequestId(24), "odyssey"},
			  C2S_ENHANCE{RequestId(25), "lens"}})
		{
			CHECK(!Peer.Request<S2C_RECEIPT>(Request).ok);
			CHECK(Peer.Expect<S2C_STATE>().profile == Initial.profile);
		}

		CHECK(Buy(Peer, "blue_beam", 26, false).profile == Initial.profile);
		CHECK(Buy(Peer, "jade_anchor", 27, false).profile == Initial.profile);

		const auto Success = Peer.Request<S2C_RECEIPT>(First);
		CHECK(Success.ok && Success.requestId == First.requestId);

		const auto Paid = Peer.Expect<S2C_STATE>().profile;
		CHECK(Paid.gold + 30 == Initial.profile.gold && Enhancement(Paid, "anchor") == 1);
		CHECK(Peer.Request<S2C_RECEIPT>(First) == Success);
		CHECK(Peer.Expect<S2C_STATE>().profile == Paid);
		CHECK(Buy(Peer, "anchor", 21, false).profile == Paid);

		// 잔액을 차감한 뒤 DB 쓰기가 실패하면 영수증까지 취소되어 같은 번호로 다시 시도할 수 있어야 한다.
		CDatabase Saved(DB);
		Saved.Exec(
			"CREATE TRIGGER fail_enhance BEFORE UPDATE OF enhancement ON bag "
			"BEGIN SELECT RAISE(ABORT,'fixture'); END;");
		CHECK(!Peer.Request<S2C_RECEIPT>(Second).ok);
		CHECK(Saved.Number("SELECT gold FROM character WHERE owner='p1/0'") == static_cast<int64_t>(Paid.gold));
		Saved.Exec("DROP TRIGGER fail_enhance");
		CHECK(Peer.Request<S2C_RECEIPT>(Second).ok);

		const auto Upgraded = Peer.Expect<S2C_STATE>().profile;
		CHECK(Upgraded.gold + 40 == Paid.gold && Enhancement(Upgraded, "anchor") == 2);
		Failure = Peer.Request<S2C_RECEIPT>(Failed);

		const auto Kept = Peer.Expect<S2C_STATE>().profile;
		CHECK(!Failure.ok && Failure.requestId == Failed.requestId);
		CHECK(Kept.gold + 10 == Upgraded.gold && Enhancement(Kept, "anchor") == 2);

		const auto Stack = Buy(Peer, "anchor", 28).profile;
		CHECK(Count(Stack, "anchor") == 3 && Enhancement(Stack, "anchor") == 2);
		Peer.Request(C2S_EQUIP{"anchor"});
		Server.Stop();
	}

	CServer Server(exe, File, DB);
	CPeer Peer(Server);
	const auto Reloaded = Peer.Login().profile;
	CHECK(Reloaded.weapon == "anchor" && Count(Reloaded, "anchor") == 3 && Enhancement(Reloaded, "anchor") == 2);
	CHECK(Peer.Request<S2C_RECEIPT>(Failed) == Failure);
	CHECK(Peer.Expect<S2C_STATE>().profile == Reloaded);
	Peer.Enter(ROOM_MODE::PRACTICE);
	CHECK(!Peer.Request<S2C_RECEIPT>(C2S_ENHANCE{RequestId(29), "anchor"}).ok);
	Peer.Attack(11);

	// 해신낙연은 여러 틱에 나누어 적중한다. 장비 보정은 시전 직후부터 마지막 판정까지 합산한다.
	const auto Before = Peer.Advance(2);
	const auto& Cast = Before.casts.at(0);
	CHECK(Cast.total == 134 && Actor(Before.enemies, Cast.targetId).hp == 1000);
	const auto Hit = Peer.Advance(Cast.total - 2);

	// 생성 지급분과 구매한 두 개를 함께 보유해도 장착한 하나의 기본 공격력과 +2 누적분만 더해진다.
	const int iDamage = Data.at("neoAwakening").at("damage").get<int>() + iBasePower + 5;
	CHECK(Actor(Hit.enemies, Cast.targetId).hp == 1000 - iDamage);
	Server.Stop();
}

static void Check_EnhancementLimits(const fs::path& exe, json Data)
{
	CTempDirectory Dir;
	Data["enhancement"] = {{{"cost", 400}, {"chance", 10000}, {"power", 2}}};

	CServer Server(exe, WriteCatalog(Dir, Data));
	CPeer Peer(Server);
	Peer.Create();
	Buy(Peer, "anchor", 1);
	Buy(Peer, "iron_anchor", 2);
	CHECK(Peer.Request<S2C_RECEIPT>(C2S_ENHANCE{RequestId(3), "anchor"}).ok);

	const auto Paid = Peer.Expect<S2C_STATE>().profile;
	CHECK(Enhancement(Paid, "anchor") == 1 && Paid.gold < 400);

	// 다음 단계가 없는 장비와 자금이 부족한 장비 모두 기존 등급과 잔액을 유지한다.
	CHECK(!Peer.Request<S2C_RECEIPT>(C2S_ENHANCE{RequestId(4), "anchor"}).ok);
	CHECK(Peer.Expect<S2C_STATE>().profile == Paid);
	CHECK(!Peer.Request<S2C_RECEIPT>(C2S_ENHANCE{RequestId(5), "iron_anchor"}).ok);
	CHECK(Peer.Expect<S2C_STATE>().profile == Paid);
	Server.Stop();
}

static void Check_RewardDefinitions(const fs::path& exe, json Data)
{
	CTempDirectory Dir;
	auto& Step = Data.at("enhancement").at(0);
	const auto Chance = Step.at("chance");
	Step["chance"] = 10001;

	CServer BadChance(exe, WriteCatalog(Dir, Data), L":memory:", true, "enhancement[0].chance");
	Step["chance"] = Chance;

	auto& Table = Data.at("bossRewards").at("venus");
	Table = {{{"item", "anchor"}, {"weight", 1}}};

	CServer MissingJob(exe, WriteCatalog(Dir, Data), L":memory:", true, "bossRewards.venus");
	Table[0]["item"] = "potion";

	CServer WrongKind(exe, WriteCatalog(Dir, Data), L":memory:", true, "bossRewards.venus[0].item");
}

static void Check_Potion(const fs::path& exe, const fs::path& file, const json& catalog)
{
	CServer server(exe, file);
	CPeer peer(server);
	peer.Create();
	Buy(peer, "odyssey", 1);
	Buy(peer, "potion", 2);
	Buy(peer, "potion", 3);
	peer.Request(C2S_EQUIP{"odyssey"});
	peer.Enter(ROOM_MODE::PRACTICE);
	peer.Attack(11);

	auto state = peer.Advance(2);
	const auto cast = state.casts.at(0);
	CHECK(cast.total == 134 && Actor(state.enemies, cast.targetId).hp == 1000);

	int power = -1;

	for (const auto& item : catalog.at("items"))
	{
		if (item.at("id") == "odyssey")
		{
			power = item.at("power").get<int>();
		}
	}

	// Lv.90 오디세이의 위력 보정 8.9%와 공격력을 각각 한 번 적용한다.
	const int iBase = catalog.at("neoAwakening").at("damage").get<int>();
	const int iExpected = iBase + (iBase * 89 + 500) / 1000 + power;
	CHECK(power >= 0 && Actor(peer.Advance(cast.total - 2).enemies, cast.targetId).hp == 1000 - iExpected);
	CHECK(peer.Advance(2).casts.empty());
	peer.Request(C2S_RETURN_TOWN{});
	peer.Request(C2S_ENTER{ROOM_MODE::RAID});

	for (int i = 0; i < 100; ++i)
	{
		state = peer.Advance(4);

		const auto& p = Hero(state);

		if (p.hp > 0 && p.maxHp - p.hp > std::ceil(p.maxHp * .30))
		{
			break;
		}
	}

	const auto before = Hero(state);
	const int healing = static_cast<int>(std::ceil(before.maxHp * .30));
	CHECK(before.hp > 0 && before.maxHp - before.hp > healing);

	const C2S_USE_POTION sip{RequestId(4)};
	CHECK(Hero(peer.Request(sip)).hp == before.hp + healing);

	const auto repeated = peer.Request(sip);
	CHECK(Count(repeated.profile, "potion") == 11 && Hero(repeated).hp == before.hp + healing);
	CHECK(Count(peer.Request(C2S_USE_POTION{RequestId(5)}).profile, "potion") == 10);
	server.Stop();
}

void Economy_Cases(const fs::path& exe, const fs::path& file)
{
	Check_Restart(exe, file);
	Check_Pickup_Rollback(exe, Catalog(file));
	Check_Equipment(exe, file);
	Check_RewardDefinitions(exe, Catalog(file));
	Check_Enhancement(exe, Catalog(file));
	Check_EnhancementLimits(exe, Catalog(file));
	Check_Potion(exe, file, Catalog(file));
}

NS_END
