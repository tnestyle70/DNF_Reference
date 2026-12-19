#include "MarketMessages.h"
#include "MessageFields.h"

NS_BEGIN(Shared)

// 거래 관련 열거형은 0부터 연속된 한 바이트다. 송신과 수신 양쪽에서 마지막 값까지 확인하여
// 범위를 벗어난 동작이 서버의 거래 처리나 클라이언트의 상태 전환에 도달하지 않게 한다.
template<class T>
static void Write_Code(CPacketWriter& writer, T value, T last)
{
	if (value > last)
	{
		writer.Fail();
		return;
	}

	writer.Write_U8(static_cast<uint8_t>(value));
}

template<class T>
static bool Read_Code(CPacketReader& reader, T& value, T last)
{
	uint8_t code{};

	if (!reader.Read_U8(code) || code > static_cast<uint8_t>(last))
	{
		return false;
	}

	value = static_cast<T>(code);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_AUCTION& msg)
{
	Write_Code(writer, msg.action, AUCTION_ACTION::CANCEL);
	Wire::Write_Field(writer, msg.requestId);
	Wire::Write_Field(writer, msg.listing);
	Wire::Write_Field(writer, msg.item, MAX_MARKET_FIELD_BYTES);
	Wire::Write_Field(writer, msg.price);
	Wire::Write_Field(writer, msg.page);

	if (msg.action == AUCTION_ACTION::LIST)
	{
		Write_Code(writer, msg.filter, AUCTION_FILTER::MINE);
		Wire::Write_Field(writer, msg.search, MAX_MARKET_FIELD_BYTES);
	}
}

bool Read_Message(CPacketReader& reader, C2S_AUCTION& out)
{
	C2S_AUCTION parsed{};

	if (!Read_Code(reader, parsed.action, AUCTION_ACTION::CANCEL) ||
		!Wire::Read_Field(reader, parsed.requestId) ||
		!Wire::Read_Field(reader, parsed.listing) ||
		!Wire::Read_Field(reader, parsed.item, MAX_MARKET_FIELD_BYTES) ||
		!Wire::Read_Field(reader, parsed.price) ||
		!Wire::Read_Field(reader, parsed.page))
	{
		return false;
	}

	// 조회에만 검색 조건이 붙는다. 등록·구매·취소에 같은 꼬리가 오면 본문 길이 검사에서 거절한다.
	if (parsed.action == AUCTION_ACTION::LIST)
	{
		if (!Read_Code(reader, parsed.filter, AUCTION_FILTER::MINE) ||
			!Wire::Read_Field(reader, parsed.search, MAX_MARKET_FIELD_BYTES))
		{
			return false;
		}
	}

	if (!reader.Is_Complete())
	{
		return false;
	}

	out = move(parsed);

	return true;
}

static void Write_Row(CPacketWriter& writer, const AUCTION_ROW& row)
{
	Wire::Write_Field(writer, row.listing);
	Wire::Write_Field(writer, row.seller, MAX_MARKET_FIELD_BYTES);
	Wire::Write_Field(writer, row.item, MAX_MARKET_FIELD_BYTES);
	Wire::Write_Field(writer, row.price);
	Wire::Write_Field(writer, row.enhancement);
	Wire::Write_Field(writer, row.mine);
}

static bool Read_Row(CPacketReader& reader, AUCTION_ROW& row)
{
	return Wire::Read_Field(reader, row.listing) &&
		Wire::Read_Field(reader, row.seller, MAX_MARKET_FIELD_BYTES) &&
		Wire::Read_Field(reader, row.item, MAX_MARKET_FIELD_BYTES) &&
		Wire::Read_Field(reader, row.price) &&
		Wire::Read_Field(reader, row.enhancement) &&
		Wire::Read_Field(reader, row.mine);
}

void Write_Message(CPacketWriter& writer, const S2C_AUCTION& msg)
{
	if (msg.rows.size() > AUCTION_PAGE_SIZE)
	{
		writer.Fail();
		return;
	}

	Wire::Write_Field(writer, msg.page);
	Wire::Write_Field(writer, msg.total);
	writer.Write_U16(static_cast<uint16_t>(msg.rows.size()));

	for (const auto& row : msg.rows)
	{
		Write_Row(writer, row);
	}
}

bool Read_Message(CPacketReader& reader, S2C_AUCTION& out)
{
	// total은 검색 결과 전체 건수다. 메모리에는 한 페이지에서 실제 수신할 행 수만큼만 준비한다.
	S2C_AUCTION parsed{};
	uint16_t count{};

	if (!Wire::Read_Field(reader, parsed.page) ||
		!Wire::Read_Field(reader, parsed.total) ||
		!reader.Read_U16(count) || count > AUCTION_PAGE_SIZE)
	{
		return false;
	}

	parsed.rows.resize(count);

	for (auto& row : parsed.rows)
	{
		if (!Read_Row(reader, row))
		{
			return false;
		}
	}

	if (!reader.Is_Complete())
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_TRADE& msg)
{
	Write_Code(writer, msg.action, TRADE_ACTION::CANCEL);
	Wire::Write_Field(writer, msg.revision);
	Wire::Write_Field(writer, msg.target, MAX_MARKET_FIELD_BYTES);
	Wire::Write_Field(writer, msg.item, MAX_MARKET_FIELD_BYTES);
	Wire::Write_Field(writer, msg.gold);
	Wire::Write_Field(writer, msg.item2, MAX_MARKET_FIELD_BYTES);
}

