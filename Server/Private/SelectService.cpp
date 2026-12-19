#include "SelectService.h"
#include "ServerApp.h"
#include <ws2tcpip.h>

NS_BEGIN(Server)

CSelectService::Winsock::Winsock()
{
	WSADATA data{};

	if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
	{
		throw runtime_error("Winsock 초기화 실패");
	}
}

CSelectService::Winsock::~Winsock()
{
	WSACleanup();
}

CSelectService::CSelectService(const ServerOptions& options, CSession_Manager& sessions, CInboundQueue& inbound)
	: m_Tcp(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)), m_Udp(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)),
	m_Wake(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)), m_Sessions(sessions), m_Inbound(inbound)
{
	sockaddr_in address{};
	address.sin_family = AF_INET;

	if (InetPtonA(AF_INET, options.host.c_str(), &address.sin_addr) != 1)
	{
		throw invalid_argument("서버 주소에 IPv4 주소를 지정해 주세요.");
	}

	// 같은 소켓에만 연결한다. 전송 내용은 없고 송신 큐를 다시 확인하라는 신호만 보낸다.
	sockaddr_in Loop{};
	Loop.sin_family = AF_INET;
	Loop.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	Loop.sin_port = htons(Bind(m_Wake.Get(), Loop, 0));

	if (connect(m_Wake.Get(), reinterpret_cast<const sockaddr*>(&Loop), sizeof(Loop)) == SOCKET_ERROR)
	{
		throw runtime_error("소켓 작업자 알림 연결 실패");
	}

	m_UdpPort = Bind(m_Udp.Get(), address, options.udpPort);
	m_TcpPort = Bind(m_Tcp.Get(), address, options.tcpPort);

	if (listen(m_Tcp.Get(), SOMAXCONN) != 0)
	{
		throw runtime_error("TCP 수신 대기 실패");
	}
}

CSelectService::~CSelectService()
{
	Stop();
}

void CSelectService::Check_Worker()
{
	lock_guard lock(m_ErrorLock);

	if (m_Error)
	{
		rethrow_exception(m_Error);
	}
}

void CSelectService::Notify_Output()
{
	// 신호가 밀려도 실제 바이트는 세션별 큐에 남아 다음 select 순회에서 처리된다.
	const char cReady = 1;

	send(m_Wake.Get(), &cReady, 1, 0);
}

void CSelectService::Stop()
{
	// 종료 의사는 atomic으로 전달한다. select가 돌아와 순회를 마친 다음에만 소켓을 정리한다.
	// 잠금을 쥔 채 join하면 작업자가 마지막 종료 메시지를 넣지 못하고 서로 기다릴 수 있다.
	m_Running = false;

	if (m_Thread.joinable())
	{
		Notify_Output();
		m_Thread.join();
	}

	m_Sessions.Close_All();
}

void CSelectService::Run_Loop() noexcept
{
	try
	{
		vector<shared_ptr<CClientSession>> sessions;

		while (m_Running)
		{
			Poll(sessions);
		}

		m_Sessions.Collect(sessions);

		for (const auto& session : sessions)
		{
			Close(session);
		}
	}
	catch (...)
	{
		// 스레드 진입 함수 밖으로 예외가 나가면 프로세스가 중단된다. 방 스레드가 Check_Worker에서 받는다.
		lock_guard lock(m_ErrorLock);

		m_Error = current_exception();
		m_Running = false;
	}
}

void CSelectService::Poll(vector<shared_ptr<CClientSession>>& sessions)
{
	// select는 호출 뒤 준비된 소켓만 남긴다. 매 회차 목록을 다시 만들고 대기 중에는 세션 목록 잠금을 놓는다.
	// Collect가 복사한 shared_ptr는 이번 순회가 끝날 때까지 각 연결의 파서와 송신 큐를 살려 둔다.
	fd_set read{}, write{};

	FD_ZERO(&read);
	FD_ZERO(&write);
	FD_SET(m_Tcp.Get(), &read);
	FD_SET(m_Udp.Get(), &read);
	FD_SET(m_Wake.Get(), &read);
	m_Sessions.Collect(sessions);

	for (const auto& session : sessions)
	{
		const auto State = session->Get_PollState();

		if (State.bRead)
		{
			FD_SET(session->Get_Socket(), &read);
		}

		if (State.bWrite)
		{
			FD_SET(session->Get_Socket(), &write);
		}
	}

	// 알림이 유실되거나 유휴 연결을 만료할 때도 다음 순회에서 확인한다.
	timeval timeout{0, 2000};

	if (select(0, &read, &write, nullptr, &timeout) == SOCKET_ERROR)
	{
		throw runtime_error("소켓 대기 실패 " + to_string(WSAGetLastError()));
	}

	const auto now = ServerClock::now();

	if (FD_ISSET(m_Wake.Get(), &read))
	{
		// 지금의 write 목록은 알림 전에 만든 것이다. 루프를 돌면 새 송신 큐까지 즉시 반영된다.
		char cReady{};

		recv(m_Wake.Get(), &cReady, 1, 0);
	}

	if (FD_ISSET(m_Tcp.Get(), &read))
	{
		Accept();
	}

	if (FD_ISSET(m_Udp.Get(), &read))
	{
		Receive_Udp();
	}

	for (const auto& session : sessions)
	{
		if ((FD_ISSET(session->Get_Socket(), &read) && !session->Receive(m_Inbound, now))
			|| !session->Flush(now, FD_ISSET(session->Get_Socket(), &write) != 0))
		{
			Close(session);
		}
	}

	Flush_Udp();
}

