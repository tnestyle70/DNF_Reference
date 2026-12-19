#include "ServerData.h"
#include "DuelFrames.h"

#include "../../Test_Defines.h"

NS_BEGIN(Harness)

// 한 클립의 실제 그림 순서와 서버가 허용하는 접촉 구간을 프레임마다 대조한다.
// 첫 접촉 그림이 나타난 프레임을 돌려줘 준비 시간의 반올림 오차와 비교한다.
static unsigned Check_Poses(const DUEL_SKILL& Skill, const json& Clip, std::size_t iSourceCount)
{
	CHECK(Clip.is_array() && Skill.startup && Skill.active && Skill.recovery);

	const std::size_t iContact = Skill.contactPose;
	CHECK(iContact > 0 && iContact + 1 < Clip.size());

	for (const auto& Index : Clip)
	{
		CHECK(Index.is_number_unsigned() && Index.get<std::size_t>() < iSourceCount);
	}

	std::size_t iPrevious{};
	unsigned iFirst = Skill.Duration();

	for (unsigned iFrame = 0; iFrame < Skill.Duration(); ++iFrame)
	{
		const auto iPose = Duel_PoseIndex(Skill, Clip.size(), iFrame);
		CHECK(iPose < Clip.size() && iPose >= iPrevious && iPose <= iPrevious + 1);

		if (iFrame < Skill.startup)
		{
			CHECK(iPose < iContact && !Skill.Is_Active(iFrame));
		}
		else if (iFrame < unsigned(Skill.startup) + Skill.active)
		{
			CHECK(iPose == iContact && Skill.Is_Active(iFrame));
			iFirst = (std::min)(iFirst, iFrame);
		}
		else
		{
			CHECK(iPose > iContact && !Skill.Is_Active(iFrame));
		}

		iPrevious = iPose;
	}

	CHECK(iPrevious == Clip.size() - 1 && Duel_PoseIndex(Skill, Clip.size(), Skill.Duration()) == iPrevious);
	CHECK(iFirst == Skill.startup);

	return iFirst;
}

static void Check_DuelFrames(const fs::path& Exe, const fs::path& File)
{
	const auto Data = Catalog(File);
	const auto Motions = Catalog(File.parent_path() / "actorMotions.json");
	const auto& Jobs = Data.at("classes");
	CHECK(Jobs.size() == 3);

	CServer Server(Exe, File);
	unsigned iCount{}, iRounded{}, iTotal20{}, iMax20{}, iTotal60{}, iMax60{};

	for (std::size_t iJob = 0; iJob < Jobs.size(); ++iJob)
	{
		const auto& ActorData = Motions.at(Jobs.at(iJob).at("id").get<std::string>());
		const auto& Slots = ActorData.at("slots");

		// 첫 직업의 기본·추가·각성 슬롯 합성은 서버의 실제 카탈로그 판독기에 맡긴다.
		// 이 계정은 체험만 열고 DB에 캐릭터를 생성하지 않는다.
		CPeer Player(Server);
		const auto State = Player.Trial("p" + std::to_string(iJob + 1), 0, static_cast<std::uint8_t>(iJob));
		CHECK(State.job == iJob && State.skills.size() == 15 && Slots.size() == State.skills.size());

		for (std::size_t iSlot = 0; iSlot < Slots.size(); ++iSlot)
		{
			CHECK(!State.skills.at(iSlot).name.empty());

			const auto& Skill = Get_DuelSkill(iJob, iSlot);
			const auto& Clip = ActorData.at("clips").at(Slots.at(iSlot).get<std::string>());
			const unsigned iFirst = Check_Poses(Skill, Clip, ActorData.at("sourceFrames").size());

			// 20Hz 판정은 60Hz의 3프레임마다 한 번 가능하다. 준비가 끝나기 전에 때리지 않으려면
			// 다음 틱으로 올림한다. 네트워크 지연과 화면 표시 시간은 이 양자화 비교에 포함하지 않는다.
			const unsigned iStep = DUEL_FRAMES_PER_TICK;
			const unsigned iTicks = (Skill.startup + iStep - 1) / iStep;
			const unsigned iDelay20 = iTicks * iStep - Skill.startup;
			const unsigned iDelay60 = iFirst - Skill.startup;
			iRounded += iDelay20 != 0;
			iTotal20 += iDelay20;
			iTotal60 += iDelay60;
			iMax20 = (std::max)(iMax20, iDelay20);
			iMax60 = (std::max)(iMax60, iDelay60);
			++iCount;
		}
	}

	Server.Stop();
	CHECK(iCount == 45 && iMax20 < DUEL_FRAMES_PER_TICK && iTotal60 == 0);

	const double dMs = 1000. / DUEL_FPS;
	std::printf(
		"duel poses OK: %u slots, %u rounded at 20 Hz. Startup delay in 60 Hz frames: "
		"20 Hz total %u (%.2f ms), max %u (%.2f ms) | 60 Hz total %u (%.2f ms), max %u (%.2f ms)\n",
		iCount,
		iRounded,
		iTotal20,
		iTotal20 * dMs,
		iMax20,
		iMax20 * dMs,
		iTotal60,
		iTotal60 * dMs,
		iMax60,
		iMax60 * dMs);
}

