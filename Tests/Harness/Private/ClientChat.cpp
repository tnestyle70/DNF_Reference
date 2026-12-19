#include "ServerFixture.h"
#include "NetworkManager.h"

#include "../../Test_Defines.h"

NS_BEGIN(Harness)

using Client::CNetworkManager;

// 실제 Client의 프레임 시작과 같은 Tick이다. Send는 전송 큐에 넣기만 하므로 소켓의 송수신과
// CReplication::Apply가 끝날 때까지 돌린다. 서버가 응답하지 않으면 단계별로 5초 안에 실패한다.
static void Tick_Client(CNetworkManager& Network, ULONGLONG iDeadline)
{
	CHECK(GetTickCount64() < iDeadline);
	Network.Tick();
	CHECK(Network.Get_Status() != CNetworkManager::STATUS::FAILED);
	CHECK(Network.Get_Replication().Get_Notice().empty());
	Sleep(1);
}

static void Wait_Phase(CNetworkManager& Network, std::string_view strPhase)
{
	const auto iDeadline = GetTickCount64() + 5000;

	for (;;)
	{
		const auto* pState = Network.Get_Replication().Get_State();

		if (pState && pState->phase == strPhase)
		{
			return;
		}

		Tick_Client(Network, iDeadline);
	}
}

static void Wait_Chat(CNetworkManager& Network, std::size_t iLines)
{
	const auto iDeadline = GetTickCount64() + 5000;

	while (Network.Get_Replication().Get_ChatMessages().size() < iLines)
	{
		Tick_Client(Network, iDeadline);
	}

	CHECK(Network.Get_Replication().Get_ChatMessages().size() == iLines);
}

// 임시 서버의 가방과 캐릭터는 메모리에만 존재한다. p1은 게임의 네트워크 관리자, p2는 검사용 TCP 상대다.
static void Enter_Town(CServer& Server, CNetworkManager& Network, CPeer& Peer)
{
	CHECK(Network.Connect("127.0.0.1", Server.tcp, Server.udp));

	const auto iDeadline = GetTickCount64() + 5000;

	while (Network.Get_Status() != CNetworkManager::STATUS::ONLINE)
	{
		Tick_Client(Network, iDeadline);
	}

	std::printf(
		"[1/6] TCP 127.0.0.1:%u  C2S_HELLO(%u) -> S2C_HELLO(%u)  version=%u  ONLINE\n",
		static_cast<unsigned>(Server.tcp),
		static_cast<unsigned>(C2S_HELLO::Type),
		static_cast<unsigned>(S2C_HELLO::Type),
		static_cast<unsigned>(PROTOCOL_VERSION));

	// 체험 입장 응답을 확인한 뒤 서버 시계를 진행한다. 전투 단계부터 캐릭터 생성 요청을 받는다.
	Peer.Create("p2", 0, 0, "나래");
	CHECK(Network.Send(C2S_TRIAL{"p1", "cain", 0, std::uint8_t{0}}));
	Wait_Phase(Network, "loading");
	CHECK(Network.Get_Replication().Get_Token().has_value());
	Server.Step(16);
	Wait_Phase(Network, "battle");

	const auto& Replication = Network.Get_Replication();
	CHECK(Replication.Get_State()->trial);
	std::printf(
		"[2/6] C2S_TRIAL(%u) -> S2C_WELCOME(%u) -> S2C_STATE(%u)  phase=%s\n",
		static_cast<unsigned>(C2S_TRIAL::Type),
		static_cast<unsigned>(S2C_WELCOME::Type),
		static_cast<unsigned>(S2C_STATE::Type),
		Replication.Get_State()->phase.c_str());

	CHECK(Network.Send(C2S_CREATE_CHARACTER{"하늘"}));
	Wait_Phase(Network, "town");
	Peer.Sync();

	const auto& State = *Replication.Get_State();
	CHECK(State.profile.created && State.profile.name == "하늘" && State.map == "dock" && State.players.size() == 2);
	std::printf(
		"[3/6] C2S_CREATE_CHARACTER(%u) -> S2C_STATE(%u)  name=%s  map=%s  players=%zu\n",
		static_cast<unsigned>(C2S_CREATE_CHARACTER::Type),
		static_cast<unsigned>(S2C_STATE::Type),
		State.profile.name.c_str(),
		State.map.c_str(),
		State.players.size());
}

