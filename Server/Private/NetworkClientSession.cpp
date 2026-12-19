#include "ClientSession.h"

NS_BEGIN(Server)

CSocket::CSocket(SOCKET socket) : m_Socket(socket)
{
}

CSocket::~CSocket()
{
	Close();
}

CSocket::CSocket(CSocket&& other) noexcept
	: m_Socket(exchange(other.m_Socket, INVALID_SOCKET))
{
}

SOCKET CSocket::Get() const
{
	return m_Socket;
}

void CSocket::Close()
{
	if (m_Socket != INVALID_SOCKET)
	{
		closesocket(exchange(m_Socket, INVALID_SOCKET));
	}
}

CClientSession::CClientSession(Shared::SESSION_ID id, CSocket socket)
	: m_Id(id), m_Socket(move(socket))
{
}

// CSelectService::Poll이 읽을 수 있는 연결마다 한 번 부른다.
// TCP에서 받은 바이트 수와 명령 개수가 다르므로 완성된 명령 수는 Read_Packets가 센다.
bool CClientSession::Receive(CInboundQueue& Inbound, ServerClock::time_point Now)
{
	uint8_t Buffer[8192];
	const int iCount = recv(m_Socket.Get(), reinterpret_cast<char*>(Buffer), sizeof(Buffer), 0);

	if (iCount <= 0)
	{
		// 판단 1. 0은 상대가 송신을 끝낸 경우다. 지금 읽을 값만 없으면 조립 중인 헤더와 연결을 보존한다.
		return iCount == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK;
	}

	// 판단 2. 직전 집계 구간이 끝난 뒤 도착한 첫 수신부터 새 구간을 시작한다.
	m_LastActive = Now;

	if (Now - m_RateStart >= chrono::seconds(1))
	{
		m_RateStart = Now;
		m_RequestCount = 0;
	}

	m_Parser.Append({Buffer, static_cast<size_t>(iCount)});

	return Read_Packets(Inbound);
}

// 방 스레드가 그 사이에 새 패킷을 넣을 수 있다. 이번 select에서 빠진 패킷은 다음 회차에 확인한다.
CClientSession::POLL_STATE CClientSession::Get_PollState() const
{
	lock_guard Lock(m_SendLock);

	return {m_Close == CLOSE_STATE::OPEN, m_PendingBytes != 0};
}

bool CClientSession::Flush(ServerClock::time_point Now, bool bWritable)
{
	{
		lock_guard Lock(m_SendLock);

		// 쓰기 가능 신호가 없는 연결도 매 회차 만료시킨다. 거절 응답을 기다리는 DRAIN도 기한이 있다.
		if (m_Close == CLOSE_STATE::IMMEDIATE || Now - m_LastActive >= chrono::seconds(30)
			|| (m_Close == CLOSE_STATE::DRAIN && Now >= m_Deadline))
		{
			return false;
		}

		if (!bWritable || !m_PendingBytes)
		{
			return m_Close == CLOSE_STATE::OPEN || m_PendingBytes != 0;
		}

		// 앞 패킷이 끝나야 다음 것을 이동한다. 소유권을 옮기므로 잠금을 풀어도 방의 push_back과 겹치지 않는다.
		if (m_Outgoing.empty())
		{
			m_Outgoing = move(m_SendQueue.front());
			m_SendQueue.pop_front();
		}
	}

	// 한 회차에는 이 연결에 send를 한 번만 시도한다. 커널 호출 동안 다른 스레드는 응답을 계속 넣을 수 있다.
	const auto* pStart = reinterpret_cast<const char*>(m_Outgoing.data() + m_FrontOffset);

	const int32_t iRemaining = static_cast<int32_t>(m_Outgoing.size() - m_FrontOffset);
	const int32_t iSent = send(m_Socket.Get(), pStart, iRemaining, 0);

	if (iSent <= 0)
	{
		// 쓰기 가능 상태가 변했으면 바이트를 차감하지 않고 같은 위치에서 재시도한다.
		return iSent == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK;
	}

	m_FrontOffset += iSent;
	m_LastActive = Now;

	if (m_FrontOffset == m_Outgoing.size())
	{
		m_Outgoing.clear();
		m_FrontOffset = 0;
	}

	// 대기량은 실제로 전송을 맡긴 양만 줄인다. 그 사이 들어온 종료 요청과 새 패킷도 같은 잠금에서 본다.
	lock_guard Lock(m_SendLock);

	m_PendingBytes -= iSent;

	return m_Close == CLOSE_STATE::OPEN || (m_Close == CLOSE_STATE::DRAIN && m_PendingBytes != 0);
}