static const DUEL_STATE& Round(const S2C_STATE& State)
{
	CHECK(State.duel.has_value());

	return *State.duel;
}

static const DUEL_FIGHTER& Fighter(const S2C_STATE& State, std::string_view strID)
{
	for (const auto& Entry : Round(State).fighters)
	{
		if (Entry.id == strID)
		{
			return Entry;
		}
	}

	throw std::runtime_error("결투 참가자 누락 " + std::string(strID));
}

// 수동 시계로 한 번에 긴 시간을 진행하면 읽지 않은 스냅샷이 소켓의 전송 한도를 넘을 수 있다.
// 한 번에 최대 1초씩 진행하고 두 수신자가 같은 프레임, 체력, 피격 상태를 받았는지 확인한다.
static void Advance(CServer& Server, CPeer& Left, CPeer& Right, unsigned iTicks)
{
	while (iTicks > 0)
	{
		const auto iStep = (std::min)(iTicks, static_cast<unsigned>(TICKS_PER_SECOND));
		Server.Step(iStep);
		Left.Sync();
		Right.Sync();
		CHECK(Round(Left.latest) == Round(Right.latest));
		CHECK(Left.latest.players == Right.latest.players);
		iTicks -= iStep;
	}
}

static void Queue_Duel(CPeer& Player)
{
	const auto State = Player.Request(C2S_ENTER{ROOM_MODE::DUEL});
	CHECK(State.phase == "duel_queue" && State.map == "dock" && State.party == 1);
	CHECK(Round(State).fighters.empty() && !Round(State).forfeit);
	CHECK(State.job != 0 || State.skills.at(8).iconId == "d");
}

static void Return_Town(CPeer& Player)
{
	const auto State = Player.Request(C2S_RETURN_TOWN{});
	CHECK(!State.duel && State.phase == "town" && State.map == "dock");
	CHECK(State.job != 0 || State.skills.at(8).iconId == "pilot.practice.d");
}

