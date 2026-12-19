#include "SaveMessages.h"
#include "MessageFields.h"

NS_BEGIN(Shared)

void Write_Message(CPacketWriter& writer, const C2S_CREATE_CHARACTER& msg)
{
	Wire::Write_Field(writer, msg.name, 240);
}

bool Read_Message(CPacketReader& reader, C2S_CREATE_CHARACTER& out)
{
	C2S_CREATE_CHARACTER parsed{};

	if (!(Wire::Read_Field(reader, parsed.name, 240) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_BUY& msg)
{
	Wire::Write_Field(writer, msg.requestId);
	Wire::Write_Field(writer, msg.item, 96);
}

bool Read_Message(CPacketReader& reader, C2S_BUY& out)
{
	C2S_BUY parsed{};

	if (!(Wire::Read_Field(reader, parsed.requestId) &&
		Wire::Read_Field(reader, parsed.item, 96) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_ENHANCE& msg)
{
	Wire::Write_Field(writer, msg.requestId);
	Wire::Write_Field(writer, msg.item, 96);
}

bool Read_Message(CPacketReader& reader, C2S_ENHANCE& out)
{
	C2S_ENHANCE parsed{};

	if (!(Wire::Read_Field(reader, parsed.requestId) &&
		Wire::Read_Field(reader, parsed.item, 96) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_EQUIP& msg)
{
	Wire::Write_Field(writer, msg.item, 96);
}

bool Read_Message(CPacketReader& reader, C2S_EQUIP& out)
{
	C2S_EQUIP parsed{};

	if (!(Wire::Read_Field(reader, parsed.item, 96) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_USE_POTION& msg)
{
	Wire::Write_Field(writer, msg.requestId);
}

bool Read_Message(CPacketReader& reader, C2S_USE_POTION& out)
{
	C2S_USE_POTION parsed{};

	if (!(Wire::Read_Field(reader, parsed.requestId) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_SKILL_TREE& msg)
{
	Wire::Write_Field(writer, msg.node, 96);
}

bool Read_Message(CPacketReader& reader, C2S_SKILL_TREE& out)
{
	C2S_SKILL_TREE parsed{};

	if (!(Wire::Read_Field(reader, parsed.node, 96) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const S2C_RECEIPT& msg)
{
	Wire::Write_Field(writer, msg.requestId);
	Wire::Write_Field(writer, msg.ok);
	Wire::Write_Field(writer, msg.message, 4096);
}

bool Read_Message(CPacketReader& reader, S2C_RECEIPT& out)
{
	S2C_RECEIPT parsed{};

	if (!(Wire::Read_Field(reader, parsed.requestId) &&
		Wire::Read_Field(reader, parsed.ok) &&
		Wire::Read_Field(reader, parsed.message, 4096) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const S2C_NOTICE& msg)
{
	Wire::Write_Field(writer, msg.message, 4096);
}

bool Read_Message(CPacketReader& reader, S2C_NOTICE& out)
{
	S2C_NOTICE parsed{};

	if (!(Wire::Read_Field(reader, parsed.message, 4096) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const S2C_REJECT& msg)
{
	Wire::Write_Field(writer, msg.requestType);
	Wire::Write_Field(writer, msg.reasonCode);
	Wire::Write_Field(writer, msg.message, 4096);
}

bool Read_Message(CPacketReader& reader, S2C_REJECT& out)
{
	S2C_REJECT parsed{};

	if (!(Wire::Read_Field(reader, parsed.requestType) &&
		Wire::Read_Field(reader, parsed.reasonCode) &&
		Wire::Read_Field(reader, parsed.message, 4096) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

NS_END
