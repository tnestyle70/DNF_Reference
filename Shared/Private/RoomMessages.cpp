#include "RoomMessages.h"
#include "MessageFields.h"

NS_BEGIN(Shared)

void Write_Message(CPacketWriter& writer, const C2S_ENTER& msg)
{
	if (msg.gate > PARADOX_GATE_COUNT || (msg.mode != ROOM_MODE::PARADOX_ROUTE && msg.gate))
	{
		writer.Fail();
		return;
	}

	Wire::Write_Field(writer, msg.mode);

	if (msg.mode == ROOM_MODE::PARADOX_ROUTE)
	{
		Wire::Write_Field(writer, msg.gate);
	}
}

bool Read_Message(CPacketReader& reader, C2S_ENTER& out)
{
	C2S_ENTER parsed{};

	if (!Wire::Read_Field(reader, parsed.mode) ||
		(parsed.mode == ROOM_MODE::PARADOX_ROUTE &&
			(!Wire::Read_Field(reader, parsed.gate) || parsed.gate > PARADOX_GATE_COUNT)) ||
		!reader.Is_Complete())
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter&, const C2S_RETURN_TOWN&)
{
}

bool Read_Message(CPacketReader& reader, C2S_RETURN_TOWN&)
{
	return reader.Is_Complete();
}

void Write_Message(CPacketWriter&, const C2S_NEXT_STAGE&)
{
}

bool Read_Message(CPacketReader& reader, C2S_NEXT_STAGE&)
{
	return reader.Is_Complete();
}

static bool Valid_Venus(const C2S_VENUS& msg)
{
	if (msg.action > VENUS_ACTION::HARBOR_TRAVEL || (msg.action == VENUS_ACTION::INVITE) != !msg.target.empty())
	{
		return false;
	}

	return msg.action == VENUS_ACTION::START ? msg.difficulty >= 1 && msg.difficulty <= 3 : msg.difficulty == 0;
}

void Write_Message(CPacketWriter& writer, const C2S_VENUS& msg)
{
	if (!Valid_Venus(msg))
	{
		writer.Fail();
		return;
	}

	writer.Write_U8(static_cast<uint8_t>(msg.action));
	writer.Write_String(msg.target, 64);
	writer.Write_U8(msg.difficulty);
}

bool Read_Message(CPacketReader& reader, C2S_VENUS& out)
{
	uint8_t action{};
	C2S_VENUS msg{};

	if (!reader.Read_U8(action) || !Wire::Read_Field(reader, msg.target, 64) ||
	    !reader.Read_U8(msg.difficulty) || !reader.Is_Complete())
	{
		return false;
	}

	msg.action = static_cast<VENUS_ACTION>(action);

	if (!Valid_Venus(msg))
	{
		return false;
	}

	out = move(msg);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_CHANGE_CHANNEL& msg)
{
	if (msg.channel == 0 || msg.channel > CHANNEL_COUNT)
	{
		writer.Fail();
		return;
	}

	writer.Write_U8(msg.channel);
}

bool Read_Message(CPacketReader& reader, C2S_CHANGE_CHANNEL& out)
{
	uint8_t channel{};

	if (!reader.Read_U8(channel) || !reader.Is_Complete() || channel == 0 || channel > CHANNEL_COUNT)
	{
		return false;
	}

	out.channel = channel;

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_WALK& msg)
{
	Wire::Write_Field(writer, msg.x);
	Wire::Write_Field(writer, msg.y);
}

bool Read_Message(CPacketReader& reader, C2S_WALK& out)
{
	C2S_WALK parsed{};

	if (!(Wire::Read_Field(reader, parsed.x) &&
		Wire::Read_Field(reader, parsed.y) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_ATTACK& msg)
{
	Wire::Write_Field(writer, msg.skill);
}

bool Read_Message(CPacketReader& reader, C2S_ATTACK& out)
{
	C2S_ATTACK parsed{};

	if (!(Wire::Read_Field(reader, parsed.skill) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_PICKUP& msg)
{
	Wire::Write_Field(writer, msg.dropId, 96);
}

bool Read_Message(CPacketReader& reader, C2S_PICKUP& out)
{
	C2S_PICKUP parsed{};

	if (!(Wire::Read_Field(reader, parsed.dropId, 96) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_PRACTICE_TARGETS& msg)
{
	Wire::Write_Field(writer, msg.enabled);
}

bool Read_Message(CPacketReader& reader, C2S_PRACTICE_TARGETS& out)
{
	C2S_PRACTICE_TARGETS parsed{};

	if (!(Wire::Read_Field(reader, parsed.enabled) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter&, const C2S_PRACTICE_RESET&)
{
}

bool Read_Message(CPacketReader& reader, C2S_PRACTICE_RESET&)
{
	return reader.Is_Complete();
}

void Write_Message(CPacketWriter&, const C2S_REVIVE&)
{
}

bool Read_Message(CPacketReader& reader, C2S_REVIVE&)
{
	return reader.Is_Complete();
}

void Write_Message(CPacketWriter& writer, const C2S_CHAT& msg)
{
	Wire::Write_Field(writer, msg.text, MAX_CHAT_TEXT_BYTES);
}

bool Read_Message(CPacketReader& reader, C2S_CHAT& out)
{
	// 요청에 본문 외의 값이 붙으면 거절한다. 잘린 UTF-8도 공통 문자열 판독기에서 걸러진다.
	C2S_CHAT parsed{};

	if (!Wire::Read_Field(reader, parsed.text, MAX_CHAT_TEXT_BYTES) || !reader.Is_Complete())
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const S2C_CHAT& msg)
{
	Wire::Write_Field(writer, msg.sender, MAX_CHAT_SENDER_BYTES);
	Wire::Write_Field(writer, msg.text, MAX_CHAT_TEXT_BYTES);
	Wire::Write_Field(writer, msg.map, MAX_CHAT_MAP_BYTES);
}

bool Read_Message(CPacketReader& reader, S2C_CHAT& out)
{
	// 마지막 맵까지 읽고 본문이 정확히 끝났을 때만 한 줄을 넘긴다. 실패하면 호출자의 이전 값이 남는다.
	S2C_CHAT parsed{};

	if (!Wire::Read_Field(reader, parsed.sender, MAX_CHAT_SENDER_BYTES) ||
		!Wire::Read_Field(reader, parsed.text, MAX_CHAT_TEXT_BYTES) ||
		!Wire::Read_Field(reader, parsed.map, MAX_CHAT_MAP_BYTES) || !reader.Is_Complete())
	{
		return false;
	}

	out = move(parsed);

	return true;
}

NS_END
