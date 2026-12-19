#include "ServerData.h"
#include "HarborAreas.h"

NS_BEGIN(Harness)

static void Check_HarborCatalog(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	auto& Rows = Data["harborPatterns"] = json::array();
	for (const auto& Pattern : HarborPatterns)
	{
		Rows.push_back({{"id", Pattern.id}, {"start", Pattern.start}, {"windup", Pattern.windup},
			{"tail", Pattern.tail}, {"damage", Pattern.damage}, {"radius", Pattern.radius}});
	}

	// 연쇄의 마지막 원이 다음 전조를 가리거나 같은 ID를 두 번 지정하면 접속을 열기 전에 거절한다.
	Rows[3]["start"] = 300;
	CServer Overlap(Exe, WriteCatalog(Dir, Data), L":memory:", true, "harborPatterns");
	Rows[3]["start"] = HarborPatterns[3].start;
	Rows[1]["id"] = HarborPatterns[0].id;
	CServer Duplicate(Exe, WriteCatalog(Dir, Data), L":memory:", true, "harborPatterns[1].id");
	Rows[1]["id"] = HarborPatterns[1].id;
	Rows[0]["radius"] = 8.01;
	CServer Radius(Exe, WriteCatalog(Dir, Data), L":memory:", true, "harborPatterns[0].radius");

	// 파일의 행 순서와 관계없이 편집한 시각·피해·반경을 실제 판정에도 사용한다.
	Rows[0] = {{"id", HarborPatterns[0].id}, {"start", 8}, {"windup", 16},
		{"tail", 8}, {"damage", 37}, {"radius", 0.75}};
	std::swap(Rows[0], Rows[10]);
	Data["classes"][0]["hp"] = 45;
	CServer Server(Exe, WriteCatalog(Dir, Data));
	CPeer Peer(Server);
	Peer.Create();
	const auto Start = Peer.Enter(ROOM_MODE::HARBOR);
	const auto Warning = Peer.Advance(8);
	const auto& First = Warning.bossCues.at(0);
	CHECK(First.startTick == Start.tick + 7 && First.hitTick == First.startTick + 16);
	CHECK(First.endTick == First.hitTick + 8 && First.radius == 0.75);
	CHECK(Hero(Peer.Advance(16)).hp == Hero(Start).hp - 37);
	CHECK(Peer.Advance(8).bossCues.empty());
	Peer.Advance(70);
	const auto Defeat = Peer.Advance(70);
	CHECK(Defeat.phase == "defeat" && Defeat.bossCues.empty() && Defeat.drops.empty() && Harbor_Gate(Defeat) == 1);
	Peer.Denied(C2S_NEXT_STAGE{});
	CHECK(Can_Revive(Defeat));
	const auto Revived = Peer.Request(C2S_REVIVE{});
	CHECK(Revived.phase == "battle" && Harbor_Gate(Revived) == 1 && Hero(Revived).hp == Hero(Start).hp);
	CHECK(!Can_Revive(Revived) && Revived.bossCues.empty());
	Peer.Denied(C2S_REVIVE{});
	CHECK(Peer.Request(C2S_RETURN_TOWN{}).phase == "town");

	// 반경 0.75인 가로띠 위에서 y=7의 두 위치는 모두 같은 칸으로 반올림된다.
	// 6 + 5/6은 안전하고 6 + 4/6은 피격되어야 한다.
	std::uint32_t iSequence{};
	for (int iTap : {1, 2})
	{
		Peer.Enter(ROOM_MODE::HARBOR);
		Peer.Request(C2S_WALK{3, 7});
		Peer.Advance(8);
		for (int i = 0; i < iTap; ++i)
		{
			Tap_Move(Server, Peer, iSequence, 0, -1);
			Peer.Advance(2);
		}
		const auto Result = Peer.Advance(16 - 2 * iTap);
		CHECK(Hero(Result).y == 7 && Hero(Result).offsetY < 0.);
		CHECK(Hero(Result).hp == Hero(Start).hp - (iTap == 1 ? 0 : 37));
		CHECK(Peer.Request(C2S_RETURN_TOWN{}).phase == "town");
	}
	Server.Stop();
}

