#include "ServerApp.h"
#include "DuelFrames.h"
#include "Catalog.h"
#include "PlayerStore.h"
#include "SelectService.h"
#include "Session_Manager.h"
#include "World.h"

#include <windows.h>
#include <timeapi.h>

#pragma comment(lib, "winmm.lib")

NS_BEGIN(Server)

// 실시간 서버의 select와 방 대기가 Windows 기본 타이머 간격까지 늘어나는 것을 줄인다.
// 성공한 요청만 종료 시 돌려준다. 실패해도 판정 시계는 기존 단조 시계로 유지한다.
class CServerTimerResolution final
{
public:
	explicit CServerTimerResolution(bool bRealtime)
		: m_bActive(bRealtime && timeBeginPeriod(1) == TIMERR_NOERROR)
	{
	}
	CServerTimerResolution(const CServerTimerResolution&) = delete;
	CServerTimerResolution& operator=(const CServerTimerResolution&) = delete;

	~CServerTimerResolution()
	{
		if (m_bActive)
		{
			timeEndPeriod(1);
		}
	}

private:
	const bool m_bActive;
};

static volatile LONG StopRequested = 0;

static BOOL WINAPI On_ConsoleSignal(DWORD signal)
{
	if (signal == CTRL_C_EVENT || signal == CTRL_BREAK_EVENT)
	{
		InterlockedExchange(&StopRequested, 1);

		return TRUE;
	}

	return FALSE;
}

// 수동 시계는 표준 입력을 소유한 시험 프로세스만 진행시킨다. 배포 게임의 패킷에는 시계 명령이 없다.
static bool Read_Control(string& pending, bool manual, int& ticks)
{
	const auto input = GetStdHandle(STD_INPUT_HANDLE);
	DWORD available = 0;

	if (!PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr))
	{
		return false;
	}

	if (available)
	{
		char buffer[512];
		DWORD read = 0;

		if (!ReadFile(input, buffer, min<DWORD>(available, sizeof(buffer)), &read, nullptr) || read == 0)
		{
			return false;
		}

		pending.append(buffer, read);
	}

	size_t end;

	while ((end = pending.find('\n')) != string::npos)
	{
		auto line = pending.substr(0, end);

		pending.erase(0, end + 1);

		if (!line.empty() && line.back() == '\r')
		{
			line.pop_back();
		}

		if (line == "stop")
		{
			return false;
		}

		if (manual && line.starts_with("tick "))
		{
			int value = 0;
			const auto last = line.data() + line.size();
			const auto parsed = from_chars(line.data() + 5, last, value);

			if (parsed.ptr != last || parsed.ec != errc() || value < 0 || value > 100000)
			{
				throw invalid_argument("수동 틱 범위 초과");
			}

			ticks = value;
			break;
		}
	}

	return pending.size() <= 4096;
}

// 소켓 작업자가 넘긴 순서를 유지한다. 방·SQLite와 Session 포인터는 이 스레드에서만 접근한다.
static void Handle_Inbound(const INBOUND_MESSAGE& input, CWorld& world,
	map<Shared::SESSION_ID, Session>& players, CSession_Manager& sockets, CSelectService& network)
{
	// 판단 1. 네트워크 작업자가 연 소켓에 해당하는 게임 세션을 처음 한 번만 만든다.
	if (input.kind == INBOUND_KIND::OPENED)
	{
		players.try_emplace(input.session, input.session, sockets);
		return;
	}

	// 판단 2. UDP는 연결 번호 대신 로그인 토큰으로 발신자를 찾는다. 승인된 표본만 보낸 주소로 응답한다.
	if (input.kind == INBOUND_KIND::DATAGRAM)
	{
		const auto& move = get<Shared::DATAGRAM_MOVE>(input.payload);

		if (world.Move(move))
		{
			network.Queue_Ack(input.remote, {move.iSequence});
		}

		return;
	}

	// 판단 3. 이미 닫힌 연결의 명령을 새 세션에 전달하지 않는다. 종료 시 방의 참조를 먼저 끊는다.
	auto player = players.find(input.session);

	if (player == players.end())
	{
		return;
	}

	if (input.kind == INBOUND_KIND::CLOSED)
	{
		world.Disconnect(player->second);
		players.erase(player);

		return;
	}

	// 판단 4. TCP 명령의 종류를 보존한다. 거절하는 경우에도 S2C_REJECT에 원래 요청 번호가 필요하다.
	auto& session = player->second;

	if (!session.closing)
	{
		session.requestType = input.type;

		try
		{
			world.Handle(session, get<Shared::TCP_MESSAGE>(input.payload));
		}
		catch (const exception& e)
		{
			cerr << "요청 처리 실패 " << e.what() << '\n';
			session.Reject("저장 결과를 확인하지 못했습니다. 같은 주문 번호로 재시도하세요.");
		}
	}
}

