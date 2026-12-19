#include "ServerData.h"

NS_BEGIN(Harness)

// Sync는 이 요청보다 앞서 도착한 상태를 모두 소비한다. 예상 밖의 S2C_CHAT이 한 건이라도 있으면 실패한다.
static void Sync_Chat(const std::vector<CPeer*>& Players)
{
	for (auto* pPlayer : Players)
	{
		pPlayer->Sync();
		CHECK(pPlayer->notices.empty());
	}
}

static void Check_ChatPolicy(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	Data["chat"] = {{"maxCharacters", 4}, {"cooldownTicks", 10}};

	CServer Server(Exe, WriteCatalog(Dir, Data));
	CPeer First(Server), Second(Server), Bakal(Server);
	const std::vector<CPeer*> Players{&First, &Second, &Bakal};

	// 정책 위반은 송신자에게만 알린다. 같은 연결에서 로그인과 생성이 계속 가능해야 한다.
	CHECK(!First.Request<S2C_NOTICE>(C2S_CHAT{"접속전"}).message.empty());
	First.Trial();
	CHECK(!First.Request<S2C_NOTICE>(C2S_CHAT{"체험중"}).message.empty());
	First.Advance(16);
	First.Request(C2S_CREATE_CHARACTER{"첫모험가"});
	Second.Create("p2", 0, 0, "둘째모험가");
	Bakal.Create("p3", 0, 0, "다른서버", "bakal");
	Sync_Chat(Players);

	// 유효한 UTF-8 안에 숨은 개행과 NUL도 거절한다. 실패한 입력은 발신 가능 시간을 늦추지 않는다.
	const std::vector<std::string>
		Invalid{"", "　 ", "A\nB", "\t", std::string("A\0B", 3), "A\u2028B", "A\u202eB", "\u200b", "다섯글자다"};

	for (const auto& Text : Invalid)
	{
		CHECK(!First.Request<S2C_NOTICE>(C2S_CHAT{Text}).message.empty());
	}

	const std::string strText = "한글A\U0001f4ac";
	const S2C_CHAT Expected{"첫모험가", strText, "dock"};
	CHECK(First.Request<S2C_CHAT>(C2S_CHAT{strText}) == Expected);
	CHECK(Second.Expect<S2C_CHAT>() == Expected);

	// 한 틱에 연속 발신은 금지한다. 다른 사용자는 바로 답장할 수 있다.
	CHECK(!First.Request<S2C_NOTICE>(C2S_CHAT{"다시"}).message.empty());

	const auto Answer = Second.Request<S2C_CHAT>(C2S_CHAT{"안녕"});
	CHECK(Answer.sender == "둘째모험가" && First.Expect<S2C_CHAT>() == Answer);
	Sync_Chat(Players);
	Server.Step(9);
	Sync_Chat(Players);
	CHECK(!First.Request<S2C_NOTICE>(C2S_CHAT{"아직"}).message.empty());
	Server.Step(1);
	Sync_Chat(Players);
	CHECK(First.Request<S2C_CHAT>(C2S_CHAT{strText}) == Expected);
	CHECK(Second.Expect<S2C_CHAT>() == Expected);
	Sync_Chat(Players);

	// 두 사람이 같은 서버의 같은 맵을 각자 열어도 서로 다른 던전 방이다.
	First.Enter(ROOM_MODE::DUNGEON);
	Sync_Chat(Players);
	Second.Enter(ROOM_MODE::DUNGEON);
	Sync_Chat(Players);

	const auto Solo = First.Request<S2C_CHAT>(C2S_CHAT{"혼자"});
	CHECK(Solo.map == "reef" && Solo.sender == "첫모험가" && Solo.text == "혼자");
	Sync_Chat(Players);
	Server.Stop();
}

