#pragma once

#include "Shared_Defines.h"

NS_BEGIN(Shared)

// TCP 메시지 하나의 앞 8바이트. 양쪽 모두 x64 Windows이므로 리틀 엔디언 그대로 쓴다.
// 받는 쪽은 iTotalSize만큼 모이기 전에는 본문을 해석하지 않는다.
struct PACKET_HEADER final
{
	uint32_t iTotalSize = 0;
	uint16_t iType = 0;
	uint16_t iProtocolVersion = 0;
};
static_assert(sizeof(PACKET_HEADER) == 8);

// UDP 데이터그램 앞 2바이트. 데이터그램 하나가 메시지 하나라 길이 필드가 없다.
struct DATAGRAM_HEADER final
{
	uint8_t iType = 0;
	uint8_t iProtocolVersion = 0;
};
static_assert(sizeof(DATAGRAM_HEADER) == 2);

// v4는 S2C_STATE의 각 배우에 칸 중심 기준의 두 축 위치를 추가한다.
inline constexpr uint16_t PROTOCOL_VERSION = 6;
// 클라이언트 명령은 모두 작다. 상한을 낮게 두어 잘못된 길이로 메모리를 잡는 연결을 바로 끊는다.
inline constexpr uint32_t MAX_C2S_PACKET_SIZE = 1024;
// 상태 스냅샷은 방 인원·몬스터·가방을 담는다.
inline constexpr uint32_t MAX_S2C_PACKET_SIZE = 64 * 1024;
inline constexpr uint32_t MAX_DATAGRAM_SIZE = 64;

NS_END
