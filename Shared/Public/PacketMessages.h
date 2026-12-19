#pragma once

#include "LobbyMessages.h"
#include "MarketMessages.h"
#include "RoomMessages.h"
#include "SaveMessages.h"
#include "StateMessages.h"
#include "PacketStreamParser.h"

NS_BEGIN(Shared)

// 같은 TCP 연결이라도 Server는 명령을, Client는 서버가 확정한 결과를 읽는다.
enum class PACKET_DIRECTION
{
	CLIENT_TO_SERVER,
	SERVER_TO_CLIENT
};

// variant의 순번은 전송하지 않는다. 각 구조체가 선언한 Type이 PACKET_HEADER의 종류다.
using TCP_MESSAGE = variant<
	C2S_HELLO,
	S2C_HELLO,
	C2S_SERVER_LIST,
	S2C_SERVER_LIST,
	C2S_SLOT_LIST,
	S2C_SLOT_LIST,
	C2S_TRIAL,
	C2S_LOGIN,
	S2C_WELCOME,
	C2S_ENTER,
	C2S_RETURN_TOWN,
	C2S_NEXT_STAGE,
	C2S_CHANGE_CHANNEL,
	C2S_VENUS,
	C2S_WALK,
	C2S_ATTACK,
	C2S_PICKUP,
	C2S_PRACTICE_TARGETS,
	C2S_PRACTICE_RESET,
	C2S_CREATE_CHARACTER,
	C2S_BUY,
	C2S_EQUIP,
	C2S_USE_POTION,
	C2S_SKILL_TREE,
	C2S_ENHANCE,
	S2C_RECEIPT,
	S2C_NOTICE,
	S2C_REJECT,
	S2C_STATE,
	C2S_CHAT,
	S2C_CHAT,
	C2S_AUCTION,
	S2C_AUCTION,
	C2S_TRADE,
	S2C_TRADE,
	C2S_GIFT,
	C2S_REVIVE>;

// 수신 방향과 메시지 종류·길이를 검증한 뒤 결과를 교체한다.
bool Read_Packet(const PACKET_VIEW& View, PACKET_DIRECTION eDirection, TCP_MESSAGE& OutMessage);

// 헤더와 본문을 한 버퍼에 완성한다. 실패하면 이전 송신 버퍼를 보존한다.
bool Write_Packet(const TCP_MESSAGE& Message, vector<uint8_t>& OutBytes);

NS_END
