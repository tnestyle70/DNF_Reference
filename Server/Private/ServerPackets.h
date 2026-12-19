#pragma once

#include "Server_Defines.h"
#include "PacketMessages.h"

NS_BEGIN(Server)

// 게임 기록의 텍스트 ID는 원장에 그대로 남기고, 전송 경계에서 16바이트로 왕복한다.
string Encode_Id(const array<uint8_t, 16>& bytes);
void Read_GameRecord(const Json& Profile, Shared::PLAYER_PROFILE& OutProfile);
Shared::TCP_MESSAGE Make_Reply(const Json& packet);

NS_END
