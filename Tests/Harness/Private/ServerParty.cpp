#include "ServerData.h"
#include "../../../Server/Private/ParadoxBalance.h"
#include "../../Test_Defines.h"

NS_BEGIN(Harness)

using PARTY = std::vector<std::unique_ptr<CPeer>>;

static PARTY Town(CServer& server)
{
	PARTY peers;

	for (int i = 1; i <= 4; ++i)
	{
		auto& peer = peers.emplace_back(std::make_unique<CPeer>(server));
		CHECK(peer->Create("p" + std::to_string(i)).players.size() == peers.size());
	}

	for (auto& peer : peers)
	{
		peer->Sync();
	}

	return peers;
}

static void Match(PARTY& peers)
{
	for (std::size_t i = 0; i < peers.size(); ++i)
	{
		auto& peer = *peers[i];
		peer.Sync();

		if (i + 1 < peers.size())
		{
			const auto state = peer.Request(C2S_ENTER{ROOM_MODE::MATCH});
			CHECK(state.phase == "queue" && state.party == i + 1);
		}
		else
		{
			peer.Send(C2S_ENTER{ROOM_MODE::MATCH});
		}
	}

	for (auto& peer : peers)
	{
		CHECK(peer->Expect<S2C_STATE>().phase == "loading");
	}
}

static void Check_Victory(const fs::path& exe, const fs::path& file)
{
	CTempDirectory dir;
	const auto db = dir.path / "raid.sqlite";
	const auto Data = Catalog(file);
	const auto reward = Data.at("monsters").at("warden").at("reward").get<std::uint64_t>();
	CServer server(exe, file, db);
	auto peers = Town(server);
	Match(peers);
	server.Step(16);

	for (int turn = 0; turn < 50; ++turn)
	{
		bool won = true;

		for (auto& peer : peers)
		{
			peer->Sync();
			won &= peer->latest.phase == "victory";
		}

		if (won)
		{
			break;
		}

		for (auto& peer : peers)
		{
			const auto& state = peer->latest;
			const auto& p = Hero(state);
			const auto& boss = state.enemies.at(0);
			const double distance = std::hypot(boss.x - p.x, boss.y - p.y);

			// 이동 중인 보스에게 시전 지점을 고정하는 긴 각성 대신 짧은 검격을 먼저 쓴다.
			for (const std::uint8_t skill : std::array<std::uint8_t, 13>{13, 9, 5, 12, 7, 4, 14, 1, 8, 3, 6, 0, 10})
			{
				if (state.skills.at(skill).range >= distance && !state.cooldowns.at(skill))
				{
					peer->Attack(skill);
					break;
				}
			}
		}

		server.Step(8);
	}

	// 승리 표본을 보내기 전에 입력한 마지막 공격이 늦게 도착해도 무기 지급 알림 한 건만 남아야 한다.
	peers.front()->Attack(0);

	std::vector<std::string> drops;

	for (auto& peer : peers)
	{
		const auto& s = peer->latest;
		CHECK(
			s.phase == "victory" && s.party == 4 && s.profile.gold == 500 && s.drops.size() == 1 && s.bossCues.empty());

		// 무기 지급은 개인 바닥 드롭을 누르기 전이다. 가방과 화면에 알린 아이템 이름이 일치해야 한다.
		CHECK(!s.clearWeapon.empty() && peer->notices.size() == 1);
		CHECK(Count(s.profile, s.clearWeapon) == (s.clearWeapon == s.profile.weapon ? 2 : 1));
		CHECK(s.profile.items.size() == (s.clearWeapon == s.profile.weapon ? 2 : 3));

		bool bFound{};

		for (const auto& Item : Data.at("items"))
		{
			if (Item.at("id") == s.clearWeapon)
			{
				CHECK(Item.at("kind") == "weapon" && Item.at("job") == s.job);
				CHECK(peer->notices.front().find(Item.at("name").get<std::string>()) != std::string::npos);
				bFound = true;
			}
		}

		CHECK(bFound);
		drops.push_back(s.drops.front().id);
	}

	CHECK(std::set<std::string>(drops.begin(), drops.end()).size() == 4);

	for (std::size_t i = 0; i < peers.size(); ++i)
	{
		auto& peer = *peers[i];
		peer.Denied(C2S_PICKUP{drops[(i + 1) % 4]});

		const auto paid = peer.Request(C2S_PICKUP{drops[i]});
		CHECK(paid.profile.gold == 500 + reward && Count(paid.profile, "prism") == 1 && paid.drops.empty());
		peer.Denied(C2S_PICKUP{drops[i]});
	}

	server.Stop();

	CDatabase saved(db);
	CHECK(saved.Number("SELECT COUNT(*) FROM reward WHERE event LIKE 'clear.%'") == 4);
	CHECK(saved.Number("SELECT COUNT(*) FROM reward") == 8);
}

