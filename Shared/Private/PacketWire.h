#pragma once

#include "PacketHeader.h"

NS_BEGIN(Shared::Wire)

// 플랫폼 구조체의 padding이나 정렬에 의존하지 않도록 바이트 순서를 직접 읽고 쓴다.
uint64_t Load_Unsigned(span<const uint8_t> bytes);
void Store_Unsigned(uint64_t value, span<uint8_t> bytes);
// 앞 8바이트를 모두 받은 뒤에만 읽는다. 길이는 헤더를 포함하므로 송신은 본문을 다 쓴 뒤 채운다.
PACKET_HEADER Read_Header(span<const uint8_t, sizeof(PACKET_HEADER)> Bytes);
void Write_Header(span<uint8_t, sizeof(PACKET_HEADER)> Bytes, const PACKET_HEADER& Header);

bool Valid_Utf8(string_view text);

NS_END
