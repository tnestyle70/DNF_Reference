#include "ServerTypes.h"
#include "Session_Manager.h"

NS_BEGIN(Server)

// CServerApp이 관리자를 먼저 만들고 마지막에 파괴한다. 연결 번호는 값으로 복사해 재사용하지 않는다.
// 월드 스레드는 직렬화와 큐 등록까지 맡고 실제 send와 부분 송신은 소켓 작업자가 맡는다.
Session::Session(Shared::SESSION_ID id, CSession_Manager& network)
{
	m_Send = [id, &network](const Shared::TCP_MESSAGE& Message)
	{
		vector<uint8_t> Bytes;

		return Shared::Write_Packet(Message, Bytes) && network.Send(id, move(Bytes));
	};
	m_RequestClose = [id, &network](bool bDrain)
	{
		network.Request_Close(id, bDrain);
	};
}

NS_END