static void Check_RewardRetry(const fs::path& exe, json Data)
{
	CTempDirectory Dir;
	const auto DB = Dir.path / "reward-retry.sqlite";
	Data["bossRewards"]["michaela"] = {
		{{"item", "jade_anchor"}, {"weight", 1}},
		{{"item", "legend_beam"}, {"weight", 7}},
		{{"item", "legend_katana"}, {"weight", 47}}};
	Data["monsters"]["warden"]["hp"] = 1;
	Data["maps"]["vault"]["spawns"] = {{{"kind", "warden"}, {"x", 4}, {"y", 6}}};

	CServer Server(exe, WriteCatalog(Dir, Data), DB);
	CDatabase Saved(DB);
	const std::string Items[]{"jade_anchor", "legend_beam", "legend_katana"};

	for (std::uint8_t iJob = 0; iJob < 3; ++iJob)
	{
		CPeer Peer(Server);
		Peer.Create("p" + std::to_string(iJob + 1), 0, iJob);
		Peer.Enter(ROOM_MODE::RAID);

		// DB가 지급 순간에 실패해도 방의 승패는 유지한다. 방을 떠난 뒤 같은 원장 키로 재시도한다.
		Saved.Exec("CREATE TRIGGER fail_reward BEFORE INSERT ON bag BEGIN SELECT RAISE(ABORT,'fixture'); END;");
		Peer.Attack(0);

		// 검귀의 기본 베기는 귀연참의 첫 검격(3틱)에 도달해야 한다.
		const auto Victory = Peer.Advance(iJob == 2 ? 4 : 2);
		CHECK(
			Victory.phase == "victory" && Victory.clearWeapon.empty() && Victory.profile.items.size() == 2 &&
			Peer.notices.empty());
		CHECK(Saved.Number("SELECT COUNT(*) FROM reward") == iJob);
		CHECK(Peer.Request(C2S_RETURN_TOWN{}).phase == "town");
		Saved.Exec("DROP TRIGGER fail_reward");

		const auto Paid = Peer.Advance(2 * TICKS_PER_SECOND);
		CHECK(Paid.clearWeapon.empty() && Paid.profile.items.size() == 3 && Count(Paid.profile, Items[iJob]) == 1);
		CHECK(Peer.notices.size() == 1 && Saved.Number("SELECT COUNT(*) FROM reward") == iJob + 1);
		CHECK(Peer.Request(C2S_EQUIP{Items[iJob]}).profile.weapon == Items[iJob]);
	}

	Server.Stop();
}

static void Check_Leave(const fs::path& exe, const fs::path& file)
{
	CServer server(exe, file);
	auto peers = Town(server);
	CHECK(peers[0]->Request(C2S_ENTER{ROOM_MODE::MATCH}).party == 1);
	peers[0]->Denied(C2S_SKILL_TREE{"focus"});
	CHECK(peers[0]->Request(C2S_RETURN_TOWN{}).phase == "town");
	Match(peers);
	CHECK(peers[3]->Request(C2S_RETURN_TOWN{}).phase == "town");

	const auto state = peers[0]->Advance(16);
	CHECK(state.phase == "battle" && state.players.size() == 3 && state.enemies.at(0).kind == "warden");

	const std::string expected[]{"p1", "p2", "p3"};

	for (std::size_t i = 0; i < std::size(expected); ++i)
	{
		CHECK(state.players[i].id == expected[i]);
	}

	// 첫 이탈과 16틱 진행 중 쌓인 방 표본을 비운 뒤 두 번째 귀환 응답을 읽는다.
	peers[1]->Sync();
	CHECK(peers[1]->Request(C2S_RETURN_TOWN{}).phase == "town");

	const auto remaining = peers[0]->Advance(2);
	CHECK(remaining.players.size() == 2 && remaining.players[0].id == "p1" && remaining.players[1].id == "p3");
	server.Stop();
}

static void Check_ParadoxMap(CPeer& Peer, std::uint8_t Cleared)
{
	const auto Before = Peer.latest;
	const auto State = Peer.Request(C2S_ENTER{ROOM_MODE::PARADOX_MAP});
	CHECK(State.phase == "town" && State.map == "dock" && State.profile == Before.profile);
	CHECK(State.paradox && State.paradox->gate == 0 && State.paradox->ticksLeft == 0);
	CHECK(State.paradox->cleared == Cleared);
}

static S2C_STATE Hit_BreakerQ(CPeer& Peer, const json& Data)
{
	const unsigned iBefore = Before_BreakerQ(Data);
	Peer.Attack(1);

	if (iBefore > 0)
	{
		const auto Before = Peer.Advance(iBefore);
		CHECK(Before.phase == "battle" && Before.casts.at(0).effectId == "q" && Before.casts.at(0).total == 59);
	}

	return Peer.Advance(2);
}