static void Check_SeparateServers(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer First(Server), Second(Server), Third(Server), Siroco(Server);
	const std::vector<CPeer*> Players{&First, &Second, &Third, &Siroco};
	First.Create("p1");
	Second.Create("p2");
	Third.Create("p3");
	Siroco.Create("p4", 0, 0, "시로코모험가", "siroco");
	Server.Step(2);
	Sync_Chat(Players);
	CHECK(First.latest.channel == Siroco.latest.channel);
	CHECK(First.latest.players.size() == 3 && Siroco.latest.players.size() == 1);
	CHECK(Siroco.latest.players.front().id == "p4");
	CHECK(Siroco.Request<S2C_CHAT>(C2S_CHAT{"혼자"}).map == "dock");
	Sync_Chat(Players);

	// 네 번째 신청자가 시로코면 카인 세 명은 마을에 남는다.
	for (auto* pPlayer : Players)
	{
		CHECK(pPlayer->Request(C2S_ENTER{ROOM_MODE::MATCH}).phase == "queue");
	}

	Server.Step(16);
	Sync_Chat(Players);

	for (auto* pPlayer : Players)
	{
		const auto& State = pPlayer->latest;
		CHECK(State.map == "dock" && State.phase == "queue");
		CHECK(State.party == (pPlayer == &Siroco ? 1 : 3));
	}

	// 시로코에서 취소하고 단독 연습로 가도 카인의 대기 인원은 그대로다.
	CHECK(Siroco.Request(C2S_RETURN_TOWN{}).players.size() == 1);

	const auto Raid = Siroco.Enter(ROOM_MODE::RAID);
	CHECK(Raid.map == "vault" && Raid.players.size() == 1 && Raid.players.front().id == "p4");
	Sync_Chat(Players);
	CHECK(First.latest.phase == "queue" && First.latest.party == 3);
	CHECK(Siroco.Request(C2S_RETURN_TOWN{}).players.size() == 1);
	CHECK(Second.Request(C2S_RETURN_TOWN{}).players.size() == 3);
	CHECK(First.Advance(2).party == 2);
	Server.Stop();
}

static void Check_ChatScopes(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	Data["chat"] = {{"maxCharacters", 80}, {"cooldownTicks", 0}};

	CServer Server(Exe, WriteCatalog(Dir, Data));
	CPeer Town(Server), Venus(Server), Channel8(Server), Siroco(Server);
	const std::vector<CPeer*> Players{&Town, &Venus, &Channel8, &Siroco};
	Town.Create("p1");
	Venus.Create("p2");
	Channel8.Create("p3");
	Siroco.Create("p4", 0, 0, "시로코모험가", "siroco");

	// 다른 캐릭터를 생성하는 동안 앞선 연결에 쌓인 마을 상태를 먼저 소비한다.
	Sync_Chat(Players);
	CHECK(Channel8.Request(C2S_CHANGE_CHANNEL{8}).channel == 8);
	Sync_Chat(Players);
	CHECK(Venus.Request(C2S_VENUS{VENUS_ACTION::TRAVEL}).venus.lobby);
	Sync_Chat(Players);

	// 같은 dock에서도 베누스 대기실은 방이 다르다. 각 단계에서 예상 밖의 수신이 한 건이라도 있으면 실패한다.
	CHECK(!Town.Request<S2C_NOTICE>(C2S_CHAT{"/모집 　"}).message.empty());
	CHECK(Town.Request<S2C_CHAT>(C2S_CHAT{"마을"}).text == "마을");
	Sync_Chat(Players);

	const auto Line = Town.Request<S2C_CHAT>(C2S_CHAT{"/채널 반갑습니다"});
	CHECK(Line.text == "/채널 반갑습니다" && Venus.Expect<S2C_CHAT>() == Line);
	Sync_Chat(Players);

	for (const auto& Text : {"/모집 베누스", "/메가폰 즐거운 하루"})
	{
		const auto Broadcast = Channel8.Request<S2C_CHAT>(C2S_CHAT{Text});
		CHECK(Broadcast.text == Text && Town.Expect<S2C_CHAT>() == Broadcast && Venus.Expect<S2C_CHAT>() == Broadcast);
		Sync_Chat(Players);
	}

	Server.Stop();
}

