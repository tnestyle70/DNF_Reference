#include "PacketMessages.h"
#include "DatagramMessages.h"
#include "PacketReader.h"
#include "PacketWriter.h"

#include "../../Test_Defines.h"

NS_BEGIN(Harness)

using namespace Shared;

static void Check(bool condition, const char* label)
{
	if (!condition)
	{
		throw std::runtime_error(label);
	}
}

static void Fill(INVENTORY_ENTRY& msg)
{
	msg.item = "value";
	msg.quantity = 9876543210ULL;
	msg.enhancement = 7;
}

static void Fill(PLAYER_PROFILE& msg)
{
	msg.created = true;
	msg.name = "테스트";
	msg.slotIndex = 7;
	msg.job.emplace() = 7;
	msg.gold = 9876543210ULL;
	msg.sera = 9876543210ULL;
	msg.equipped = "value";
	msg.weapon = "value";
	msg.hair = "value";
	msg.tree = "value";
	Fill(msg.items.emplace_back());
}

static void Fill(SERVER_LIST_ENTRY& msg)
{
	msg.id = "value";
	msg.count = 70555;
}

static void Fill(C2S_HELLO& msg)
{
	msg.protocolVersion = 501;
}

static void Fill(S2C_HELLO& msg)
{
	msg.protocolVersion = 501;
}

static void Fill(C2S_SERVER_LIST& msg)
{
	msg.account = "p3";
}

static void Fill(S2C_SERVER_LIST& msg)
{
	Fill(msg.servers.emplace_back());
}

static void Fill(C2S_SLOT_LIST& msg)
{
	msg.account = "p3";
	msg.server = "value";
}

static void Fill(S2C_SLOT_LIST& msg)
{
	msg.server = "value";
	Fill(msg.slots.emplace_back());
}

static void Fill(C2S_TRIAL& msg)
{
	msg.account = "p3";
	msg.server = "value";
	msg.slot = 7;
	msg.job.emplace() = 7;
}

static void Fill(C2S_LOGIN& msg)
{
	msg.account = "p3";
	msg.server = "value";
	msg.slot = 7;
}

static void Fill(S2C_WELCOME& msg)
{
	msg.token.fill(0x42);
}

static void Fill(C2S_ENTER& msg)
{
	msg.mode = ROOM_MODE::RAID;
}

static void Fill(C2S_RETURN_TOWN& msg)
{
	(void)msg;
}

static void Fill(C2S_NEXT_STAGE& msg)
{
	(void)msg;
}

static void Fill(C2S_VENUS& msg)
{
	msg = {VENUS_ACTION::INVITE, "p2"};
}

static void Fill(C2S_CHANGE_CHANNEL& msg)
{
	msg.channel = 3;
}

static void Fill(C2S_WALK& msg)
{
	msg.x = -14;
	msg.y = -14;
}

static void Fill(C2S_ATTACK& msg)
{
	msg.skill = 7;
}

static void Fill(C2S_PICKUP& msg)
{
	msg.dropId = "value";
}

static void Fill(C2S_PRACTICE_TARGETS& msg)
{
	msg.enabled = true;
}

static void Fill(C2S_PRACTICE_RESET& msg)
{
	(void)msg;
}

static void Fill(C2S_REVIVE& msg)
{
	(void)msg;
}

static void Fill(C2S_CHAT& msg)
{
	// 마지막 한글 한 음절이 정확히 바이트 한도에 걸리도록 만든다.
	msg.text.assign(MAX_CHAT_TEXT_BYTES - 3, 'a');
	msg.text += "한";
}

static void Fill(S2C_CHAT& msg)
{
	msg.sender.assign(MAX_CHAT_SENDER_BYTES, 's');
	msg.text.assign(MAX_CHAT_TEXT_BYTES - 3, 'b');
	msg.text += "글";
	msg.map.assign(MAX_CHAT_MAP_BYTES, 'm');
}

static void Fill(C2S_AUCTION& msg)
{
	msg.action = AUCTION_ACTION::REGISTER;
	msg.requestId.Bytes.fill(0xd1);
	msg.listing = 9876543210ULL;
	msg.item = "anchor";
	msg.price = 50000;
	msg.page = 2;
}

static void Fill(S2C_AUCTION& msg)
{
	msg.page = 3;
	msg.total = 50;

	for (std::uint32_t i = 0; i < AUCTION_PAGE_SIZE; ++i)
	{
		msg.rows.push_back({9876543210ULL + i, "판매자", "anchor", 100 + i, 7, i == 1});
	}
}

static void Fill(C2S_TRADE& msg)
{
	msg = {TRADE_ACTION::OFFER, 9876543210ULL, "교환대상", "lens", 120000, "potion"};
}

static void Fill(S2C_TRADE& msg)
{
	msg = {TRADE_STATE::OPEN, 9876543210ULL, "모험가",
		{"anchor", 70, 2, true, "lens", 0}, {"", 80, 0, false, "iron_anchor", 3},
		"확인 대기", {{"iron_anchor", 1, 3}, {"potion", 10, 0}}};
}

