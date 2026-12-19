#pragma once

#include "LobbyMessages.h"

NS_BEGIN(Shared)

class CPacketReader;
class CPacketWriter;

// 서버의 한 번 조회량과 클라이언트의 한 화면 행 수를 맞춘다.
inline constexpr uint32_t AUCTION_PAGE_SIZE = 8;
inline constexpr size_t MAX_MARKET_FIELD_BYTES = 96;
inline constexpr size_t MAX_TRADE_MESSAGE_BYTES = 384;

// 한 요청에 한 동작을 담는다. 가격을 정하는 등록과 이미 등록한 물품의 구매·취소를 구분한다.
enum class AUCTION_ACTION : uint8_t
{
	LIST,
	REGISTER,
	BUY,
	CANCEL
};

// 목록 조회에서만 판매 종류와 본인 등록분을 구분한다. 매물 번호와 필터는 별도 필드에 둔다.
enum class AUCTION_FILTER : uint8_t
{
	ALL,
	WEAPON,
	ACCESSORY,
	POTION,
	MINE
};

// requestId는 재전송을 구분하는 거래 번호다. listing은 화면을 넘겨도 바뀌지 않는 매물 번호다.
struct C2S_AUCTION final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_AUCTION;
	AUCTION_ACTION action{};
	REQUEST_ID requestId{};
	uint64_t listing{};
	string item{};
	uint32_t price{};
	uint32_t page{};
	AUCTION_FILTER filter{};
	string search{};
	bool operator==(const C2S_AUCTION&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_AUCTION& message);
bool Read_Message(CPacketReader& reader, C2S_AUCTION& message);

// 현재 페이지의 한 행이다. 판매자 표시 이름이 같아도 본인 여부는 서버가 보낸 mine으로 표시한다.
struct AUCTION_ROW final
{
	uint64_t listing{};
	string seller{};
	string item{};
	uint32_t price{};
	uint8_t enhancement{};
	bool mine{};
	bool operator==(const AUCTION_ROW&) const = default;
};

// 목록을 새로 받을 때마다 페이지와 총 매물 수, 그 페이지의 행을 함께 교체한다.
struct S2C_AUCTION final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_AUCTION;
	uint32_t page{};
	uint32_t total{};
	vector<AUCTION_ROW> rows{};
	bool operator==(const S2C_AUCTION&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_AUCTION& message);
bool Read_Message(CPacketReader& reader, S2C_AUCTION& message);

// 초대를 수락하는 단계와 양측이 제안 내용을 최종 확인하는 단계를 구분한다.
enum class TRADE_ACTION : uint8_t
{
	INVITE,
	ACCEPT,
	OFFER,
	CONFIRM,
	CANCEL
};

// target은 상대 캐릭터 이름이다. revision으로 어느 시점의 제안을 보고 요청했는지 서버에 알린다.
struct C2S_TRADE final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_TRADE;
	TRADE_ACTION action{};
	uint64_t revision{};
	string target{};
	string item{};
	uint32_t gold{};
	string item2{};
	bool operator==(const C2S_TRADE&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_TRADE& message);
bool Read_Message(CPacketReader& reader, C2S_TRADE& message);

// 서버가 확인한 한쪽의 제안이다. 확정 여부와 강화 단계는 이 제안이 교체될 때까지 유효하다.
struct TRADE_OFFER final
{
	string item{};
	uint32_t gold{};
	uint8_t enhancement{};
	bool confirmed{};
	string item2{};
	uint8_t enhancement2{};
	bool Empty() const;
	bool operator==(const TRADE_OFFER&) const = default;
};

// 수신자 기준으로 받은 초대, 보낸 초대, 교환 중, 종료를 구분한다.
enum class TRADE_STATE : uint8_t
{
	CLOSED,
	INCOMING,
	OUTGOING,
	OPEN
};

// 양쪽 제안은 같은 revision에 속한다. CLOSED도 결과 문구를 표시할 수 있도록 마지막 응답으로 보관한다.
struct S2C_TRADE final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_TRADE;
	TRADE_STATE state{};
	uint64_t revision{};
	string partner{};
	TRADE_OFFER mine{};
	TRADE_OFFER theirs{};
	string message{};
	// 초대 수락 후에만 상대의 거래 가능한 품목을 읽는다. 상대의 잔고와 개인 정보는 보내지 않는다.
	vector<INVENTORY_ENTRY> partnerItems{};
	bool operator==(const S2C_TRADE&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_TRADE& message);
bool Read_Message(CPacketReader& reader, S2C_TRADE& message);

// 선물 한 건의 대상은 계정이 아닌 캐릭터 이름이다. 같은 요청을 다시 보낼 때는 requestId를 유지한다.
struct C2S_GIFT final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_GIFT;
	REQUEST_ID requestId{};
	string target{};
	string item{};
	bool operator==(const C2S_GIFT&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_GIFT& message);
bool Read_Message(CPacketReader& reader, C2S_GIFT& message);

NS_END
