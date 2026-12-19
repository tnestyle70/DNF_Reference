#include "PacketReader.h"
#include "PacketWire.h"
#include "MessageFields.h"

NS_BEGIN(Shared)

CPacketReader::CPacketReader(span<const uint8_t> Body)
	: m_Body(Body)
{
}

bool CPacketReader::Read_U8(uint8_t& iOutValue)
{
	return Read_Unsigned(iOutValue);
}

bool CPacketReader::Read_U16(uint16_t& iOutValue)
{
	return Read_Unsigned(iOutValue);
}

bool CPacketReader::Read_U32(uint32_t& iOutValue)
{
	return Read_Unsigned(iOutValue);
}

bool CPacketReader::Read_U64(uint64_t& iOutValue)
{
	return Read_Unsigned(iOutValue);
}

bool CPacketReader::Read_I32(int32_t& iOutValue)
{
	uint32_t iBits{};

	if (!Read_U32(iBits))
	{
		return false;
	}

	iOutValue = bit_cast<int32_t>(iBits);

	return true;
}

bool CPacketReader::Read_String(string& strOutValue, size_t iMaxBytes)
{
	// 판단 1. 길이 칸을 읽은 시점의 남은 본문과 메시지별 상한을 모두 확인한 뒤에만 메모리를 빌린다.
	uint16_t iSize{};

	if (!Read_U16(iSize) || iSize > iMaxBytes || iSize > Remaining())
	{
		m_bFailed = true;
		return false;
	}

	// 판단 2. UTF-8 검사가 끝난 뒤 문자열을 복사한다. 다음 수신이 파서 버퍼를 바꿔도 메시지의 값은 남는다.
	const string_view strValue(reinterpret_cast<const char*>(m_Body.data() + m_iOffset), iSize);

	if (!Wire::Valid_Utf8(strValue))
	{
		m_bFailed = true;
		return false;
	}

	strOutValue.assign(strValue);
	m_iOffset += iSize;

	return true;
}

bool CPacketReader::Read_RequestId(REQUEST_ID& OutRequestId)
{
	if (Remaining() < OutRequestId.Bytes.size())
	{
		m_bFailed = true;
		return false;
	}

	ranges::copy(m_Body.subspan(m_iOffset, OutRequestId.Bytes.size()), OutRequestId.Bytes.begin());
	m_iOffset += OutRequestId.Bytes.size();

	return true;
}

size_t CPacketReader::Remaining() const noexcept
{
	return m_bFailed ? 0 : m_Body.size() - m_iOffset;
}

bool CPacketReader::Is_Complete() const
{
	// 필드를 다 읽고도 바이트가 남으면 다른 형식의 본문이다. Read_Message가 결과를 확정하기 전에 검사한다.
	return !m_bFailed && m_iOffset == m_Body.size();
}

// 부호 없는 정수 네 종류의 전송 폭은 각각 1·2·4·8바이트다.
// 입력이 짧으면 해당 필드와 커서를 보존하고 이후의 읽기와 Is_Complete도 실패시킨다.
template<class T>
bool CPacketReader::Read_Unsigned(T& iOutValue)
{
	if (Remaining() < sizeof(T))
	{
		m_bFailed = true;
		return false;
	}

	iOutValue = static_cast<T>(Wire::Load_Unsigned(m_Body.subspan(m_iOffset, sizeof(T))));
	m_iOffset += sizeof(T);

	return true;
}

NS_END

NS_BEGIN(Shared::Wire)

bool Read_Field(CPacketReader& Reader, uint8_t& iValue)
{
	return Reader.Read_U8(iValue);
}

bool Read_Field(CPacketReader& Reader, uint16_t& iValue)
{
	return Reader.Read_U16(iValue);
}

bool Read_Field(CPacketReader& Reader, uint32_t& iValue)
{
	return Reader.Read_U32(iValue);
}

bool Read_Field(CPacketReader& Reader, uint64_t& iValue)
{
	return Reader.Read_U64(iValue);
}

bool Read_Field(CPacketReader& Reader, int32_t& iValue)
{
	return Reader.Read_I32(iValue);
}

bool Read_Field(CPacketReader& Reader, REQUEST_ID& RequestId)
{
	return Reader.Read_RequestId(RequestId);
}

bool Read_Field(CPacketReader& Reader, string& strOut, size_t iLimit)
{
	return Reader.Read_String(strOut, iLimit);
}

bool Read_Field(CPacketReader& Reader, bool& bValue)
{
	uint8_t iByte{};

	if (!Reader.Read_U8(iByte) || iByte > 1)
	{
		return false;
	}

	bValue = iByte != 0;

	return true;
}

bool Read_Field(CPacketReader& Reader, double& fValue)
{
	uint64_t iBits{};

	if (!Reader.Read_U64(iBits))
	{
		return false;
	}

	fValue = bit_cast<double>(iBits);

	return isfinite(fValue);
}

bool Read_Field(CPacketReader& Reader, ROOM_MODE& eMode)
{
	uint8_t iValue{};

	if (!Reader.Read_U8(iValue) || !Is_RoomMode(static_cast<ROOM_MODE>(iValue)))
	{
		return false;
	}

	eMode = static_cast<ROOM_MODE>(iValue);

	return true;
}

bool Read_Field(CPacketReader& Reader, array<uint8_t, 16>& Token)
{
	for (auto& iByte : Token)
	{
		if (!Reader.Read_U8(iByte))
		{
			return false;
		}
	}

	return true;
}

NS_END
