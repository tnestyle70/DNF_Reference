#pragma once

#include "PacketHeader.h"
#include "PacketType.h"

NS_BEGIN(Shared)

enum class PARSE_RESULT : uint8_t
{
	NEED_MORE,          // 헤더나 본문이 아직 덜 왔다
	PACKET_READY,       // OutPacket에 메시지 하나를 채웠다
	INVALID_SIZE,       // 길이가 헤더보다 작거나 상한을 넘는다. 호출자는 연결을 닫는다
	VERSION_MISMATCH,   // 다른 프로토콜 버전이다. 호출자는 연결을 닫는다
};

// 꺼낸 메시지 하나. Body는 파서 버퍼를 가리키므로 다음 Append·Reset이나 파서 소멸 전까지만 유효하다.
struct PACKET_VIEW final
{
	PACKET_TYPE eType = PACKET_TYPE::NONE;
	span<const uint8_t> Body;
};

// TCP 바이트 흐름을 메시지 단위로 자른다. recv 한 번이 메시지 하나라는 보장이 없기 때문이다.
// 한 연결의 수신 스레드만 사용한다.
class CPacketStreamParser final
{
public:
	explicit CPacketStreamParser(uint32_t iMaxPacketSize);

public:
	// 받은 바이트를 뒤에 붙인다. 이미 꺼낸 앞부분은 이때 당겨서 버퍼가 계속 자라지 않게 한다.
	void Append(span<const uint8_t> Bytes);
	// 완성된 메시지가 있으면 하나 꺼낸다. 메시지 종류 값이 아는 값인지는 호출자가 판단한다.
	PARSE_RESULT Try_Pop(PACKET_VIEW& OutPacket);
	void Reset();

private:
	// 미완성 본문은 다음 recv까지 버퍼에 보관한다. 읽은 바이트 수만 옮겨 여러 메시지를 순서대로 꺼낸다.
	vector<uint8_t> m_Buffer;
	size_t m_iReadOffset = 0;
	uint32_t m_iMaxPacketSize = 0;
};

NS_END