static void Check_PartyChat(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	Data["chat"] = {{"maxCharacters", 96}, {"cooldownTicks", 0}};

	CServer Server(Exe, WriteCatalog(Dir, Data));
	CPeer First(Server), Second(Server), Third(Server), Fourth(Server);
	const std::vector<CPeer*> Players{&First, &Second, &Third, &Fourth};
	First.Create("p1");
	Second.Create("p2");
	Third.Create("p3");
	Fourth.Create("p4");
	Sync_Chat(Players);

	for (auto* pPlayer : Players)
	{
		pPlayer->Send(C2S_ENTER{ROOM_MODE::MATCH});
		pPlayer->Sync();
	}

	Server.Step(16);
	Sync_Chat(Players);

	for (auto* pPlayer : Players)
	{
		CHECK(pPlayer->latest.map == "vault" && pPlayer->latest.party == 4);
	}

	// 같은 서버 네 명이 한 방에서 수신한다. 쿨다운 0은 같은 틱의 두 건을 모두 허용한다.
	std::string strLongest;

	for (int i = 0; i < 96; ++i)
	{
		strLongest += "\U0001f4ac";
	}

	CHECK(strLongest.size() == MAX_CHAT_TEXT_BYTES);

	for (int i = 0; i < 2; ++i)
	{
		const auto Message = First.Request<S2C_CHAT>(C2S_CHAT{strLongest});
		CHECK(Message.sender == First.latest.profile.name && Message.text == strLongest && Message.map == "vault");
		CHECK(Second.Expect<S2C_CHAT>() == Message);
		CHECK(Third.Expect<S2C_CHAT>() == Message);
		CHECK(Fourth.Expect<S2C_CHAT>() == Message);
	}

	Sync_Chat(Players);
	CHECK(Third.Request(C2S_RETURN_TOWN{}).phase == "town");

	const auto Remaining = Second.Request<S2C_CHAT>(C2S_CHAT{"셋이 남았습니다"});
	CHECK(First.Expect<S2C_CHAT>() == Remaining);
	CHECK(Fourth.Expect<S2C_CHAT>() == Remaining);
	Sync_Chat(Players);
	Server.Stop();
}

static void Check_ChatPackets(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer Sender(Server), BadText(Server), BadDirection(Server);

	// 잘못된 UTF-8과 발신자를 직접 지정한 서버 전용 패킷은 기존 수신기에서 해당 연결만 종료한다.
	auto Bytes = Frame(C2S_CHAT{"가"});
	Bytes.back() = 0xff;
	BadText.Write(Bytes);
	CHECK(BadText.Ended());
	BadDirection.Send(S2C_CHAT{"다른사람", "본문", "dock"});
	CHECK(BadDirection.Ended());
	Sender.Sync();
	Server.Stop();
}

void Chat_Cases(const fs::path& Exe, const fs::path& File)
{
	const auto Data = Catalog(File);
	Check_ChatPolicy(Exe, Data);
	Check_SeparateServers(Exe, File);
	Check_ChatScopes(Exe, Data);
	Check_PartyChat(Exe, Data);
	Check_ChatPackets(Exe, File);

	CTempDirectory Dir;
	auto Invalid = Data;
	Invalid["chat"]["maxCharacters"] = 97;

	CServer Length(Exe, WriteCatalog(Dir, Invalid), L":memory:", true, "chat.maxCharacters");
	Invalid["chat"] = {{"maxCharacters", 80}, {"cooldownTicks", 201}};

	CServer Cooldown(Exe, WriteCatalog(Dir, Invalid), L":memory:", true, "chat.cooldownTicks");
	std::puts(
		"chat OK: room, channel, recruit, megaphone, server isolation, party, sender, UTF-8, text limits and cooldown");
}

NS_END
