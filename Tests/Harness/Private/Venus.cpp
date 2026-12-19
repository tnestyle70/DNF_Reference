#include "ServerData.h"
#include "GameRoom.h"
#include "PlayerStore.h"
#include "VenusAreas.h"
#include "World.h"
#include "../../Test_Defines.h"

NS_BEGIN(Harness)

using Action = VENUS_ACTION;

// 명령 주체가 받은 응답을 먼저 확인한 뒤 다른 쪽의 이전 상태와 알림을 소비한다.
static void Party_Request(CPeer& Sender, CPeer& Other, const C2S_VENUS& Request)
{
	Sender.Request(Request);
	Other.Sync();
}

static void Form_Party(CPeer& Knight, CPeer& Ghost)
{
	Knight.Denied(C2S_VENUS{Action::CREATE});

	const auto Invite = Knight.Request<S2C_TRADE>(C2S_TRADE{TRADE_ACTION::INVITE, 0, Ghost.latest.profile.name});
	CHECK(Ghost.Expect<S2C_TRADE>().state == TRADE_STATE::INCOMING);

	const auto Open = Ghost.Request<S2C_TRADE>(C2S_TRADE{TRADE_ACTION::ACCEPT, Invite.revision});
	CHECK(Knight.Expect<S2C_TRADE>().state == TRADE_STATE::OPEN);
	Knight.Denied(C2S_VENUS{Action::TRAVEL});
	Knight.Send(C2S_TRADE{TRADE_ACTION::CANCEL, Open.revision});
	CHECK(Ghost.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
	CHECK(Knight.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);

	CHECK(Knight.Request(C2S_VENUS{Action::TRAVEL}).venus.lobby);
	CHECK(Knight.latest.map == "dock" && Knight.latest.players.size() == 1);
	CHECK(Knight.Request<S2C_CHAT>(C2S_CHAT{"대기실"}).sender == "하늘");
	Ghost.Sync();
	CHECK(!Ghost.latest.venus.lobby);
	Knight.Denied(C2S_ENTER{ROOM_MODE::MATCH});
	Knight.Denied(C2S_VENUS{Action::START, {}, 1});
	CHECK(Knight.Request(C2S_VENUS{Action::CREATE}).venus.leader == "p1");

	const C2S_VENUS Ask{Action::INVITE, "p2"};
	Knight.Denied(Ask);
	CHECK(Ghost.Request(C2S_CHANGE_CHANNEL{8}).channel == 8);
	CHECK(Ghost.Request(C2S_VENUS{Action::TRAVEL}).players.size() == 1);
	Knight.Denied(Ask);
	CHECK(Ghost.Request(C2S_CHANGE_CHANNEL{7}).players.size() == 2);
	CHECK(Ghost.latest.venus.lobby && Actor(Ghost.latest.players, "p1").slot == 0);

	Party_Request(Knight, Ghost, Ask);
	CHECK(Ghost.latest.venus.inviteFrom == "p1");
	Party_Request(Ghost, Knight, {Action::DECLINE});
	CHECK(Ghost.latest.venus.inviteFrom.empty() && Knight.latest.venus.members.size() == 1);
	Ghost.Denied(C2S_VENUS{Action::ACCEPT});
	Party_Request(Knight, Ghost, Ask);
	Party_Request(Ghost, Knight, {Action::ACCEPT});
	CHECK(Knight.latest.venus.members.size() == 2 && Ghost.latest.venus.leader == "p1");
	Ghost.Denied(C2S_VENUS{Action::START, {}, 1});
	Ghost.Denied(C2S_CHANGE_CHANNEL{8});
	const auto LobbyInvite = Knight.Request<S2C_TRADE>(C2S_TRADE{TRADE_ACTION::INVITE, 0, Ghost.latest.profile.name});
	CHECK(Ghost.Expect<S2C_TRADE>().state == TRADE_STATE::INCOMING);
	const auto LobbyOpen = Ghost.Request<S2C_TRADE>(C2S_TRADE{TRADE_ACTION::ACCEPT, LobbyInvite.revision});
	CHECK(Knight.Expect<S2C_TRADE>().state == TRADE_STATE::OPEN);
	Knight.Denied(C2S_VENUS{Action::START, {}, 1});
	Ghost.Send(C2S_TRADE{TRADE_ACTION::CANCEL, LobbyOpen.revision});
	CHECK(Knight.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
	CHECK(Ghost.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
	Party_Request(Ghost, Knight, {Action::LEAVE});
	CHECK(Ghost.latest.venus.members.empty() && Knight.latest.venus.members.size() == 1);
	Party_Request(Knight, Ghost, Ask);
	Party_Request(Ghost, Knight, {Action::ACCEPT});
	Party_Request(Knight, Ghost, {Action::LEAVE});
	CHECK(Knight.latest.venus.members.empty() && Ghost.latest.venus.members.empty());
	Party_Request(Knight, Ghost, {Action::CREATE});
	Party_Request(Knight, Ghost, Ask);
	Party_Request(Ghost, Knight, {Action::ACCEPT});
	Party_Request(Knight, Ghost, {Action::START, {}, 2});
	CHECK(Knight.latest.phase == "loading" && Ghost.latest.phase == "loading");
}

// 서버의 배치와 쿨다운을 읽어 실제 기술 입력만 보낸다. 적의 체력과 위치는 테스트가 변경하지 않는다.
static void Attack_Boss(CPeer& Peer)
{
	const auto& State = Peer.latest;
	const auto& Me = Hero(State);

	if (Me.hp <= 0 || State.recoveryTicks > 0)
	{
		return;
	}

	const auto& Boss = State.enemies.at(0);
	const double dRange = std::hypot(Boss.x - Me.x, Boss.y - Me.y);
	if (dRange > 3 && !State.destination)
	{
		for (const auto& Cue : State.bossCues)
		{
			if (Cue.effectId == "venus.bind" && Cue.occurrenceId == Me.id && State.tick < Cue.hitTick)
			{
				return;
			}
		}

		Peer.Request(C2S_WALK{Boss.x, Boss.y});
		return;
	}

	// 쿨다운이 끝나도 각성 화면이 남으면 Ctrl 재입력을 피한다. 브레이커만 Alt까지 함께 제한한다.
	const bool bAwakening = std::any_of(State.casts.begin(), State.casts.end(),
		[&Me](const auto& Cast)
		{
			return Cast.id == Me.id && (Cast.skill == 2 || Cast.effectId == "neo");
		});

	// 두 사람이 동시에 긴 각성을 준비하지 않도록 사거리에 들어오는 일반기부터 사용한다.
	for (const auto iSkill : std::array<std::uint8_t, 14>{13, 10, 12, 9, 5, 1, 7, 4, 8, 6, 3, 0, 2, 11})
	{
		if (bAwakening && (iSkill == 2 || (State.job == 0 && iSkill == 11)))
		{
			continue;
		}

		if (iSkill < State.skills.size() && State.skills[iSkill].range >= dRange && !State.cooldowns[iSkill])
		{
			Peer.Attack(iSkill);

			return;
		}
	}
}

// 컷인 뒤부터 센 시간이다. 두 클라이언트 모두 같은 서버 시각을 사용한다.
static void Check_Mechanics(CServer& Server, CPeer& Knight, CPeer& Ghost, int iGate)
{
	unsigned iAge = 1;
	const auto At = [&](unsigned iNext)
	{
		CHECK(iNext > iAge);
		while (iAge < iNext)
		{
			const unsigned iStep = std::min(32u, iNext - iAge);
			Server.Step(iStep);
			iAge += iStep;
			Knight.Sync();
			Ghost.Sync();
		}
		CHECK(Knight.latest.tick == Ghost.latest.tick);
	};

	const auto& First = Knight.latest;
	const auto& Second = Ghost.latest;
	if (iGate == 1)
	{
		At(21);
		CHECK(First.bossCues.size() == 6 && First.bossCues == Second.bossCues);
		CHECK(First.bossCues[0].sequenceId == "venus.1.1.tide");
		CHECK(First.bossCues[2].hitTick == First.bossCues[0].hitTick + 12);
		const int iBefore = Hero(First).hp;
		At(57);
		CHECK(iBefore - Hero(First).hp == 19);
		At(97);
		CHECK(First.bossCues.size() == 1 && First.bossCues.front().sequenceId == "venus.1.1.sink");
		const auto iBossHP = First.enemies.at(0).hp;
		const auto iGhostHP = Hero(Second).hp;
		At(155);
		CHECK(First.enemies.size() == 1 && First.enemies.front().name == "러블리 자일");
		CHECK(First.enemies.front().id == "zile.p1" && Second.enemies.at(0).id == "zile.p2");
		CHECK(First.players.size() == 1 && Second.players.size() == 1 && Hero(First).x == 8 && Hero(First).y == 6);

		// 같은 관문에서 한 명만 자일을 파괴한다. 다른 한 명은 제한 시간이 끝나야 복귀한다.
		for (int i = 0; i < 10 && First.enemies.front().id == "zile.p1"; ++i)
		{
			Knight.Attack(0);
			At(iAge + 4);
		}
		CHECK(First.enemies.front().id == "e1" && First.enemies.front().hp == iBossHP);
		CHECK(First.bossCues.at(0).effectId == "venus.shatter" && First.bossCues[0].endTick - First.bossCues[0].hitTick == 18);
		CHECK(Hero(First).x == 3 && Hero(First).y == 6 && Second.enemies.front().hp == 90);
		At(441);
		CHECK(Second.enemies.front().id == "zile.p2");
		At(443);
		CHECK(Second.enemies.front().id == "e1" && Hero(Second).y == 4 && iGhostHP - Hero(Second).hp == 30);
		CHECK(Second.bossCues.at(0).effectId == "venus.shatter" && First.players.size() == 2);
		At(461);
		CHECK(Second.bossCues.empty() && iGhostHP - Hero(Second).hp == 30);
	}
	else if (iGate == 2)
	{
		CHECK(First.phase == "loading" && Second.phase == "loading");
		Knight.Denied(C2S_ATTACK{0});
		At(57);
		CHECK(First.casts.empty() && First.bossCues.empty() && First.enemies.at(0).hp == First.enemies.at(0).maxHp);
		At(Shared::LUDIS_ENTRY_TICKS - 1);
		CHECK(First.phase == "loading" && Second.phase == "loading");
		At(Shared::LUDIS_ENTRY_TICKS + 1);
		CHECK(First.phase == "battle" && Second.phase == "battle" && First.casts.empty());
		At(87);
		CHECK(First.bossCues.size() == 2 && First.bossCues.at(0).sequenceId == "venus.2.1.tide");
		CHECK(First.bossCues[0].y == 3 && First.bossCues[1].y == 8 && First.enemies.front().x == 2);
		const auto iSafe = Hero(First).hp;
		const auto iBefore = Hero(Second).hp;
		At(131);
		CHECK(First.enemies.front().x == 21 && Hero(First).hp == iSafe && iBefore - Hero(Second).hp == 21);
		At(147);
		CHECK(First.enemies.front().x == 2 && First.enemies.front().y == 8);
		At(159);
		CHECK(First.bossCues.size() == 2 && First.bossCues.at(0).sequenceId == "venus.2.1.sink");
		CHECK(First.bossCues[0].y == 2 && First.bossCues[1].y == 10 && First.warnings.empty());
		At(205);
		CHECK(Hero(First).hp == iSafe && iBefore - Hero(Second).hp == 21 + 28);
	}
	else
	{
		// 두 사람 모두 같은 경계 칸에서 시작한다. 한 명만 키를 살짝 눌러 1/6칸 밖으로 나간다.
		Knight.Request(C2S_WALK{6, 10});
		Ghost.Request(C2S_WALK{6, 10});
		At(103);
		CHECK(First.bossCues.size() == 4 && First.bossCues.front().sequenceId == "venus.3.1.sink");
		CHECK(First.enemies.front().x == 12 && First.enemies.front().y == 4 && First.warnings.empty());
		CHECK(First.bossCues[1].x == 8 && First.bossCues[1].y == 10 && First.bossCues[1].radius == 2);
		const auto iSafe = Hero(First).hp;
		const auto iBefore = Hero(Second).hp;
		std::uint32_t iSequence{};
		Tap_Move(Server, Ghost, iSequence, -1, 0);
		At(177);
		CHECK(Hero(First).x == 6 && Hero(Second).x == 6 && Hero(First).offsetX == 0.);
		CHECK(std::abs(Hero(Second).offsetX + 1. / 6.) < .0001);
		CHECK(First.bossCues.size() == 4 && First.bossCues.front().stage == "telegraph");
		At(179);
		CHECK(First.bossCues.size() == 5 && First.bossCues == Second.bossCues);
		const auto Bind = Second.bossCues.back();
		CHECK(Bind.effectId == "venus.bind" && Bind.occurrenceId == "p2");
		CHECK(Bind.hitTick == Bind.startTick + 64 && Bind.endTick == Bind.hitTick + 14);
		Ghost.Denied(C2S_WALK{8, 10});
		Ghost.Attack(0);
		Knight.Request(C2S_WALK{3, 2});
		At(241);
		CHECK(Hero(Second).x == 6 && Hero(Second).y == 10 && Hero(Second).hp == iBefore && Second.casts.empty());
		CHECK(Hero(First).x == 3 && Hero(First).y == 2);
		At(243);
		CHECK(iBefore - Hero(Second).hp == 40 && Hero(First).hp == iSafe);
		Ghost.Request(C2S_WALK{8, 6});
		At(257);
		CHECK(Hero(Second).y != 10 && iBefore - Hero(Second).hp == 40 && First.bossCues.empty());
		At(273);
		CHECK(First.bossCues.size() == 14 && First.warnings.size() == 14 && First.bossCues == Second.bossCues);
		const auto Origin = First.bossCues.front();
		for (size_t i = 0; i < First.bossCues.size(); ++i)
		{
			const auto& Gem = First.bossCues[i];
			CHECK(Gem.sequenceId == "venus.3.1.tide" && Gem.circleIndex == i && Gem.occurrenceId == Origin.occurrenceId);
			CHECK(Gem.hitTick == Gem.startTick + 38 + (i % 5) * 4);
			CHECK(Gem.x == First.warnings[i].x && Gem.y == First.warnings[i].y);
		}
		At(311);
		CHECK(First.bossCues.at(0).stage == "impact" && First.bossCues.at(1).stage == "telegraph");
		CHECK(iSafe - Hero(First).hp == 21);
		At(335);
		CHECK(First.bossCues.empty() && iSafe - Hero(First).hp == 21);
	}
}

static void Battle(CServer& Server, CPeer& Knight, CPeer& Ghost, const json& Data)
{
	for (int iGate = 1; iGate <= 3; ++iGate)
	{
		Server.Step(16);

		for (auto* pPeer : {&Knight, &Ghost})
		{
			pPeer->Sync();

			const auto& State = pPeer->latest;
			CHECK(State.map == "vault" && State.phase == (iGate == 2 ? "loading" : "battle") && State.party == 2);
			CHECK(State.venus.gate == iGate && State.venus.difficulty == 2 && !State.venus.lobby);
			CHECK(State.venus.leader == "p1" && State.venus.members.size() == 2);
			CHECK(Actor(State.players, "p1").slot == 0 && Actor(State.players, "p2").slot == 2);
			CHECK(State.enemies.at(0).maxHp == 900 + 450 * iGate);
		}

		Check_Mechanics(Server, Knight, Ghost, iGate);

		for (int iTurn = 0; iTurn < 180 && Knight.latest.phase == "battle"; ++iTurn)
		{
			Attack_Boss(Knight);
			Attack_Boss(Ghost);
			Server.Step(4);
			Knight.Sync();
			Ghost.Sync();
		}

		CHECK(Knight.latest.tick == Ghost.latest.tick && Knight.latest.phase == Ghost.latest.phase);

		if (iGate != 3)
		{
			CHECK(Knight.latest.phase == "roomClear" && !Knight.latest.venus.rewarded);
			CHECK(Knight.latest.profile.items.size() == 2 && Ghost.latest.profile.items.size() == 2);
			Ghost.Denied(C2S_NEXT_STAGE{});
			CHECK(Knight.Request(C2S_NEXT_STAGE{}).phase == "loading");
			CHECK(Ghost.Expect<S2C_STATE>().phase == "loading");
		}
	}

	for (auto* pPeer : {&Knight, &Ghost})
	{
		const auto& State = pPeer->latest;
		CHECK(State.phase == "victory" && State.venus.rewarded && State.drops.empty());
		CHECK(Count(State.profile, "venus_silk") == 1 && Count(State.profile, State.clearWeapon) == 1);
		CHECK(State.clearWeapon == VENUS_BOX && Count(State.profile, "potion") == 15);
		CHECK(State.profile.items.size() == 4 && State.profile.weapon == Starter_Weapon(State.job));

		const auto strEpic = Box_Weapon(VENUS_BOX, State.job);
		CHECK(Count(State.profile, strEpic) == 0);
		CHECK(
			std::any_of(
				Data.at("items").begin(),
				Data.at("items").end(),
				[&](const auto& Row)
				{
					return Row.at("id") == strEpic && Row.at("job") == State.job;
				}));
	}
}

// 상자도 주문 번호를 재사용한다. 동일 요청은 성공을 다시 돌려주되 무기 수량은 늘지 않아야 한다.
static void Check_OpenBox(CPeer& Peer, const std::string& strWeapon, unsigned iID)
{
	const auto Before = Peer.latest.profile;
	const auto iCount = Count(Before, strWeapon);
	CHECK(Count(Before, "venus_epic_box") == 1);

	for (unsigned i = 0; i < 3; ++i)
	{
		const auto Order = C2S_BUY{RequestId(iID + (i == 2)), "venus_epic_box"};
		const auto Receipt = Peer.Request<S2C_RECEIPT>(Order);
		CHECK(Receipt.ok == (i != 2) && Receipt.requestId == Order.requestId);

		const auto Profile = Peer.Expect<S2C_STATE>().profile;
		CHECK(Count(Profile, "venus_epic_box") == 0 && Count(Profile, strWeapon) == iCount + 1);
		CHECK(Profile.gold == Before.gold && Profile.sera == Before.sera && Count(Profile, "venus_silk") == 1);
	}
}

static void Check_Persistence(const fs::path& Exe, const fs::path& File)
{
	CTempDirectory Dir;
	const auto DB = Dir.path / "venus.sqlite";
	const auto Data = Catalog(File);

	{
		CServer Server(Exe, File, DB);
		CPeer Knight(Server), Ghost(Server);
		Knight.Create("p1", 0, 0, "하늘");
		Ghost.Create("p2", 1, 2, "나래");
		Knight.Sync();
		Form_Party(Knight, Ghost);
		Battle(Server, Knight, Ghost, Data);
		CHECK(Knight.Advance(20).venus.rewarded);
		Ghost.Sync();
		CHECK(Knight.Request(C2S_RETURN_TOWN{}).venus.lobby);
		CHECK(Ghost.Request(C2S_VENUS{Action::RETURN}).venus.lobby);
		CHECK(Ghost.latest.players.size() == 2 && Ghost.latest.venus.members.empty());
		CHECK(!Knight.Request(C2S_VENUS{Action::RETURN}).venus.lobby);
		Server.Stop();
	}

	{
		CDatabase Saved(DB);
		CHECK(Saved.Number("SELECT COUNT(*) FROM reward WHERE event LIKE 'clear.%'") == 2);
		CHECK(Saved.Number("SELECT COUNT(*) FROM reward WHERE item='venus_silk'") == 2);
		CHECK(Saved.Number("SELECT COUNT(*) FROM bag WHERE item='venus_silk' AND qty=1") == 2);
	}

	CServer Server(Exe, File, DB);
	CPeer First(Server), Second(Server);
	CHECK(Count(First.Login("p1").profile, "venus_silk") == 1);
	CHECK(Count(Second.Login("p2", 1).profile, "venus_silk") == 1);
	CHECK(First.latest.profile.items.size() == 4 && Second.latest.profile.items.size() == 4);
	CHECK(!First.latest.venus.lobby && !Second.latest.venus.rewarded);
	Check_OpenBox(First, "tide_anchor", 500);
	Check_OpenBox(Second, "epic_katana", 510);
	Server.Stop();
}

static void Check_Four(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer Leader(Server), Second(Server), Third(Server), Fourth(Server);
	int iAccount{};

	for (auto* pPeer : {&Leader, &Second, &Third, &Fourth})
	{
		pPeer->Create("p" + std::to_string(++iAccount));
		CHECK(pPeer->Request(C2S_VENUS{Action::TRAVEL}).venus.lobby);
	}

	Leader.Sync();
	CHECK(Leader.Request(C2S_VENUS{Action::CREATE}).venus.leader == "p1");

	for (auto* pMember : {&Second, &Third, &Fourth})
	{
		Party_Request(Leader, *pMember, {Action::INVITE, pMember->latest.me});
		CHECK(pMember->latest.venus.inviteFrom == "p1");
		Party_Request(*pMember, Leader, {Action::ACCEPT});
	}

	CHECK(Leader.latest.venus.members.size() == 4);

	const auto Start = Leader.Request(C2S_VENUS{Action::START, {}, 1});
	CHECK(Start.venus.gate == 1 && Start.venus.difficulty == 1 && Start.enemies.at(0).maxHp == 1800);
	CHECK(Leader.Request(C2S_RETURN_TOWN{}).venus.lobby);

	// 출발 후 이탈한 사람의 자리를 봇으로 대체하거나 보스 체력을 다시 계산하지 않는다.
	const auto Remain = Second.Advance(16);
	CHECK(Remain.venus.leader == "p2" && Remain.venus.members.size() == 3 && Remain.players.size() == 3);
	CHECK(Remain.enemies.at(0).maxHp == 1800 && !Remain.venus.rewarded);
	Server.Stop();
}

// 격리한 서버에서 기본 공격 한 번으로 다음 외형 경계를 통과시킨다. 연출의 시작 시각과
// 좌표는 게시한 그대로 두고, 피격 여부와 위치는 패킷으로 확인한다.
static void Check_PhaseClock(const fs::path& Exe, const fs::path& File)
{
	CTempDirectory Dir;
	auto Data = Catalog(File);
	Data["monsters"]["warden"]["hp"] = 2000;
	Data["classes"][0]["hp"] = 2000;
	Data["classes"][0]["skills"][0]["damage"] = 254;
	Data["classes"][0]["skills"][0]["range"] = 24;
	CServer Server(Exe, WriteCatalog(Dir, Data));
	CPeer Solo(Server);
	Solo.Create();
	Solo.Request(C2S_VENUS{Action::TRAVEL});
	Solo.Request(C2S_VENUS{Action::CREATE});
	Solo.Request(C2S_VENUS{Action::START, {}, 1});
	const auto& State = Solo.latest;
	for (int iGate = 1; iGate <= 2; ++iGate)
	{
		Solo.Advance(16);
		if (iGate == 2)
		{
			Solo.Advance(80);
		}
		for (int i = 0; i < 5 && State.phase == "battle"; ++i)
		{
			Solo.Attack(0);
			Solo.Advance(8);
		}
		CHECK(State.phase == "roomClear");
		Solo.Request(C2S_NEXT_STAGE{});
	}

	Solo.Advance(16);
	unsigned iAge = 1;
	const auto At = [&](unsigned iNext)
	{
		CHECK(iNext > iAge);
		while (iAge < iNext)
		{
			const unsigned iStep = std::min(32u, iNext - iAge);
			Solo.Advance(iStep);
			iAge += iStep;
		}
	};

	Solo.Request(C2S_WALK{8, 10});
	At(59);
	Solo.Attack(0);
	At(99);
	CHECK(State.enemies.at(0).hp == 1000);
	At(179);
	CHECK(State.bossCues.size() == 4 && State.bossCues.at(0).stage == "impact");
	Solo.Request(C2S_WALK{6, 6});
	At(253);
	Solo.Attack(0);
	At(255);
	CHECK(State.enemies.at(0).hp <= 750 && State.bossCues.at(0).sequenceId == "venus.3.1.sink");
	At(265);
	CHECK(State.bossCues.size() == 14 && State.bossCues.at(0).sequenceId == "venus.3.2.tide");
	At(347);
	CHECK(State.bossCues.size() == 2 && State.bossCues[0].sequenceId == "venus.3.2.sink");
	CHECK(State.bossCues[0].x == 4 && State.bossCues[0].radius == 2 && State.bossCues[1].x == 19);
	CHECK(State.warnings.empty());
	const int iDoorHP = Hero(State).hp;
	At(407);
	CHECK(Hero(State).hp == iDoorHP);
	std::uint32_t iSequence{};
	Tap_Move(Server, Solo, iSequence, 1, 0);
	At(445);
	CHECK(Hero(State).hp == iDoorHP - 30 && Hero(State).x == 6 && Hero(State).offsetX > 0.);

	At(449);
	Solo.Attack(0);
	At(475);
	CHECK(State.bossCues.size() == 1 && State.bossCues[0].sequenceId == "venus.3.3.tide");
	const auto Star = State.bossCues.front();
	CHECK(Star.stage == "telegraph" && Star.x == 6 && Star.y == 6 && State.warnings.empty());
	CHECK(Star.hitTick == Star.startTick + 20 && Star.endTick == Star.hitTick + 20);

	// 전조를 본 뒤 오른쪽으로 달린다. 이전 원은 움직이지 않으며, 두 번째부터는 달린 자리에 찍힌다.
	const auto iStarHP = Hero(State).hp;
	Solo.Request(C2S_WALK{23, 6});
	At(499);
	CHECK(State.bossCues.size() == 2 && Hero(State).hp == iStarHP);
	CHECK(State.bossCues[0].x == Star.x && State.bossCues[0].stage == "impact");
	CHECK(State.bossCues[1].x > Star.x && State.bossCues[1].x < Hero(State).x);
	CHECK(State.bossCues[1].stage == "telegraph" && State.bossCues[1].hitTick == Star.hitTick + 16);
	At(512);
	CHECK(State.bossCues.size() == 3 && State.bossCues[0].stage == "impact" && State.bossCues[1].stage == "impact");
	At(525);
	CHECK(State.bossCues.back().circleIndex == 3 && State.bossCues.back().hitTick == Star.hitTick + 48);
	At(541);
	CHECK(State.bossCues.size() == 5 && State.bossCues.back().stage == "telegraph");
	CHECK(State.bossCues.back().x == 0 && State.bossCues.back().hitTick == Star.startTick + 80);
	CHECK(Hero(State).hp == iStarHP);

	// 원을 피한 뒤 반대 방향으로 이동해 횡단 열을 맞는다. 매 틱 겹쳐도 피해는 한 번만 들어간다.
	At(545);
	Solo.Request(C2S_WALK{6, 6});
	At(557);
	CHECK(Hero(State).hp == iStarHP && State.bossCues.back().stage == "impact");
	CHECK(State.bossCues.back().x > 0 && State.bossCues.back().x < 5);
	At(569);
	CHECK(State.bossCues.size() == 3 && Hero(State).hp == iStarHP);
	for (std::size_t i = 0; i < State.bossCues.size(); ++i)
	{
		const auto& Cue = State.bossCues[i];
		CHECK(Cue.occurrenceId == Star.occurrenceId && Cue.startTick == Star.startTick);
		CHECK(Cue.circleIndex == 16 + i && Cue.x >= 10 && Cue.x <= 13 && Cue.y == 1 + 4 * int(i));
		CHECK(Cue.radius == 1.5 && Cue.endTick == Star.startTick + 120);
	}
	At(587);
	CHECK(State.bossCues.size() == 3 && State.bossCues.front().x == 23 && Hero(State).hp == iStarHP - 20);
	At(599);
	CHECK(State.bossCues.empty() && Hero(State).hp == iStarHP - 20);
	At(613);
	CHECK(State.bossCues.size() == 2 && State.bossCues[0].sequenceId == "venus.3.3.sink");
	CHECK(State.bossCues[1].hitTick == State.bossCues[0].hitTick + 10);
	const int iGeminiHP = Hero(State).hp;
	At(949);
	CHECK(Hero(State).hp == iGeminiHP - 28);

	At(953);
	Solo.Attack(0);
	At(973);
	CHECK(State.bossCues.at(0).sequenceId == "venus.3.4.tide");
	const double dPreviousX = Hero(State).World_X();
	At(1019);
	CHECK(Hero(State).World_X() > dPreviousX);
	At(1079);
	CHECK(State.bossCues.size() == 5 && State.bossCues[0].sequenceId == "venus.3.4.sink");
	CHECK(State.bossCues[1].hitTick == State.bossCues[0].hitTick + 12);
	Server.Stop();
}

// 네 명이 계속 서 있으면 개인 낙하 16개와 횡단 열이 모두 닿을 수 있다. 패턴은 한 번만
// 피해를 주고, 이미 사라진 원을 제외한 패킷이 모든 플레이어에게 전달되는지 확인한다.
static void Check_FourStars(const fs::path& File)
{
	const auto Catalog = Server::Load_Catalog(File);
	Server::CPlayerStore Store(L":memory:", Catalog);
	std::vector<TCP_MESSAGE> Replies;
	Server::Session Leader(Replies), Second(Replies), Third(Replies), Fourth(Replies);
	Server::CWorld World(Catalog, Store);
	int iPlayer{};
	for (auto* pPlayer : {&Leader, &Second, &Third, &Fourth})
	{
		const auto Account = "p" + std::to_string(++iPlayer);
		CHECK(Store.Create(Account + "/0", "별자리" + std::to_string(iPlayer), "base", 0));
		World.Handle(*pPlayer, C2S_HELLO{PROTOCOL_VERSION});
		World.Handle(*pPlayer, C2S_LOGIN{Account, "cain", 0});
		World.Handle(*pPlayer, C2S_VENUS{Action::TRAVEL});
		if (pPlayer == &Leader)
		{
			World.Handle(Leader, C2S_VENUS{Action::CREATE});
		}
		else
		{
			World.Handle(Leader, C2S_VENUS{Action::INVITE, Account});
			World.Handle(*pPlayer, C2S_VENUS{Action::ACCEPT});
		}
	}
	World.Handle(Leader, C2S_VENUS{Action::START, {}, 1});
	CHECK(Leader.room && Leader.room->Set_PracticeVenusPattern(3, 3, "tide"));
	CHECK(Leader.room->Snapshot(Leader).party == 4);

	std::size_t iPeak{}, iBytes{};
	unsigned iFrames{};
	std::array<bool, 19> Seen{};
	for (int i = 0; i < 150; ++i)
	{
		Replies.clear();
		World.Tick();
		const auto State = Leader.room->Snapshot(Leader);
		if (State.bossCues.empty())
		{
			continue;
		}
		CHECK(State.warnings.empty() && State.tick - State.bossCues.front().startTick == iFrames);
		for (const auto& Cue : State.bossCues)
		{
			Seen.at(Cue.circleIndex) = true;
		}
		++iFrames;
		iPeak = std::max(iPeak, State.bossCues.size());
		iBytes = std::max(iBytes, Frame(State).size());
	}
	CHECK(iFrames == 120 && iPeak == 12 && iBytes < MAX_S2C_PACKET_SIZE);
	CHECK(std::all_of(Seen.begin(), Seen.end(), [](bool bAppeared) { return bAppeared; }));
	const auto Final = Leader.room->Snapshot(Leader);
	CHECK(Final.bossCues.empty() && Final.players.size() == 4);
	for (const auto& Player : Final.players)
	{
		CHECK(Player.hp == Player.maxHp - 20);
	}
	for (auto* pPlayer : {&Leader, &Second, &Third, &Fourth})
	{
		World.Disconnect(*pPlayer);
	}
	std::printf("venus constellation OK: 4 players, 120 ticks, 16 marks + 3 lanes, peak %zu cues, %zu bytes\n", iPeak, iBytes);
}

// 체력 1인 검사용 보스를 공격한다. 재입장해도 앞 관문에서 지난 회차의 보상 표시가 남으면 안 된다.
static void Clear_Solo(CPeer& Solo)
{
	for (int iGate = 1; iGate <= 3; ++iGate)
	{
		const auto Start = Solo.Advance(16);
		CHECK(Start.venus.gate == iGate && Start.party == 1 && Start.players.size() == 1);
		CHECK(!Start.venus.rewarded && Start.clearWeapon.empty());
		if (iGate == 2)
		{
			Solo.Advance(80);
		}
		else if (iGate == 3)
		{
			Solo.Request(C2S_WALK{12, 4});
			Solo.Advance(102);
		}
		Solo.Attack(0);

		const auto End = Solo.Advance(2);
		if (iGate < 3)
		{
			CHECK(!End.venus.rewarded && End.clearWeapon.empty());
			CHECK(End.phase == "roomClear" && Solo.Request(C2S_NEXT_STAGE{}).phase == "loading");
		}
	}

	CHECK(Solo.latest.phase == "victory" && Solo.latest.drops.empty());
}

static void Check_VenusBag(const PLAYER_PROFILE& Profile, std::uint64_t iClears)
{
	CHECK(Count(Profile, VENUS_BOX) == iClears);
	CHECK(Count(Profile, "venus_silk") == iClears);
	CHECK(Count(Profile, "potion") == 10 + iClears * VENUS_POTIONS);
}

static void Check_Retry(const fs::path& Exe, const fs::path& File)
{
	// 테스트 사본에서만 보스를 한 번에 잡을 수 있게 배치해 실패하는 SQL 문장의 순서를 고정한다.
	CTempDirectory Dir;
	auto Data = Catalog(File);
	Data["monsters"]["warden"]["hp"] = 1;
	Data["maps"]["vault"]["spawns"] = {{{"kind", "warden"}, {"x", 4}, {"y", 6}}};

	const auto Path = Dir.path / "retry.sqlite";
	const auto Fixture = WriteCatalog(Dir, Data);
	CServer Server(Exe, Fixture, Path);
	CPeer Solo(Server), OtherRealm(Server);
	Solo.Create();
	OtherRealm.Create("p2", 0, 2, "다른서버", "siroco");
	Solo.Sync();
	CHECK(Solo.Request(C2S_VENUS{Action::TRAVEL}).venus.lobby);
	CHECK(OtherRealm.Request(C2S_VENUS{Action::TRAVEL}).players.size() == 1);
	CHECK(Solo.Request(C2S_VENUS{Action::CREATE}).venus.leader == "p1");
	Solo.Denied(C2S_VENUS{Action::INVITE, "p2"});
	CHECK(OtherRealm.Request(C2S_VENUS{Action::CREATE}).venus.leader == "p2");
	OtherRealm.Denied(C2S_VENUS{Action::INVITE, "p1"});
	CHECK(OtherRealm.Request(C2S_VENUS{Action::START, {}, 1}).venus.difficulty == 1);
	CHECK(Solo.Request(C2S_VENUS{Action::START, {}, 3}).venus.difficulty == 3);

	CDatabase Db(Path);
	Db.Exec(
		"CREATE TRIGGER fail_silk BEFORE INSERT ON bag WHEN NEW.item='venus_silk' "
		"BEGIN SELECT RAISE(ABORT,'fixture'); END;");

	Clear_Solo(Solo);
	CHECK(!Solo.latest.venus.rewarded && Solo.latest.clearWeapon.empty());

	// 같은 채널, 같은 관문에서 출발해도 다른 서버 방은 1관문에 남고 보상과 체력은 전파되지 않는다.
	OtherRealm.Sync();

	const auto& Other = OtherRealm.latest;
	CHECK(Other.phase == "battle" && Other.venus.gate == 1 && Other.venus.difficulty == 1);
	CHECK(Other.players.size() == 1 && Other.venus.leader == "p2" && Other.channel == Solo.latest.channel);
	CHECK(Other.enemies.at(0).hp == Other.enemies.at(0).maxHp && !Other.venus.rewarded);
	CHECK(Other.profile.items.size() == 2 && Other.clearWeapon.empty());
	CHECK(Db.Number("SELECT count(*) FROM bag") == 4 && Db.Number("SELECT count(*) FROM reward") == 0);
	Db.Exec("DROP TRIGGER fail_silk");
	Db.Exec(
		"CREATE TRIGGER fail_box BEFORE INSERT ON bag WHEN NEW.item='venus_epic_box' "
		"BEGIN SELECT RAISE(ABORT,'fixture'); END;");
	CHECK(!Solo.Advance(TICKS_PER_SECOND).venus.rewarded);
	CHECK(Db.Number("SELECT count(*) FROM bag") == 4 && Db.Number("SELECT count(*) FROM reward") == 0);
	Db.Exec("DROP TRIGGER fail_box");

	const auto Retry = Solo.Advance(2 * TICKS_PER_SECOND);
	CHECK(Retry.venus.rewarded && Retry.clearWeapon == VENUS_BOX);
	Check_VenusBag(Retry.profile, 1);
	CHECK(Db.Number("SELECT count(*) FROM reward") == 2);
	OtherRealm.Sync();
	CHECK(OtherRealm.latest.profile.items.size() == 2 && !OtherRealm.latest.venus.rewarded);

	// 동일 회차의 결과를 여러 번 읽어도 한 번만 지급하고, 같은 캐릭터의 다음 승리에는 다시 지급한다.
	Check_VenusBag(Solo.Advance(TICKS_PER_SECOND).profile, 1);
	CHECK(Solo.Request(C2S_RETURN_TOWN{}).venus.lobby);
	CHECK(Solo.Request(C2S_VENUS{Action::CREATE}).venus.leader == "p1");
	CHECK(Solo.Request(C2S_VENUS{Action::START, {}, 3}).venus.difficulty == 3);
	Clear_Solo(Solo);
	CHECK(Solo.latest.venus.rewarded && Solo.latest.clearWeapon == VENUS_BOX);
	Check_VenusBag(Solo.latest.profile, 2);
	Server.Stop();

	// 계정이 같은 두 번째 캐릭터의 첫 승리와 기존 캐릭터의 재접속을 같은 임시 DB에서 확인한다.
	{
		CServer Restarted(Exe, Fixture, Path);
		CPeer Second(Restarted);
		Check_VenusBag(Second.Create("p1", 1).profile, 0);
		CHECK(Second.Request(C2S_VENUS{Action::TRAVEL}).venus.lobby);
		CHECK(Second.Request(C2S_VENUS{Action::CREATE}).venus.leader == "p1");
		CHECK(Second.Request(C2S_VENUS{Action::START, {}, 3}).venus.difficulty == 3);
		Clear_Solo(Second);
		CHECK(Second.latest.venus.rewarded && Second.latest.clearWeapon == VENUS_BOX);
		Check_VenusBag(Second.latest.profile, 1);
		Restarted.Stop();
	}

	CServer Reconnected(Exe, Fixture, Path);
	CPeer First(Reconnected);
	Check_VenusBag(First.Login("p1", 0).profile, 2);
	CHECK(!First.latest.venus.rewarded && First.latest.clearWeapon.empty());
	CHECK(Db.Number("SELECT count(DISTINCT event) FROM reward WHERE item='venus_epic_box'") == 3);
	CHECK(Db.Number("SELECT count(*) FROM reward") == 6);
	Reconnected.Stop();
	std::puts("venus reward OK: one account, first slot 2 clears, second slot 1 clear, pending save retry and reconnect");
}

int Run_Venus(const fs::path& Exe, const fs::path& File)
{
	{
		CTempDirectory Dir;
		auto Data = Catalog(File);
		auto& Rows = Data["venusPatterns"];
		Rows[0]["formation"] = "mirror";
		CServer Wrong(Exe, WriteCatalog(Dir, Data), L":memory:", true, "venusPatterns[0].formation");
		Rows[0]["formation"] = "hearts";
		Rows[1]["logicDuration"] = 18;
		CServer Short(Exe, WriteCatalog(Dir, Data), L":memory:", true, "venusPatterns[1].logicDuration");
		Rows[1]["logicDuration"] = 306;
		Rows[5]["logicDuration"] = 14;
		CServer Flash(Exe, WriteCatalog(Dir, Data), L":memory:", true, "venusPatterns[5].logicDuration");
	}
	Check_Persistence(Exe, File);
	Check_Four(Exe, File);
	Check_PhaseClock(Exe, File);
	Check_FourStars(File);
	std::puts("venus mechanics OK: 12 patterns, prison break/timeout, bands, ring and mirror 1/6-cell boundaries, phase timing");
	Check_Retry(Exe, File);
	std::puts(
		"venus OK: lobby, party, two jobs, three gates, I/II/III, leader exit, separate realms, box/silk/potion retry, restart and idempotent opening");

	return 0;
}

NS_END
