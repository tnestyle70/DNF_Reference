#pragma once

#include "Server_Defines.h"
#include "DatagramMessages.h"
#include "PacketMessages.h"

NS_BEGIN(Server)

// 작업자가 Push한 시점부터 월드가 한 번 소비할 때까지 유지한다.
// OPENED와 CLOSED는 연결 번호, PACKET은 TCP 본문, DATAGRAM은 방향 표본과 회신 주소를 사용한다.
enum class INBOUND_KIND
{
	OPENED,
	CLOSED,
	PACKET,
	DATAGRAM
};

struct UDP_PEER
{
	uint32_t address{};
	uint16_t port{};
};

// 주소는 UDP의 응답 대상으로만 사용한다. 게임 객체나 파서 버퍼에 대한 참조는 큐에 넣지 않는다.
struct INBOUND_MESSAGE
{
	INBOUND_KIND kind{};
	Shared::SESSION_ID session{};
	variant<monostate, Shared::TCP_MESSAGE, Shared::DATAGRAM_MOVE> payload;
	UDP_PEER remote{};
	Shared::PACKET_TYPE type = Shared::PACKET_TYPE::NONE;
};

class CInboundQueue final
{
public:
	// OPENED를 받을 때 CLOSED 한 자리까지 예약해 방이 지연되어도 세션 해제가 유실되지 않게 한다.
	bool Push(INBOUND_MESSAGE message);
	// 월드에서는 대기 목록 전체를 교환해 잠금 밖에서 수신 순서대로 처리한다.
	void Wait_Swap(vector<INBOUND_MESSAGE>& messages);

private:
	mutex m_Lock;
	condition_variable m_Ready;
	// 소켓 작업자가 추가하는 값은 다음 Wait_Swap까지 이 큐가 소유한다.
	vector<INBOUND_MESSAGE> m_Pending;
	size_t m_CloseReservations{};
};

NS_END