static void Begin_Duel(CServer& Server, CPeer& Left, CPeer& Right)
{
	Queue_Duel(Left);
	Right.Request(C2S_ENTER{ROOM_MODE::DUEL});
	Left.Expect<S2C_STATE>();

	for (const auto* pPlayer : {&Left, &Right})
	{
		const auto& State = pPlayer->latest;
		CHECK(State.map == "arena" && State.phase == "loading" && State.party == 2);
		CHECK(State.job != 0 || (State.skills.at(8).iconId == "d" && State.skills.at(8).name == "피어스 임팩트"));
		CHECK(State.players.size() == 2 && State.enemies.empty() && State.drops.empty() && State.casts.empty());
		CHECK(Round(State).fighters.size() == 2 && Round(State).remaining == 3 * DUEL_FPS);
		CHECK(Hero(State).hp == 1000 && Hero(State).maxHp == 1000 && Hero(State).y == 6);
		CHECK(Fighter(State, State.me).reaction == DUEL_REACTION::FREE);
	}

	CHECK(Hero(Left.latest).x == 9 && Hero(Left.latest).facing == 1);
	CHECK(Hero(Right.latest).x == 14 && Hero(Right.latest).facing == -1);
	Left.Denied(C2S_ATTACK{0});

	// 마지막 월드 틱이 오기 전에는 준비 중이다. 시작과 동시에 경기 시간 90초를 새로 센다.
	Advance(Server, Left, Right, 3 * TICKS_PER_SECOND - 1);
	CHECK(Left.latest.phase == "loading" && Round(Left.latest).remaining > 0);
	Advance(Server, Left, Right, 1);
	CHECK(Left.latest.phase == "battle" && Right.latest.phase == "battle");
	CHECK(Round(Left.latest).frame == 0 && Round(Left.latest).remaining == 90 * DUEL_FPS);
}

static void Check_Queue(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer Left(Server), OtherRealm(Server);
	Left.Create();
	OtherRealm.Create("p3", 0, 0, "다른서버", "bakal");
	Left.Sync();
	Queue_Duel(Left);
	Queue_Duel(OtherRealm);
	Left.Denied(C2S_ENTER{ROOM_MODE::DUEL});
	Left.Denied(C2S_WALK{6, 6});
	Return_Town(Left);
	Return_Town(OtherRealm);

	{
		// 대기 중 연결을 끊은 사람은 매칭 목록에서 빠진다. 다른 서버의 신청자를 대신 뽑아서도 안 된다.
		CPeer Waiting(Server);
		Waiting.Create("p2");
		Left.Sync();
		Queue_Duel(Waiting);
	}

	// 계정 접속 해제는 남은 사람의 다음 마을 스냅샷에서 확인한다. 벽시계 지연을 가정하지 않는다.
	bool bLeftQueue{};

	for (unsigned i = 0; i < 20; ++i)
	{
		Left.Advance(2);

		const auto& Players = Left.latest.players;

		if (std::ranges::find(Players, "p2", &STATE_ACTOR::id) == Players.end())
		{
			bLeftQueue = true;
			break;
		}
	}

	CHECK(bLeftQueue);
	OtherRealm.Sync();

	{
		CPeer Right(Server);
		Right.Login("p2");
		Begin_Duel(Server, Left, Right);
		Return_Town(Right);

		const auto Won = Left.Expect<S2C_STATE>();
		CHECK(Won.phase == "win" && Round(Won).forfeit && Round(Won).fighters.size() == 1);
		Return_Town(Left);
		Begin_Duel(Server, Left, Right);
	}

	// 기권 버튼 없이 소켓이 닫혀도 같은 승패 규칙을 적용한다.
	const auto Won = Left.Expect<S2C_STATE>();
	CHECK(Won.phase == "win" && Round(Won).forfeit && Round(Won).fighters.size() == 1);
	Return_Town(Left);

	CPeer Again(Server);
	Again.Login("p2");
	Queue_Duel(Again);
	Return_Town(Again);
	Server.Stop();
}

// Sync는 최신 상태만 남긴다. 한 틱 안의 준비·첫 접촉·회수 경계는 그 사이에 도착한 모든 상태로 검사한다.
// HELLO 응답은 같은 TCP 연결에서 그보다 앞선 전송이 끝났음을 표시한다.
static std::vector<S2C_STATE> Read_Frames(CPeer& Player)
{
	std::vector<S2C_STATE> Frames;
	Player.Send(C2S_HELLO{PROTOCOL_VERSION});

	for (;;)
	{
		auto Packet = Player.Read();

		if (std::holds_alternative<S2C_HELLO>(Packet))
		{
			return Frames;
		}

		CHECK(std::holds_alternative<S2C_STATE>(Packet));
		Frames.push_back(std::move(std::get<S2C_STATE>(Packet)));
	}
}