static void Check_Paradox(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	const auto DB = Dir.path / "paradox.sqlite";

	// 일반 던전과 같은 격자를 쓰되, 한 번에 처치할 수 있는 적으로 관문 결과만 분리한다.
	for (const char* Map : {"ruins", "reef"})
	{
		Data["maps"][Map]["spawns"] = {{{"kind", "crab"}, {"x", 4}, {"y", 6}}};
	}

	Data["monsters"]["crab"]["hp"] = 1;

	// 이 검사에서는 기존 지갑 검증 금액과 아이템을 유지하고 관문 입장·실패만 분리한다.
	Data["monsters"]["warden"]["hp"] = 1;
	Data["monsters"]["warden"]["drop"] = "shell";
	Data["monsters"]["warden"]["reward"] = Data["monsters"]["crab"]["reward"];
	Data["classes"][0]["hp"] = 10000;
	Data["tree"]["base"]["skill"]["range"] = 20;

	const auto File = WriteCatalog(Dir, Data);
	std::uint64_t PaidGold{}, PaidCount{};

	{
		CServer Server(Exe, File, DB);
		CPeer Peer(Server);
		CHECK(!Peer.Create().paradox);
		Check_ParadoxMap(Peer, 0);

		CDatabase Saved(DB);
		CHECK(Saved.Number("SELECT COUNT(*) FROM paradox") == 0);
		Peer.Denied(C2S_ENTER{ROOM_MODE::PARADOX_LAST});
		Check_ParadoxMap(Peer, 0);

		// 구 DB에서 1층을 마친 계정은 과거 규칙으로 3·4를 남겨 두고도 2 다음 5에 입장한다.
		Saved.Exec("INSERT INTO paradox(realm,account,cleared) VALUES('cain','p1',1)");

		std::uint8_t Cleared{1};
		constexpr std::uint8_t Gates[]{1, 2, 5, 6, 3, 4, 7, 8, 1};

		for (const auto Gate : Gates)
		{
			if (Gate == 6)
			{
				Peer.Denied(C2S_ENTER{static_cast<ROOM_MODE>(15 + 7)});
				Check_ParadoxMap(Peer, Cleared);
			}

			const auto Mode = static_cast<ROOM_MODE>(15 + Gate);
			const auto Loading = Peer.Request(C2S_ENTER{Mode});
			if (!Is_ParadoxCleared(Gate, Cleared))
			{
				--PaidGold;
				CHECK(Loading.profile.gold == PaidGold);
			}
			CHECK(Loading.phase == "loading" && Loading.paradox && Loading.paradox->gate == Gate);
			CHECK(Loading.paradox->cleared == Cleared && Loading.paradox->ticksLeft == PARADOX_TICKS);
			CHECK(Loading.map == ((Gate == 1 || Gate == 2 || Gate == 5 || Gate == 6) ? "ruins" : "reef"));
			CHECK(Loading.party == 1 && Loading.players.size() == 1);

			const auto Waiting = Peer.Advance(14);
			CHECK(Waiting.phase == "loading" && Waiting.paradox && Waiting.paradox->ticksLeft == PARADOX_TICKS);

			const auto Battle = Peer.Advance(2);
			CHECK(Battle.phase == "battle" && Battle.paradox && Battle.paradox->ticksLeft == PARADOX_TICKS - 2);

			const auto Won = Hit_BreakerQ(Peer, Data);
			Cleared = static_cast<std::uint8_t>(Cleared | (1u << (Gate - 1)));
			CHECK(Won.phase == "victory" && Won.map == Loading.map && Won.paradox);
			CHECK(Won.paradox->gate == Gate && Won.paradox->cleared == Cleared);
			CHECK(Peer.Advance(2).paradox == Won.paradox);
			CHECK(Saved.Number("SELECT cleared FROM paradox WHERE realm='cain' AND account='p1'") == Cleared);
			CHECK(Won.clearWeapon == PARADOX_BOX);

			if (Cleared == 1)
			{
				CHECK(Count(Won.profile, PARADOX_BOX) == 1 && Count(Won.profile, "potion") == 13);

				// 카드 클릭은 개인 드롭 ID 하나만 보낸다. 가방 저장이 실패하면 이미 지급된 상자와 포션은 유지한다.
				CHECK(Won.drops.size() == 1 && Won.clearWeapon == PARADOX_BOX);

				const auto& Drop = Won.drops.front();
				CHECK(!Drop.id.empty() && Drop.item == "shell" && Drop.qty == 1);
				CHECK(Drop.gold == Data.at("monsters").at("crab").at("reward").get<std::uint64_t>());
				Saved.Exec("CREATE TRIGGER fail_card BEFORE INSERT ON bag BEGIN SELECT RAISE(ABORT,'fixture'); END;");
				Peer.Denied(C2S_PICKUP{Drop.id});

				const auto Failed = Peer.Advance(2);
				CHECK(Failed.profile == Won.profile && Failed.drops == Won.drops && Failed.paradox == Won.paradox);
				CHECK(Saved.Number("SELECT COUNT(*) FROM reward") == 1);
				Saved.Exec("DROP TRIGGER fail_card");

				const auto Paid = Peer.Request(C2S_PICKUP{Drop.id});
				PaidGold = Won.profile.gold + Drop.gold;
				PaidCount = Count(Won.profile, Drop.item) + Drop.qty;
				CHECK(Paid.phase == "victory" && Paid.drops.empty() && Paid.profile.gold == PaidGold);
				CHECK(Count(Paid.profile, Drop.item) == PaidCount);
				Peer.Denied(C2S_PICKUP{Drop.id});
				CHECK(Saved.Number("SELECT COUNT(*) FROM reward WHERE owner='p1/0' AND item='shell'") == 1);

				// F10은 마을 응답을 받은 뒤 같은 관문을 요청한다. 이전 방의 ID로 새 보상을 수령할 수 없다.
				const auto Returned = Peer.Request(C2S_RETURN_TOWN{});
				CHECK(
					Returned.phase == "town" && Returned.paradox && !Returned.paradox->gate &&
					Returned.paradox->cleared == Cleared && Returned.profile == Paid.profile);

				const auto Retry = Peer.Request(C2S_ENTER{Mode});
				CHECK(Retry.phase == "loading" && Retry.paradox && Retry.paradox->gate == Gate);
				CHECK(Peer.Advance(16).phase == "battle");

				const auto Again = Hit_BreakerQ(Peer, Data);
				CHECK(Again.phase == "victory" && Again.drops.size() == 1 && Again.drops.front().id != Drop.id);
				Peer.Denied(C2S_PICKUP{Drop.id});
				CHECK(Peer.Advance(2).drops == Again.drops && Saved.Number("SELECT COUNT(*) FROM reward") == 3);
				CHECK(Count(Again.profile, PARADOX_BOX) == 2 && Count(Again.profile, "potion") == 16);
			}

			CHECK(Peer.Request(C2S_RETURN_TOWN{}).phase == "town");
			Check_ParadoxMap(Peer, Cleared);

			if (Cleared == 1)
			{
				Peer.Denied(C2S_ENTER{static_cast<ROOM_MODE>(20)});
				Check_ParadoxMap(Peer, Cleared);
			}
		}

		CHECK(Cleared == 255 && Saved.Number("SELECT COUNT(*) FROM paradox") == 1);
		Server.Stop();
	}

	{
		CServer Server(Exe, File, DB);
		CPeer Peer(Server);
		const auto Saved = Peer.Login();
		CHECK(Saved.profile.gold == PaidGold && Count(Saved.profile, "shell") == PaidCount);
		Check_ParadoxMap(Peer, 255);

		// 같은 reef라도 일반 던전은 다음 방으로 넘어갈 수 있어야 한다.
		CHECK(!Peer.Enter(ROOM_MODE::DUNGEON).paradox);
		CHECK(Hit_BreakerQ(Peer, Data).phase == "roomClear");
		Server.Stop();
	}

	{
		CServer Server(Exe, File, DB);
		CPeer Peer(Server);
		const auto Other = Peer.Create("p1", 0, 0, "바칼미궁", "bakal");
		CHECK(Count(Other.profile, "shell") == 0);
		Check_ParadoxMap(Peer, 0);
		Peer.Denied(C2S_ENTER{ROOM_MODE::PARADOX_LAST});

		// 로딩 14틱은 제외하고 마지막 두 틱 이전까지 충분히 큰 체력으로 버틴다.
		CHECK(Peer.Request(C2S_ENTER{ROOM_MODE::PARADOX_FIRST}).phase == "loading");
		Peer.Advance(14);

		for (unsigned Remaining = PARADOX_TICKS - 2; Remaining > 0;)
		{
			const auto Batch = (std::min)(Remaining, 80u);
			Peer.Advance(Batch);
			Remaining -= Batch;
		}

		CHECK(Peer.latest.phase == "battle" && Peer.latest.paradox && Peer.latest.paradox->ticksLeft == 2);

		const auto Expired = Peer.Advance(2);
		CHECK(
			Expired.phase == "defeat" && Expired.players.front().hp > 0 && Expired.paradox &&
			!Expired.paradox->ticksLeft && !Expired.paradox->cleared);
		CHECK(!Can_Revive(Expired));
		Peer.Denied(C2S_REVIVE{});
		CHECK(Peer.Request(C2S_RETURN_TOWN{}).phase == "town");
		Check_ParadoxMap(Peer, 0);
		Server.Stop();
	}

	std::puts("paradox OK: map, gates 1-8, locks, timer, victory, restart and realm isolation");
}