static void Fill(C2S_GIFT& msg)
{
	msg.requestId.Bytes.fill(0xd2);
	msg.target = "수신자";
	msg.item = "pony_c";
}

static void Fill(C2S_CREATE_CHARACTER& msg)
{
	msg.name = "테스트";
}

static void Fill(C2S_BUY& msg)
{
	msg.requestId.Bytes.fill(0xc4);
	msg.item = "value";
}

static void Fill(C2S_ENHANCE& msg)
{
	msg.requestId.Bytes.fill(0xc4);
	msg.item = "value";
}

static void Fill(C2S_EQUIP& msg)
{
	msg.item = "value";
}

static void Fill(C2S_USE_POTION& msg)
{
	msg.requestId.Bytes.fill(0xc4);
}

static void Fill(C2S_SKILL_TREE& msg)
{
	msg.node = "value";
}

static void Fill(S2C_RECEIPT& msg)
{
	msg.requestId.emplace().Bytes.fill(0x5f);
	msg.ok = true;
	msg.message = "테스트";
}

static void Fill(S2C_NOTICE& msg)
{
	msg.message = "테스트";
}

static void Fill(S2C_REJECT& msg)
{
	msg.requestType = 501;
	msg.reasonCode = 501;
	msg.message = "테스트";
}

static void Fill(CELL_POSITION& msg)
{
	msg.x = -14;
	msg.y = -14;
}

static void Fill(STATE_SKILL& msg)
{
	msg.id.emplace() = std::string("효과");
	msg.name = "테스트";
	msg.damage = -14;
	msg.range = 4.25;
	msg.cooldown = 70555;
	msg.iconId = "value";
	msg.effectId = "value";
}

static void Fill(STATE_ACTOR& msg)
{
	msg.id = "value";
	msg.name.emplace() = std::string("효과");
	msg.x = -14;
	msg.y = -14;
	msg.hp = -14;
	msg.maxHp = -14;
	msg.slot.emplace() = 7;
	msg.kind.emplace() = std::string("효과");
	msg.weapon.emplace() = std::string("효과");
	msg.hair.emplace() = std::string("효과");
	msg.facing = -14;
	msg.stepTicks = 70555;
	msg.offsetX = .25;
	msg.offsetY = -.5;
}

static void Fill(STATE_DROP& msg)
{
	msg.id = "value";
	msg.item = "value";
	msg.qty = 70555;
	msg.gold = 9876543210ULL;
	msg.x = -14;
	msg.y = -14;
}

static void Fill(STATE_CAST& msg)
{
	msg.id = "value";
	msg.job = 7;
	msg.facing = -14;
	msg.originX = -14;
	msg.originY = -14;
	msg.skill = 7;
	msg.total = -14;
	msg.left = -14;
	msg.node = "value";
	msg.targetId = "value";
	msg.x = 4.25;
	msg.y = 4.25;
	msg.effectId.emplace() = std::string("효과");
}

static void Fill(STATE_WARNING& msg)
{
	msg.x = -14;
	msg.y = -14;
	msg.radius = 4.25;
	msg.left = -14;
	msg.total = -14;
}

static void Fill(STATE_BOSS_CUE& msg)
{
	msg.x = -14;
	msg.y = -14;
	msg.radius = 4.25;
	msg.patternId = "value";
	msg.sequenceId = "value";
	msg.occurrenceId = "value";
	msg.circleIndex = 70555;
	msg.stage = "value";
	msg.effectId = "value";
	msg.startTick = 9876543210ULL;
	msg.hitTick = 9876543210ULL;
	msg.endTick = 9876543210ULL;
}

static void Fill(S2C_STATE& msg)
{
	msg.stats = Calculate_Stats(Base_Stats(0), 5, 1, 2);
	msg.channel = 2;
	msg.venus = {true, 0, 0, "p1", {"p1", "p2"}, "", false};
	Fill(msg.profile);
	msg.phase = "value";
	msg.trial = true;
	Fill(msg.destination.emplace());
	msg.tick = 9876543210ULL;
	msg.map = "value";
	msg.me = "value";
	msg.job = 7;
	msg.slot = 7;
	msg.level = 501;
	Fill(msg.skills.emplace_back());

	// 이전 게시 형식에서는 기술 아이콘과 이펙트 ID가 생략될 수 있다.
	msg.skills.emplace_back();
	msg.practice = true;
	msg.cooldowns.emplace_back() = 1000;
	msg.recoveryTicks = 70555;
	msg.party = 501;
	Fill(msg.players.emplace_back());
	Fill(msg.enemies.emplace_back());
	Fill(msg.drops.emplace_back());
	Fill(msg.casts.emplace_back());
	msg.clearWeapon = "tide_anchor";
	msg.bossAction.emplace() = std::string("효과");
	Fill(msg.warnings.emplace_back());
	Fill(msg.bossCues.emplace_back());
}

