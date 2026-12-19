#include "PacketStreamParser.h"
#include "PacketWire.h"

NS_BEGIN(Shared)

CPacketStreamParser::CPacketStreamParser(uint32_t iMaxPacketSize)
	: m_iMaxPacketSize(iMaxPacketSize)
{
}

// 한 TCP 연결의 recv 결과를 차례로 붙인다. 앞에서 꺼낸 프레임은 이때 버린다.
// Client와 Server는 다음 Append 전에 PACKET_VIEW의 본문을 자기 메시지로 읽어야 한다.
void CPacketStreamParser::Append(span<const uint8_t> Bytes)
{
	if (m_iReadOffset != 0)
	{
		m_Buffer.erase(m_Buffer.begin(), m_Buffer.begin() + m_iReadOffset);
		m_iReadOffset = 0;
	}

	m_Buffer.insert(m_Buffer.end(), Bytes.begin(), Bytes.end());
}

PARSE_RESULT CPacketStreamParser::Try_Pop(PACKET_VIEW& OutPacket)
{
	// 판단 1. TCP 수신 한 번에 헤더 일부만 도착할 수도 있다. 부족하면 현재 위치에서 기다린다.
	const auto Bytes = span<const uint8_t>(m_Buffer).subspan(m_iReadOffset);

	if (Bytes.size() < sizeof(PACKET_HEADER))
	{
		return PARSE_RESULT::NEED_MORE;
	}

	// 판단 2. 잘못된 크기나 버전을 만나면 다음 패킷의 시작점을 신뢰할 수 없다.
	// 호출자가 연결을 정리하도록 오류를 구분하고 읽기 위치와 지난 출력은 유지한다.
	const auto Header = Wire::Read_Header(Bytes.first<sizeof(PACKET_HEADER)>());

	if (Header.iTotalSize < sizeof(PACKET_HEADER) || Header.iTotalSize > m_iMaxPacketSize)
	{
		return PARSE_RESULT::INVALID_SIZE;
	}

	if (Header.iProtocolVersion != PROTOCOL_VERSION)
	{
		return PARSE_RESULT::VERSION_MISMATCH;
	}

	// 판단 3. 본문까지 모이면 정확히 한 건만 빌려 준다. 이어 받은 다음 헤더는 다음 Try_Pop이 읽는다.
	if (Bytes.size() < Header.iTotalSize)
	{
		return PARSE_RESULT::NEED_MORE;
	}

	OutPacket.eType = static_cast<PACKET_TYPE>(Header.iType);
	OutPacket.Body = Bytes.first(Header.iTotalSize).subspan(sizeof(PACKET_HEADER));
	m_iReadOffset += Header.iTotalSize;

	return PARSE_RESULT::PACKET_READY;
}

void CPacketStreamParser::Reset()
{
	m_Buffer.clear();
	m_iReadOffset = 0;
}

NS_END
