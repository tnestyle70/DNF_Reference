#pragma once

#include <winsock2.h>
#include "InboundQueue.h"

// accept 직후부터 세션 생성·등록이 완료될 때까지도 핸들이 하나의 소유자를 갖는다.
NS_BEGIN(Server)

class CSocket final
{
public:
	explicit CSocket(SOCKET socket);
	~CSocket();
	CSocket(CSocket&& other) noexcept;
	CSocket(const CSocket&) = delete;
	CSocket& operator=(const CSocket&) = delete;

public:
	SOCKET Get() const;
	void Close();

private:
	// 이동할 때 원래 핸들을 비워 같은 소켓을 두 번 닫지 않는다.
	SOCKET m_Socket;
};

// 네트워크 작업자 한 명이 이 연결의 바이트를 조립한다. 월드 스레드는 송신 큐와 종료 상태만 바꾼다.
class CClientSession final
{
public:
	CClientSession(Shared::SESSION_ID id, CSocket socket);

public:
	// select가 관찰할 읽기와 쓰기 조건을 같은 시점에 한 번만 확인한다.
	struct POLL_STATE final
	{
		bool bRead{};
		bool bWrite{};
	};

	// 매 순회에서 읽기와 쓰기 가능 여부를 확인하고 부분 송수신을 이어 간다.
	bool Receive(CInboundQueue& Inbound, ServerClock::time_point Now);
	POLL_STATE Get_PollState() const;
	bool Flush(ServerClock::time_point Now, bool bWritable);

private:
	bool Read_Packets(CInboundQueue& Inbound);

public:
	// 관리자의 접속 번호와 select가 사용하는 핸들을 함께 조회한다.
	Shared::SESSION_ID Get_Id() const;
	SOCKET Get_Socket() const;
	bool Can_Read() const;
	bool Has_Output() const;

	// 송신 요청과 종료 요청은 관리자에서 전달한다. 소켓 핸들은 작업자만 닫는다.
	bool Queue_Send(vector<uint8_t> bytes);
	void Request_Close(bool drain);
	void Close_Socket();

private:
	// 소켓·수신 파서·시간은 네트워크 작업자 전용이다. 방 스레드는 아래 잠금으로 송신과 종료만 요청한다.
	Shared::SESSION_ID m_Id;
	CSocket m_Socket;
	Shared::CPacketStreamParser m_Parser{Shared::MAX_C2S_PACKET_SIZE};
	ServerClock::time_point m_LastActive = ServerClock::now();
	ServerClock::time_point m_RateStart = m_LastActive;
	unsigned m_RequestCount{};
	// TCP 한 프레임을 큐에서 꺼내면 이후 부분 송신은 작업자만 이어 간다.
	// m_FrontOffset은 이미 send가 받은 바이트 수다. 방 스레드는 이 벡터와 커서에 접근하지 않는다.
	vector<uint8_t> m_Outgoing;
	size_t m_FrontOffset{};

	// 큐와 종료 요청은 두 스레드가 함께 읽는다. m_PendingBytes에는 작업자가 꺼낸 미송신분도 포함한다.
	mutable mutex m_SendLock;
	deque<vector<uint8_t>> m_SendQueue;
	size_t m_PendingBytes{};
	// 방 스레드가 종료를 요청한 뒤 소켓 작업자가 Flush에서 남은 바이트와 기한을 확인한다.
	enum class CLOSE_STATE
	{
		OPEN,
		DRAIN,
		IMMEDIATE
	};
	CLOSE_STATE m_Close = CLOSE_STATE::OPEN;
	ServerClock::time_point m_Deadline{};
};

NS_END
