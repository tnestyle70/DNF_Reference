#include "NetworkManager_Transport.h"
#include "DatagramMessages.h"

NS_BEGIN(Client)

// 접속 도중 실패해도 생성된 소켓만 닫고 마지막에 WSAStartup과 짝을 맞춘다.
CNetworkManager::TRANSPORT::~TRANSPORT()
{
	if (socket != INVALID_SOCKET)
	{
		closesocket(socket);
	}

	if (udp != INVALID_SOCKET)
	{
		closesocket(udp);
	}

	if (winsock)
	{
		WSACleanup();
	}
}

CNetworkManager::CNetworkManager() = default;
CNetworkManager::~CNetworkManager() = default;

CNetworkManager& CNetworkManager::Get()
{
	static CNetworkManager instance;

	return instance;
}

static void Drain_MoveAcks(SOCKET hSocket)
{
	// UDP 응답은 수신 확인이다. 좌표는 TCP의 S2C_STATE가 확정하므로 응답을 기다리거나 위치를 다시 적용하지 않는다.
	array<uint8_t, Shared::MAX_DATAGRAM_SIZE> Ack{};

	for (uint32_t i = 0; i < 16; ++i)
	{
		if (recv(hSocket, reinterpret_cast<char*>(Ack.data()), static_cast<int32_t>(Ack.size()), 0) <= 0)
		{
			break;
		}
	}
}

void CNetworkManager::Tick()
{
	if (!m_Transport)
	{
		return;
	}

	Drain_MoveAcks(m_Transport->udp);

	const auto iNow = GetTickCount64();

	if (m_Status != STATUS::ONLINE && iNow >= m_Transport->deadline)
	{
		Fail(L"서버 응답 시간이 초과되었습니다.");
		return;
	}

	if (Is_WaitingForLogin() && iNow >= m_Transport->replyDeadline)
	{
		Fail(L"캐릭터 목록 또는 로그인 응답 시간이 초과되었습니다.");
		return;
	}

	if (m_Status == STATUS::CONNECTING)
	{
		Update_Connection();

		if (m_Status != STATUS::HELLO)
		{
			return;
		}
	}

	// 로비에서 아무 입력 없이 기다려도 서버가 유휴 연결로 판단하지 않도록 버전 확인을 주기적으로 보낸다.
	if (m_Status == STATUS::ONLINE && !m_Replication.Get_Token() && iNow >= m_Transport->nextLobbyPing)
	{
		Queue(Shared::C2S_HELLO{Shared::PROTOCOL_VERSION});
		m_Transport->nextLobbyPing = iNow + 10000;
	}

	Flush_Packets();

	// 전송 실패 시 Fail이 TRANSPORT를 즉시 해제하므로 수신 전에 다시 확인한다.
	if (m_Transport)
	{
		Receive_Packets();
	}
}

void CNetworkManager::Update_Connection()
{
	// 프레임 스레드는 시간 제한을 0으로 두고 결과만 조회한다. 연결 시도 중에는 다음 프레임에 다시 검사한다.
	const SOCKET Socket = m_Transport->socket;
	fd_set Writable{};
	fd_set Errors{};

	FD_SET(Socket, &Writable);
	FD_SET(Socket, &Errors);
	timeval Timeout{};
	const int32_t iCount = select(0, nullptr, &Writable, &Errors, &Timeout);

	if (iCount == SOCKET_ERROR || FD_ISSET(Socket, &Errors))
	{
		Fail(L"서버 연결이 거절되었습니다.");
		return;
	}

	if (!iCount)
	{
		return;
	}

	int32_t iError{};
	int32_t iSize = sizeof(iError);

	if (getsockopt(Socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&iError), &iSize) || iError || !Begin_Hello())
	{
		Fail(L"서버 연결에 실패했습니다.");
	}
}

bool_t CNetworkManager::Begin_Hello()
{
	m_Status = STATUS::HELLO;
	return Queue(Shared::C2S_HELLO{Shared::PROTOCOL_VERSION});
}

const CReplication& CNetworkManager::Get_Replication() const
{
	return m_Replication;
}

bool_t CNetworkManager::Is_WaitingForLogin() const
{
	return m_Transport && m_Transport->pendingReply != Shared::PACKET_TYPE::NONE;
}

CNetworkManager::STATUS CNetworkManager::Get_Status() const
{
	return m_Status;
}

const wstring& CNetworkManager::Get_Error() const
{
	return m_Error;
}

void CNetworkManager::Close()
{
	m_Transport.reset();
	m_Replication.Reset();
	m_Error.clear();
	m_Status = STATUS::OFFLINE;
}

void CNetworkManager::Fail(const wchar_t* error)
{
	Close();
	m_Status = STATUS::FAILED;
	m_Error = error;
}