static void Check_Launch(CServer& Server, CPeer& Left, CPeer& Right)
{
	const auto& Skill = Get_DuelSkill(0, 6);
	Left.Attack(6);
	Server.Step(6);

	const auto Frames = Read_Frames(Left);
	Right.Sync();
	CHECK(!Frames.empty() && Round(Left.latest) == Round(Right.latest));

	const auto iFirst = Round(Frames.front()).frame;
	bool bContact{}, bRecovery{};

	for (const auto& State : Frames)
	{
		const auto iFrame = Round(State).frame - iFirst;
		CHECK(State.casts.size() == 1);

		const auto& Cast = State.casts.front();
		CHECK(Cast.id == State.me && Cast.skill == 6 && Cast.total == Skill.Duration());
		CHECK(Cast.total - Cast.left == static_cast<int>(iFrame));

		const auto& Victim = Actor(State.players, Right.latest.me);
		const auto& Reaction = Fighter(State, Victim.id);
		const auto& Attacker = Fighter(State, State.me);

		if (iFrame < Skill.startup)
		{
			CHECK(Victim.hp == 1000 && Reaction.reaction == DUEL_REACTION::FREE && Attacker.combo == 0);
			continue;
		}

		// 여러 프레임 동안 공격이 유효해도 피해와 콤보는 첫 접촉 한 번만 증가한다.
		bContact |= iFrame == Skill.startup;
		bRecovery |= !Skill.Is_Active(iFrame);
		CHECK(Victim.hp == 1000 - Skill.damage && Attacker.combo == 1 && Attacker.comboDamage == Skill.damage);
		CHECK(Reaction.reaction == DUEL_REACTION::AIR && Reaction.reactionFrame == iFrame - Skill.startup);
		CHECK(Reaction.reactionTotal == Skill.airFrames && Reaction.peak == Skill.peak);

		const auto dHeight = Duel_Height(Reaction.reactionFrame, Skill.airFrames, Skill.peak);
		CHECK(std::abs(Reaction.height - dHeight) <= 1.);
	}

	CHECK(bContact && bRecovery && Left.latest.cooldowns.at(6) > 0 && Left.latest.cooldowns.at(6) <= Skill.cooldown);
}

static void Check_Recovery(CServer& Server, CPeer& Left, CPeer& Right)
{
	// 띄우기 시작 뒤 6틱째다. 시전자는 회수 중이고 상대는 공중이라 두 사람 모두 이동할 수 없다.
	const auto iHP = Hero(Right.latest).hp;
	Left.Denied(C2S_WALK{10, 6});
	Right.Denied(C2S_WALK{15, 6});
	Right.Attack(0);
	Advance(Server, Left, Right, 3);
	CHECK(Hero(Left.latest).hp == 1000 && Hero(Right.latest).x == 14 && Right.latest.casts.empty());
	CHECK(Right.latest.recoveryTicks > 0 && Hero(Left.latest).x == 11);

	// 9틱째 시작하는 기본 공격은 상대가 최고점에 가까워 높이가 닿지 않는다.
	Left.Attack(0);
	Advance(Server, Left, Right, 3);

	const auto& High = Fighter(Right.latest, Right.latest.me);
	CHECK(High.reaction == DUEL_REACTION::AIR && High.height > Get_DuelSkill(0, 0).hitHeight);
	CHECK(Hero(Right.latest).hp == iHP);
	Advance(Server, Left, Right, 8);
	CHECK(Fighter(Right.latest, Right.latest.me).reaction == DUEL_REACTION::DOWN);
	Right.Denied(C2S_WALK{15, 6});

	// 다운과 기상에 걸쳐 유효 프레임이 지나가도 재피격하지 않는다.
	Left.Attack(0);
	Advance(Server, Left, Right, 4);
	CHECK(Fighter(Right.latest, Right.latest.me).reaction == DUEL_REACTION::RISE);
	CHECK(Hero(Right.latest).hp == iHP);
	Right.Denied(C2S_WALK{15, 6});
	Advance(Server, Left, Right, 6);
	CHECK(Fighter(Right.latest, Right.latest.me).reaction == DUEL_REACTION::FREE);
	CHECK(Fighter(Left.latest, Left.latest.me).combo == 0 && Right.latest.recoveryTicks == 0);

	// 피격 중 무시된 공격은 자동으로 재생되지 않는다. 기상한 뒤 직접 입력한 공격으로만 반격한다.
	CHECK(Hero(Left.latest).hp == 1000 && Right.latest.casts.empty());
	Right.Attack(0);
	Advance(Server, Left, Right, 2);
	CHECK(Hero(Left.latest).hp == 1000 - Get_DuelSkill(0, 0).damage);
	CHECK(Fighter(Left.latest, Left.latest.me).reaction == DUEL_REACTION::HIT);
	Advance(Server, Left, Right, 20);
	CHECK(Left.latest.cooldowns.at(6) == 0 && Left.latest.recoveryTicks == 0);
}

