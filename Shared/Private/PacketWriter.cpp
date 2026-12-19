#include "PacketWriter.h"
#include "PacketWire.h"
#include "MessageFields.h"

NS_BEGIN(Shared)

CPacketWriter::CPacketWriter(PACKET_TYPE eType)
	: m_Bytes(sizeof(PACKET_HEADER), 0)
{
	// 종류와 버전은 시점에 따라 달라지지 않는다. 길이는 Finish에서 확정할 때까지 0으로 둔다.
	PACKET_HEADER Header{};
	Header.iType = static_cast<uint16_t>(eType);
	Header.iProtocolVersion = PROTOCOL_VERSION;
	Wire::Write_Header(span<uint8_t>(m_Bytes).first<sizeof(PACKET_HEADER)>(), Header);
}

void CPacketWriter::Write_U8(uint8_t iValue)
{
	Write_Unsigned(iValue, sizeof(iValue));
}

void CPacketWriter::Write_U16(uint16_t iValue)
{
	Write_Unsigned(iValue, sizeof(iValue));
}

void CPacketWriter::Write_U32(uint32_t iValue)
{
	Write_Unsigned(iValue, sizeof(iValue));
}

void CPacketWriter::Write_U64(uint64_t iValue)
{
	Write_Unsigned(iValue, sizeof(iValue));
}

void CPacketWriter::Write_I32(int32_t iValue)
{
	// 음수의 상위 비트도 유지한다. Read_I32는 같은 네 바이트를 부호 있는 값으로 돌려놓는다.
	Write_U32(bit_cast<uint32_t>(iValue));
}

void CPacketWriter::Write_String(string_view strValue, size_t iMaxBytes)
{
	// 판단 1. 길이 칸과 메시지별 한도는 모두 UTF-8 바이트 수다. 한글 글자 수로 계산하면 다음 필드가 밀린다.
	if (strValue.size() > UINT16_MAX || strValue.size() > iMaxBytes || !Wire::Valid_Utf8(strValue))
	{
		Fail();
		return;
	}

	// 판단 2. 길이 칸을 먼저 기록한 뒤 남은 용량에서 문자열 전체가 들어가는지 확인한다.
	Write_U16(static_cast<uint16_t>(strValue.size()));

	if (m_bFailed || strValue.size() > MAX_S2C_PACKET_SIZE - m_Bytes.size())
	{
		Fail();
		return;
	}

	m_Bytes.insert(m_Bytes.end(), strValue.begin(), strValue.end());
}

void CPacketWriter::Write_RequestId(const REQUEST_ID& RequestId)
{
	// 주문 번호는 고정 길이의 원본 바이트다. 화면 표기용 문자열의 길이나 구분자를 넣지 않는다.
	for (uint8_t iByte : RequestId.Bytes)
	{
		Write_U8(iByte);
	}
}

void CPacketWriter::Fail() noexcept
{
	m_bFailed = true;
}

bool CPacketWriter::Finish(uint32_t iMaxPacketSize, vector<uint8_t>& OutBytes)
{
	// 판단 1. 한 필드라도 실패했거나 송신 방향의 상한을 넘으면 이전 출력 버퍼를 그대로 둔다.
	if (m_bFailed || m_Bytes.size() < sizeof(PACKET_HEADER) || m_Bytes.size() > iMaxPacketSize)
	{
		return false;
	}

	// 판단 2. 완성된 한 건만 넘긴다. 옮긴 버퍼에 다음 필드나 패킷을 이어 쓰지 못하게 막는다.
	Wire::Store_Unsigned(m_Bytes.size(), span<uint8_t>(m_Bytes).first<sizeof(PACKET_HEADER::iTotalSize)>());
	OutBytes = move(m_Bytes);
	m_bFailed = true;

	return true;
}

// 여러 바이트를 쓰는 도중 끊기지 않게 필드 전체를 먼저 확보한다.
// 작성 중에는 양방향 중 큰 한도를 적용하고 Finish가 송신 방향별 상한을 확정한다.
void CPacketWriter::Write_Unsigned(uint64_t iValue, size_t iByteCount)
{
	if (m_bFailed || iByteCount > MAX_S2C_PACKET_SIZE - m_Bytes.size())
	{
		Fail();
		return;
	}

	m_Bytes.resize(m_Bytes.size() + iByteCount);
	Wire::Store_Unsigned(iValue, span<uint8_t>(m_Bytes).last(iByteCount));
}

NS_END

NS_BEGIN(Shared::Wire)

void Write_Field(CPacketWriter& Writer, bool bValue)
{
	Writer.Write_U8(bValue ? 1 : 0);
}

void Write_Field(CPacketWriter& Writer, uint8_t iValue)
{
	Writer.Write_U8(iValue);
}

void Write_Field(CPacketWriter& Writer, uint16_t iValue)
{
	Writer.Write_U16(iValue);
}

void Write_Field(CPacketWriter& Writer, uint32_t iValue)
{
	Writer.Write_U32(iValue);
}

void Write_Field(CPacketWriter& Writer, uint64_t iValue)
{
	Writer.Write_U64(iValue);
}

void Write_Field(CPacketWriter& Writer, int32_t iValue)
{
	Writer.Write_I32(iValue);
}

void Write_Field(CPacketWriter& Writer, const REQUEST_ID& RequestId)
{
	Writer.Write_RequestId(RequestId);
}

void Write_Field(CPacketWriter& Writer, const string& strValue, size_t iLimit)
{
	Writer.Write_String(strValue, iLimit);
}

void Write_Field(CPacketWriter& Writer, double fValue)
{
	if (!isfinite(fValue))
	{
		Writer.Fail();
		return;
	}

	Writer.Write_U64(bit_cast<uint64_t>(fValue));
}

void Write_Field(CPacketWriter& Writer, ROOM_MODE eMode)
{
	if (!Is_RoomMode(eMode))
	{
		Writer.Fail();
		return;
	}

	Writer.Write_U8(static_cast<uint8_t>(eMode));
}

void Write_Field(CPacketWriter& Writer, const array<uint8_t, 16>& Token)
{
	for (const auto iByte : Token)
	{
		Writer.Write_U8(iByte);
	}
}

NS_END