// 잔액은 선택한 캐릭터에서 차감하고, 완료 기록은 서버별 계정에만 남겨야 한다.
static void Check_ParadoxFee(const fs::path& Exe, const fs::path& File, const fs::path& DB, const json& Data)
{
	{
		CServer Server(Exe, File, DB);
		CPeer Peer(Server);
		CHECK(Peer.Create().profile.gold == 500);
		CDatabase Saved(DB);
		CHECK(Peer.Request(Paradox_Enter(0)).profile.gold == 500);
		Saved.Exec("CREATE TRIGGER fail_fee BEFORE UPDATE OF gold ON character BEGIN SELECT RAISE(ABORT,'fee'); END;");
		Peer.Denied(Paradox_Enter(250));
		CHECK(Peer.Request(Paradox_Enter(0)).phase == "town");
		CHECK(Saved.Number("SELECT gold FROM character") == 500);
		Saved.Exec("DROP TRIGGER fail_fee");
		Saved.Exec("UPDATE character SET gold=1");

		const auto Loading = Peer.Request(Paradox_Enter(250));
		CHECK(Loading.phase == "loading" && Loading.profile.gold == 0 && Loading.paradox->gate == 250);
		Peer.Denied(Paradox_Enter(250));
		CHECK(Peer.Advance(16).phase == "battle");
		const auto Won = Hit_BreakerQ(Peer, Data);
		CHECK(Won.phase == "victory" && Won.paradox && Is_ParadoxCleared(250, Won.paradox->cleared));
		Peer.Denied(C2S_REVIVE{});
		CHECK(!Is_ParadoxCleared(249, Won.paradox->cleared) && !Is_ParadoxCleared(1, Won.paradox->cleared));
		CHECK(Saved.Number("SELECT gold FROM character") == 0);
		CHECK(Saved.Number("SELECT last_gate FROM paradox_route") == 0);
		CHECK(Saved.Number("SELECT gate FROM paradox_individual") == 250);
		Server.Stop();
	}

	{
		CServer Server(Exe, File, DB);
		CPeer Peer(Server);
		CHECK(Peer.Login().profile.gold == 0);
		Peer.Denied(Paradox_Enter(1));
		const auto Map = Peer.Request(Paradox_Enter(0));
		CHECK(Map.phase == "town" && Map.profile.gold == 0 && Map.paradox);
		CHECK(Is_ParadoxCleared(250, Map.paradox->cleared) && !Is_ParadoxCleared(249, Map.paradox->cleared));
		const auto Retry = Peer.Request(Paradox_Enter(250));
		CHECK(Retry.phase == "loading" && Retry.profile.gold == 0);
		Server.Stop();
	}
}