// 각 방에 처음 들어온 때를 기준으로 진행한다. 일반 송신 표본은 두 틱마다 오므로 홀수 나이에 읽는다.
static void Check_HarborBattle(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	Data.erase("harborPatterns");
	Data["classes"][0]["hp"] = 2000;
	Data["classes"][0]["skills"][0]["damage"] = 50000;
	Data["classes"][0]["skills"][0]["range"] = 26;
	CServer Server(Exe, WriteCatalog(Dir, Data));
	CPeer Peer(Server);
	CHECK(!Harbor_Gate(Peer.Create()));
	const auto& State = Peer.latest;
	Peer.Request(C2S_ENTER{ROOM_MODE::HARBOR});
	CHECK(State.phase == "loading" && Harbor_Gate(State) == 1 && !State.paradox && !State.venus.gate);
	CHECK(State.enemies.at(0).id == "rubra" && State.enemies[0].kind == "warden" && State.enemies[0].x == 16);
	Peer.Denied(C2S_NEXT_STAGE{});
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
	const auto Check_Cues = [&](size_t iPattern, size_t iCount)
	{
		const auto& Pattern = HarborPatterns[iPattern];
		CHECK(State.bossAction == "cast" && State.bossCues.size() == iCount);
		for (const auto& Cue : State.bossCues)
		{
			CHECK(Cue.patternId == Pattern.id && Cue.sequenceId == Pattern.id && Cue.stage == "telegraph");
			CHECK(Cue.startTick <= State.tick && State.tick < Cue.hitTick && Cue.radius == Pattern.radius);
			CHECK(Cue.hitTick - Cue.startTick == static_cast<uint64_t>(Pattern.windup));
			CHECK(Cue.endTick - Cue.hitTick == static_cast<uint64_t>(Pattern.tail));
		}
	};

	At(39);
	CHECK(State.bossCues.empty() && State.bossAction == "walk" && State.enemies.at(0).x < 16);
	At(41);
	Check_Cues(0, 3);
	const auto strFirst = State.bossCues[0].occurrenceId;
	const auto iFullHP = Hero(State).hp;
	At(75);
	CHECK(Hero(State).hp == iFullHP);
	At(77);
	CHECK(State.bossAction == "strike" && Hero(State).hp == iFullHP - 16);
	At(93);
	CHECK(State.bossCues.empty() && Hero(State).hp == iFullHP - 16);
	At(133);
	Check_Cues(1, 1);
	Peer.Request(C2S_WALK{3, 9});
	At(173);
	CHECK(State.bossCues.at(0).y == 6 && Hero(State).y == 9 && Hero(State).hp == iFullHP - 16);

	At(219);
	Check_Cues(2, 1);
	At(261);
	CHECK(State.bossCues.size() == 2 && State.bossCues[0].stage == "impact" && State.bossCues[1].stage == "telegraph");
	CHECK(Hero(State).hp == iFullHP - 36);
	Peer.Request(C2S_WALK{22, 9});
	At(297);
	CHECK(State.bossCues.at(0).circleIndex == 1 && Hero(State).hp == iFullHP - 56);
	At(349);
	Check_Cues(3, 2);
	const auto iTetherHP = Hero(State).hp;
	At(401);
	CHECK(Hero(State).hp == iTetherHP - 18);
	At(451);
	Check_Cues(4, 1);
	At(475);
	Check_Cues(4, 9);
	CHECK(State.bossCues.back().hitTick - State.bossCues.front().hitTick == 24);
	At(531);
	CHECK(State.bossCues.empty() && Hero(State).hp == iTetherHP - 34);
	At(573);
	Check_Cues(5, 1);
	const auto Landing = State.bossCues.front();
	Peer.Request(C2S_WALK{4, 9});
	At(643);
	CHECK(State.enemies.front().x == Landing.x && State.enemies.front().y == Landing.y);
	CHECK(Hero(State).hp == iTetherHP - 34);
	At(761);
	Check_Cues(0, 3);
	CHECK(strFirst != State.bossCues.front().occurrenceId);
	Peer.Attack(0);
	At(763);
	CHECK(State.phase == "roomClear" && Harbor_Gate(State) == 1 && State.enemies.empty());
	CHECK(State.drops.empty() && State.bossCues.empty() && State.clearWeapon.empty());
	Peer.Request(C2S_NEXT_STAGE{});
	CHECK(State.phase == "loading" && Harbor_Gate(State) == 2 && State.enemies.at(0).id == "selgeiper");
	CHECK(State.bossCues.empty() && State.casts.empty() && Hero(State).hp == iFullHP);
	Peer.Denied(C2S_NEXT_STAGE{});
	Peer.Advance(16);
	iAge = 1;
	At(41);
	Check_Cues(6, 3);
	At(89);
	CHECK(Hero(State).hp == iFullHP - 18);
	At(161);
	Check_Cues(7, 4);
	Peer.Request(C2S_WALK{5, 3});
	At(213);
	CHECK(Hero(State).hp == iFullHP - 38);
	At(271);
	Check_Cues(8, 7);
	At(313);
	CHECK(Hero(State).hp == iFullHP - 58);
	At(367);
	Check_Cues(9, 1);
	At(445);
	CHECK(Hero(State).hp == iFullHP - 80);
	Peer.Request(C2S_WALK{7, 3});
	At(495);
	Check_Cues(10, 4);
	At(539);
	CHECK(Hero(State).hp == iFullHP - 98);
	Peer.Denied(C2S_WALK{9, 6});
	Peer.Attack(0);
	At(559);
	CHECK(State.phase == "battle" && State.casts.empty() && Hero(State).x == 7);
	Peer.Request(C2S_WALK{9, 6});
	At(589);
	Check_Cues(11, 2);
	CHECK(State.bossCues[0].x == 5 && State.bossCues[0].y == 3 && State.bossCues[1].y == 6);
	Peer.Request(C2S_WALK{9, 10});
	At(651);
	CHECK(Hero(State).hp == iFullHP - 98 && State.bossAction == "strike");
	Peer.Attack(0);
	At(653);
	CHECK(State.phase == "victory" && Harbor_Gate(State) == 2 && State.drops.size() == 1);
	CHECK(State.bossCues.empty() && State.clearWeapon.empty() && !State.venus.rewarded);
	// 최종 전리품은 클릭 전까지 바닥에 남고, 획득 성공 뒤 같은 ID를 다시 보낼 수 없다.
	const auto Drop = State.drops.front();
	const auto& Boss = Data.at("monsters").at("warden");
	CHECK(Drop.item == Boss.at("drop").get<std::string>() && Drop.qty == 1 && Drop.gold == Boss.at("reward").get<uint64_t>());
	const auto Before = State.profile;
	Peer.Request(C2S_PICKUP{Drop.id});
	CHECK(State.drops.empty() && State.profile.gold == Before.gold + Drop.gold);
	CHECK(Count(State.profile, Drop.item) == Count(Before, Drop.item) + Drop.qty);
	Peer.Denied(C2S_PICKUP{Drop.id});
	Peer.Denied(C2S_NEXT_STAGE{});
	CHECK(!Harbor_Gate(Peer.Request(C2S_RETURN_TOWN{})));
	CHECK(Harbor_Gate(Peer.Request(C2S_ENTER{ROOM_MODE::HARBOR})) == 1);
	Server.Stop();
}

