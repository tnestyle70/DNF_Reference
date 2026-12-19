#pragma once

#include "Session_Manager.h"

NS_BEGIN(Server)

struct ServerOptions;

class CSelectService final
{
	NO_COPY(CSelectService)

public:
	CSelectService(const ServerOptions& options, CSession_Manager& sessions, CInboundQueue& inbound);
	~CSelectService();

	// 작업자는 select 결과를 처리하고 월드 스레드는 한 순회마다 작업자의 예외를 확인한다.
public:
	void Check_Worker();
	void Notify_Output();
	void Stop();

private:
	void Run_Loop() noexcept;
	void Poll(vector<shared_ptr<CClientSession>>& sessions);
	void Accept();
	void Receive_Udp();
	void Flush_Udp();
	void Close(const shared_ptr<CClientSession>& session);

	// UDP ACK는 월드가 생성하고 작업자가 소켓으로 보낸다.
public:
	uint16_t Get_TcpPort() const;
	uint16_t Get_UdpPort() const;
	void Queue_Ack(const UDP_PEER& remote, const Shared::DATAGRAM_MOVE_ACK& ack);

private:
	struct Winsock
	{
		Winsock();
		~Winsock();
	};

	struct UDP_REPLY
	{
		UDP_PEER remote;
		vector<uint8_t> bytes;
	};

private:
	// 소켓을 닫은 뒤 마지막에 Winsock을 해제한다. Stop이 작업자를 합류시킨 뒤에만 멤버를 파괴한다.
	Winsock m_Winsock;
	CSocket m_Tcp;
	CSocket m_Udp;
	// 자체 루프백 소켓의 읽기 신호로 select를 깨운다. 클라이언트 패킷과 분리한다.
	CSocket m_Wake;
	CSession_Manager& m_Sessions;
	CInboundQueue& m_Inbound;
	uint16_t m_TcpPort{};
	uint16_t m_UdpPort{};
	// 작업자는 Stop에서 join한다. 예외 전달과 UDP 회신 목록은 별개의 잠금으로 보호한다.
	atomic_bool m_Running{};
	thread m_Thread;
	mutex m_ErrorLock;
	exception_ptr m_Error;
	mutex m_UdpLock;
	vector<UDP_REPLY> m_UdpReplies;

	// 생성자가 소켓을 준비한다. 월드와 저장소가 준비된 후에만 작업자를 시작한다.
private:
	static bool Nonblocking(SOCKET socket);
	static uint16_t Bind(SOCKET socket, sockaddr_in address, uint16_t port);

public:
	void Start();
};

NS_END