template <class T> static void Roundtrip(PACKET_DIRECTION direction)
{
	T expected{};
	Fill(expected);

	std::vector<std::uint8_t> bytes;
	Check(Write_Packet(expected, bytes), "typed encode");

	const auto limit = direction == PACKET_DIRECTION::CLIENT_TO_SERVER ? MAX_C2S_PACKET_SIZE : MAX_S2C_PACKET_SIZE;
	CPacketStreamParser parser(limit);
	PACKET_VIEW view;

	for (std::size_t i = 0; i < bytes.size(); ++i)
	{
		parser.Append(std::span(bytes).subspan(i, 1));

		const auto status = parser.Try_Pop(view);
		Check(
			status == (i + 1 == bytes.size() ? PARSE_RESULT::PACKET_READY : PARSE_RESULT::NEED_MORE),
			"fragmentation");
	}

	TCP_MESSAGE out;
	Check(Read_Packet(view, direction, out) && std::get<T>(out) == expected, "typed decode");
	Check(
		!Read_Packet(
			view,
			direction == PACKET_DIRECTION::CLIENT_TO_SERVER ? PACKET_DIRECTION::SERVER_TO_CLIENT
															: PACKET_DIRECTION::CLIENT_TO_SERVER,
			out),
		"direction");

	if (!view.Body.empty())
	{
		auto truncated = view;
		truncated.Body = truncated.Body.first(truncated.Body.size() - 1);
		Check(!Read_Packet(truncated, direction, out) && std::get<T>(out) == expected, "truncated body rollback");
	}

	bytes.push_back(0);
	Check(!Read_Packet({T::Type, std::span<const std::uint8_t>(bytes).subspan(8)}, direction, out), "trailing bytes");
}

static void Framing()
{
	CPacketStreamParser parser(MAX_C2S_PACKET_SIZE);
	PACKET_VIEW view;
	const std::vector<std::uint8_t> expected{10, 0, 0, 0, 1, 0, 6, 0, 6, 0};
	std::vector<std::uint8_t> bytes;
	Check(Write_Packet(C2S_HELLO{PROTOCOL_VERSION}, bytes) && bytes == expected, "little-endian golden frame");
	parser.Append(std::span(bytes).first(8));
	Check(parser.Try_Pop(view) == PARSE_RESULT::NEED_MORE, "header only");
	parser.Append(std::span(bytes).subspan(8));
	parser.Append(bytes);
	Check(parser.Try_Pop(view) == PARSE_RESULT::PACKET_READY, "first joined");
	Check(parser.Try_Pop(view) == PARSE_RESULT::PACKET_READY, "second joined");
	Check(parser.Try_Pop(view) == PARSE_RESULT::NEED_MORE, "drained");
	parser.Reset();
	bytes[0] = 1;
	bytes[1] = 4;
	parser.Append(bytes);
	Check(parser.Try_Pop(view) == PARSE_RESULT::INVALID_SIZE, "client limit + 1");
	parser.Reset();
	bytes[0] = 7;
	bytes[1] = 0;
	parser.Append(bytes);
	Check(parser.Try_Pop(view) == PARSE_RESULT::INVALID_SIZE, "undersized header");
	parser.Reset();
	bytes = expected;
	bytes[6] = 3;
	parser.Append(bytes);
	Check(parser.Try_Pop(view) == PARSE_RESULT::VERSION_MISMATCH, "version mismatch");

	const std::array<std::uint8_t, 8> badLarge{1, 0, 1, 0, 60, 0, 6, 0};
	CPacketStreamParser server(MAX_S2C_PACKET_SIZE);
	server.Append(badLarge);
	Check(server.Try_Pop(view) == PARSE_RESULT::INVALID_SIZE, "server limit + 1");

	// 잘못된 UTF-8 및 잘린 문자열은 기존 결과에 어떤 바이트도 반영하지 않는다.
	const std::array<std::uint8_t, 5> badText{3, 0, 0xed, 0xa0, 0x80};
	CPacketReader reader(badText);
	std::string text = "old";
	Check(!reader.Read_String(text, 3) && text == "old" && !reader.Is_Complete(), "UTF-8 surrogate");

	CPacketWriter writer(PACKET_TYPE::S2C_NOTICE);
	writer.Write_String(std::string(70000, 'a'));
	Check(!writer.Finish(MAX_S2C_PACKET_SIZE, bytes) && bytes[6] == 3, "write rollback");
}

