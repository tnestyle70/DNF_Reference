#pragma once

#include "Shared_Defines.h"

NS_BEGIN(Shared)

// 본문을 앞에서부터 읽는다. 한 번 실패하면 이후 읽기도 모두 실패해서 반쯤 읽은 값을 쓰지 않게 한다.
class CPacketReader final
{
public:
	explicit CPacketReader(span<const uint8_t> Body);

public:
	// 정수는 같은 경계 검사를 거쳐 작은 자리부터 읽는다.
	bool Read_U8(uint8_t& iOutValue);
	bool Read_U16(uint16_t& iOutValue);
	bool Read_U32(uint32_t& iOutValue);
	bool Read_U64(uint64_t& iOutValue);
	bool Read_I32(int32_t& iOutValue);

	// iMaxBytes보다 길거나 UTF-8이 아니면 실패한다. 계정·이름 입력 검사를 여기서 한 번 한다.
	bool Read_String(string& strOutValue, size_t iMaxBytes);
	bool Read_RequestId(REQUEST_ID& OutRequestId);

	size_t Remaining() const noexcept;
	// 모든 필드를 읽은 뒤 남은 바이트가 0이어야 정상 메시지다.
	bool Is_Complete() const;

private:
	template<class T>
	bool Read_Unsigned(T& iOutValue);

private:
	// Read_Message가 한 본문을 읽는 동안만 파서의 메모리를 빌린다. 실패한 본문은 다시 이어 읽지 않는다.
	span<const uint8_t> m_Body;
	size_t m_iOffset = 0;
	bool m_bFailed = false;
};

NS_END