// 실제 소켓으로 신규 순차 진행과 확장 저장, 구역 증가분을 함께 확인한다.
static void Check_ParadoxRoute(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	const auto DB = Dir.path / "paradox-route.sqlite";

	// 플레이어의 첫 공격만 사거리와 피해를 늘린다. 몬스터 기본 수치·보상은 게시본 그대로다.
	Data["tree"]["base"]["skill"]["range"] = 20;
	Data["tree"]["base"]["skill"]["damage"] = 50000;

	const auto File = WriteCatalog(Dir, Data);
	const auto& Boss = Data.at("monsters").at("warden");
	const int BaseHP = Boss.at("hp"), BaseDamage = Boss.at("damage"), BaseGold = Boss.at("reward");
	Check_ParadoxFee(Exe, File, Dir.path / "paradox-fee.sqlite", Data);

	{
		CServer Server(Exe, File, DB);
		CPeer Peer(Server);
		Peer.Create();

		const auto Map = Peer.Request(Paradox_Enter(0));
		CHECK(Map.paradox && !Map.paradox->cleared && !Map.paradox->cleared.legacyRules);

		CDatabase Saved(DB);

		// 첫 테이블 기록 뒤 보조 행에서 실패하더라도 두 테이블 모두 이전 상태여야 한다.
		Saved.Exec("CREATE TRIGGER fail_route BEFORE INSERT ON paradox_route BEGIN SELECT RAISE(ABORT,'route'); END;");
		CHECK(Peer.Request(Paradox_Enter(1)).profile.gold == Map.profile.gold - 1);
		Peer.Denied(Paradox_Enter(1));
		CHECK(Saved.Number("SELECT gold FROM character") == 499);
		Peer.Advance(16);

		// 첫 적중 시 저장이 실패하면 그 틱엔 중단 알림만 온다. 다음 정기 전송에서 패배를 확인한다.
		Hit_BreakerQ(Peer, Data);

		const auto Failed = Peer.Advance(2);
		CHECK(Failed.phase == "defeat" && Failed.drops.empty() && Failed.clearWeapon.empty());
		CHECK(Count(Failed.profile, PARADOX_BOX) == 0 && Count(Failed.profile, "potion") == 10);
		CHECK(Saved.Number("SELECT COUNT(*) FROM reward") == 0);
		CHECK(
			Saved.Number("SELECT COUNT(*) FROM paradox") == 0 &&
			Saved.Number("SELECT COUNT(*) FROM paradox_route") == 0);
		Saved.Exec("DROP TRIGGER fail_route");
		CHECK(Peer.Request(C2S_RETURN_TOWN{}).phase == "town");

		// 앞 두 구역은 예전 비트 번호와 화면 순서가 다르다.
		const auto Clear = [&](uint8_t Gate, bool bFree = false)
		{
			const int Floor = Paradox_Floor(Gate);
			const int Page = Paradox_Page(Gate);
			const auto Balance = Saved.Number("SELECT gold FROM character");
			const auto Loading = Peer.Request(Paradox_Enter(Gate));
			CHECK(Loading.phase == "loading" && Loading.paradox && Loading.paradox->gate == Gate);
			CHECK(Loading.profile.gold == static_cast<uint64_t>(Balance) - (bFree ? 0 : 1));
			CHECK(Loading.enemies.size() == 1 && Loading.enemies.front().kind == "warden");
			CHECK(Loading.enemies.front().name == Server::PARADOX_FLOOR_BOSS[Floor - 1]);

			const int HP =
				(BaseHP * Server::PARADOX_FLOOR_HP[Floor - 1] * (100 + (Page - 1) * Server::PARADOX_HP_PER_PAGE) +
				 9999) /
				10000;
			const int Damage = (BaseDamage * (100 + (Page - 1) * Server::PARADOX_DAMAGE_PER_PAGE) + 99) / 100;
			const int Gold = (BaseGold * (100 + (Page - 1) * Server::PARADOX_GOLD_PER_PAGE) + 99) / 100;
			CHECK(Loading.enemies.front().maxHp == HP);

			const auto Start = Peer.Advance(16);
			CHECK(Start.phase == "battle" && Start.bossCues.empty());

			if (Floor == 2)
			{
				// 개방 보행 격자에서 기존 ruins 장애물까지 입력하고 첫 피격값을 측정한다.
				CHECK(Peer.Request(C2S_WALK{6, 6}).destination.has_value());

				for (int i = 0; i < 60 && Hero(Peer.latest).hp == Hero(Start).hp; ++i)
				{
					Peer.Advance(2);
				}

				CHECK(Hero(Peer.latest).hp == Hero(Start).hp - Damage && Peer.latest.bossCues.empty());
				std::printf("paradox area %d floor %d HP=%d damage=%d gold=%d\n", Page, Floor, HP, Damage, Gold);
			}

			const auto Won = Hit_BreakerQ(Peer, Data);
			CHECK(Won.phase == "victory" && Won.paradox && !Won.paradox->cleared.legacyRules);
			CHECK(Is_ParadoxCleared(Gate, Won.paradox->cleared) && Won.drops.size() == 1);
			CHECK(Won.drops.front().gold == static_cast<uint64_t>(Gold));

			const auto Paid = Peer.Request(C2S_PICKUP{Won.drops.front().id});
			CHECK(Paid.drops.empty() && Paid.profile.gold == Won.profile.gold + Gold);
			Peer.Denied(C2S_PICKUP{Won.drops.front().id});
			CHECK(Peer.Request(C2S_RETURN_TOWN{}).phase == "town");
		};

		Clear(1);
		Clear(2);
		Clear(5);
		Peer.Denied(C2S_ENTER{static_cast<ROOM_MODE>(20)});
		Clear(3);
		Clear(4);
		CHECK(Saved.Number("SELECT gate FROM paradox_individual") == 5);
		Clear(9);
		CHECK(Saved.Number("SELECT COUNT(*) FROM paradox_individual") == 0);
		Clear(5, true);
		Clear(6);
		Clear(7);
		Clear(8);
		Clear(11);
		CHECK(Saved.Number("SELECT last_gate FROM paradox_route") == 0);
		Clear(10);
		Clear(11, true);
		Clear(1, true);
		CHECK(Saved.Number("SELECT last_gate FROM paradox_route") == 11);

		for (const auto Page : std::array<uint8_t, 2>{25, 50})
		{
			// 중간 층은 순번만 준비한다. 선택, 전투, 처치, 차등 보상, 저장은 실제 서버의 경로다.
			Saved.Exec(("UPDATE paradox_route SET last_gate=" + std::to_string(Paradox_Id(Page, 1))).c_str());
			Clear(Paradox_Id(Page, 2));
		}

		Clear(248);
		Clear(249);
		Clear(250);
		Server.Stop();
	}

	{
		CServer Server(Exe, File, DB);
		CPeer Peer(Server);
		Peer.Login();

		const auto State = Peer.Request(Paradox_Enter(0));
		const PARADOX_PROGRESS Complete{255, true, 250, false};
		CHECK(State.paradox && State.paradox->cleared == Complete);
		Check_ParadoxMap(Peer, 255);
		CHECK(Peer.Request(Paradox_Enter(250)).paradox->gate == 250);
		Server.Stop();
	}

	std::puts("paradox route OK: paid entry, free retry, sparse clears, 50x5 IDs, growth, rollback and restart");
}

