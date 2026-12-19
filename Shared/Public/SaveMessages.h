#pragma once

#include "PacketType.h"

NS_BEGIN(Shared)

class CPacketReader;
class CPacketWriter;

struct C2S_CREATE_CHARACTER final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_CREATE_CHARACTER;
	string name{};
	bool operator==(const C2S_CREATE_CHARACTER&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_CREATE_CHARACTER& message);
bool Read_Message(CPacketReader& reader, C2S_CREATE_CHARACTER& message);

struct C2S_BUY final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_BUY;
	REQUEST_ID requestId{};
	string item{};
	bool operator==(const C2S_BUY&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_BUY& message);
bool Read_Message(CPacketReader& reader, C2S_BUY& message);

// 강화는 대상과 요청 번호만 보낸다. 비용·확률·현재 단계는 서버가 저장소에서 읽어 결정한다.
struct C2S_ENHANCE final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_ENHANCE;
	REQUEST_ID requestId{};
	string item{};
	bool operator==(const C2S_ENHANCE&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_ENHANCE& message);
bool Read_Message(CPacketReader& reader, C2S_ENHANCE& message);

struct C2S_EQUIP final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_EQUIP;
	string item{};
	bool operator==(const C2S_EQUIP&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_EQUIP& message);
bool Read_Message(CPacketReader& reader, C2S_EQUIP& message);

struct C2S_USE_POTION final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_USE_POTION;
	REQUEST_ID requestId{};
	bool operator==(const C2S_USE_POTION&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_USE_POTION& message);
bool Read_Message(CPacketReader& reader, C2S_USE_POTION& message);

struct C2S_SKILL_TREE final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_SKILL_TREE;
	string node{};
	bool operator==(const C2S_SKILL_TREE&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_SKILL_TREE& message);
bool Read_Message(CPacketReader& reader, C2S_SKILL_TREE& message);

struct S2C_RECEIPT final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_RECEIPT;
	optional<REQUEST_ID> requestId{};
	bool ok{};
	string message{};
	bool operator==(const S2C_RECEIPT&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_RECEIPT& message);
bool Read_Message(CPacketReader& reader, S2C_RECEIPT& message);

struct S2C_NOTICE final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_NOTICE;
	string message{};
	bool operator==(const S2C_NOTICE&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_NOTICE& message);
bool Read_Message(CPacketReader& reader, S2C_NOTICE& message);

struct S2C_REJECT final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_REJECT;
	uint16_t requestType{};
	uint16_t reasonCode{};
	string message{};
	bool operator==(const S2C_REJECT&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_REJECT& message);
bool Read_Message(CPacketReader& reader, S2C_REJECT& message);

NS_END
