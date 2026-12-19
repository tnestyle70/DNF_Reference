#include "ServerData.h"
#include "../../Test_Defines.h"
#include "../../../Server/Private/ClientSession.h"

NS_BEGIN(Harness)

static void Check_Lobby(const fs::path& exe, const fs::path& file)
{
	CServer server(exe, file);
	CPeer peer(server, false);
	auto hello = Frame(C2S_HELLO{PROTOCOL_VERSION});
	const auto slotsFrame = Frame(C2S_SLOT_LIST{"p1", "cain"});
	const auto finalByte = hello.size() - 1;

	for (std::size_t i = 0; i < finalByte; ++i)
	{
		peer.Write(std::span(hello).subspan(i, 1));
	}

	hello.insert(hello.end(), slotsFrame.begin(), slotsFrame.end());
	peer.Write(std::span(hello).subspan(finalByte));
	CHECK(peer.Expect<S2C_HELLO>().protocolVersion == PROTOCOL_VERSION);

	const auto slots = peer.Expect<S2C_SLOT_LIST>().slots;
	CHECK(slots.size() == 25);

	for (const auto& slot : slots)
	{
		CHECK(!slot.created);
	}

	peer.Denied(C2S_LOGIN{"p1", "cain", 5});

	const auto trial = peer.Trial("p1", 5, 0);
	CHECK(trial.trial && trial.practice);
	peer.Denied(C2S_CREATE_CHARACTER{"검사새싹"});
	peer.Advance(16);
	peer.Denied(C2S_RETURN_TOWN{});
	peer.Denied(C2S_CREATE_CHARACTER{"!"});
	peer.Request(C2S_SKILL_TREE{"focus"});

	const auto state = peer.Request(C2S_CREATE_CHARACTER{"검사새싹"});
	CHECK(
		state.profile.slotIndex == 5 && state.job == 0 && state.phase == "town" && state.profile.gold == 500 &&
		state.profile.tree == "focus");

	CPeer duplicate(server);
	duplicate.Denied(C2S_LOGIN{"p1", "cain", 5});

	CPeer other(server);
	other.Trial("p2");
	other.Advance(16);
	other.Denied(C2S_CREATE_CHARACTER{"검사새싹"});
	CHECK(other.Request(C2S_CREATE_CHARACTER{"겨울모험가"}).players.size() == 2);

	// 잘못된 bool과 버전은 해당 연결에서만 수신을 종료한다.
	CPeer badBool(server);
	auto invalid = Frame(C2S_PRACTICE_TARGETS{false});
	invalid.back() = 2;
	badBool.Write(invalid);
	CHECK(badBool.Ended());

	CPeer badVersion(server, false);
	invalid = Frame(C2S_HELLO{PROTOCOL_VERSION});
	++invalid[6];
	badVersion.Write(invalid);
	CHECK(badVersion.Ended());
	other.Sync();
	server.Stop();
}

class CUdp final
{
public:
	CUdp() : value(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP))
	{
		CHECK(value != INVALID_SOCKET);
	}

	~CUdp()
	{
		closesocket(value);
	}
	CUdp(const CUdp&) = delete;
	CUdp& operator=(const CUdp&) = delete;
	void Connect(unsigned short port)
	{
		const DWORD timeout = 1200;
		CHECK(
			setsockopt(value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout)) == 0);

		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_port = htons(port);
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		CHECK(connect(value, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
	}

	void Move(const CPeer& Peer, std::uint32_t sequence, std::int8_t dx, std::int8_t dy)
	{
		std::vector<std::uint8_t> bytes;
		CHECK(Write_Datagram(DATAGRAM_MOVE{Peer.token, sequence, dx, dy}, bytes));

		const auto size = static_cast<int>(bytes.size());
		CHECK(send(value, reinterpret_cast<const char*>(bytes.data()), size, 0) == size);

		std::array<std::uint8_t, MAX_DATAGRAM_SIZE> buffer{};
		const int n = recv(value, reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0);
		DATAGRAM_MOVE_ACK Ack;
		CHECK(n > 0 && Read_Datagram(std::span(buffer).first(n), Ack) && Ack.iSequence == sequence);
	}

	SOCKET value;
};

