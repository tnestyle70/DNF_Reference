#include "LobbyMessages.h"
#include "MessageFields.h"

NS_BEGIN(Shared)

void Write_Record(CPacketWriter& writer, const INVENTORY_ENTRY& msg)
{
	Wire::Write_Field(writer, msg.item, 96);
	Wire::Write_Field(writer, msg.quantity);
	Wire::Write_Field(writer, msg.enhancement);
}

bool Read_Record(CPacketReader& reader, INVENTORY_ENTRY& out)
{
	INVENTORY_ENTRY parsed{};

	if (!(Wire::Read_Field(reader, parsed.item, 96) &&
		Wire::Read_Field(reader, parsed.quantity) &&
		Wire::Read_Field(reader, parsed.enhancement)))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Record(CPacketWriter& writer, const PLAYER_PROFILE& msg)
{
	Wire::Write_Field(writer, msg.created);
	Wire::Write_Field(writer, msg.name, 240);
	Wire::Write_Field(writer, msg.slotIndex);
	Wire::Write_Field(writer, msg.job);
	Wire::Write_Field(writer, msg.gold);
	Wire::Write_Field(writer, msg.sera);
	Wire::Write_Field(writer, msg.equipped, 256);
	Wire::Write_Field(writer, msg.weapon, 256);
	Wire::Write_Field(writer, msg.hair, 256);
	Wire::Write_Field(writer, msg.tree, 256);
	Wire::Write_Field(writer, msg.items);
}

bool Read_Record(CPacketReader& reader, PLAYER_PROFILE& out)
{
	PLAYER_PROFILE parsed{};

	if (!(Wire::Read_Field(reader, parsed.created) &&
		Wire::Read_Field(reader, parsed.name, 240) &&
		Wire::Read_Field(reader, parsed.slotIndex) &&
		Wire::Read_Field(reader, parsed.job) &&
		Wire::Read_Field(reader, parsed.gold) &&
		Wire::Read_Field(reader, parsed.sera) &&
		Wire::Read_Field(reader, parsed.equipped, 256) &&
		Wire::Read_Field(reader, parsed.weapon, 256) &&
		Wire::Read_Field(reader, parsed.hair, 256) &&
		Wire::Read_Field(reader, parsed.tree, 256) &&
		Wire::Read_Field(reader, parsed.items)))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Record(CPacketWriter& writer, const SERVER_LIST_ENTRY& msg)
{
	Wire::Write_Field(writer, msg.id, 128);
	Wire::Write_Field(writer, msg.count);
}

bool Read_Record(CPacketReader& reader, SERVER_LIST_ENTRY& out)
{
	SERVER_LIST_ENTRY parsed{};

	if (!(Wire::Read_Field(reader, parsed.id, 128) &&
		Wire::Read_Field(reader, parsed.count)))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_HELLO& msg)
{
	Wire::Write_Field(writer, msg.protocolVersion);
}

bool Read_Message(CPacketReader& reader, C2S_HELLO& out)
{
	C2S_HELLO parsed{};

	if (!(Wire::Read_Field(reader, parsed.protocolVersion) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const S2C_HELLO& msg)
{
	Wire::Write_Field(writer, msg.protocolVersion);
}

bool Read_Message(CPacketReader& reader, S2C_HELLO& out)
{
	S2C_HELLO parsed{};

	if (!(Wire::Read_Field(reader, parsed.protocolVersion) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_SERVER_LIST& msg)
{
	Wire::Write_Field(writer, msg.account, 2);
}

bool Read_Message(CPacketReader& reader, C2S_SERVER_LIST& out)
{
	C2S_SERVER_LIST parsed{};

	if (!(Wire::Read_Field(reader, parsed.account, 2) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const S2C_SERVER_LIST& msg)
{
	Wire::Write_Field(writer, msg.servers);
}

bool Read_Message(CPacketReader& reader, S2C_SERVER_LIST& out)
{
	S2C_SERVER_LIST parsed{};

	if (!(Wire::Read_Field(reader, parsed.servers) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_SLOT_LIST& msg)
{
	Wire::Write_Field(writer, msg.account, 2);
	Wire::Write_Field(writer, msg.server, 32);
}

bool Read_Message(CPacketReader& reader, C2S_SLOT_LIST& out)
{
	C2S_SLOT_LIST parsed{};

	if (!(Wire::Read_Field(reader, parsed.account, 2) &&
		Wire::Read_Field(reader, parsed.server, 32) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const S2C_SLOT_LIST& msg)
{
	Wire::Write_Field(writer, msg.server, 32);
	Wire::Write_Field(writer, msg.slots);
}

bool Read_Message(CPacketReader& reader, S2C_SLOT_LIST& out)
{
	S2C_SLOT_LIST parsed{};

	if (!(Wire::Read_Field(reader, parsed.server, 32) &&
		Wire::Read_Field(reader, parsed.slots) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_TRIAL& msg)
{
	Wire::Write_Field(writer, msg.account, 2);
	Wire::Write_Field(writer, msg.server, 32);
	Wire::Write_Field(writer, msg.slot);
	Wire::Write_Field(writer, msg.job);
}

bool Read_Message(CPacketReader& reader, C2S_TRIAL& out)
{
	C2S_TRIAL parsed{};

	if (!(Wire::Read_Field(reader, parsed.account, 2) &&
		Wire::Read_Field(reader, parsed.server, 32) &&
		Wire::Read_Field(reader, parsed.slot) &&
		Wire::Read_Field(reader, parsed.job) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_LOGIN& msg)
{
	Wire::Write_Field(writer, msg.account, 2);
	Wire::Write_Field(writer, msg.server, 32);
	Wire::Write_Field(writer, msg.slot);
}

bool Read_Message(CPacketReader& reader, C2S_LOGIN& out)
{
	C2S_LOGIN parsed{};

	if (!(Wire::Read_Field(reader, parsed.account, 2) &&
		Wire::Read_Field(reader, parsed.server, 32) &&
		Wire::Read_Field(reader, parsed.slot) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const S2C_WELCOME& msg)
{
	Wire::Write_Field(writer, msg.token);
}

bool Read_Message(CPacketReader& reader, S2C_WELCOME& out)
{
	S2C_WELCOME parsed{};

	if (!(Wire::Read_Field(reader, parsed.token) &&
		reader.Is_Complete()))
	{
		return false;
	}

	out = move(parsed);

	return true;
}

NS_END
