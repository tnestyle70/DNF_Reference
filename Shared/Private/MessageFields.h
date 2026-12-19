#pragma once

#include "PacketReader.h"
#include "PacketWriter.h"
#include "RoomMessages.h"

NS_BEGIN(Shared::Wire)

void Write_Field(CPacketWriter& Writer, bool bValue);
void Write_Field(CPacketWriter& Writer, uint8_t iValue);
void Write_Field(CPacketWriter& Writer, uint16_t iValue);
void Write_Field(CPacketWriter& Writer, uint32_t iValue);
void Write_Field(CPacketWriter& Writer, uint64_t iValue);
void Write_Field(CPacketWriter& Writer, int32_t iValue);
void Write_Field(CPacketWriter& Writer, const REQUEST_ID& RequestId);
void Write_Field(CPacketWriter& Writer, const string& strValue, size_t iLimit = 256);
void Write_Field(CPacketWriter& Writer, double fValue);
void Write_Field(CPacketWriter& Writer, ROOM_MODE eMode);
void Write_Field(CPacketWriter& Writer, const array<uint8_t, 16>& Token);

template<class T>
void Write_Field(CPacketWriter& Writer, const T& Value)
{
	Write_Record(Writer, Value);
}

template<class T>
void Write_Field(CPacketWriter& Writer, const optional<T>& Value)
{
	Write_Field(Writer, Value.has_value());

	if (Value)
	{
		Write_Field(Writer, *Value);
	}
}

template<class T>
void Write_Field(CPacketWriter& Writer, const vector<T>& Values)
{
	if (Values.size() > UINT16_MAX)
	{
		Writer.Fail();
		return;
	}

	Writer.Write_U16(static_cast<uint16_t>(Values.size()));

	for (const auto& Value : Values)
	{
		Write_Field(Writer, Value);
	}
}

bool Read_Field(CPacketReader& Reader, uint8_t& iValue);
bool Read_Field(CPacketReader& Reader, uint16_t& iValue);
bool Read_Field(CPacketReader& Reader, uint32_t& iValue);
bool Read_Field(CPacketReader& Reader, uint64_t& iValue);
bool Read_Field(CPacketReader& Reader, int32_t& iValue);
bool Read_Field(CPacketReader& Reader, REQUEST_ID& RequestId);
bool Read_Field(CPacketReader& Reader, string& strOut, size_t iLimit = 256);
bool Read_Field(CPacketReader& Reader, bool& bValue);
bool Read_Field(CPacketReader& Reader, double& fValue);
bool Read_Field(CPacketReader& Reader, ROOM_MODE& eMode);
bool Read_Field(CPacketReader& Reader, array<uint8_t, 16>& Token);

template<class T>
bool Read_Field(CPacketReader& Reader, T& Value)
{
	return Read_Record(Reader, Value);
}

template<class T>
bool Read_Field(CPacketReader& Reader, optional<T>& Out)
{
	bool bPresent{};

	if (!Read_Field(Reader, bPresent))
	{
		return false;
	}

	if (!bPresent)
	{
		Out.reset();
		return true;
	}

	T Value{};

	if (!Read_Field(Reader, Value))
	{
		return false;
	}

	Out = move(Value);

	return true;
}

template<class T>
bool Read_Field(CPacketReader& Reader, vector<T>& Out)
{
	uint16_t iCount{};

	if (!Reader.Read_U16(iCount) || iCount > Reader.Remaining())
	{
		return false;
	}

	// 전송자가 선언한 개수만으로 메모리를 예약하지 않는다. 실제로 읽은 항목만 보관한다.
	vector<T> Parsed;

	for (uint16_t i = 0; i < iCount; ++i)
	{
		T Value{};

		if (!Read_Field(Reader, Value))
		{
			return false;
		}

		Parsed.push_back(move(Value));
	}

	Out = move(Parsed);

	return true;
}

NS_END