// 수동 시계의 다음 틱 전에 누름과 뗌을 모두 보낸다. 정수 좌표와 한 걸음 차이의 경계를 재현한다.
void Tap_Move(const CServer& Server, const CPeer& Peer, std::uint32_t& sequence, std::int8_t dx, std::int8_t dy)
{
	CUdp Socket;
	Socket.Connect(Server.udp);
	Socket.Move(Peer, ++sequence, dx, dy);
	Socket.Move(Peer, ++sequence, 0, 0);
}

// 4 콘텐츠 틱에 한 칸인 기본 이동은 30Hz로 나누면 한 번에 1/6칸이다.
static constexpr double MOVE_STEP = 1. / 6.;

static bool Near_Position(double dActual, double dExpected)
{
	return std::abs(dActual - dExpected) < .001;
}

// 자동 시계의 순번·만료 검사와 별도로, 각 입력의 UDP 수신 확인 후에만 수동 시계를 진행한다.
static void Check_MovementCadence(const fs::path& exe, const fs::path& file)
{
	CServer Server(exe, file);
	CPeer Peer(Server);
	CUdp Socket;
	Socket.Connect(Server.udp);

	std::uint32_t sequence{};
	const auto Send = [&](std::int8_t dx, std::int8_t dy = 0)
	{
		Socket.Move(Peer, ++sequence, dx, dy);
	};

	const auto At = [](const S2C_STATE& State, double x, double y)
	{
		const auto& Actor = Hero(State);

		return Actor.Has_ValidOffsets() && Near_Position(Actor.World_X(), x) && Near_Position(Actor.World_Y(), y);
	};
	const auto Check_Directions = [&](const S2C_STATE& Start)
	{
		const auto& Origin = Hero(Start);
		const auto x = Origin.x, y = Origin.y;
		CHECK(Origin.stepTicks == 4 && At(Start, x, y));

		// 이동이 먼저 일어나면 직전 콘텐츠 틱 번호로 첫 표본이 온다. 정지 중복은 추가 이동을 만들지 않는다.
		Send(1);
		Send(0);
		Send(0);

		const auto First = Peer.Advance(1);
		CHECK(First.tick >= Start.tick && First.tick <= Start.tick + 1 && Hero(First).stepTicks == 1);
		CHECK(Hero(First).x == x && At(First, x + MOVE_STEP, y));
		Send(-1);
		Send(0);
		CHECK(At(Peer.Advance(1), x, y));

		// 100ms마다 방향을 갱신한다. 마지막 상태만 남기는 Advance 대신 TCP 경계까지 모든 위치를 읽는다.
		// 같은 콘텐츠 틱에 위치가 둘 도착해도 둘 다 확인해야 1초 동안 30번, 총 5칸이 검증된다.
		int iSamples{};

		for (int i = 0; i < 10; ++i)
		{
			Send(1);
			Server.Step(2);
			Peer.Send(C2S_HELLO{PROTOCOL_VERSION});

			for (;;)
			{
				const auto Packet = Peer.Read();

				if (std::holds_alternative<S2C_HELLO>(Packet))
				{
					break;
				}

				const auto* pState = std::get_if<S2C_STATE>(&Packet);
				CHECK(pState && Hero(*pState).stepTicks == 1);
				++iSamples;
				CHECK(At(*pState, x + iSamples * MOVE_STEP, y));
			}

			CHECK(iSamples == (i + 1) * 3);
		}

		CHECK(iSamples == 30 && At(Peer.latest, x + 5., y));
		std::printf(
			"manual %s hold: %d positions, %.2f cells in 1s\n",
			Start.trial ? "trial" : "town",
			iSamples,
			Hero(Peer.latest).World_X() - x);

		Send(-1);
		CHECK(At(Peer.Advance(2), x + 4.5, y));
		Send(0);
		Send(0, -1);
		Send(0);

		const double dX = x + 4.5, dY = y - MOVE_STEP;
		CHECK(At(Peer.Advance(2), dX, dY));

		// 100ms의 대각 이동 거리는 수평 이동과 같은 반 칸이다.
		const double d = .5 / std::sqrt(2.);
		Send(1, 1);
		CHECK(At(Peer.Advance(2), dX + d, dY + d));
		Send(-1, -1);
		CHECK(At(Peer.Advance(2), dX, dY));
		Send(-1, -1);
		Send(0);
		CHECK(At(Peer.Advance(2), dX, dY));

		// 짝수 콘텐츠 틱이면 다음 이동은 2프레임 뒤, 홀수면 1프레임 뒤다. 15프레임 이내에 7번 또는 8번 걷는다.
		const int iSteps = Start.tick % 2 ? 8 : 7;
		const double dEndX = dX - iSteps * MOVE_STEP;
		Send(-1);
		CHECK(At(Peer.Advance(6), dEndX, dY));
		CHECK(At(Peer.Advance(4), dEndX, dY));
	};

	Peer.Trial();

	const auto Trial = Peer.Advance(16);
	CHECK(Trial.trial && Trial.practice && Trial.phase == "battle" && At(Trial, 3., 6.));
	Check_Directions(Trial);

	// 시작과 같은 짝수 틱이다. 현재 판정 칸의 중심까지 (-2, 1) 방향으로 한 번에 1/6칸을 걷는다.
	const auto Click = Peer.Request(C2S_WALK{6, 6});
	CHECK(Click.destination && At(Click, 6. + 2. * MOVE_STEP, 6. - MOVE_STEP));

	const double d = MOVE_STEP / std::sqrt(5.);
	CHECK(At(Peer.Advance(1), 6. + 2. * (MOVE_STEP - d), 6. - MOVE_STEP + d));

	// 수련장과 마을 검사를 각각 짝수와 홀수 콘텐츠 틱에서 시작해 두 만료 경계를 모두 확인한다.
	const auto Arrived = Peer.Advance(3);
	CHECK(At(Arrived, 6., 6.) && !Arrived.destination);

	// 수련장 배경에는 산호 여울의 (15, 6), (16, 6) 장애물이 없다. 방향을 누른 채 그 자리를 통과한다.
	for (int i = 0; i < 23; ++i)
	{
		Send(1);
		CHECK(At(Peer.Advance(2), 6. + (i + 1) * .5, 6.));
	}

	Send(0);
	CHECK(At(Peer.Advance(4), 17.5, 6.));

	// 수련장에서 남은 소수점 위치는 새 방에 가져가지 않는다. 우클릭은 기존 한 칸과 4틱 간격을 지킨다.
	const auto Town = Peer.Request(C2S_CREATE_CHARACTER{"이동검사"});
	const auto& Origin = Hero(Town);
	CHECK(Town.phase == "town" && At(Town, Origin.x, Origin.y));
	Peer.Request(C2S_WALK{Origin.x + 2, Origin.y});
	CHECK(At(Peer.Advance(1), Origin.x + 1, Origin.y));
	CHECK(At(Peer.Advance(3), Origin.x + 1, Origin.y));

	const auto Next = Peer.Advance(1);
	CHECK(Next.tick == Town.tick + 5 && At(Next, Origin.x + 2, Origin.y) && !Next.destination);
	CHECK(Trial.tick % 2 == 0 && Next.tick % 2 == 1);
	Check_Directions(Next);

	// 마을 왼쪽 경계에서 막힌 탭은 사라지고 반대 입력은 다음 틱부터 유효하다.
	Peer.Request(C2S_WALK{0, Origin.y});

	const auto Edge = Peer.Advance(static_cast<unsigned>(Origin.x + 8) * 4);
	CHECK(At(Edge, 0., Origin.y) && !Edge.destination);
	Send(-1);
	Send(0);
	CHECK(At(Peer.Advance(1), 0., Origin.y));
	Send(1);
	Send(0);
	CHECK(At(Peer.Advance(1), MOVE_STEP, Origin.y));
	CHECK(At(Peer.Advance(6), MOVE_STEP, Origin.y));
	std::puts(
		"PASS trial and town UDP: tap, hold through training field, reverse, diagonal, stop, expiry, boundary, click");
	Server.Stop();
}