// 동일한 실전 데이터에서 한 번은 그대로 맞고 한 번은 전조를 본 뒤 등 뒤로 이동한다.
static void Check_Vanitas(const fs::path& Exe, const fs::path& File)
{
	CTempDirectory Dir;
	const auto Runtime = Dir.path / "Data" / "runtime.json";
	const auto Folder = fs::path("Resource") / "Paradox" / "Vanitas";
	const auto Root = fs::absolute(File).parent_path().parent_path();
	fs::create_directories(Runtime.parent_path());
	fs::create_directories(Dir.path / Folder);
	fs::copy_file(File, Runtime);
	fs::copy_file(Root / Folder / "scatter.json", Dir.path / Folder / "scatter.json");

	{
		CServer Missing(Exe, Runtime, Dir.path / "missing.sqlite", true, "vanitas.front");
	}

	fs::copy_file(Root / Folder / "front.json", Dir.path / Folder / "front.json");

	for (const bool bDodge : {false, true})
	{
		const auto DB = Dir.path / (bDodge ? "dodge.sqlite" : "direct.sqlite");
		CServer Server(Exe, Runtime, DB);
		CPeer Peer(Server);
		Peer.Create();

		CDatabase Saved(DB);
		Saved.Exec("INSERT INTO paradox(realm,account,cleared) VALUES('cain','p1',3)");
		Check_ParadoxMap(Peer, 3);

		const auto Start = Peer.Enter(static_cast<ROOM_MODE>(20));
		CHECK(Start.paradox && Start.paradox->gate == 5 && Start.enemies.size() == 1);
		CHECK(Start.enemies.front().kind == "warden" && Start.enemies.front().name == "정예 바니타스 대원");

		const auto HP = Start.players.front().hp;
		CHECK(Peer.Advance(62).bossCues.empty());

		const auto Scatter = Peer.Advance(2);
		CHECK(Scatter.bossCues.size() == 8 && Scatter.warnings.empty());

		const auto& Landing = Scatter.bossCues.at(2);
		CHECK(Landing.patternId == "vanitas.scatter" && Landing.stage == "telegraph");
		CHECK(Landing.x == 3 && Landing.y == 6 && Landing.hitTick - Landing.startTick == 42);
		CHECK(Peer.Advance(40).players.front().hp == HP);

		const auto Hit = Peer.Advance(2);
		const int ScatterDamage = (16 * (100 + Server::PARADOX_DAMAGE_PER_PAGE) + 99) / 100;
		const int FrontDamage = (24 * (100 + Server::PARADOX_DAMAGE_PER_PAGE) + 99) / 100;
		CHECK(Hit.bossCues.at(2).stage == "impact" && Hit.players.front().hp == HP - ScatterDamage);

		const auto Front = Peer.Advance(44);
		CHECK(Front.bossCues.size() == 1 && Front.players.front().hp == HP - ScatterDamage);

		const auto& Band = Front.bossCues.front();
		CHECK(Band.patternId == "vanitas.front" && Band.stage == "telegraph" && Band.hitTick - Band.startTick == 70);
		CHECK(Front.enemies.front().facing == -1 && Band.x > 3 && Band.radius == 6.8);

		if (bDodge)
		{
			CHECK(Peer.Request(C2S_WALK{13, 6}).destination.has_value());
		}

		const auto Before = Peer.Advance(68);
		CHECK(Before.enemies.front().facing == -1 && Before.players.front().hp == HP - ScatterDamage);
		CHECK((Before.players.front().x > Band.x) == bDodge);

		const auto After = Peer.Advance(2);
		CHECK(After.bossCues.front().effectId == "vanitas.front.impact");
		CHECK(After.players.front().hp == HP - ScatterDamage - (bDodge ? 0 : FrontDamage));

		const auto Tail = Peer.Advance(12);
		CHECK(Tail.bossCues.empty() && Tail.players.front().hp == After.players.front().hp);
		Server.Stop();
	}

	std::puts("Vanitas OK: required patterns, scatter timing, directional hit, dodge and expiry");
}