static void Check_Combo(CServer& Server, CPeer& Left, CPeer& Right)
{
	const auto iBefore = Hero(Right.latest).hp;
	Left.Attack(6);
	Advance(Server, Left, Right, 9);

	// 같은 9틱째 입력이라도 게일 슬래시는 높이가 닿고 공중에서 다시 띄운다.
	Left.Attack(5);
	Advance(Server, Left, Right, 6);

	const auto& Attacker = Fighter(Left.latest, Left.latest.me);
	const auto& Victim = Fighter(Right.latest, Right.latest.me);
	const auto iDamage = Get_DuelSkill(0, 6).damage + Get_DuelSkill(0, 5).damage * 90 / 100;
	CHECK(Attacker.combo == 2 && Attacker.comboDamage == static_cast<std::uint32_t>(iDamage));
	CHECK(Hero(Right.latest).hp == iBefore - iDamage);
	CHECK(Victim.reaction == DUEL_REACTION::AIR && Victim.height > 0);
}

static void Check_Timeout(CServer& Server, CPeer& Left, CPeer& Right, bool bDraw)
{
	// 마지막 한 틱 직전과 직후를 분리한다. 전송 주기가 두 프레임이므로 마지막 표본에 한 프레임 오차가 있을 수 있다.
	const auto iRemaining = Round(Left.latest).remaining;
	const auto iTicks = iRemaining / DUEL_FRAMES_PER_TICK;
	CHECK(iTicks > 1);
	Advance(Server, Left, Right, iTicks - 1);
	CHECK(Left.latest.phase == "battle" && Round(Left.latest).remaining > 0);
	Advance(Server, Left, Right, 1);
	CHECK(Left.latest.phase == (bDraw ? "draw" : "win"));
	CHECK(Right.latest.phase == (bDraw ? "draw" : "lose"));
	CHECK(!Round(Left.latest).forfeit && Round(Left.latest).remaining == 0);
	CHECK(Round(Left.latest).frame == 90 * DUEL_FPS);
}