// 두 포트의 입력 규칙이 같다. 환경 변수가 없을 때는 호출자가 넣은 Shared의 기본값을 보존한다.
static bool_t Read_Port(const char* pName, uint16_t& iPort)
{
	char szValue[8]{};
	const DWORD iLength = GetEnvironmentVariableA(pName, szValue, sizeof(szValue));

	if (iLength == 0)
	{
		return true;
	}

	if (iLength >= sizeof(szValue))
	{
		return false;
	}

	const auto Result = from_chars(szValue, szValue + iLength, iPort);

	return Result.ec == errc{} && Result.ptr == szValue + iLength && iPort != 0;
}

bool_t CNetworkManager::Connect_Default()
{
	char szHost[INET_ADDRSTRLEN]{};
	const DWORD iLength = GetEnvironmentVariableA("VOYAGE_HOST", szHost, sizeof(szHost));

	if (iLength >= sizeof(szHost))
	{
		Fail(L"서버 IPv4 주소를 확인하세요.");
		return false;
	}

	uint16_t iTcpPort = Shared::DEFAULT_TCP_PORT;
	uint16_t iUdpPort = Shared::DEFAULT_UDP_PORT;

	if (!Read_Port("VOYAGE_TCP_PORT", iTcpPort) || !Read_Port("VOYAGE_UDP_PORT", iUdpPort))
	{
		Fail(L"서버 포트 범위를 확인하세요.");
		return false;
	}

	return Connect(iLength ? szHost : "127.0.0.1", iTcpPort, iUdpPort);
}

bool_t CNetworkManager::Connect(const string& host, uint16_t port, uint16_t udpPort)
{
	Close();

	auto pConnection = make_unique<TRANSPORT>();
	WSADATA Data{};

	if (WSAStartup(MAKEWORD(2, 2), &Data))
	{
		Fail(L"네트워크 초기화에 실패했습니다.");
		return false;
	}

	pConnection->winsock = true;
	sockaddr_in Address{};
	Address.sin_family = AF_INET;
	Address.sin_port = htons(port);

	if (!port || InetPtonA(AF_INET, host.c_str(), &Address.sin_addr) != 1)
	{
		Fail(L"서버 주소를 확인하세요.");
		return false;
	}

	// 네트워크 작업을 기다리는 동안에도 창 메시지와 렌더링을 처리하도록 두 소켓을 비차단으로 연다.
	u_long iNonblocking = 1;
	pConnection->socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

	if (pConnection->socket == INVALID_SOCKET ||
		ioctlsocket(pConnection->socket, FIONBIO, &iNonblocking) == SOCKET_ERROR)
	{
		Fail(L"연결 소켓을 열 수 없습니다.");
		return false;
	}

	// 작은 입력 패킷이 앞 패킷의 ACK를 기다리지 않게 한다. 재접속 시에도 새 소켓마다 확인한다.
	const BOOL bNoDelay = TRUE;
	BOOL bEnabled = FALSE;
	int iLength = sizeof(bEnabled);

	if (setsockopt(pConnection->socket, IPPROTO_TCP, TCP_NODELAY,
				   reinterpret_cast<const char*>(&bNoDelay), sizeof(bNoDelay)) == SOCKET_ERROR ||
		getsockopt(pConnection->socket, IPPROTO_TCP, TCP_NODELAY,
				   reinterpret_cast<char*>(&bEnabled), &iLength) == SOCKET_ERROR || !bEnabled)
	{
		Fail(L"TCP 입력 지연 설정을 적용할 수 없습니다.");
		return false;
	}

	// UDP의 connect는 이동 명령을 주고받을 상대 주소만 고정한다. 순번과 토큰은 별도로 보낸다.
	pConnection->udpAddress = Address;
	pConnection->udpAddress.sin_port = htons(udpPort);
	pConnection->udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

	if (!udpPort || pConnection->udp == INVALID_SOCKET ||
		ioctlsocket(pConnection->udp, FIONBIO, &iNonblocking) == SOCKET_ERROR ||
		connect(pConnection->udp, reinterpret_cast<const sockaddr*>(&pConnection->udpAddress),
				sizeof(pConnection->udpAddress)) == SOCKET_ERROR)
	{
		Fail(L"이동 소켓을 열 수 없습니다.");
		return false;
	}

	// TCP 연결이 바로 완료되지 않아도 다음 Tick이 결과를 확인한다. 실패하면 지역 소유자가 두 소켓을 닫는다.
	const int32_t iResult = connect(pConnection->socket, reinterpret_cast<const sockaddr*>(&Address), sizeof(Address));

	if (iResult == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK)
	{
		Fail(L"서버에 연결할 수 없습니다.");
		return false;
	}

	pConnection->deadline = GetTickCount64() + 5000;
	m_Transport = move(pConnection);
	m_Status = STATUS::CONNECTING;

	if (iResult == 0 && !Begin_Hello())
	{
		Fail(L"서버 연결에 실패했습니다.");
		return false;
	}

	return true;
}

NS_END
