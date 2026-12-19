#include "ServerFixture.h"
#include "GameRoom.h"
#include "PlayerStore.h"
#include "World.h"
#include "../../Test_Defines.h"

NS_BEGIN(Harness)

// 서버와 클라이언트가 같은 함수를 호출해도 잘못된 옵션이 함께 통과하지 않도록 기준값을 직접 비교한다.
static void Check_EpicStats()
{
	const auto& Items = Epic_Items();
	const auto& Necklace = Items.at(6);
	CHECK(Items.size() == 11 && ALL_EPICS == 2047);
	CHECK(std::wstring_view(Necklace.slot) == L"목걸이" && Necklace.quality == 28);
	CHECK(Necklace.fame == 1300 && Necklace.bonusFame == 196 && Necklace.points == 215);
	CHECK(Necklace.strength == 86 && Necklace.magicDefense == 10155);
	CHECK(Necklace.attackIncrease == 318900 && Necklace.finalDamage == 4570);
	CHECK(Necklace.element == 40 && Necklace.enchant == 35);

	auto Base = Base_Stats(0);
	const auto Full = Calculate_Stats(Base, 0, 100, 100);
	CHECK(Full.epicMask == ALL_EPICS && Full[STAT::SCORE] == 1047);
	CHECK(Full[STAT::SET_POINTS] == 2365 && Full[STAT::FAME] == 14496);
	CHECK(Full[STAT::STRENGTH] == 4334 && Full[STAT::PHYSICAL_ATTACK] == 2931);
	CHECK(Full[STAT::MAX_HP] == 171534 && Full[STAT::HP] == 171534);
	CHECK(Full[STAT::ATTACK_INCREASE] == 5775950 && Full[STAT::FINAL_DAMAGE] == 146164580);

	const auto Half = Calculate_Stats(Base, 17, 1, 2);
	CHECK(Half[STAT::HP] == 85767 && Half[STAT::SCORE] == 1064 && Half[STAT::PHYSICAL_ATTACK] == 2948);

	Base.epicMask = ALL_EPICS ^ (1u << 6);

	const auto Without = Calculate_Stats(Base, 0, 100, 100);
	CHECK(Without[STAT::FAME] == 13000 && Without[STAT::SET_POINTS] == 2150);
	CHECK(Without[STAT::STRENGTH] == 4248 && Without[STAT::MAGIC_DEFENSE] == 31567);
	CHECK(Without[STAT::FIRE] == 163 && Without[STAT::DARK] == 160);
	CHECK(Without[STAT::ATTACK_INCREASE] == 5457050 && Without[STAT::FINAL_DAMAGE] == 100315724);

	// 비어 있는 세트부터 전 부위까지 검사한다. 무기 공격력과 목걸이의 추가 명성은 각각 한 번만 더한다.
	for (uint16_t iMask = 0; iMask <= ALL_EPICS; ++iMask)
	{
		Base.epicMask = iMask;

		const int iCount = std::popcount(iMask);
		const auto Stats = Calculate_Stats(Base, 17, 1, 1);
		CHECK(Stats.epicMask == iMask && Stats[STAT::SET_POINTS] == 215 * iCount);
		CHECK(Stats[STAT::FAME] == 1300 * iCount + ((iMask & (1u << 6)) ? 196 : 0));
		CHECK(Stats[STAT::SCORE] == 112 + 85 * iCount + 17);
		CHECK(Stats[STAT::PHYSICAL_ATTACK] == 2948);
		CHECK(Stats[STAT::MAX_HP] == ((iMask & 1) ? 171534 : 149160));
		CHECK(Stats[STAT::HP] == Stats[STAT::MAX_HP]);
	}

	Base.epicMask = 0xffff;
	CHECK(Calculate_Stats(Base, 0, 1, 1) == Full);

	// 공격력을 고정하고 레벨만 바꾸거나 한 항목씩 바꿔, 상쇄 또는 중복 합산을 검출한다.
	CHECK(Pve_Damage(Full, 0, "", 1000) == 1000);
	CHECK(Pve_Damage(Full, 0, "jade_anchor", 1000) == 1104);
	CHECK(Pve_Damage(Full, 0, "tide_anchor", 1000) == 1114);
	CHECK(Pve_Damage(Half, 0, "tide_anchor", 1000) == 1131);
	for (const auto Key : {STAT::STRENGTH, STAT::PHYSICAL_ATTACK, STAT::PHYSICAL_CRITICAL,
		STAT::ATTACK_INCREASE, STAT::ATTACK_AMPLIFY, STAT::FIRE_DAMAGE, STAT::FINAL_DAMAGE})
	{
		auto Changed = Full;
		Changed[Key] /= 2;
		CHECK(Pve_Damage(Changed, 0, "anchor", 1000) < 1000);
	}
	CHECK(Pve_Damage(Full, 0, "tide_anchor", INT32_MAX) == INT32_MAX);
}