// 공격력과 사거리만 조정한 검사 계정이다. 방 나이 1부터 실제 게시 순서로 이동하며,
// 이펙트가 맞는 위치에만 피해가 들어오고 교대 때 이전 동작이 남지 않는지 확인한다.
static void Check_ParadoxBosses(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	Data["classes"][0]["hp"] = 2000;
	Data["classes"][0]["skills"][0]["damage"] = 528;
	Data["classes"][0]["skills"][0]["range"] = 24;
	Data["tree"]["base"]["skill"]["damage"] = 50000;
	Data["tree"]["base"]["skill"]["range"] = 24;
	CServer Server(Exe, WriteCatalog(Dir, Data));
	CPeer Peer(Server);
	Peer.Create();
	Peer.Request(Paradox_Enter(0));

	const auto& State = Peer.latest;
	for (const uint8_t iGate : std::array<uint8_t, 6>{1, 2, 3, 4, 9, 3})
	{
		CHECK(Peer.Request(Paradox_Enter(iGate)).phase == "loading");
		Peer.Advance(16);
		unsigned iAge = 1;
		const auto At = [&](unsigned iNext)
		{
			CHECK(iNext > iAge);
			while (iAge < iNext)
			{
				const auto iStep = std::min(32u, iNext - iAge);
				Peer.Advance(iStep);
				iAge += iStep;
			}
		};
		const auto Cue = [&](const std::string& ID, int iWindup)
		{
			const auto& First = State.bossCues.at(0);
			CHECK(First.patternId == ID && First.sequenceId == ID && First.stage == "telegraph");
			CHECK(First.hitTick - First.startTick == static_cast<uint64_t>(iWindup) && State.bossAction == "cast");
		};

		if (iGate == 2)
		{
			At(89);
			Cue("paradox.florian.spear", 36);
			const int iHP = Hero(State).hp;
			At(125);
			CHECK(State.bossAction == "strike" && Hero(State).hp == iHP - 16);
			At(167);
			Cue("paradox.florian.sword", 38);
			const int iBefore = Hero(State).hp;
			At(205);
			CHECK(Hero(State).hp == iBefore - 20);
		}
		else if (iGate == 3)
		{
			const bool bCancel = Is_ParadoxCleared(iGate, State.paradox->cleared);
			At(33);
			Cue("paradox.disso_nantia.dash", 32);
			if (!bCancel)
			{
				const auto iX = State.bossCues.front().x;
				const int iHP = Hero(State).hp;
				At(65);
				CHECK(State.enemies.front().x == iX - 6 && Hero(State).hp == iHP - 16);
				At(133);
				Cue("paradox.disso_nantia.slash", 42);
				const int iBefore = Hero(State).hp;
				At(175);
				CHECK(Hero(State).hp == iBefore - 18);
				// 190틱부터 일반 평타가 다시 열리므로 위에서는 판정 직후 표본만 비교한다.
				At(191);
			}

			const int iOldHP = Hero(State).hp;
			Peer.Attack(0);
			At(iAge + 2);
			Cue("paradox.nantia.change", 20);
			CHECK(State.bossCues.size() == 1 && State.enemies.front().name == "난티아");
			CHECK(State.enemies.front().hp * 100 <= State.enemies.front().maxHp * 80);
			At(iAge + 32);
			CHECK(Hero(State).hp == iOldHP && State.bossCues.front().stage == "impact");
			if (!bCancel)
			{
				At(267);
				Cue("paradox.nantia.cross", 62);
				const auto iX = Hero(State).x;
				const int iHP = Hero(State).hp;
				Peer.Request(C2S_WALK{iX + 3, 6});
				At(329);
				CHECK(State.bossCues.front().x == iX && Hero(State).hp == iHP);
				At(389);
				Cue("paradox.nantia.burst", 38);
				const int iBefore = Hero(State).hp;
				At(427);
				CHECK(Hero(State).hp == iBefore - 18);
			}
		}
		else if (iGate == 4)
		{
			Peer.Request(C2S_WALK{8, 6});
			At(41);
			Cue("paradox.pius.tentacle", 38);
			CHECK(State.bossCues.size() == 3 && State.bossCues[0].x == 8 && State.bossCues[1].x == 4);
			CHECK(State.bossCues[2].hitTick == State.bossCues[0].hitTick + 8);
			const int iHP = Hero(State).hp;
			Peer.Request(C2S_WALK{6, 6});
			At(87);
			CHECK(Hero(State).hp == iHP - 16);
			At(145);
			Cue("paradox.pius.ball", 46);
			const int iBefore = Hero(State).hp;
			At(191);
			CHECK(Hero(State).hp == iBefore - 20);
		}
		else if (iGate == 9)
		{
			At(53);
			Cue("paradox.vagus.circle", 42);
			const int iHP = Hero(State).hp;
			Peer.Request(C2S_WALK{State.bossCues.front().x, 6});
			At(95);
			CHECK(Hero(State).hp == iHP - 18);
			At(151);
			Cue("paradox.vagus.line", 48);
			const int iBefore = Hero(State).hp;
			Peer.Request(C2S_WALK{Hero(State).x, 10});
			At(199);
			CHECK(Hero(State).hp == iBefore);
		}

		CHECK(Hit_BreakerQ(Peer, Data).phase == "victory" && State.bossCues.empty());
		Peer.Request(C2S_RETURN_TOWN{});
	}

	Server.Stop();
	std::puts("Paradox bosses OK: 10 pattern cues, HP, movement, dodge, twin handoff and cancellation");
}