// 게임 상태는 월드 스레드에서만 바꾼다. 여기서는 연결 번호와 검증된 명령을 순서대로 큐에 넘긴다.
bool CClientSession::Read_Packets(CInboundQueue& Inbound)
{
	constexpr unsigned iMaxRequestsPerSecond = 120;

	for (;;)
	{
		// 판단 1. 다음 패킷이 덜 왔으면 연결을 유지한다. 이외의 오류는 Poll이 연결을 정리한다.
		Shared::PACKET_VIEW View;
		const auto eResult = m_Parser.Try_Pop(View);

		if (eResult == Shared::PARSE_RESULT::NEED_MORE)
		{
			return true;
		}

		if (eResult != Shared::PARSE_RESULT::PACKET_READY || ++m_RequestCount > iMaxRequestsPerSecond)
		{
			return false;
		}

		// 판단 2. View.Body는 파서가 소유한다. 다음 Append 전에 독립된 문자열과 배열을 가진 값으로 읽는다.
		Shared::TCP_MESSAGE Message;

		if (!Shared::Read_Packet(View, Shared::PACKET_DIRECTION::CLIENT_TO_SERVER, Message))
		{
			return false;
		}

		// 판단 3. 전송 순서를 지켜야 하므로 큐가 가득 차면 이 명령을 건너뛰고 다음 것을 받지 않는다.
		if (!Inbound.Push({INBOUND_KIND::PACKET, m_Id, move(Message), {}, View.eType}))
		{
			return false;
		}
	}
}

Shared::SESSION_ID CClientSession::Get_Id() const
{
	return m_Id;
}

SOCKET CClientSession::Get_Socket() const
{
	return m_Socket.Get();
}

bool CClientSession::Can_Read() const
{
	return Get_PollState().bRead;
}

bool CClientSession::Has_Output() const
{
	return Get_PollState().bWrite;
}

// 방 스레드는 소켓 대신 완성한 바이트를 넘긴다. 한 명이 읽지 않아도 다른 세션의 큐는 독립적으로 진행한다.
bool CClientSession::Queue_Send(vector<uint8_t> bytes)
{
	lock_guard lock(m_SendLock);

	if (m_Close != CLOSE_STATE::OPEN)
	{
		return false;
	}

	constexpr size_t iMaxPendingBytes = 256 * 1024;

	if (bytes.empty() || bytes.size() > iMaxPendingBytes - m_PendingBytes)
	{
		m_Close = CLOSE_STATE::IMMEDIATE;
		return false;
	}

	m_SendQueue.push_back(move(bytes));
	m_PendingBytes += m_SendQueue.back().size();

	return true;
}

// 거절 사유는 전송할 기회를 주되, 대기량 초과 등으로 이미 결정된 즉시 종료를 취소하지 않는다.
void CClientSession::Request_Close(bool drain)
{
	lock_guard lock(m_SendLock);

	if (!drain || m_Close == CLOSE_STATE::OPEN)
	{
		m_Close = drain ? CLOSE_STATE::DRAIN : CLOSE_STATE::IMMEDIATE;
		m_Deadline = ServerClock::now() + chrono::seconds(2);
	}
}

void CClientSession::Close_Socket()
{
	Request_Close(false);
	m_Socket.Close();
}

NS_END