// 브레이커의 씨 베인은 경과 87틱에 한 번 적중한다. 스킬 표의 수치와 표적의 실제 HP를 구분한다.
static void Check_PracticeDamage(CPeer& Player, bool bNecklace)
{
	const int iBase = Player.latest.skills.at(2).damage + 3;
	// 기준값은 실서버 함수로 재계산하지 않는다. 목걸이를 빼면 힘 86, 속성 75와 두 피해 배율이 빠진다.
	const double dRatio = (4498. / 4584.) * (17835. / 21210.) *
		((10000. + 5457050. * 1.43) / (10000. + 5775950. * 1.43)) * (100325724. / 146174580.);
	const int iExpected = bNecklace ? iBase : static_cast<int>(std::round(iBase * dRatio));

	Player.Attack(2);

	const auto Before = Player.Advance(87);
	const auto& Target = Before.casts.at(0).targetId;
	CHECK(!Target.empty() && Actor(Before.enemies, Target).hp == 1000);
	const auto After = Player.Advance(2);
	CHECK(Actor(After.enemies, Target).hp == 1000 - iExpected);
	CHECK(After.hits.size() == 1);
	const auto& Hit = After.hits.front();
	CHECK(Hit.id && Hit.source == After.me && Hit.target == Target && Hit.damage == iExpected);
	CHECK(Hit.combo == 1 && Hit.tick <= After.tick);
	CHECK(Pve_CombatValue(Hit.damage) == Pve_CombatValue(1000) - Pve_CombatValue(Actor(After.enemies, Target).hp));
}