static void Check_Revive(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	Data["classes"][0]["hp"] = 1;
	Data["monsters"]["warden"]["hp"] = 2000;
	Data["maps"]["vault"]["spawns"] = {{{"kind", "warden"}, {"x", 4}, {"y", 6}}};
	Data["tree"]["base"]["skill"]["range"] = 20;
	const auto File = WriteCatalog(Dir, Data);

	{
		CServer Server(Exe, File);
		CPeer Peer(Server);
		Peer.Create();
		Peer.Denied(C2S_REVIVE{});
		const auto Loading = Peer.Request(Paradox_Enter(2));
		CHECK(Loading.phase == "loading" && Loading.profile.gold == 499);
		CHECK(Peer.Advance(16).phase == "battle");
		Peer.Denied(C2S_REVIVE{});
		const auto Hit = Hit_BreakerQ(Peer, Data);
		CHECK(Hit.enemies.front().hp < Loading.enemies.front().hp);

		for (int i = 0; i < 80 && Peer.latest.phase == "battle"; ++i)
		{
			Peer.Advance(2);
		}

		const auto Lost = Peer.latest;
		CHECK(Lost.phase == "defeat" && Hero(Lost).hp == 0 && Can_Revive(Lost));
		CHECK(Peer.Advance(10).paradox == Lost.paradox);
		const auto Alive = Peer.Request(C2S_REVIVE{});
		CHECK(Alive.phase == "battle" && Hero(Alive).hp == Hero(Alive).maxHp && !Can_Revive(Alive));
		CHECK(Hero(Alive).x == Hero(Lost).x && Hero(Alive).y == Hero(Lost).y && !Alive.destination);
		CHECK(Alive.enemies == Lost.enemies && Alive.paradox == Lost.paradox && Alive.profile == Lost.profile);
		CHECK(Alive.cooldowns == Lost.cooldowns && Alive.casts.empty() && Alive.bossCues.empty());
		Peer.Denied(C2S_REVIVE{});
		CHECK(Peer.Advance(2).paradox->ticksLeft == Alive.paradox->ticksLeft - 2);
		Server.Stop();
	}

	{
		CServer Server(Exe, File);
		auto Peers = Town(Server);
		Match(Peers);
		Server.Step(16);
		for (auto& Peer : Peers)
		{
			Peer->Sync();
		}

		const auto Fallen = Peers.front()->latest;
		CHECK(Fallen.phase == "battle" && Can_Revive(Fallen));
		CHECK(!Can_Revive(Peers.back()->latest));
		const auto Alive = Peers.front()->Request(C2S_REVIVE{});
		CHECK(Hero(Alive).hp == Hero(Alive).maxHp && Alive.party == 4);
		for (size_t i = 1; i < Peers.size(); ++i)
		{
			const auto Update = Peers[i]->Expect<S2C_STATE>();
			CHECK(Update.players == Alive.players && Update.phase == "battle");
		}
		Server.Stop();
	}
	std::puts("revive OK: defeat, in-place, progress, duplicate and four-player snapshots");
}

int Run_Party(const fs::path& exe, const fs::path& file)
{
	Check_Revive(exe, Catalog(file));
	Check_Paradox(exe, Catalog(file));
	Check_ParadoxRoute(exe, Catalog(file));
	Check_Vanitas(exe, file);
	Check_ParadoxBosses(exe, Catalog(file));
	Check_Victory(exe, file);
	Check_RewardRetry(exe, Catalog(file));
	Check_Leave(exe, file);
	std::puts(
		"party OK: four clients, queue/cancel, no AI replacement, raid victory, loot ownership and durable rewards");

	return 0;
}

NS_END
