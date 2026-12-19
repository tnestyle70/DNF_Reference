#pragma once

#include "PacketHeader.h"
#include "PacketType.h"

NS_BEGIN(Shared)

// UDP 이동 입력. 손실·중복·순서 바뀜을 전제로 서버는 iSequence가 커진 입력만 받는다.
struct DATAGRAM_MOVE final
{
	array<uint8_t, 16> Token{};   // 로그인 때 S2C_WELCOME으로 받은 값
	uint32_t iSequence = 0;       // 세션마다 0부터 증가한다. 이전·같은 번호는 버린다
	int8_t iDirX = 0;             // -1, 0, 1
	int8_t iDirY = 0;             // -1, 0, 1
};

// 서버가 입력을 받아들였다는 확인이다. 위치 확정은 TCP의 다음 S2C_STATE가 맡는다.
struct DATAGRAM_MOVE_ACK final
{
	uint32_t iSequence = 0;
};

// 2바이트 헤더까지 포함한 데이터그램 바이트를 만든다.
bool Write_Datagram(const DATAGRAM_MOVE& Message, vector<uint8_t>& OutBytes);
bool Write_Datagram(const DATAGRAM_MOVE_ACK& Message, vector<uint8_t>& OutBytes);
// 종류·버전·길이·방향 범위를 검사한다. 하나라도 틀리면 false다.
bool Read_Datagram(span<const uint8_t> Bytes, DATAGRAM_MOVE& OutMessage);
bool Read_Datagram(span<const uint8_t> Bytes, DATAGRAM_MOVE_ACK& OutMessage);

NS_END