int CServerApp::Run(const ServerOptions& options)
{
	// 서버의 읽기 전용 게시본은 월드, 방, DB보다 오래 살아야 한다. 저장 데이터와 게시 데이터는 별개다.
	const GAME_CATALOG Catalog = Load_Catalog(options.catalog);
	const CServerTimerResolution TimerResolution(!options.manual);
	CSession_Manager sockets;
	CInboundQueue inbound;
	CSelectService network(options, sockets, inbound);

	if (!options.database.parent_path().empty())
	{
		filesystem::create_directories(options.database.parent_path());
	}

	CPlayerStore store(options.database, Catalog);
	map<Shared::SESSION_ID, Session> players;
	CWorld world(Catalog, store);

	network.Start();

	vector<INBOUND_MESSAGE> messages;
	string control;

	SetConsoleCtrlHandler(On_ConsoleSignal, TRUE);
	cout << "READY " << options.host << ' ' << network.Get_TcpPort() << ' ' << network.Get_UdpPort() << endl;

	// 1/60초를 정수 밀리초로 반올림하면 경기가 길수록 오차가 쌓인다. 단조 시계에 정확한 분수를 더한다.
	constexpr chrono::duration<int64_t, ratio<1, Shared::DUEL_FPS>> FrameInterval{1};
	constexpr uint32_t iMaxCatchUp = 4 * Shared::DUEL_FRAMES_PER_TICK;
	auto next = ServerClock::now() + FrameInterval;

	while (InterlockedCompareExchange(&StopRequested, 0, 0) == 0)
	{
		// 소켓 쪽의 실패를 먼저 확인한다. Wait_Swap이 잠금을 푼 다음에만 월드와 SQLite에 접근한다.
		network.Check_Worker();
		inbound.Wait_Swap(messages);

		bool bDatagram = false;

		for (const auto& input : messages)
		{
			Handle_Inbound(input, world, players, sockets, network);
			bDatagram |= input.kind == INBOUND_KIND::DATAGRAM;
		}

		const auto now = ServerClock::now();
		int manualTicks = -1;

		if ((options.launcher || options.manual) && !Read_Control(control, options.manual, manualTicks))
		{
			break;
		}

		if (manualTicks >= 0)
		{
			for (int i = 0; i < manualTicks; ++i)
			{
				world.Tick();
			}

			cout << "TICK " << world.tick << endl;
		}

		if (!options.manual)
		{
			// 긴 정지 뒤 입력 처리가 밀리지 않게 한 번에 따라잡을 시간은 기존 4월드 틱(200ms)으로 제한한다.
			uint32_t count = 0;

			while (now >= next && count < iMaxCatchUp)
			{
				world.Advance_Frame();
				next += FrameInterval;
				++count;
			}

			if (now >= next)
			{
				next = now + FrameInterval;
			}
		}

		// 응답을 등록한 뒤에만 깨운다. 소켓의 실제 송신과 부분 송신 커서는 작업자가 계속 소유한다.
		if (sockets.Take_OutputNotice() || bDatagram)
		{
			network.Notify_Output();
		}
	}

	network.Stop();
	network.Check_Worker();
	SetConsoleCtrlHandler(On_ConsoleSignal, FALSE);

	return 0;
}

NS_END
