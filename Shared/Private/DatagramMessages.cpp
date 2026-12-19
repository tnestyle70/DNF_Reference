#include "DatagramMessages.h"
#include "PacketWire.h"

NS_BEGIN(Shared)

bool Write_Datagram(const DATAGRAM_MOVE& msg, vector<uint8_t>& out)
{
	if (msg.iDirX < -1 || msg.iDirX > 1 || msg.iDirY < -1 || msg.iDirY > 1)
	{
		return false;
	}

	vector<uint8_t> bytes(24);
	bytes[0] = static_cast<uint8_t>(DATAGRAM_TYPE::MOVE);
	bytes[1] = PROTOCOL_VERSION;
	ranges::copy(msg.Token, bytes.begin() + 2);
	Wire::Store_Unsigned(msg.iSequence, span<uint8_t>(bytes).subspan(18, 4));
	bytes[22] = bit_cast<uint8_t>(msg.iDirX);
	bytes[23] = bit_cast<uint8_t>(msg.iDirY);
	out = move(bytes);

	return true;
}

bool Write_Datagram(const DATAGRAM_MOVE_ACK& msg, vector<uint8_t>& out)
{
	vector<uint8_t> bytes(6);
	bytes[0] = static_cast<uint8_t>(DATAGRAM_TYPE::MOVE_ACK);
	bytes[1] = PROTOCOL_VERSION;
	Wire::Store_Unsigned(msg.iSequence, span<uint8_t>(bytes).subspan(2));
	out = move(bytes);

	return true;
}

bool Read_Datagram(span<const uint8_t> bytes, DATAGRAM_MOVE& out)
{
	if (bytes.size() != 24 || bytes[0] != static_cast<uint8_t>(DATAGRAM_TYPE::MOVE) || bytes[1] != PROTOCOL_VERSION)
	{
		return false;
	}

	DATAGRAM_MOVE parsed{};

	ranges::copy(bytes.subspan(2, 16), parsed.Token.begin());
	parsed.iSequence = static_cast<uint32_t>(Wire::Load_Unsigned(bytes.subspan(18, 4)));
	parsed.iDirX = bit_cast<int8_t>(bytes[22]);
	parsed.iDirY = bit_cast<int8_t>(bytes[23]);

	if (parsed.iDirX < -1 || parsed.iDirX > 1 || parsed.iDirY < -1 || parsed.iDirY > 1)
	{
		return false;
	}

	out = parsed;

	return true;
}

bool Read_Datagram(span<const uint8_t> bytes, DATAGRAM_MOVE_ACK& out)
{
	if (bytes.size() != 6 || bytes[0] != static_cast<uint8_t>(DATAGRAM_TYPE::MOVE_ACK) || bytes[1] != PROTOCOL_VERSION)
	{
		return false;
	}

	out.iSequence = static_cast<uint32_t>(Wire::Load_Unsigned(bytes.subspan(2)));

	return true;
}

NS_END
