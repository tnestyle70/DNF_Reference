#pragma once

#include "PacketType.h"

NS_BEGIN(Shared)

// 메시지 하나를 만든다. 생성자에서 헤더 자리를 비워 두고 Finish에서 길이를 채운다.
class CPacketWriter final
{
public:
	explicit CPacketWriter(PACKET_TYPE eType);

public:
	// 정수는 크기만 다르므로 같은 함수에 바이트 수를 넘긴다.
	void Write_U8(uint8_t iValue);
	void Write_U16(uint16_t iValue);
	void Write_U32(uint32_t iValue);
	void Write_U64(uint64_t iValue);
	void Write_I32(int32_t iValue);

	// 길이(U16) 뒤에 UTF-8 바이트를 쓴다. 65,535바이트를 넘으면 실패 상태가 된다.
	void Write_String(string_view strValue, size_t iMaxBytes = UINT16_MAX);
	void Write_RequestId(const REQUEST_ID& RequestId);

	void Fail() noexcept;
	// 헤더 길이를 채워 OutBytes로 넘긴다. 실패 상태이거나 iMaxPacketSize를 넘으면 false다.
	bool Finish(uint32_t iMaxPacketSize, vector<uint8_t>& OutBytes);

private:
	void Write_Unsigned(uint64_t iValue, size_t iByteCount);

private:
	// Finish가 본문의 최종 길이를 알아야 헤더를 완성할 수 있다. 성공하면 호출자에게 버퍼를 옮긴다.
	vector<uint8_t> m_Bytes;
	bool m_bFailed = false;
};

NS_END