static void Check_Battle(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer Left(Server), Right(Server);
	Left.Create();
	Right.Create("p2");
	Left.Sync();

	// 장비를 실제로 착용한 뒤 입장해도 두 선수의 체력과 피해는 결투 전용 수치를 쓴다.
	CHECK(Left.Request<S2C_RECEIPT>(C2S_BUY{RequestId(1), "anchor"}).ok);
	Left.Expect<S2C_STATE>();

	const auto Before = Left.Request(C2S_EQUIP{"anchor"});
	CHECK(Right.Request<S2C_RECEIPT>(C2S_BUY{RequestId(2), "potion"}).ok);

	const auto Other = Right.Expect<S2C_STATE>();
	Begin_Duel(Server, Left, Right);
	Left.Denied(C2S_SKILL_TREE{"focus"});
	Left.Denied(C2S_EQUIP{"anchor"});
	Left.Denied(C2S_PICKUP{"drop"});
	Left.Denied(C2S_ATTACK{255});
	Left.Attack(0);
	Advance(Server, Left, Right, 8);
	CHECK(Hero(Right.latest).hp == 1000 && Fighter(Left.latest, Left.latest.me).combo == 0);
	CHECK(Left.Request(C2S_WALK{11, 6}).destination.has_value());
	Advance(Server, Left, Right, 12);
	CHECK(Hero(Left.latest).x == 11 && Hero(Left.latest).y == 6);
	Check_Launch(Server, Left, Right);
	Right.Denied(C2S_USE_POTION{RequestId(3)});
	Check_Recovery(Server, Left, Right);
	Check_Combo(Server, Left, Right);
	Check_Timeout(Server, Left, Right, false);

	for (const auto* pPlayer : {&Left, &Right})
	{
		CHECK(pPlayer->latest.clearWeapon.empty() && pPlayer->latest.drops.empty());
	}

	Return_Town(Left);
	Return_Town(Right);
	CHECK(Left.latest.profile == Before.profile && Right.latest.profile == Other.profile);
	CHECK(Hero(Left.latest).maxHp == Hero(Before).maxHp && Hero(Right.latest).maxHp == Hero(Other).maxHp);

	// 같은 프레임의 동시 타격은 먼저 들어온 소켓의 공격만 남아서는 안 된다.
	Begin_Duel(Server, Left, Right);
	Left.Request(C2S_WALK{11, 6});
	Advance(Server, Left, Right, 12);
	Left.Attack(0);
	Right.Attack(0);
	Advance(Server, Left, Right, 2);

	for (const auto* pPlayer : {&Left, &Right})
	{
		CHECK(Hero(pPlayer->latest).hp == 1000 - Get_DuelSkill(0, 0).damage);
		CHECK(Fighter(pPlayer->latest, pPlayer->latest.me).reaction == DUEL_REACTION::HIT);
	}

	Server.Stop();
}

static void Check_Result(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer Left(Server), Right(Server);
	Left.Create("p1", 0, 1);
	Right.Create("p2", 0, 2);
	Left.Sync();
	Begin_Duel(Server, Left, Right);
	Check_Timeout(Server, Left, Right, true);
	Return_Town(Left);
	Return_Town(Right);
	Begin_Duel(Server, Left, Right);
	Left.Request(C2S_WALK{11, 6});
	Advance(Server, Left, Right, 12);

	// 경직과 쿨타임이 모두 끝난 뒤 다음 공격을 보내 매 타격을 첫 타로 만든다.
	const auto& Skill = Get_DuelSkill(1, 0);
	const int iHits = (1000 + Skill.damage - 1) / Skill.damage;

	for (int i = 1; i <= iHits; ++i)
	{
		Left.Attack(0);
		Advance(Server, Left, Right, 10);
		CHECK(Hero(Right.latest).hp == (std::max)(0, 1000 - i * Skill.damage));
	}

	CHECK(Left.latest.phase == "win" && Right.latest.phase == "lose");
	CHECK(!Round(Left.latest).forfeit && Round(Left.latest).frame < 90 * DUEL_FPS);

	// 마지막 표본의 공격이 늦게 도착해도 승패는 유지한다. 잘못된 슬롯은 계속 거절한다.
	const auto iNotices = Left.notices.size();
	Left.Attack(0);
	Right.Sync();
	CHECK(Left.notices.size() == iNotices && Left.latest.phase == "win" && Hero(Right.latest).hp == 0);
	Left.Denied(C2S_ATTACK{255});
	Server.Stop();
}

int Run_Duel(const fs::path& Exe, const fs::path& File)
{
	// 각 검사는 새 로컬 서버의 메모리 DB와 실제 TCP 세션에서 진행한다.
	Check_DuelFrames(Exe, File);
	Check_Queue(Exe, File);
	std::puts("duel queue OK: realm isolation, cancellation, forfeit, disconnect and re-entry");
	Check_Battle(Exe, File);
	std::puts("duel combat OK: range, 60 Hz frames, air, locks, rise, counter, combo and HP timeout");
	Check_Result(Exe, File);
	std::puts("duel results OK: draw and knockout");

	return 0;
}

NS_END