static void ChatFields()
{
	// 양쪽 코드가 동시에 같은 순서로 잘못 바뀌면 왕복 비교만으로는 알아낼 수 없다.
	// 요청은 본문 한 개, 응답은 이름·본문·맵 순서라는 전송 규약을 바이트로 고정한다.
	std::vector<std::uint8_t> bytes;
	const std::vector<std::uint8_t> request{11, 0, 0, 0, 35, 0, 6, 0, 1, 0, 'T'};
	const std::vector<std::uint8_t> reply{17, 0, 0, 0, 64, 0, 6, 0, 1, 0, 'S', 1, 0, 'T', 1, 0, 'M'};
	Check(Write_Packet(C2S_CHAT{"T"}, bytes) && bytes == request, "chat request layout");
	Check(Write_Packet(S2C_CHAT{"S", "T", "M"}, bytes) && bytes == reply, "chat reply layout");

	const std::string longText(MAX_CHAT_TEXT_BYTES + 1, 'a');
	const std::string longSender(MAX_CHAT_SENDER_BYTES + 1, 's');
	const std::string longMap(MAX_CHAT_MAP_BYTES + 1, 'm');
	Check(!Write_Packet(C2S_CHAT{longText}, bytes), "chat request length");
	Check(!Write_Packet(S2C_CHAT{longSender, "T", "M"}, bytes), "chat sender length");
	Check(!Write_Packet(S2C_CHAT{"S", longText, "M"}, bytes), "chat reply length");
	Check(!Write_Packet(S2C_CHAT{"S", "T", longMap}, bytes), "chat map length");
	Check(!Write_Packet(C2S_CHAT{"\xed\xa0\x80"}, bytes) && bytes == reply, "chat invalid UTF-8 rollback");

	// 송신기의 필드 한도를 거치지 않은 입력도 수신기에서 거절해야 한다.
	CPacketWriter writer(PACKET_TYPE::C2S_CHAT);
	writer.Write_String(longText);
	Check(writer.Finish(MAX_C2S_PACKET_SIZE, bytes), "chat overlong body fixture");

	const auto body = std::span<const std::uint8_t>(bytes).subspan(sizeof(PACKET_HEADER));
	TCP_MESSAGE result = C2S_CHAT{"old"};
	Check(
		!Read_Packet({PACKET_TYPE::C2S_CHAT, body}, PACKET_DIRECTION::CLIENT_TO_SERVER, result) &&
			std::get<C2S_CHAT>(result).text == "old",
		"chat overlong body rollback");
}

static void Check_BadField(
	PACKET_TYPE type, PACKET_DIRECTION direction, const std::vector<std::uint8_t>& bytes, const char* label)
{
	const auto body = std::span<const std::uint8_t>(bytes).subspan(sizeof(PACKET_HEADER));
	TCP_MESSAGE result = C2S_CHAT{"old"};
	Check(!Read_Packet({type, body}, direction, result) && std::get<C2S_CHAT>(result).text == "old", label);
}

static void MarketFields()
{
	constexpr auto request = PACKET_DIRECTION::CLIENT_TO_SERVER;
	constexpr auto reply = PACKET_DIRECTION::SERVER_TO_CLIENT;
	constexpr auto header = sizeof(PACKET_HEADER);
	std::vector<std::uint8_t> bytes;
	const std::string tooLong(MAX_MARKET_FIELD_BYTES + 1, 'x');
	C2S_AUCTION query{};
	query.page = 2;
	query.filter = AUCTION_FILTER::WEAPON;
	query.search = "닻";
	Check(Write_Packet(query, bytes), "auction search encode");

	TCP_MESSAGE result;
	const auto body = std::span<const std::uint8_t>(bytes).subspan(header);
	Check(
		Read_Packet({query.Type, body}, request, result) && std::get<C2S_AUCTION>(result) == query,
		"auction search decode");

	// 검색 조건은 LIST의 마지막 두 필드다. 다른 동작으로 해석하거나 잘못된 필터를 읽으면 거절한다.
	const auto filter = bytes.size() - query.search.size() - sizeof(std::uint16_t) - 1;
	bytes.at(header) = static_cast<std::uint8_t>(AUCTION_ACTION::BUY);
	Check_BadField(query.Type, request, bytes, "auction unexpected search");
	bytes.at(header) = 0xff;
	Check_BadField(query.Type, request, bytes, "auction bad action");
	bytes.at(header) = static_cast<std::uint8_t>(AUCTION_ACTION::LIST);
	bytes.at(filter) = 0xff;
	Check_BadField(query.Type, request, bytes, "auction bad filter");
	query.filter = static_cast<AUCTION_FILTER>(0xff);
	Check(!Write_Packet(query, bytes), "auction filter range");
	query.filter = AUCTION_FILTER::ALL;
	query.search = tooLong;
	Check(!Write_Packet(query, bytes), "auction search length");
	query.action = AUCTION_ACTION::BUY;
	Check(Write_Packet(query, bytes) && bytes.size() == filter, "auction omits search on buy");
	query.item = tooLong;
	Check(!Write_Packet(query, bytes), "auction item length");

	S2C_AUCTION page{};
	Fill(page);
	Check(Write_Packet(page, bytes), "auction full page");
	bytes.back() = 2;
	Check_BadField(page.Type, reply, bytes, "auction invalid mine flag");
	bytes.back() = 0;
	bytes.at(header + 2 * sizeof(std::uint32_t)) = AUCTION_PAGE_SIZE + 1;
	Check_BadField(page.Type, reply, bytes, "auction read row count");
	page.rows.emplace_back();
	Check(!Write_Packet(page, bytes), "auction write row count");
	page.rows.pop_back();
	page.rows.back().seller = tooLong;
	Check(!Write_Packet(page, bytes), "auction seller length");

	C2S_TRADE trade{};
	Check(Write_Packet(trade, bytes), "trade request");
	bytes.at(header) = 0xff;
	Check_BadField(trade.Type, request, bytes, "trade bad action");
	trade.target = tooLong;
	Check(!Write_Packet(trade, bytes), "trade target length");
	trade.target.clear();
	trade.item2 = tooLong;
	Check(!Write_Packet(trade, bytes), "trade second slot length");

	S2C_TRADE state{};
	state.message.assign(MAX_TRADE_MESSAGE_BYTES, 'a');
	Check(Write_Packet(state, bytes), "trade closed with message");
	bytes.at(header) = 0xff;
	Check_BadField(state.Type, reply, bytes, "trade bad state");
	state.message += "x";
	Check(!Write_Packet(state, bytes), "trade message length");
	Fill(state);
	Check(Write_Packet(state, bytes), "trade inventory");
	bytes.at(header) = static_cast<std::uint8_t>(TRADE_STATE::INCOMING);
	Check_BadField(state.Type, reply, bytes, "inventory requires accepted invitation");
	state.state = TRADE_STATE::CLOSED;
	Check(!Write_Packet(state, bytes), "trade inventory stays private after closing");
	state.state = TRADE_STATE::OPEN;
	state.partnerItems.back().item = tooLong;
	Check(!Write_Packet(state, bytes), "trade inventory item length");
	state.partnerItems.clear();
	state.theirs.item2 = tooLong;
	Check(!Write_Packet(state, bytes), "trade second offer length");
	Check(!Write_Packet(C2S_GIFT{{}, tooLong, "pony_c"}, bytes), "gift target length");
	Check(!Write_Packet(C2S_GIFT{{}, "받는이", tooLong}, bytes), "gift item length");
}

