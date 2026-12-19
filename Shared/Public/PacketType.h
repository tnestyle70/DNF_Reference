#pragma once

#include "Shared_Defines.h"

NS_BEGIN(Shared)

// 값은 전송 계약이다. 새 메시지는 같은 구간의 끝에 추가하고 지운 값은 재사용하지 않는다.
enum class PACKET_TYPE : uint16_t
{
	NONE = 0,

	// 로비
	C2S_HELLO = 1,
	S2C_HELLO = 2,
	C2S_SERVER_LIST = 3,
	S2C_SERVER_LIST = 4,
	C2S_SLOT_LIST = 5,
	S2C_SLOT_LIST = 6,
	C2S_TRIAL = 7,
	C2S_LOGIN = 8,
	S2C_WELCOME = 9,

	// 방 입장과 전환
	C2S_ENTER = 20,
	C2S_RETURN_TOWN = 21,
	C2S_NEXT_STAGE = 22,
	C2S_CHANGE_CHANNEL = 23,
	C2S_VENUS = 24,

	// 방 안의 입력
	C2S_WALK = 30,
	C2S_ATTACK = 31,
	C2S_PICKUP = 32,
	C2S_PRACTICE_TARGETS = 33,
	C2S_PRACTICE_RESET = 34,
	C2S_CHAT = 35,
	C2S_REVIVE = 36,

	// 저장 요청
	C2S_CREATE_CHARACTER = 40,
	C2S_BUY = 41,
	C2S_EQUIP = 42,
	C2S_USE_POTION = 43,
	C2S_SKILL_TREE = 44,
	C2S_ENHANCE = 45,
	C2S_AUCTION = 46,
	C2S_TRADE = 47,
	C2S_GIFT = 48,

	// 서버 결과
	S2C_STATE = 60,
	S2C_RECEIPT = 61,
	S2C_NOTICE = 62,
	S2C_REJECT = 63,
	S2C_CHAT = 64,
	S2C_AUCTION = 65,
	S2C_TRADE = 66,
};

enum class DATAGRAM_TYPE : uint8_t
{
	MOVE = 1,
	MOVE_ACK = 2,
};

NS_END