static void Exchange_Chat(CNetworkManager& Network, CPeer& Peer)
{
	const auto& Replication = Network.Get_Replication();
	const auto iBefore = Replication.Get_ChatRevision();
	CHECK(Replication.Get_ChatMessages().empty());

	// 보내는 쪽은 본문만 지정한다. 상대가 받은 이름과 맵은 서버가 p1의 현재 세션에서 붙인 값이다.
	const C2S_CHAT Request{"봄"};
	CHECK(Network.Send(Request));

	// 다음 Tick을 호출하기 전에 다른 소켓이 받아야 한 프레임 대기를 실제로 없앤 것이다.
	const auto iStart = GetTickCount64();
	Network.Flush_Input();

	const auto Received = Peer.Expect<S2C_CHAT>();
	std::printf("chat send to peer without client Tick %llu ms\n", GetTickCount64() - iStart);
	Wait_Chat(Network, 1);
	CHECK(Received.sender == "하늘" && Received.text == Request.text && Received.map == "dock");
	CHECK(Replication.Get_ChatMessages().front() == Received);

	// Frame은 전송 없이 같은 Shared 직렬화기로 헤더를 포함한 패킷 길이만 측정한다.
	std::printf(
		"[4/6] C2S_CHAT(%u) %zu B -> S2C_CHAT(%u) %zu B  peer received [%s] %s: %s  UTF-8=%zu B\n",
		static_cast<unsigned>(C2S_CHAT::Type),
		Frame(Request).size(),
		static_cast<unsigned>(S2C_CHAT::Type),
		Frame(Received).size(),
		Received.map.c_str(),
		Received.sender.c_str(),
		Received.text.c_str(),
		Received.text.size());

	// p2의 답장이 p1의 전투 상태를 덮지 않고 기존 한 줄 뒤에 추가되는지 확인한다.
	const auto Reply = Peer.Request<S2C_CHAT>(C2S_CHAT{"꽃"});
	Wait_Chat(Network, 2);

	const auto& History = Replication.Get_ChatMessages();
	CHECK(Reply.sender == "나래" && Reply.text == "꽃" && Reply.map == "dock");
	CHECK(History.front() == Received && History.back() == Reply);
	CHECK(Replication.Get_ChatRevision() == iBefore + 2);
	CHECK(Replication.Get_State() && Replication.Get_State()->phase == "town");
	std::printf(
		"[5/6] C2S_CHAT(%u) -> S2C_CHAT(%u)  client received [%s] %s: %s  UTF-8=%zu B  history=%zu\n",
		static_cast<unsigned>(C2S_CHAT::Type),
		static_cast<unsigned>(S2C_CHAT::Type),
		History.back().map.c_str(),
		History.back().sender.c_str(),
		History.back().text.c_str(),
		History.back().text.size(),
		History.size());
}

int Run_Chat(const fs::path& Exe, const fs::path& File)
{
	// 한 프레임에 같은 공지가 여러 번 와도 접수 순서를 보존한다. 필드의 임시 문구만 지워 본다.
	Client::CReplication History;

	for (int i = 0; i < 52; ++i)
	{
		Shared::TCP_MESSAGE Message = Shared::S2C_NOTICE{std::to_string(i / 2)};
		CHECK(History.Apply(Message));
	}

	History.Clear_Notice();
	CHECK(History.Get_RecentNotice().empty() && History.Get_NoticeRevision() == 52);
	CHECK(History.Get_NoticeHistory().size() == 50 && History.Get_NoticeHistory().front() == "1");
	CHECK(History.Get_NoticeHistory().back() == "25" && History.Get_NoticeHistory()[48] == "25");
	History.Reset();
	CHECK(History.Get_NoticeHistory().empty());

	CServer Server(Exe, File);
	CPeer Peer(Server);
	auto& Network = CNetworkManager::Get();
	const UINT iPreviousCP = GetConsoleOutputCP();

	if (iPreviousCP)
	{
		SetConsoleOutputCP(CP_UTF8);
	}

	try
	{
		Enter_Town(Server, Network, Peer);
		Exchange_Chat(Network, Peer);
	}
	catch (...)
	{
		Network.Close();

		if (iPreviousCP)
		{
			SetConsoleOutputCP(iPreviousCP);
		}

		throw;
	}

	if (iPreviousCP)
	{
		SetConsoleOutputCP(iPreviousCP);
	}

	// 같은 관리자에 다음 계정으로 연결해도 직전 대화가 남지 않아야 한다.
	const auto iBeforeClose = Network.Get_Replication().Get_ChatRevision();
	Network.Close();

	const auto& Cleared = Network.Get_Replication();
	CHECK(Network.Get_Status() == CNetworkManager::STATUS::OFFLINE);
	CHECK(!Cleared.Get_State() && !Cleared.Get_Token() && Cleared.Get_ChatMessages().empty());
	CHECK(Cleared.Get_ChatRevision() == iBeforeClose + 1);
	Server.Stop();
	std::printf("[6/6] Close -> OFFLINE  history=%zu  chat OK\n", Cleared.Get_ChatMessages().size());

	return 0;
}

NS_END