// 같은 갑판의 실플레이어만 한 방으로 옮긴다. 전조는 같아도 맞은 사람과 각자 줍는 보상은 다를 수 있다.
static void Check_HarborParty(const fs::path& Exe, json Data)
{
	using Action = VENUS_ACTION;
	CTempDirectory Dir;
	Data.erase("harborPatterns");
	Data["classes"][0]["hp"] = 2000;
	Data["classes"][0]["skills"][0]["damage"] = 50000;
	Data["classes"][0]["skills"][0]["range"] = 26;
	CServer Server(Exe, WriteCatalog(Dir, Data));
	CPeer Leader(Server), Member(Server), Other(Server);
	Leader.Create("p1");
	Member.Create("p2");
	Other.Create("p3", 0, 0, "다른서버", "siroco");
	Leader.Sync();
	Member.Sync();

	const C2S_VENUS Deck{Action::HARBOR_TRAVEL};
	const C2S_VENUS Start{Action::START, {}, 1};
	const C2S_VENUS Invite{Action::INVITE, "p2"};
	CHECK(Leader.Request(Deck).venus.harborLobby && !Leader.latest.venus.lobby);
	CHECK(Leader.latest.phase == "town" && Leader.latest.players.size() == 1 && Leader.latest.map == "dock");
	CHECK(Other.Request(Deck).players.size() == 1);
	CHECK(Leader.Request(C2S_VENUS{Action::CREATE}).venus.leader == "p1");
	Leader.Denied(C2S_VENUS{Action::INVITE, "p3"});
	Leader.Denied(Invite);
	CHECK(Member.Request(C2S_VENUS{Action::TRAVEL}).venus.lobby);
	Leader.Denied(Invite);
	CHECK(!Member.Request(C2S_VENUS{Action::RETURN}).venus.lobby);
	CHECK(Member.Request(C2S_CHANGE_CHANNEL{8}).channel == 8);
	CHECK(Member.Request(Deck).players.size() == 1);
	Leader.Denied(Invite);
	CHECK(Member.Request(C2S_CHANGE_CHANNEL{7}).players.size() == 2 && Member.latest.venus.harborLobby);
	Member.Denied(C2S_WALK{9, 5});
	Member.Request(C2S_WALK{11, 8});
	Member.Advance(24);
	Leader.Sync();
	CHECK(Hero(Member.latest).x == 11 && Actor(Leader.latest.players, "p2").x == 11);
	Leader.Request(Invite);
	Member.Sync();
	CHECK(Member.latest.venus.inviteFrom == "p1");
	Member.Denied(Start);
	CHECK(Member.Request(C2S_VENUS{Action::ACCEPT}).venus.leader == "p1");
	Leader.Sync();
	CHECK(Leader.latest.party == 2 && Leader.latest.venus.members == Member.latest.venus.members);
	Member.Denied(C2S_CHANGE_CHANNEL{8});
	Member.Denied(Start);
	Member.Denied(C2S_ENTER{ROOM_MODE::HARBOR});
	Leader.Denied(C2S_VENUS{Action::START, {}, 2});
	CHECK(Leader.Request(Start).phase == "loading");
	Member.Sync();
	CHECK(Member.latest.phase == "loading" && Member.latest.venus.leader == "p1");
	CHECK(Member.latest.players.size() == 2 && Harbor_Gate(Member.latest) == 1);

	const auto Advance = [&](unsigned iTicks)
	{
		while (iTicks)
		{
			const auto iStep = std::min(iTicks, 32u);
			Server.Step(iStep);
			Leader.Sync();
			Member.Sync();
			iTicks -= iStep;
		}
		CHECK(Leader.latest.tick == Member.latest.tick);
		CHECK(Leader.latest.bossCues == Member.latest.bossCues);
	};

	Advance(16);
	Member.Request(C2S_WALK{3, 10});
	Advance(40);
	CHECK(Leader.latest.bossCues.size() == 3 && Hero(Member.latest).y == 10);
	Advance(36);
	// 두 사람이 다른 줄에 있어도 같은 시전으로 각각 정확히 한 번만 피격된다.
	CHECK(Hero(Leader.latest).hp == Hero(Leader.latest).maxHp - 16);
	CHECK(Hero(Member.latest).hp == Hero(Member.latest).maxHp - 16);
	Leader.Attack(0);
	Advance(2);
	CHECK(Leader.latest.phase == "roomClear" && Member.latest.phase == "roomClear");
	Member.Denied(C2S_NEXT_STAGE{});
	CHECK(Leader.Request(C2S_NEXT_STAGE{}).phase == "loading");
	Member.Sync();
	CHECK(Member.latest.phase == "loading" && Harbor_Gate(Member.latest) == 2);

	Advance(16);
	Member.Request(C2S_WALK{7, 3});
	Advance(538);
	CHECK(Member.latest.bossCues.at(0).patternId == "harbor.selgeiper.cage");
	Member.Denied(C2S_WALK{9, 6});
	Leader.Request(C2S_WALK{4, 6});
	Advance(20);
	CHECK(Hero(Leader.latest).x == 4 && Hero(Member.latest).x == 7);
	Leader.Attack(0);
	Advance(2);
	CHECK(Leader.latest.phase == "victory" && Member.latest.phase == "victory");
	CHECK(Leader.latest.drops.size() == 1 && Member.latest.drops.size() == 1);
	const auto FirstDrop = Leader.latest.drops.front();
	const auto SecondDrop = Member.latest.drops.front();
	CHECK(FirstDrop.id != SecondDrop.id);
	Member.Denied(C2S_PICKUP{FirstDrop.id});
	CHECK(Leader.Request(C2S_PICKUP{FirstDrop.id}).drops.empty());
	CHECK(Member.Request(C2S_PICKUP{SecondDrop.id}).drops.empty());
	CHECK(Leader.Request(C2S_RETURN_TOWN{}).venus.harborLobby);
	CHECK(Member.Request(C2S_RETURN_TOWN{}).venus.harborLobby && Member.latest.players.size() == 2);
	CHECK(Member.latest.venus.members.empty() && Member.latest.venus.inviteFrom.empty());
	CHECK(Member.Request(Start).party == 1 && Harbor_Gate(Member.latest) == 1);
	CHECK(Member.Request(C2S_RETURN_TOWN{}).venus.harborLobby);
	CHECK(!Member.Request(C2S_VENUS{Action::RETURN}).venus.harborLobby);
	Server.Stop();
}

