#include "PacketWire.h"

NS_BEGIN(Shared::Wire)

uint64_t Load_Unsigned(span<const uint8_t> bytes)
{
	uint64_t value = 0;

	for (size_t i = 0; i < bytes.size(); ++i)
	{
		value |= static_cast<uint64_t>(bytes[i]) << (8 * i);
	}

	return value;
}

void Store_Unsigned(uint64_t value, span<uint8_t> bytes)
{
	for (auto& byte : bytes)
	{
		byte = static_cast<uint8_t>(value);
		value >>= 8;
	}
}

// 리틀 엔디언 전송 순서는 전체 크기 4바이트, 종류 2바이트, 버전 2바이트다.
// recv의 시작 주소가 구조체 정렬을 만족한다고 가정하지 않고 각 필드만 복원한다.
PACKET_HEADER Read_Header(span<const uint8_t, sizeof(PACKET_HEADER)> Bytes)
{
	PACKET_HEADER Header{};
	Header.iTotalSize = static_cast<uint32_t>(Load_Unsigned(Bytes.first<4>()));
	Header.iType = static_cast<uint16_t>(Load_Unsigned(Bytes.subspan<4, 2>()));
	Header.iProtocolVersion = static_cast<uint16_t>(Load_Unsigned(Bytes.subspan<6, 2>()));

	return Header;
}

void Write_Header(span<uint8_t, sizeof(PACKET_HEADER)> Bytes, const PACKET_HEADER& Header)
{
	Store_Unsigned(Header.iTotalSize, Bytes.first<4>());
	Store_Unsigned(Header.iType, Bytes.subspan<4, 2>());
	Store_Unsigned(Header.iProtocolVersion, Bytes.subspan<6, 2>());
}

bool Valid_Utf8(string_view text)
{
	size_t pos = 0;

	while (pos < text.size())
	{
		const auto lead = static_cast<uint8_t>(text[pos++]);

		if (lead < 0x80)
		{
			continue;
		}

		if (lead < 0xc2 || lead > 0xf4)
		{
			return false;
		}

		const size_t count = lead < 0xe0 ? 1 : (lead < 0xf0 ? 2 : 3);

		if (count > text.size() - pos)
		{
			return false;
		}

		const auto first = static_cast<uint8_t>(text[pos]);

		// 최단 인코딩, surrogate 제외, U+10FFFF 이하를 첫 continuation에서 함께 검사한다.
		if ((lead == 0xe0 && first < 0xa0) || (lead == 0xed && first >= 0xa0) ||
			(lead == 0xf0 && first < 0x90) || (lead == 0xf4 && first > 0x8f))
		{
			return false;
		}

		for (size_t i = 0; i < count; ++i)
		{
			if ((static_cast<uint8_t>(text[pos++]) & 0xc0) != 0x80)
			{
				return false;
			}
		}
	}

	return true;
}

NS_END