// 자동 시계에서 실제 UDP 왕복과 좌표가 바뀐 TCP 표본 수신을 따로 잰다.
// 테스트 장비의 부하에 따라 절대 시간은 달라지므로 첫 표본의 1회 이동과 정지를 검사한다.
static void Check_LocalMovementDelay(CPeer& Peer, CUdp& Socket, std::uint32_t& iSequence)
{
	using Clock = std::chrono::steady_clock;
	const auto Send = [&](std::int8_t dx)
	{
		std::vector<std::uint8_t> bytes;
		CHECK(Write_Datagram(DATAGRAM_MOVE{Peer.token, ++iSequence, dx, 0}, bytes));

		const auto n = static_cast<int>(bytes.size());
		CHECK(send(Socket.value, reinterpret_cast<const char*>(bytes.data()), n, 0) == n);
	};
	const auto Receive = [&](std::uint32_t iExpected)
	{
		std::array<std::uint8_t, MAX_DATAGRAM_SIZE> buffer{};
		const auto n = recv(Socket.value, reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0);
		DATAGRAM_MOVE_ACK Ack;
		CHECK(n > 0 && Read_Datagram(std::span(buffer).first(n), Ack) && Ack.iSequence == iExpected);
	};

	for (int i = 0; i < 10; ++i)
	{
		const auto iTick = Peer.latest.tick;
		const auto dStartX = Hero(Peer.latest).World_X();
		const std::int8_t dx = i % 2 ? 1 : -1;
		Sleep(5 * i);

		const auto Start = Clock::now();
		Send(dx);
		Send(0);
		Receive(iSequence - 1);

		const auto Receipt = Clock::now();
		Receive(iSequence);

		while (Peer.latest.tick < iTick + 10 && Hero(Peer.latest).World_X() == dStartX)
		{
			Peer.Expect<S2C_STATE>();
		}

		const auto Changed = Clock::now();
		CHECK(Near_Position(Hero(Peer.latest).World_X(), dStartX + dx * MOVE_STEP));
		using Milliseconds = std::chrono::duration<double, std::milli>;
		std::printf(
			"loopback %s tap %d: UDP %.2f ms, TCP position %.2f ms, tick +%llu\n",
			Peer.latest.trial ? "trial" : "town",
			i + 1,
			Milliseconds(Receipt - Start).count(),
			Milliseconds(Changed - Start).count(),
			static_cast<unsigned long long>(Peer.latest.tick - iTick));

		while (Peer.latest.tick < iTick + 6)
		{
			Peer.Expect<S2C_STATE>();
		}

		CHECK(Near_Position(Hero(Peer.latest).World_X(), dStartX + dx * MOVE_STEP));
	}
}