static void DuelFields()
{
	constexpr auto request = PACKET_DIRECTION::CLIENT_TO_SERVER;
	constexpr auto reply = PACKET_DIRECTION::SERVER_TO_CLIENT;
	std::vector<std::uint8_t> bytes;
	TCP_MESSAGE result;
	const std::vector<std::uint8_t> enter{9, 0, 0, 0, 20, 0, 6, 0, 4};
	Check(Write_Packet(C2S_ENTER{ROOM_MODE::DUEL}, bytes) && bytes == enter, "duel enter layout");
	bytes.back() = 5;
	Check_BadField(C2S_ENTER::Type, request, bytes, "duel invalid room mode");
	Check(!Write_Packet(C2S_ENTER{static_cast<ROOM_MODE>(5)}, bytes), "duel invalid room write");

	// v3는 채널 1, 마스크 2, 능력치 82개를 추가한다.
	static_assert(STAT_COUNT == 82);
	constexpr std::size_t common = 85 + 3 + 4 * STAT_COUNT + 1 + 2;
	std::vector<std::uint8_t> empty(common, 0);
	empty[0] = static_cast<uint8_t>(common & 255);
	empty[1] = static_cast<uint8_t>(common >> 8);
	empty[4] = 60;
	empty[6] = 6;
	empty[85] = DEFAULT_CHANNEL;

	S2C_STATE state{};
	Check(Write_Packet(state, bytes) && bytes == empty, "v6 state without duel");

	S2C_STATE Moving;
	Moving.hits.push_back({1, "player", "warden", 40, true, 15, 3, 6, 20});
	Moving.tick = 20;
	static_assert(Pve_CombatValue(40) == 1'600'000 && Pve_CombatValue(100000) == 4'000'000'000LL);
	auto& Actor = Moving.players.emplace_back();
	Actor.x = 3;
	Actor.y = 6;
	Actor.offsetX = .25;
	Actor.offsetY = -.5;

	std::vector<std::uint8_t> position;
	Check(
		Write_Packet(Moving, position) &&
			Read_Packet(
				{Moving.Type, std::span<const uint8_t>(position).subspan(sizeof(PACKET_HEADER))},
				reply,
				result) &&
			std::get<S2C_STATE>(result) == Moving && Actor.World_X() == 3.25 && Actor.World_Y() == 5.5,
		"v4 exact actor feet");
	Actor.offsetX = .5;
	Check(!Write_Packet(Moving, position), "actor offset outside cell");
	bytes[85] = 0;
	Check_BadField(state.Type, reply, bytes, "invalid channel");
	bytes[85] = DEFAULT_CHANNEL;
	bytes[87] = 8;
	Check_BadField(state.Type, reply, bytes, "invalid equipment mask");
	state.duel.emplace();
	Check(!Write_Packet(state, bytes), "duel payload outside arena");
	state.phase = "duel_queue";
	state.map = "dock";

	const auto queuePrefix = common + state.phase.size() + state.map.size();
	Check(Write_Packet(state, bytes) && bytes.size() == queuePrefix + 11, "duel queue layout");
	Check(
		Read_Packet({state.Type, std::span<const std::uint8_t>(bytes).subspan(sizeof(PACKET_HEADER))}, reply, result) &&
			std::get<S2C_STATE>(result) == state,
		"duel queue decode");
	bytes.resize(queuePrefix);
	Check_BadField(state.Type, reply, bytes, "missing duel queue");

	state.phase = "battle";
	state.map = "arena";

	const auto prefix = common + state.phase.size() + state.map.size();
	state.duel.reset();
	Check(!Write_Packet(state, bytes), "missing duel arena write");

	auto& duel = state.duel.emplace();
	duel.frame = 96;
	duel.remaining = 5304;
	duel.fighters = {{"p1", DUEL_REACTION::FREE, 0, 0, 0, 0, 3, 288}, {"p2", DUEL_REACTION::AIR, 4, 36, 27, 81, 0, 0}};
	Check(Write_Packet(state, bytes), "duel arena encode");
	Check(
		Read_Packet({state.Type, std::span<const std::uint8_t>(bytes).subspan(sizeof(PACKET_HEADER))}, reply, result) &&
			std::get<S2C_STATE>(result) == state,
		"duel arena decode");

	// 두 시각(각 4바이트), 인원 수(2바이트), 첫 ID의 길이와 본문을 지난 곳이 첫 반응 값이다.
	const auto count = prefix + 8;
	const auto reaction = count + 2 + 2 + duel.fighters.front().id.size();
	bytes.at(reaction) = 5;
	Check_BadField(state.Type, reply, bytes, "duel reaction range");
	bytes.at(reaction) = 0;
	bytes.at(count) = 3;
	Check_BadField(state.Type, reply, bytes, "duel fighter count");
	bytes.at(count) = 2;
	bytes.back() = 2;
	Check_BadField(state.Type, reply, bytes, "duel invalid forfeit flag");
	bytes.pop_back();
	Check_BadField(state.Type, reply, bytes, "duel truncated result");
	bytes.resize(prefix);
	Check_BadField(state.Type, reply, bytes, "missing duel arena body");
	duel.fighters.push_back({"p3"});
	Check(!Write_Packet(state, bytes), "duel too many fighters");
	duel.fighters.pop_back();
	duel.fighters.back().id = "p1";
	Check(!Write_Packet(state, bytes), "duel duplicate fighter");
	duel.fighters.pop_back();
	duel.forfeit = true;
	state.phase = "win";
	Check(Write_Packet(state, bytes), "duel one fighter encode");
	Check(
		Read_Packet({state.Type, std::span<const std::uint8_t>(bytes).subspan(sizeof(PACKET_HEADER))}, reply, result) &&
			std::get<S2C_STATE>(result) == state,
		"duel one fighter decode");
}

static void ParadoxFields()
{
	constexpr auto request = PACKET_DIRECTION::CLIENT_TO_SERVER;
	constexpr auto reply = PACKET_DIRECTION::SERVER_TO_CLIENT;
	static_assert(PARADOX_PAGE_COUNT == 50 && PARADOX_FLOOR_COUNT == 5 && PARADOX_GATE_COUNT == 250);
	static_assert(PARADOX_TICKS == 4800);
	static_assert(Paradox_Id(1, 5) == 9 && Paradox_Id(2, 5) == 10 && Paradox_Id(50, 5) == 250);
	static_assert(!Paradox_Id(0, 1) && !Paradox_Id(1, 6) && !Paradox_Id(51, 1));
	static_assert(!Paradox_Floor(0) && !Paradox_Page(251) && !Paradox_Template(255));
	static_assert(!Can_EnterParadox(5, PARADOX_PROGRESS{3, false, 0, false}));
	static_assert(Can_EnterParadox(5, PARADOX_PROGRESS{15, true, 0, false}));
	static_assert(Can_EnterParadox(5, 3) && !Can_EnterParadox(6, 3));
	static_assert(Can_EnterParadox(6, 19) && !Can_EnterParadox(7, 19));
	static_assert(Can_EnterParadox(7, 51) && Can_EnterParadox(7, 19 | 64));
	std::vector<std::uint8_t> bytes;
	TCP_MESSAGE result;

	for (unsigned mode = 0; mode <= 255; ++mode)
	{
		const auto value = static_cast<std::uint8_t>(mode);
		const C2S_ENTER enter{static_cast<ROOM_MODE>(value)};
		const std::vector<std::uint8_t> wire{9, 0, 0, 0, 20, 0, 6, 0, value};

		if (mode == 24)
		{
			Check_BadField(C2S_ENTER::Type, request, wire, "missing paradox route gate");
			continue;
		}

		if (mode > 4 && (mode < 15 || mode > 25))
		{
			Check(!Write_Packet(enter, bytes), "reserved room mode encode");
			Check_BadField(C2S_ENTER::Type, request, wire, "reserved room mode decode");
			continue;
		}

		Check(Write_Packet(enter, bytes) && bytes == wire, "v4 room mode layout");
		Check(
			Read_Packet(
				{enter.Type, std::span<const std::uint8_t>(bytes).subspan(sizeof(PACKET_HEADER))},
				request,
				result) &&
				std::get<C2S_ENTER>(result) == enter,
			"v4 room mode decode");
	}

	// 구역마다 층은 반복돼도 실제 입장 번호는 서로 중복되지 않는다.
	std::array<bool, PARADOX_GATE_COUNT + 1> Seen{};

	for (uint8_t iPage = 1; iPage <= PARADOX_PAGE_COUNT; ++iPage)
	{
		for (uint8_t iFloor = 1; iFloor <= PARADOX_FLOOR_COUNT; ++iFloor)
		{
			const auto iGate = Paradox_Id(iPage, iFloor);
			Check(iGate && !Seen[iGate], "unique route gate");
			Seen[iGate] = true;
			Check(Paradox_Floor(iGate) == iFloor && Paradox_Page(iGate) == iPage, "route inverse");
			Check(Paradox_Template(iGate) == Paradox_Id(2, iFloor), "shared floor template");
		}
	}

	for (unsigned i = 0; i <= 255; ++i)
	{
		const auto gate = static_cast<uint8_t>(i);
		const auto enter = Paradox_Enter(gate);
		const std::vector<uint8_t> wire{10, 0, 0, 0, 20, 0, 6, 0, 24, gate};

		if (gate > PARADOX_GATE_COUNT)
		{
			Check(!Write_Packet(enter, bytes), "invalid route request");
			Check_BadField(C2S_ENTER::Type, request, wire, "invalid route decode");
			continue;
		}

		Check(Write_Packet(enter, bytes) && bytes == wire, "route request bytes");
		Check(
			Read_Packet(
				{enter.Type, std::span<const uint8_t>(bytes).subspan(sizeof(PACKET_HEADER))},
				request,
				result) &&
				std::get<C2S_ENTER>(result) == enter,
			"route request decode");
	}

	Check(!Write_Packet(C2S_ENTER{ROOM_MODE::PRACTICE, 3}, bytes), "gate field on non-route request");
	Check(!Write_Packet(C2S_ENTER{ROOM_MODE::HARBOR, 2}, bytes), "harbor cannot skip first boss");

	// 기존 마을 패킷은 확장 없이 그대로 읽는다. 조회 후에만 v4 본문 뒤에 5바이트가 붙는다.
	S2C_STATE state{};
	state.map = "dock";
	state.phase = "town";
	state.party = 1;

	std::vector<std::uint8_t> town;
	Check(Write_Packet(state, town), "v4 town encode");
	state.paradox = PARADOX_STATE{0, 51, 0};
	Check(Write_Packet(state, bytes) && bytes.size() == town.size() + 5, "map extension length");

	auto expected = town;
	expected[0] = static_cast<std::uint8_t>(bytes.size() & 255);
	expected[1] = static_cast<std::uint8_t>(bytes.size() >> 8);
	expected.insert(expected.end(), {0xf1, 0, 51, 0, 0});
	Check(bytes == expected, "v4 town extension layout");
	Check(
		Read_Packet({state.Type, std::span<const std::uint8_t>(bytes).subspan(sizeof(PACKET_HEADER))}, reply, result) &&
			std::get<S2C_STATE>(result) == state,
		"map reply decode");
	Check(
		Read_Packet({state.Type, std::span<const std::uint8_t>(town).subspan(sizeof(PACKET_HEADER))}, reply, result) &&
			!std::get<S2C_STATE>(result).paradox,
		"legacy reply clears extension");
	bytes.back() = 1;
	Check_BadField(state.Type, reply, bytes, "town with timer");

	state.map = "reef";
	state.phase = "battle";
	state.paradox = PARADOX_STATE{8, 51, PARADOX_TICKS};
	Check(Write_Packet(state, bytes), "outer gate encode");

	const auto tag = bytes.size() - 5;
	Check(
		bytes[tag] == 0xf1 && bytes[tag + 1] == 8 && bytes[tag + 2] == 51 && bytes[tag + 3] == 0xc0 &&
			bytes[tag + 4] == 0x12,
		"gate timer little endian");
	Check(
		Read_Packet({state.Type, std::span<const std::uint8_t>(bytes).subspan(sizeof(PACKET_HEADER))}, reply, result) &&
			std::get<S2C_STATE>(result) == state,
		"outer gate decode");

	for (unsigned i = 1; i < 5; ++i)
	{
		auto truncated = bytes;
		truncated.resize(tag + i);
		Check_BadField(state.Type, reply, truncated, "partial paradox extension");
	}

	for (unsigned i = 0; i < 4; ++i)
	{
		constexpr std::uint8_t invalid[]{0xf0, 9, 19, 0xc1};
		auto corrupt = bytes;
		corrupt[tag + i] = invalid[i];
		Check_BadField(state.Type, reply, corrupt, "bad tag, gate, progression or timer");
	}

	bytes.push_back(0);
	Check_BadField(state.Type, reply, bytes, "trailing paradox data");
	state.party = 2;
	Check(!Write_Packet(state, bytes), "paradox party forbidden");
	state.party = 1;
	state.practice = true;
	Check(!Write_Packet(state, bytes), "paradox practice forbidden");

	state.practice = false;
	state.paradox = PARADOX_STATE{250, PARADOX_PROGRESS{255, true, 249, false}, PARADOX_TICKS};
	Check(Write_Packet(state, bytes), "route extension encode");

	const std::vector<uint8_t> suffix{0xf2, 250, 255, 0xc0, 0x12, 1, 249, 0};
	const auto offset = bytes.size() - suffix.size();
	Check(std::equal(suffix.begin(), suffix.end(), bytes.begin() + offset), "route extension layout");
	Check(
		Read_Packet({state.Type, std::span<const uint8_t>(bytes).subspan(sizeof(PACKET_HEADER))}, reply, result) &&
			std::get<S2C_STATE>(result) == state,
		"route extension decode");

	for (size_t i = 1; i < suffix.size(); ++i)
	{
		auto partial = bytes;
		partial.resize(offset + i);
		Check_BadField(state.Type, reply, partial, "partial route extension");
	}

	for (size_t i = 0; i < suffix.size(); ++i)
	{
		constexpr uint8_t invalid[]{0xf1, 251, 127, 0xc1, 0x13, 2, 248, 2};
		auto bad = bytes;
		bad[offset + i] = invalid[i];
		Check_BadField(state.Type, reply, bad, "invalid route extension");
	}

	state.paradox->cleared.last = 251;
	Check(!Write_Packet(state, bytes), "reject progression past route end");
	state.paradox->cleared = PARADOX_PROGRESS{255, false, 249, false};
	Check(!Write_Packet(state, bytes), "new save cannot skip first area fifth");

	// 연속 진도를 건드리지 않고 먼 층을 선택한다. 완료 비트는 전투 승리 후에만 붙는다.
	state.paradox->cleared = {};
	Check(Paradox_EntryCost(0, {}) == 0 && Paradox_EntryCost(250, {}) == 1, "map and entry costs");
	Check(Write_Packet(state, bytes) && bytes[bytes.size() - 40] == 0xf3, "skipped gate before victory");
	auto& Cleared = state.paradox->cleared;
	Cleared.individual.back() = 2;
	Check(Paradox_EntryCost(250, Cleared) == 0 && Paradox_EntryCost(249, Cleared) == 1, "only the beaten gate is free");
	Check(Write_Packet(state, bytes) && bytes.back() == 2, "individual gate encode");
	Check(
		Read_Packet({state.Type, std::span<const uint8_t>(bytes).subspan(sizeof(PACKET_HEADER))}, reply, result) &&
			std::get<S2C_STATE>(result) == state,
		"individual gate decode");
	bytes.back() = 4;
	Check_BadField(state.Type, reply, bytes, "individual gate past 250");
	bytes.pop_back();
	Check_BadField(state.Type, reply, bytes, "partial individual progress");
	Cleared.individual.front() = 1;
	Check(!Write_Packet(state, bytes), "first gate belongs to normal progress");
}

static void Datagram()
{
	DATAGRAM_MOVE move{};
	move.Token.fill(0x42);
	move.iDirX = -1;
	move.iDirY = 1;
	move.iSequence = 0xaabbccddu;

	std::vector<std::uint8_t> bytes;
	Check(Write_Datagram(move, bytes) && bytes.size() == 24 && bytes[18] == 0xdd && bytes[22] == 255, "UDP golden");

	DATAGRAM_MOVE out{};
	Check(
		Read_Datagram(bytes, out) && out.Token == move.Token && out.iSequence == move.iSequence && out.iDirX == -1 &&
			out.iDirY == 1,
		"UDP move");
	bytes[22] = 2;
	Check(!Read_Datagram(bytes, out) && out.iDirX == -1, "UDP direction range");

	DATAGRAM_MOVE_ACK ack{123456};
	Check(Write_Datagram(ack, bytes) && bytes.size() == 6, "UDP ack write");

	DATAGRAM_MOVE_ACK decoded{};
	Check(Read_Datagram(bytes, decoded) && decoded.iSequence == ack.iSequence, "UDP ack read");
	bytes.push_back(0);
	Check(!Read_Datagram(bytes, decoded), "UDP trailing bytes");
}

int Run_Protocol()
{
	Framing();
	Roundtrip<C2S_HELLO>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<S2C_HELLO>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<C2S_SERVER_LIST>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<S2C_SERVER_LIST>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<C2S_SLOT_LIST>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<S2C_SLOT_LIST>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<C2S_TRIAL>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_LOGIN>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<S2C_WELCOME>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<C2S_ENTER>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_RETURN_TOWN>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_NEXT_STAGE>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_WALK>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_CHANGE_CHANNEL>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_VENUS>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_ATTACK>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_PICKUP>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_PRACTICE_TARGETS>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_PRACTICE_RESET>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_REVIVE>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_CHAT>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_AUCTION>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_TRADE>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_GIFT>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_CREATE_CHARACTER>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_BUY>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_ENHANCE>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_EQUIP>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_USE_POTION>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<C2S_SKILL_TREE>(PACKET_DIRECTION::CLIENT_TO_SERVER);
	Roundtrip<S2C_RECEIPT>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<S2C_NOTICE>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<S2C_REJECT>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<S2C_STATE>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<S2C_CHAT>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<S2C_AUCTION>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	Roundtrip<S2C_TRADE>(PACKET_DIRECTION::SERVER_TO_CLIENT);
	ChatFields();
	MarketFields();
	DuelFields();
	ParadoxFields();
	Datagram();
	std::printf(
		"protocol OK: %zu TCP types, two UDP types, fragmented and coalesced frames, limits, version and UTF-8\n",
		std::variant_size_v<TCP_MESSAGE>);

	return 0;
}

NS_END
