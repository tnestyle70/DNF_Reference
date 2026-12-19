#pragma once

#include "GameSession.h"

NS_BEGIN(Client)

// 접속 한 번의 소켓과 서버에서 확인한 상태를 소유한다. Tick을 부르는 프레임 스레드에서만 접근한다.
class CNetworkManager final : public IGameSession
{
private:
	CNetworkManager();
	CNetworkManager(const CNetworkManager&) = delete;
	CNetworkManager& operator=(const CNetworkManager&) = delete;

public:
	~CNetworkManager() override;
	static CNetworkManager& Get();

	// 이번 프레임에 연결이 끝났는가? 보내다 남은 바이트와 새로 완성된 패킷이 있는가?
public:
	void Tick();

private:
	void Update_Connection();
	bool_t Begin_Hello();

	// 일반 명령은 TCP 큐에 이어 붙인다. 이동은 순번과 토큰을 붙여 UDP로 즉시 보낸다.
public:
	bool_t Send(const Shared::TCP_MESSAGE& Message) override;
	bool_t Send_Move(int iX, int iY) override;
	void Flush_Input();

private:
	bool_t Queue(const Shared::TCP_MESSAGE& Message);
	void Flush_Packets();

	// 조각을 먼저 모으고, 완성된 패킷만 복제 상태에 반영한다.
private:
	void Receive_Packets();
	bool_t Apply_Packet(const Shared::PACKET_VIEW& View);

public:
	const CReplication& Get_Replication() const override;
	bool_t Is_WaitingForLogin() const override;
	STATUS Get_Status() const override;
	const wstring& Get_Error() const override;

	// 연결을 끊으면 두 소켓과 미완성 패킷을 함께 버린다. 오류 문구는 재접속 전까지 남긴다.
public:
	void Close();

private:
	void Fail(const wchar_t* pError);

	// TRANSPORT의 포트, 파서, 송신 위치는 연결마다 달라진다. 화면은 패킷 대신 복제 상태를 빌린다.
private:
	struct TRANSPORT;
	unique_ptr<TRANSPORT> m_Transport;
	CReplication m_Replication;
	STATUS m_Status{STATUS::OFFLINE};
	wstring m_Error;

	// 비차단 연결을 시작한다. TCP 연결 후 HELLO 응답까지 확인해야 ONLINE으로 전환한다.
public:
	bool_t Connect_Default() override;
	bool_t Connect(const string& strHost, uint16_t iPort, uint16_t iUdpPort = Shared::DEFAULT_UDP_PORT);
};

NS_END