bool Read_Message(CPacketReader& reader, C2S_TRADE& out)
{
	C2S_TRADE parsed{};

	if (!Read_Code(reader, parsed.action, TRADE_ACTION::CANCEL) ||
		!Wire::Read_Field(reader, parsed.revision) ||
		!Wire::Read_Field(reader, parsed.target, MAX_MARKET_FIELD_BYTES) ||
		!Wire::Read_Field(reader, parsed.item, MAX_MARKET_FIELD_BYTES) ||
		!Wire::Read_Field(reader, parsed.gold) ||
		!Wire::Read_Field(reader, parsed.item2, MAX_MARKET_FIELD_BYTES) || !reader.Is_Complete())
	{
		return false;
	}

	out = move(parsed);

	return true;
}

bool TRADE_OFFER::Empty() const
{
	return item.empty() && item2.empty() && gold == 0;
}

static void Write_Offer(CPacketWriter& writer, const TRADE_OFFER& offer)
{
	Wire::Write_Field(writer, offer.item, MAX_MARKET_FIELD_BYTES);
	Wire::Write_Field(writer, offer.gold);
	Wire::Write_Field(writer, offer.enhancement);
	Wire::Write_Field(writer, offer.confirmed);
	Wire::Write_Field(writer, offer.item2, MAX_MARKET_FIELD_BYTES);
	Wire::Write_Field(writer, offer.enhancement2);
}

static bool Read_Offer(CPacketReader& reader, TRADE_OFFER& offer)
{
	return Wire::Read_Field(reader, offer.item, MAX_MARKET_FIELD_BYTES) &&
		Wire::Read_Field(reader, offer.gold) &&
		Wire::Read_Field(reader, offer.enhancement) &&
		Wire::Read_Field(reader, offer.confirmed) &&
		Wire::Read_Field(reader, offer.item2, MAX_MARKET_FIELD_BYTES) &&
		Wire::Read_Field(reader, offer.enhancement2);
}

void Write_Message(CPacketWriter& writer, const S2C_TRADE& msg)
{
	if (msg.state != TRADE_STATE::OPEN && !msg.partnerItems.empty())
	{
		writer.Fail();
		return;
	}

	Write_Code(writer, msg.state, TRADE_STATE::OPEN);
	Wire::Write_Field(writer, msg.revision);
	Wire::Write_Field(writer, msg.partner, MAX_MARKET_FIELD_BYTES);
	Write_Offer(writer, msg.mine);
	Write_Offer(writer, msg.theirs);
	Wire::Write_Field(writer, msg.message, MAX_TRADE_MESSAGE_BYTES);

	if (msg.state == TRADE_STATE::OPEN)
	{
		Wire::Write_Field(writer, msg.partnerItems);
	}
}

bool Read_Message(CPacketReader& reader, S2C_TRADE& out)
{
	// 양쪽 제안과 설명이 모두 같은 revision으로 도착했을 때만 이전 창의 내용을 교체한다.
	S2C_TRADE parsed{};

	if (!Read_Code(reader, parsed.state, TRADE_STATE::OPEN) ||
		!Wire::Read_Field(reader, parsed.revision) ||
		!Wire::Read_Field(reader, parsed.partner, MAX_MARKET_FIELD_BYTES) ||
		!Read_Offer(reader, parsed.mine) ||
		!Read_Offer(reader, parsed.theirs) ||
		!Wire::Read_Field(reader, parsed.message, MAX_TRADE_MESSAGE_BYTES) ||
		(parsed.state == TRADE_STATE::OPEN && !Wire::Read_Field(reader, parsed.partnerItems)) ||
		!reader.Is_Complete())
	{
		return false;
	}

	out = move(parsed);

	return true;
}

void Write_Message(CPacketWriter& writer, const C2S_GIFT& msg)
{
	Wire::Write_Field(writer, msg.requestId);
	Wire::Write_Field(writer, msg.target, MAX_MARKET_FIELD_BYTES);
	Wire::Write_Field(writer, msg.item, MAX_MARKET_FIELD_BYTES);
}

bool Read_Message(CPacketReader& reader, C2S_GIFT& out)
{
	C2S_GIFT parsed{};

	if (!Wire::Read_Field(reader, parsed.requestId) ||
		!Wire::Read_Field(reader, parsed.target, MAX_MARKET_FIELD_BYTES) ||
		!Wire::Read_Field(reader, parsed.item, MAX_MARKET_FIELD_BYTES) || !reader.Is_Complete())
	{
		return false;
	}

	out = move(parsed);

	return true;
}

NS_END