static void Check_Datagram(const fs::path& exe, const fs::path& file)
{
	CServer server(exe, file, L":memory:", false);
	CPeer peer(server);
	peer.Trial();

	while (peer.latest.phase != "battle")
	{
		peer.Expect<S2C_STATE>();
	}

	const auto origin = Hero(peer.latest);
	const auto tick = peer.latest.tick;
	CUdp socket;
	socket.Connect(server.udp);

	for (const auto [seq, dx] : std::array<std::pair<unsigned, int>, 4>{{{5, 1}, {4, -1}, {5, -1}, {6, 90}}})
	{
		std::vector<std::uint8_t> bytes;
		CHECK(Write_Datagram(DATAGRAM_MOVE{peer.token, seq, static_cast<std::int8_t>(dx == 90 ? 0 : dx), 0}, bytes));

		if (dx == 90)
		{
			bytes.at(22) = 90;
		}

		CHECK(
			send(socket.value, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()), 0) ==
			static_cast<int>(bytes.size()));
	}

	std::array<std::uint8_t, MAX_DATAGRAM_SIZE> buffer{};
	int n = recv(socket.value, reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0);
	DATAGRAM_MOVE_ACK ack;
	CHECK(n > 0 && Read_Datagram(std::span(buffer).first(n), ack) && ack.iSequence == 5);

	while (peer.latest.tick < tick + 16)
	{
		peer.Expect<S2C_STATE>();
	}

	const auto stopped = Hero(peer.latest);

	// 자동 시계는 수신 프레임의 홀짝을 고정할 수 없다.
	const double dMoved = stopped.World_X() - origin.World_X();
	CHECK(
		stopped.World_Y() == origin.World_Y() &&
		(Near_Position(dMoved, 7 * MOVE_STEP) || Near_Position(dMoved, 8 * MOVE_STEP)));

	while (peer.latest.tick < tick + 24)
	{
		peer.Expect<S2C_STATE>();
	}

	CHECK(Hero(peer.latest).World_X() == stopped.World_X());

	fd_set reads{};
	FD_ZERO(&reads);
	FD_SET(socket.value, &reads);

	timeval now{};
	CHECK(select(0, &reads, nullptr, nullptr, &now) == 0);

	std::uint32_t iSequence = ack.iSequence;
	Check_LocalMovementDelay(peer, socket, iSequence);
	peer.Send(C2S_CREATE_CHARACTER{"자동시계"});

	while (peer.latest.phase != "town")
	{
		peer.Expect<S2C_STATE>();
	}

	Check_LocalMovementDelay(peer, socket, iSequence);
	server.Stop();
}