void CSelectService::Accept()
{
	CSocket socket(accept(m_Tcp.Get(), nullptr, nullptr));

	if (socket.Get() == INVALID_SOCKET || !Nonblocking(socket.Get()))
	{
		return;
	}

	const BOOL nodelay = TRUE;
	BOOL bEnabled = FALSE;
	int iLength = sizeof(bEnabled);

	if (setsockopt(socket.Get(), IPPROTO_TCP, TCP_NODELAY,
	               reinterpret_cast<const char*>(&nodelay), sizeof(nodelay)) == SOCKET_ERROR ||
	    getsockopt(socket.Get(), IPPROTO_TCP, TCP_NODELAY,
	               reinterpret_cast<char*>(&bEnabled), &iLength) == SOCKET_ERROR || !bEnabled)
	{
		// 설정에 실패한 연결은 세션에 넘기지 않는다. 지역 소켓만 해제하고 나머지 연결은 계속 처리한다.
		return;
	}

	const auto session = m_Sessions.Add(move(socket));

	if (session && !m_Inbound.Push({INBOUND_KIND::OPENED, session->Get_Id(), {}, {}}))
	{
		m_Sessions.Remove(session->Get_Id());
		session->Close_Socket();
	}
}

void CSelectService::Receive_Udp()
{
	uint8_t bytes[Shared::MAX_DATAGRAM_SIZE];
	sockaddr_in remote{};
	int size = sizeof(remote);
	const int count = recvfrom(m_Udp.Get(), reinterpret_cast<char*>(bytes), sizeof(bytes), 0,
		reinterpret_cast<sockaddr*>(&remote), &size);
	Shared::DATAGRAM_MOVE move;

	if (count > 0 && Shared::Read_Datagram({bytes, static_cast<size_t>(count)}, move))
	{
		m_Inbound.Push({INBOUND_KIND::DATAGRAM, 0, move, {remote.sin_addr.s_addr, remote.sin_port}});
	}
}

void CSelectService::Flush_Udp()
{
	vector<UDP_REPLY> outgoing;

	{
		lock_guard lock(m_UdpLock);

		outgoing.swap(m_UdpReplies);
	}

	for (const auto& reply : outgoing)
	{
		sockaddr_in remote{};
		remote.sin_family = AF_INET;
		remote.sin_addr.s_addr = reply.remote.address;
		remote.sin_port = reply.remote.port;
		sendto(m_Udp.Get(), reinterpret_cast<const char*>(reply.bytes.data()), static_cast<int>(reply.bytes.size()),
			0, reinterpret_cast<const sockaddr*>(&remote), sizeof(remote));
	}
}

// 이 연결에서 먼저 조립한 명령 다음에 CLOSED를 넣는다. 방은 그 순서로 소비한 뒤 게임 세션을 지운다.
// 목록에서 먼저 제외해야 늦게 완성된 응답이 닫힌 소켓에 대기하지 않는다.
void CSelectService::Close(const shared_ptr<CClientSession>& session)
{
	m_Sessions.Remove(session->Get_Id());
	session->Close_Socket();

	if (!m_Inbound.Push({INBOUND_KIND::CLOSED, session->Get_Id(), {}, {}}))
	{
		throw logic_error("세션 종료 이벤트 예약이 없습니다.");
	}
}

uint16_t CSelectService::Get_TcpPort() const
{
	return m_TcpPort;
}

uint16_t CSelectService::Get_UdpPort() const
{
	return m_UdpPort;
}

void CSelectService::Queue_Ack(const UDP_PEER& remote, const Shared::DATAGRAM_MOVE_ACK& ack)
{
	UDP_REPLY reply{remote, {}};

	if (!Shared::Write_Datagram(ack, reply.bytes))
	{
		return;
	}

	lock_guard lock(m_UdpLock);

	if (m_UdpReplies.size() < 4096)
	{
		m_UdpReplies.push_back(move(reply));
	}
}

bool CSelectService::Nonblocking(SOCKET socket)
{
	u_long enabled = 1;

	return ioctlsocket(socket, FIONBIO, &enabled) == 0;
}

uint16_t CSelectService::Bind(SOCKET socket, sockaddr_in address, uint16_t port)
{
	address.sin_port = htons(port);

	const BOOL exclusive = TRUE;

	if (socket == INVALID_SOCKET || setsockopt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
		reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) != 0 ||
		::bind(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || !Nonblocking(socket))
	{
		throw runtime_error("포트를 열 수 없습니다. Winsock " + to_string(WSAGetLastError()));
	}

	int size = sizeof(address);

	if (getsockname(socket, reinterpret_cast<sockaddr*>(&address), &size) != 0)
	{
		throw runtime_error("포트 조회 실패");
	}

	return ntohs(address.sin_port);
}

// 서버 시작 시 CServerApp이 큐와 세션 목록을 먼저 만든다. 작업자는 그 객체들을 빌려 입출력만 처리한다.
// 스레드로 넘기는 this가 유효하려면 파괴 전에 Stop이 작업의 종료까지 기다려야 한다.
void CSelectService::Start()
{
	if (m_Thread.joinable())
	{
		throw logic_error("네트워크 작업자가 이미 실행 중입니다.");
	}

	m_Running = true;
	m_Thread = thread(&CSelectService::Run_Loop, this);
}

NS_END
