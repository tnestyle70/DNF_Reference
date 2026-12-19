#pragma once

#include "PacketType.h"

NS_BEGIN(Shared)

class CPacketReader;
class CPacketWriter;

struct INVENTORY_ENTRY final
{
	string item{};
	uint64_t quantity{};
	// 같은 캐릭터의 동일 아이템 ID를 한 칸에 모은다. 무기 이외의 항목은 0이다.
	uint8_t enhancement{};
	bool operator==(const INVENTORY_ENTRY&) const = default;
};

void Write_Record(CPacketWriter& writer, const INVENTORY_ENTRY& message);
bool Read_Record(CPacketReader& reader, INVENTORY_ENTRY& message);

struct PLAYER_PROFILE final
{
	bool created{};
	string name{};
	uint8_t slotIndex{};
	optional<uint8_t> job{};
	uint64_t gold{};
	uint64_t sera{};
	string equipped{};
	string weapon{};
	string hair{};
	string tree{};
	vector<INVENTORY_ENTRY> items{};
	bool operator==(const PLAYER_PROFILE&) const = default;
};

void Write_Record(CPacketWriter& writer, const PLAYER_PROFILE& message);
bool Read_Record(CPacketReader& reader, PLAYER_PROFILE& message);

struct SERVER_LIST_ENTRY final
{
	string id{};
	uint32_t count{};
	bool operator==(const SERVER_LIST_ENTRY&) const = default;
};

void Write_Record(CPacketWriter& writer, const SERVER_LIST_ENTRY& message);
bool Read_Record(CPacketReader& reader, SERVER_LIST_ENTRY& message);

struct C2S_HELLO final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_HELLO;
	uint16_t protocolVersion{};
	bool operator==(const C2S_HELLO&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_HELLO& message);
bool Read_Message(CPacketReader& reader, C2S_HELLO& message);

struct S2C_HELLO final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_HELLO;
	uint16_t protocolVersion{};
	bool operator==(const S2C_HELLO&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_HELLO& message);
bool Read_Message(CPacketReader& reader, S2C_HELLO& message);

struct C2S_SERVER_LIST final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_SERVER_LIST;
	string account{};
	bool operator==(const C2S_SERVER_LIST&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_SERVER_LIST& message);
bool Read_Message(CPacketReader& reader, C2S_SERVER_LIST& message);

struct S2C_SERVER_LIST final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_SERVER_LIST;
	vector<SERVER_LIST_ENTRY> servers{};
	bool operator==(const S2C_SERVER_LIST&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_SERVER_LIST& message);
bool Read_Message(CPacketReader& reader, S2C_SERVER_LIST& message);

struct C2S_SLOT_LIST final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_SLOT_LIST;
	string account{};
	string server{};
	bool operator==(const C2S_SLOT_LIST&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_SLOT_LIST& message);
bool Read_Message(CPacketReader& reader, C2S_SLOT_LIST& message);

struct S2C_SLOT_LIST final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_SLOT_LIST;
	string server{};
	vector<PLAYER_PROFILE> slots{};
	bool operator==(const S2C_SLOT_LIST&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_SLOT_LIST& message);
bool Read_Message(CPacketReader& reader, S2C_SLOT_LIST& message);

struct C2S_TRIAL final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_TRIAL;
	string account{};
	string server{};
	uint8_t slot{};
	optional<uint8_t> job{};
	bool operator==(const C2S_TRIAL&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_TRIAL& message);
bool Read_Message(CPacketReader& reader, C2S_TRIAL& message);

struct C2S_LOGIN final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_LOGIN;
	string account{};
	string server{};
	uint8_t slot{};
	bool operator==(const C2S_LOGIN&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_LOGIN& message);
bool Read_Message(CPacketReader& reader, C2S_LOGIN& message);

struct S2C_WELCOME final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_WELCOME;
	TOKEN token{};
	bool operator==(const S2C_WELCOME&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_WELCOME& message);
bool Read_Message(CPacketReader& reader, S2C_WELCOME& message);

NS_END