static void Check_Channel(CServer& Server, CPeer& First, CPeer& Second)
{
	CHECK(First.latest.channel == 7 && Second.latest.channel == 7);
	CHECK(First.Request(C2S_CHANGE_CHANNEL{8}).players.size() == 1);
	Second.Advance(2);
	First.Sync();
	CHECK(First.latest.channel == 8 && Second.latest.channel == 7 && Second.latest.players.size() == 1);

	const C2S_TRADE Invite{TRADE_ACTION::INVITE, 0, Second.latest.profile.name};
	First.Denied(Invite);

	CHECK(Second.Request(C2S_CHANGE_CHANNEL{8}).players.size() == 2);
	Server.Step(2);
	First.Sync();
	Second.Sync();
	CHECK(First.latest.players.size() == 2 && Second.latest.channel == 8);

	const auto Message = First.Request<S2C_CHAT>(C2S_CHAT{"봄"});
	CHECK(Message.sender == "하늘" && Message.text == "봄" && Second.Expect<S2C_CHAT>() == Message);

	const auto Reply = Second.Request<S2C_CHAT>(C2S_CHAT{"꽃"});
	CHECK(Reply.sender == "나래" && Reply.text == "꽃" && First.Expect<S2C_CHAT>() == Reply);

	// 요청 직후에는 기존 좌표와 목적지가 보인다. 양쪽에 다음 이동 주기가 지나면 확정 좌표만 남는다.
	const auto A = First.Request(C2S_WALK{14, 8});
	const auto B = Second.Request(C2S_WALK{12, 8});
	CHECK(Hero(A).x == 13 && A.destination && A.destination->x == 14);
	CHECK(Hero(B).x == 11 && B.destination && B.destination->x == 12);
	Server.Step(4);
	First.Sync();
	Second.Sync();
	CHECK(First.latest.tick == Second.latest.tick);

	for (const auto* State : {&First.latest, &Second.latest})
	{
		const auto& Knight = Actor(State->players, "p1");
		const auto& Ghost = Actor(State->players, "p2");
		CHECK(!State->destination && State->channel == 8 && State->players.size() == 2);
		CHECK(Knight.slot == 0 && Knight.x == 14 && Knight.y == 8);
		CHECK(Ghost.slot == 2 && Ghost.x == 12 && Ghost.y == 8);
	}

	const auto Waiting = First.Request<S2C_TRADE>(Invite);
	CHECK(Second.Expect<S2C_TRADE>().state == TRADE_STATE::INCOMING);

	const auto Open = Second.Request<S2C_TRADE>(C2S_TRADE{TRADE_ACTION::ACCEPT, Waiting.revision});
	CHECK(Open.state == TRADE_STATE::OPEN && First.Expect<S2C_TRADE>().state == TRADE_STATE::OPEN);
	First.Denied(C2S_CHANGE_CHANNEL{1});
	First.Denied(C2S_EQUIP{"dragon:6"});
	First.Denied(C2S_EQUIP{UNEQUIP_WEAPON + First.latest.profile.weapon});
	First.Send(C2S_TRADE{TRADE_ACTION::CANCEL, Open.revision});
	CHECK(First.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
	CHECK(Second.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
	CHECK(First.Enter(ROOM_MODE::PRACTICE).channel == 8);
	First.Denied(C2S_CHANGE_CHANNEL{1});
	First.Denied(C2S_EQUIP{"dragon:6"});
	First.Denied(C2S_EQUIP{UNEQUIP_WEAPON + First.latest.profile.weapon});
	Check_PracticeDamage(First, true);
	CHECK(First.Request(C2S_RETURN_TOWN{}).channel == 8);
	CHECK(First.latest.players.size() == 2 && First.latest.stats.epicMask == ALL_EPICS);
}

// 같은 월드와 같은 로그인 절차로 비교한다. 파일 DB도 새 임시 디렉터리에 만들고 실제 저장본은 열지 않는다.
static void Check_PracticeAccess(const Server::GAME_CATALOG& Catalog, const fs::path& Database, bool bAllowed)
{
	Server::CPlayerStore Store(Database, Catalog);
	CHECK(Store.Create("p1/0", "연습", "base", 0));

	std::vector<TCP_MESSAGE> Replies;
	Server::Session Player(Replies);
	Server::CWorld World(Catalog, Store);
	World.Handle(Player, C2S_HELLO{PROTOCOL_VERSION});
	World.Handle(Player, C2S_LOGIN{"p1", "cain", 0});
	CHECK(!Player.closing && !Replies.empty() && Player.room && Player.room->map == "dock");

	const auto Before = Store.Load(Player.owner);
	CHECK(Store.Grant_PracticeCurrency(Player.owner, 100, 50) == bAllowed);

	const auto After = Store.Load(Player.owner);
	CHECK(After.at("gold") == Before.at("gold").get<int64_t>() + (bAllowed ? 100 : 0));
	CHECK(After.at("sera") == Before.at("sera").get<int64_t>() + (bAllowed ? 50 : 0));

	World.Enter_PracticeStage(Player, "vault");
	CHECK(Player.room && Player.room->map == (bAllowed ? "vault" : "dock"));
	Player.room->Set_PracticePattern(20);
	CHECK(Player.room->Is_PracticePatternPlaying() == bAllowed);
	CHECK(Player.room->phase == (bAllowed ? "battle" : "town"));
	World.Disconnect(Player);
}

// 실제 상자 주문과 장착 요청을 보낸 뒤 서버가 차감한 샌드백 HP를 비교한다.
static void Check_WeaponProgression(
	const fs::path& Exe, const fs::path& File, const Server::GAME_CATALOG& Catalog, uint8_t iJob)
{
	CTempDirectory Dir;
	const auto Path = Dir.path / "weapons.sqlite";
	const std::string Starters[]{"anchor", "blue_beam", "steel_katana"};
	const std::string Legends[]{"jade_anchor", "legend_beam", "legend_katana"};
	const std::string Epics[]{"tide_anchor", "epic_beam", "epic_katana"};

	{
		Server::CPlayerStore Store(Path, Catalog);
		CHECK(Store.Create("p1/0", "성장", "base", iJob));

		std::vector<TCP_MESSAGE> Replies;
		Server::Session Player(Replies);
		Player.owner = "p1/0";
		Player.account = "p1";
		Player.strServerID = "cain";
		Store.Clear_Paradox(Player, 1, "clear.test1");
		Store.Clear_Paradox(Player, 1, "clear.test1");
		CHECK(Store.Collect("p1/0", "clear.test2", VENUS_BOX, 0, "venus_silk"));
		CHECK(!Store.Collect("p1/0", "clear.test2", VENUS_BOX, 0, "venus_silk"));
	}

	CServer Server(Exe, File, Path);
	CPeer Peer(Server);
	const auto Initial = Peer.Login("p1");
	CHECK(Initial.profile.weapon == Starters[iJob] && Hero(Initial).weapon == Starters[iJob]);
	CHECK(Count(Initial.profile, "potion") == 18 && Count(Initial.profile, Starters[iJob]) == 1);
	CHECK(Count(Initial.profile, PARADOX_BOX) == 1 && Count(Initial.profile, VENUS_BOX) == 1);

	const auto Open = [&](const char* pBox, const std::string& Weapon, unsigned iID)
	{
		const auto Before = Peer.latest;

		// 상자를 한 개 차감한 다음 무기 추가에서 실패한다. 같은 주문 번호로 다시 열 수 있어야 한다.
		CDatabase Db(Path);
		Db.Exec("CREATE TRIGGER fail_open BEFORE INSERT ON bag BEGIN SELECT RAISE(ABORT,'open'); END;");
		CHECK(!Peer.Request<S2C_RECEIPT>(C2S_BUY{RequestId(iID), pBox}).ok);
		CHECK(Peer.Advance(2).profile == Before.profile);
		Db.Exec("DROP TRIGGER fail_open");

		for (unsigned i = 0; i < 3; ++i)
		{
			const auto Receipt = Peer.Request<S2C_RECEIPT>(C2S_BUY{RequestId(iID + (i == 2)), pBox});
			CHECK(Receipt.ok == (i != 2));

			const auto State = Peer.Expect<S2C_STATE>();
			CHECK(Count(State.profile, pBox) == 0 && Count(State.profile, Weapon) == 1);
			CHECK(State.profile.weapon == Before.profile.weapon && State.stats == Before.stats);
			CHECK(State.profile.gold == Before.profile.gold && State.profile.sera == Before.profile.sera);
		}
	};
	const auto Measure = [&](const std::string& Weapon, int iPower, int iFame, int iLevel)
	{
		const auto Town = Weapon.empty() ? Peer.latest : Peer.Request(C2S_EQUIP{Weapon});
		CHECK(Town.profile.weapon == Weapon && Hero(Town).weapon == Weapon);
		CHECK(Weapon_Info(Weapon).iLevel == iLevel && Town.stats[STAT::FAME] == iFame);
		CHECK(Town.stats[STAT::SCORE] == 1047 + iPower);

		const auto Expected = Calculate_Stats(Base_Stats(iJob), iPower, 1, 1);

		for (auto Key : {STAT::PHYSICAL_ATTACK, STAT::MAGIC_ATTACK, STAT::INDEPENDENT_ATTACK})
		{
			CHECK(Town.stats[Key] == Expected[Key]);
		}

		const auto Practice = Peer.Enter(ROOM_MODE::PRACTICE);
		CHECK(Practice.stats == Town.stats && Hero(Practice).weapon == Weapon);
		Peer.Attack(2);

		constexpr unsigned CtrlHitTicks[]{87, 106, 61};
		const auto Before = Peer.Advance(CtrlHitTicks[iJob]);
		const auto Target = Before.casts.at(0).targetId;
		const auto After = Peer.Advance(2);
		const auto iDamage = Actor(Before.enemies, Target).hp - Actor(After.enemies, Target).hp;
		const int iSkill = Practice.skills.at(2).damage;
		const int iBonus = iLevel > 1 ? (iSkill * (iLevel - 1) + 500) / 1000 : 0;
		CHECK(iDamage == iSkill + iBonus + iPower);
		CHECK(Pve_Damage(Practice.stats, iJob, Weapon, iSkill) == iDamage);
		CHECK(Peer.Request(C2S_RETURN_TOWN{}).profile.weapon == Weapon);
		std::printf(
			"job=%d item=%s level=%d fame=%d power=%d damage=%d\n",
			iJob,
			Weapon.c_str(),
			iLevel,
			iFame,
			iPower,
			iDamage);

		return iDamage;
	};
	const int iBasic = Measure(Starters[iJob], iJob == 0 ? 3 : 8, 14496, 1);
	Open(PARADOX_BOX, Legends[iJob], 110);

	const int iLegend = Measure(Legends[iJob], 21, 15696, 105);
	Open(VENUS_BOX, Epics[iJob], 120);

	const int iEpic = Measure(Epics[iJob], 26, 16496, 115);
	CHECK(iBasic < iLegend && iLegend < iEpic);

	// 잘못된 종류·이전 무기 ID·중복 해제는 새 장비나 가방에 영향을 주지 않는다.
	const auto Before = Peer.latest;
	const C2S_EQUIP Remove{UNEQUIP_WEAPON + Epics[iJob]};
	Peer.Denied(C2S_EQUIP{UNEQUIP_WEAPON});
	Peer.Denied(C2S_EQUIP{UNEQUIP_WEAPON + std::string("potion")});
	Peer.Denied(C2S_EQUIP{UNEQUIP_WEAPON + Legends[iJob]});
	const auto Empty = Peer.Request(Remove);
	CHECK(Empty.profile.items == Before.profile.items && Empty.profile.gold == Before.profile.gold);
	CHECK(Empty.profile.weapon.empty() && Hero(Empty).weapon == "");
	CHECK(Empty.stats == Calculate_Stats(Base_Stats(iJob), 0, 1, 1));
	Peer.Denied(Remove);
	const int iEmpty = Measure("", 0, 14496, 0);
	CHECK(iEmpty < iBasic);
	Server.Stop();

	CServer Restart(Exe, File, Path);
	CPeer Reload(Restart);
	const auto Saved = Reload.Login("p1");
	CHECK(Saved.profile.weapon.empty() && Hero(Saved).weapon == "" && Saved.stats == Empty.stats);
	CHECK(Count(Saved.profile, Epics[iJob]) == 1);
	CHECK(Reload.Request(C2S_EQUIP{Epics[iJob]}).stats == Before.stats);
	CHECK(Reload.Request(C2S_EQUIP{Starters[iJob]}).stats == Initial.stats);
	Reload.Denied(Remove);
	CHECK(Reload.Advance(2).profile.weapon == Starters[iJob]);
	Restart.Stop();
}

int Run_Character(const fs::path& Exe, const fs::path& File)
{
	Check_EpicStats();

	CTempDirectory Dir;
	const auto Catalog = Server::Load_Catalog(File);

	for (uint8_t iJob = 0; iJob < 3; ++iJob)
	{
		Check_WeaponProgression(Exe, File, Catalog, iJob);
	}

	Check_PracticeAccess(Catalog, ":memory:", true);
	Check_PracticeAccess(Catalog, Dir.path / "practice-access.sqlite", false);
	std::puts("Practice currency, stage and pattern enabled in memory only, file database unchanged");

	const auto Path = Dir.path / "character.sqlite";
	CHARACTER_STATS Saved{};

	{
		CServer Server(Exe, File, Path);
		CPeer First(Server), Second(Server);
		const auto Full = First.Create("p1", 0, 0, "하늘").stats;
		CHECK(Full == Calculate_Stats(Base_Stats(0), 3, 1, 1));
		CHECK(Second.Create("p2", 0, 2, "나래").stats == Calculate_Stats(Base_Stats(2), 8, 1, 1));
		First.Sync();
		Check_Channel(Server, First, Second);
		First.Denied(C2S_EQUIP{"dragon:11"});

		for (size_t i = 0; i < EPIC_COUNT; ++i)
		{
			const C2S_EQUIP Toggle{"dragon:" + std::to_string(i)};
			const auto Changed = First.Request(Toggle).stats;
			CHECK(Changed.epicMask == (ALL_EPICS ^ (1u << i)));
			CHECK(Changed[STAT::FINAL_DAMAGE] < Full[STAT::FINAL_DAMAGE]);
			CHECK(First.Request(Toggle).stats == Full);
		}

		Saved = First.Request(C2S_EQUIP{"dragon:6"}).stats;
		CHECK(Saved.epicMask == 1983 && Saved[STAT::STRENGTH] == 4248);
		Server.Stop();
	}

	{
		// 임시 DB에서만 두 번째 캐릭터의 스탯 행을 제거해 기존 저장본의 최초 로그인을 재현한다.
		CDatabase Db(Path);
		CHECK(Db.Number("SELECT count(*) FROM character_stats") == 2);
		CHECK(Db.Number("SELECT epic_mask FROM character_stats WHERE owner='p1/0'") == 1983);
		CHECK(Db.Number("SELECT epic_mask FROM character_stats WHERE owner='p2/0'") == 2047);
		Db.Exec("DELETE FROM character_stats WHERE owner='p2/0'");
	}

	{
		CServer Server(Exe, File, Path);
		CPeer First(Server), Second(Server);
		CHECK(First.Login("p1").stats == Saved);
		CHECK(Second.Login("p2").stats == Calculate_Stats(Base_Stats(2), 8, 1, 1));
		CHECK(First.latest.channel == 7 && Second.latest.channel == 7);
		CHECK(First.Request(C2S_CHANGE_CHANNEL{1}).channel == 1);
		CHECK(First.Request<S2C_CHAT>(C2S_CHAT{"혼자"}).sender == "하늘");

		// Sync는 예상 밖의 S2C_CHAT이 한 건이라도 섞이면 실패한다.
		Second.Advance(2);
		CHECK(Second.latest.channel == 7 && Second.latest.players.size() == 1 && Second.notices.empty());
		First.Sync();
		CHECK(First.Enter(ROOM_MODE::PRACTICE).stats == Saved);
		Check_PracticeDamage(First, false);
		Server.Stop();
	}

	CDatabase Db(Path);
	CHECK(Db.Number("SELECT count(*) FROM character_stats JOIN character USING(owner)") == 2);
	CHECK(Db.Number("SELECT count(*) FROM pragma_foreign_key_check") == 0);
	std::puts(
		"character OK: 11 epic slots, necklace and damage, restart and legacy login, channels, trade, chat and WALK");

	return 0;
}

NS_END