static void Check_HarborLeader(const fs::path& Exe, const fs::path& File)
{
	using Action = VENUS_ACTION;
	CServer Server(Exe, File);
	CPeer Leader(Server), Second(Server), Third(Server), Fourth(Server);
	int iAccount{};
	for (auto* pPeer : {&Leader, &Second, &Third, &Fourth})
	{
		pPeer->Create("p" + std::to_string(++iAccount));
		CHECK(pPeer->Request(C2S_VENUS{Action::HARBOR_TRAVEL}).venus.harborLobby);
	}

	Leader.Sync();
	Leader.Request(C2S_VENUS{Action::CREATE});
	for (auto* pMember : {&Second, &Third, &Fourth})
	{
		Leader.Request(C2S_VENUS{Action::INVITE, pMember->latest.me});
		pMember->Sync();
		pMember->Request(C2S_VENUS{Action::ACCEPT});
		Leader.Sync();
	}

	CHECK(Leader.Request(C2S_VENUS{Action::START, {}, 1}).party == 4);
	CHECK(Leader.Request(C2S_RETURN_TOWN{}).venus.harborLobby);
	const auto Remaining = Second.Advance(16);
	CHECK(Remaining.venus.leader == "p2" && Remaining.party == 3 && Remaining.players.size() == 3);
	CHECK(Remaining.map == "harbor" && Remaining.phase == "battle");
	Server.Stop();
}

int Run_Harbor(const fs::path& Exe, const fs::path& File)
{
	const auto Data = Catalog(File);
	Check_HarborCatalog(Exe, Data);
	Check_HarborBattle(Exe, Data);
	Check_HarborParty(Exe, Data);
	Check_HarborLeader(Exe, File);
	std::puts("Harbor OK: channel deck, party of four, leader handoff, two gates, twelve patterns, individual hits, cage, loot and overrides");
	return 0;
}

NS_END