static void Check_Backpressure()
{
	// 쓰기를 멈춘 세션의 송신 큐를 정확히 상한까지 채운다. 다른 세션의 큐는 계속 입력을 받는다.
	Server::CClientSession slow(1, Server::CSocket(INVALID_SOCKET));
	Server::CClientSession healthy(2, Server::CSocket(INVALID_SOCKET));

	for (int i = 0; i < 4; ++i)
	{
		CHECK(slow.Queue_Send(std::vector<std::uint8_t>(MAX_S2C_PACKET_SIZE, 0)));
	}

	CHECK(slow.Can_Read() && slow.Has_Output());
	CHECK(!slow.Queue_Send({1}) && !slow.Can_Read());
	CHECK(healthy.Queue_Send(Frame(S2C_HELLO{PROTOCOL_VERSION})) && healthy.Can_Read());
}

static void Check_ThreeSkillCatalog(const fs::path& exe, json catalog)
{
	CTempDirectory directory;
	// 구형 문서에는 효과 ID를 참조하는 스킬 판정 표도 없다.
	catalog.erase("playerHits");
	auto& classes = catalog.at("classes");
	classes[0].erase("additionalSkills");

	for (auto& job : classes)
	{
		auto& skills = job.at("skills");
		skills.erase(skills.begin() + 3, skills.end());

		for (auto& skill : skills)
		{
			skill.erase("iconId");
			skill.erase("effectId");
		}
	}

	CServer server(exe, WriteCatalog(directory, catalog));
	CPeer peer(server);
	const auto state = peer.Trial();
	CHECK(!state.skills.empty() && !state.skills.front().iconId && !state.skills.front().effectId);
	server.Stop();
}

int Run_Movement(const fs::path& exe, const fs::path& file)
{
	Check_MovementCadence(exe, file);
	Check_Datagram(exe, file);

	return 0;
}

int Run_Server(const fs::path& exe, const fs::path& file)
{
	CHECK(fs::is_regular_file(exe) && fs::is_regular_file(file));
	Check_Backpressure();
	Check_Lobby(exe, file);
	Run_Movement(exe, file);

	const auto catalog = Catalog(file);
	Check_ThreeSkillCatalog(exe, catalog);

	{
		CTempDirectory dir;
		auto invalid = catalog;
		invalid["patterns"][0]["windup"] = invalid.at("period");

		CServer rejected(exe, WriteCatalog(dir, invalid), L":memory:", true, "patterns[0].windup");
	}

	Combat_Cases(exe, file);
	Chat_Cases(exe, file);
	Economy_Cases(exe, file);
	Run_Party(exe, file);
	std::puts(
		"server OK: protocol admission, slow reader queue, UDP movement/expiry, 45 skills, navigation, cues, catalog validation, SQLite migration/restart/rollback, gear and receipt replay");

	return 0;
}

NS_END
