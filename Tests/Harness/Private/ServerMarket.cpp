#include "ServerData.h"
#include "TradeFee.h"
#include "Replication.h"

#include "../../Test_Defines.h"

NS_BEGIN(Harness)

// 접속을 교체할 때 조회 결과 두 개가 모두 비워지는지 확인한다.
// 제안 번호가 같은 확인 응답도 클라이언트에는 새 소식이므로 수신 횟수는 매번 증가해야 한다.
static void Check_MarketReplication()
{
	Client::CReplication Replication;
	TCP_MESSAGE Packet = S2C_AUCTION{0, 1, {{42, "판매자", "anchor", 50, 1, false}}};
	CHECK(Replication.Apply(Packet));
	CHECK(Replication.Get_AuctionRevision() == 1 && Replication.Get_Auction()->rows.at(0).listing == 42);

	S2C_TRADE Trade{TRADE_STATE::OPEN, 9, "상대방"};
	Packet = Trade;
	CHECK(Replication.Apply(Packet));
	Trade.mine.confirmed = true;
	Packet = Trade;
	CHECK(Replication.Apply(Packet));
	CHECK(Replication.Get_TradeRevision() == 2 && Replication.Get_Trade() == Trade);
	Trade.state = TRADE_STATE::CLOSED;
	Trade.message = "취소";
	Packet = Trade;
	CHECK(Replication.Apply(Packet));
	CHECK(Replication.Get_TradeRevision() == 3 && Replication.Get_Trade() == Trade);
	Replication.Reset();
	CHECK(!Replication.Get_Trade() && Replication.Get_TradeRevision() == 4);
	CHECK(!Replication.Get_Auction() && Replication.Get_AuctionRevision() == 2);
}

// 영수증 다음 상태가 해당 캐릭터의 실제 잔액과 수량이다. 실패하면 요청 전 값과 같아야 한다.
// 성공한 경매 요청의 후속 목록은 각 호출자가 읽어 매물의 등록·삭제를 따로 검증한다.
template <class T> static S2C_RECEIPT Order(CPeer& Player, const T& Request, bool bSuccess = true)
{
	const auto Before = Player.latest.profile;
	const auto Receipt = Player.Request<S2C_RECEIPT>(Request);
	CHECK(Receipt.requestId == Request.requestId && Receipt.ok == bSuccess);
	Player.Expect<S2C_STATE>();

	if (!bSuccess)
	{
		CHECK(Player.latest.profile == Before);
	}

	return Receipt;
}

static S2C_AUCTION List(
	CPeer& Player,
	AUCTION_FILTER Filter = AUCTION_FILTER::ALL,
	const std::string& strSearch = {},
	std::uint32_t iPage = 0)
{
	C2S_AUCTION Query{};
	Query.page = iPage;
	Query.filter = Filter;
	Query.search = strSearch;

	return Player.Request<S2C_AUCTION>(Query);
}

static void Check_Stack(
	const CPeer& Player, const std::string& strItem, std::uint64_t iQuantity, std::uint8_t iEnhancement)
{
	for (const auto& Entry : Player.latest.profile.items)
	{
		if (Entry.item == strItem)
		{
			CHECK(Entry.quantity == iQuantity && Entry.enhancement == iEnhancement);

			return;
		}
	}

	throw std::runtime_error("가방에 검증할 항목이 없습니다. " + strItem);
}

// 생성 시 지급된 훈련용 앵커 한 개를 거래에 쓴다. 장착한 채로는 같은 ID의 여분도 내놓을 수 없다.
static void Prepare_AnchorSale(CPeer& Player, unsigned iRequest)
{
	CHECK(Player.latest.profile.weapon == "anchor");
	Check_Stack(Player, "anchor", 1, 0);
	Order(Player, C2S_BUY{RequestId(iRequest), "odyssey"});
	CHECK(Player.Request(C2S_EQUIP{"odyssey"}).profile.weapon == "odyssey");
	Check_Stack(Player, "anchor", 1, 0);
}

static std::uint64_t Check_Registration(const fs::path& Exe, const fs::path& File, const fs::path& DB)
{
	CServer Server(Exe, File, DB);
	CPeer Seller(Server), Buyer(Server), OtherJob(Server), OtherRealm(Server);
	Seller.Denied(C2S_AUCTION{});
	Seller.Denied(C2S_TRADE{TRADE_ACTION::INVITE, 0, "판매자"});
	Seller.Denied(C2S_GIFT{RequestId(1), "판매자", "pony_c"});
	Seller.Create("p1", 0, 0, "판매자");
	Buyer.Create("p2", 0, 0, "구매자");
	OtherJob.Create("p3", 0, 1, "다른직업");
	OtherRealm.Create("p4", 0, 0, "외지인", "bakal");
	Seller.Sync();
	Buyer.Sync();
	OtherJob.Sync();

	Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(19), 0, "anchor", 137}, false);
	Prepare_AnchorSale(Seller, 1);
	Order(Seller, C2S_BUY{RequestId(2), "anchor"});
	Order(Seller, C2S_ENHANCE{RequestId(3), "anchor"});
	Check_Stack(Seller, "anchor", 2, 1);
	Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, {}, 0, "anchor", 100}, false);
	Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(4), 0, "anchor", 0}, false);
	Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(16), 0, "anchor", 100000001}, false);

	// 같은 요청을 재전송해도 보관되는 수량은 하나다. 등록 중에는 남은 무기의 등급을 바꿀 수 없다.
	const C2S_AUCTION Register{AUCTION_ACTION::REGISTER, RequestId(5), 0, "anchor", 137};
	const auto Registered = Order(Seller, Register);
	const auto First = Seller.Expect<S2C_AUCTION>();
	CHECK(First.total == 1 && First.rows.size() == 1 && First.rows.front().mine);
	CHECK(First.rows.front().enhancement == 0);
	CHECK(Order(Seller, Register) == Registered);
	CHECK(Seller.Expect<S2C_AUCTION>() == First);
	Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, Register.requestId, 0, "anchor", 138}, false);
	Check_Stack(Seller, "anchor", 1, 1);
	Order(Seller, C2S_ENHANCE{RequestId(6), "anchor"}, false);

	const auto iFirst = First.rows.front().listing;
	CHECK(iFirst != 0);
	CHECK(List(Seller, AUCTION_FILTER::MINE) == First);
	CHECK(List(Buyer, AUCTION_FILTER::MINE).total == 0);
	CHECK(List(Buyer, AUCTION_FILTER::WEAPON, "훈련용").total == 1);
	CHECK(List(Buyer, AUCTION_FILTER::WEAPON, "없는물건").total == 0);
	CHECK(List(Buyer, AUCTION_FILTER::ACCESSORY).total == 0);
	CHECK(List(OtherRealm).total == 0);
	Order(OtherRealm, C2S_AUCTION{AUCTION_ACTION::BUY, RequestId(7), iFirst}, false);
	Order(OtherJob, C2S_AUCTION{AUCTION_ACTION::BUY, RequestId(8), iFirst}, false);
	Order(Seller, C2S_AUCTION{AUCTION_ACTION::BUY, RequestId(9), iFirst}, false);
	Order(Buyer, C2S_AUCTION{AUCTION_ACTION::CANCEL, RequestId(10), iFirst}, false);

	const C2S_AUCTION Cancel{AUCTION_ACTION::CANCEL, RequestId(11), iFirst};
	const auto Cancelled = Order(Seller, Cancel);
	CHECK(Seller.Expect<S2C_AUCTION>().total == 0);
	CHECK(Order(Seller, Cancel) == Cancelled);
	CHECK(Seller.Expect<S2C_AUCTION>().total == 0);
	Check_Stack(Seller, "anchor", 2, 1);

	// 두 개를 모두 등록하면 기본 한 개와 강화 한 개여야 한다. 기본만 돌려받고 강화품은 판매 중으로 둔다.
	Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(12), 0, "anchor", 137});

	const auto Plain = Seller.Expect<S2C_AUCTION>().rows.at(0);
	CHECK(Plain.enhancement == 0 && Plain.listing != iFirst);
	Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(17), 0, "anchor", 137});

	const auto Both = Seller.Expect<S2C_AUCTION>();
	CHECK(Both.rows.size() == 2 && Both.rows.front().enhancement == 1 && Both.rows.back() == Plain);
	CHECK(Count(Seller.latest.profile, "anchor") == 0);
	Order(Seller, C2S_AUCTION{AUCTION_ACTION::CANCEL, RequestId(18), Plain.listing});

	const auto iListing = Seller.Expect<S2C_AUCTION>().rows.at(0).listing;
	CHECK(iListing == Both.rows.front().listing);
	Check_Stack(Seller, "anchor", 1, 0);
	Order(Buyer, C2S_AUCTION{AUCTION_ACTION::BUY, RequestId(13), iFirst}, false);
	Server.Stop();

	return iListing;
}

static void Check_OfflineSale(const fs::path& Exe, const fs::path& File)
{
	CTempDirectory Dir;
	const auto DB = Dir.path / "auction.sqlite";
	const auto iListing = Check_Registration(Exe, File, DB);
	CDatabase Saved(DB);
	const auto iBefore = Saved.Number("SELECT gold FROM character WHERE owner='p1/0'");
	const C2S_AUCTION Purchase{AUCTION_ACTION::BUY, RequestId(14), iListing};
	S2C_RECEIPT Receipt;

	{
		CServer Server(Exe, File, DB);
		CPeer Buyer(Server);
		Buyer.Login("p2");

		const AUCTION_ROW Expected{iListing, "판매자", "anchor", 137, 1, false};
		CHECK(List(Buyer).rows.at(0) == Expected);

		// 매물 삭제와 결제 중 가방 쓰기가 실패하면 정산·수량·영수증이 모두 돌아와야 한다.
		Saved.Exec("CREATE TRIGGER deny_sale BEFORE INSERT ON bag BEGIN SELECT RAISE(ABORT,'fixture'); END;");
		Order(Buyer, Purchase, false);
		CHECK(Saved.Number("SELECT gold FROM character WHERE owner='p1/0'") == iBefore);
		CHECK(Saved.Number("SELECT gold FROM character WHERE owner='p2/0'") == 500);
		CHECK(List(Buyer).rows.at(0) == Expected);
		Saved.Exec("DROP TRIGGER deny_sale");
		Receipt = Order(Buyer, Purchase);
		CHECK(Buyer.Expect<S2C_AUCTION>().total == 0 && Buyer.latest.profile.gold == 500 - 137);
		Check_Stack(Buyer, "anchor", 2, 1);
		CHECK(Buyer.latest.profile.weapon == "anchor");
		Server.Stop();
	}

	// 구매자는 서버를 재시작한 뒤 같은 번호로 응답을 재요청한다. 수수료의 소수 부분은 버린다.
	CServer Server(Exe, File, DB);
	CPeer Buyer(Server), Seller(Server);
	Buyer.Login("p2");

	const auto Paid = Buyer.latest.profile;
	CHECK(Order(Buyer, Purchase) == Receipt && Buyer.latest.profile == Paid);
	CHECK(Buyer.Expect<S2C_AUCTION>().total == 0);
	Order(Buyer, C2S_AUCTION{AUCTION_ACTION::BUY, RequestId(15), iListing}, false);

	const auto iRate = Catalog(File).at("market").at("feePercent").get<int>();
	const auto iNet = 137 - 137 * iRate / 100;
	CHECK(Seller.Login().profile.gold == static_cast<std::uint64_t>(iBefore + iNet));
	Check_Stack(Seller, "anchor", 1, 0);
	Server.Stop();
}

static void Check_AuctionPages(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer Seller(Server), Buyer(Server);
	Seller.Create();
	Buyer.Create("p2");
	Seller.Sync();

	// 한 페이지를 넘기는 동안 전체 수와 실제 수신 행 수를 별도로 확인한다.
	for (std::uint32_t i = 0; i < AUCTION_PAGE_SIZE; ++i)
	{
		Order(Seller, C2S_BUY{RequestId(1 + i), "potion"});
		Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(20 + i), 0, "potion", 100 + i});
		CHECK(Seller.Expect<S2C_AUCTION>().total == i + 1);
	}

	Order(Seller, C2S_BUY{RequestId(40), "lens"});
	Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(41), 0, "lens", 501});
	CHECK(Seller.Expect<S2C_AUCTION>().total == AUCTION_PAGE_SIZE + 1);

	const auto First = List(Buyer);
	const auto Last = List(Buyer, AUCTION_FILTER::ALL, {}, 1);
	CHECK(First.page == 0 && First.rows.size() == AUCTION_PAGE_SIZE);
	CHECK(Last.page == 1 && Last.rows.size() == 1 && Last.total == First.total);

	for (const auto& Row : First.rows)
	{
		CHECK(Row.listing != Last.rows.front().listing);
	}

	const auto Lens = List(Buyer, AUCTION_FILTER::ACCESSORY);
	CHECK(Lens.total == 1 && Lens.rows.at(0).item == "lens");
	Order(Buyer, C2S_AUCTION{AUCTION_ACTION::BUY, RequestId(42), Lens.rows.front().listing}, false);

	const auto Potions = List(Buyer, AUCTION_FILTER::POTION);
	CHECK(Potions.total == AUCTION_PAGE_SIZE);

	const auto& Row = Potions.rows.at(0);
	const auto iBefore = Seller.latest.profile.gold;
	Order(Buyer, C2S_AUCTION{AUCTION_ACTION::BUY, RequestId(43), Row.listing});
	CHECK(Buyer.Expect<S2C_AUCTION>().total == AUCTION_PAGE_SIZE);
	CHECK(Seller.Expect<S2C_STATE>().profile.gold > iBefore);
	Check_Stack(Buyer, "potion", 11, 0);

	// 매물이 8개 남았다. 10개까지 등록한 뒤 거절된 11번째 물약은 판매자의 가방에 남아야 한다.
	for (std::uint32_t i = 0; i < 3; ++i)
	{
		Order(Seller, C2S_BUY{RequestId(50 + i), "potion"});
	}

	for (std::uint32_t i = 0; i < 2; ++i)
	{
		Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(60 + i), 0, "potion", 1});
		CHECK(Seller.Expect<S2C_AUCTION>().total == 9 + i);
	}

	Order(Seller, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(62), 0, "potion", 1}, false);
	Check_Stack(Seller, "potion", 11, 0);
	Server.Stop();
}

// 같은 요청으로 받은 두 패킷이 동일한 제안을 각자의 관점에서 표시하는지 비교한다.
static S2C_TRADE Trade(CPeer& Sender, CPeer& Partner, const C2S_TRADE& Request, TRADE_STATE State)
{
	const auto Mine = Sender.Request<S2C_TRADE>(Request);
	const auto Theirs = Partner.Expect<S2C_TRADE>();
	const auto OtherState = State == TRADE_STATE::OUTGOING ? TRADE_STATE::INCOMING : State;
	CHECK(Mine.state == State && Theirs.state == OtherState);
	CHECK(Mine.revision == Theirs.revision && Mine.revision != 0);
	CHECK(Mine.partner == Partner.latest.profile.name && Theirs.partner == Sender.latest.profile.name);
	CHECK(Mine.mine == Theirs.theirs && Mine.theirs == Theirs.mine);
	if (State != TRADE_STATE::OPEN)
	{
		CHECK(Mine.partnerItems.empty() && Theirs.partnerItems.empty());
	}

	return Mine;
}

static std::uint64_t Open_Trade(CPeer& First, CPeer& Second)
{
	const C2S_TRADE Invite{TRADE_ACTION::INVITE, 0, Second.latest.profile.name};
	const auto Waiting = Trade(First, Second, Invite, TRADE_STATE::OUTGOING);
	First.Denied(Invite);

	const auto Open = Trade(Second, First, {TRADE_ACTION::ACCEPT, Waiting.revision}, TRADE_STATE::OPEN);
	CHECK(Open.revision > Waiting.revision);

	return Open.revision;
}

static void Check_TradeExchange(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer First(Server), Second(Server), OtherJob(Server);
	First.Create();
	Second.Create("p2");
	OtherJob.Create("p3", 0, 1);
	First.Sync();
	Second.Sync();
	Prepare_AnchorSale(First, 1);
	Order(First, C2S_BUY{RequestId(2), "anchor"});
	Order(First, C2S_ENHANCE{RequestId(3), "anchor"});
	Order(First, C2S_BUY{RequestId(4), "lens"});
	CHECK(First.Request(C2S_EQUIP{"lens"}).profile.equipped == "lens");
	Order(First, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(5), 0, "lens", 1}, false);
	Order(Second, C2S_BUY{RequestId(6), "potion"});

	const auto iFirstGold = First.latest.profile.gold;
	const auto iSecondGold = Second.latest.profile.gold;

	// 직업, 장착 여부와 지급할 골드를 제안 시점에 검사한다. 거절된 제안은 번호도 바꾸지 않는다.
	const auto iOther = Open_Trade(First, OtherJob);
	First.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iOther, {}, "anchor"});
	First.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iOther, {}, "potion", 0, "anchor"});
	Trade(OtherJob, First, {TRADE_ACTION::CANCEL, iOther}, TRADE_STATE::CLOSED);

	const auto iOpen = Open_Trade(First, Second);
	First.Denied(C2S_TRADE{TRADE_ACTION::CONFIRM, iOpen});
	First.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iOpen, {}, "lens"});
	First.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iOpen, {}, "potion", 0, "lens"});
	First.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iOpen, {}, "", 501});
	Order(First, C2S_BUY{RequestId(7), "potion"}, false);
	Order(First, C2S_ENHANCE{RequestId(10), "anchor"}, false);
	First.Denied(C2S_EQUIP{"anchor"});
	Order(First, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(8), 0, "anchor", 20}, false);

	const auto Left = Trade(First, Second, {TRADE_ACTION::OFFER, iOpen, {}, "anchor", 10}, TRADE_STATE::OPEN);
	CHECK(Left.revision > iOpen && Left.mine.item == "anchor" && Left.mine.enhancement == 0);

	const auto Confirm = Trade(First, Second, {TRADE_ACTION::CONFIRM, Left.revision}, TRADE_STATE::OPEN);
	CHECK(Confirm.revision == Left.revision && Confirm.mine.confirmed && !Confirm.theirs.confirmed);
	First.Denied(C2S_TRADE{TRADE_ACTION::CONFIRM, Confirm.revision});

	// 한쪽이 이미 확인했더라도 상대가 제안을 수정하면 양쪽 모두 다시 확인해야 한다.
	const auto Right =
		Trade(Second, First, {TRADE_ACTION::OFFER, Confirm.revision, {}, "potion", 40}, TRADE_STATE::OPEN);

	CHECK(Right.revision > Confirm.revision && !Right.mine.confirmed && !Right.theirs.confirmed);
	CHECK(Right.mine.item == "potion" && Right.mine.gold == 40 && Right.theirs == Left.mine);
	First.Denied(C2S_TRADE{TRADE_ACTION::CONFIRM, Confirm.revision});

	const C2S_TRADE Finish{TRADE_ACTION::CONFIRM, Right.revision};
	Trade(First, Second, Finish, TRADE_STATE::OPEN);
	Trade(Second, First, Finish, TRADE_STATE::CLOSED);
	CHECK(First.Expect<S2C_STATE>().profile.gold == iFirstGold + 30);
	CHECK(Second.Expect<S2C_STATE>().profile.gold == iSecondGold - 30);
	Check_Stack(First, "anchor", 1, 1);
	Check_Stack(First, "potion", 11, 0);
	Check_Stack(Second, "anchor", 2, 0);
	CHECK(Count(Second.latest.profile, "potion") == 10);
	Second.Denied(Finish);

	// 완료된 거래의 재요청과 이전 제안 번호가 다음 거래를 확정 또는 취소하지 못하게 한다.
	const auto iNew = Open_Trade(First, Second);
	CHECK(iNew > Right.revision);
	Second.Denied(Finish);
	First.Denied(C2S_TRADE{TRADE_ACTION::CANCEL, Right.revision});
	Trade(Second, First, {TRADE_ACTION::CANCEL, iNew}, TRADE_STATE::CLOSED);
	Order(First, C2S_ENHANCE{RequestId(9), "anchor"});
	Order(Second, C2S_ENHANCE{RequestId(11), "anchor"});
	Check_Stack(First, "anchor", 1, 2);
	Check_Stack(Second, "anchor", 2, 1);

	const auto iLevels = Open_Trade(First, Second);
	First.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iLevels, {}, "anchor"});
	Trade(First, Second, {TRADE_ACTION::CANCEL, iLevels}, TRADE_STATE::CLOSED);
	Server.Stop();
}

static void Check_TwoSlotTrade(const fs::path& Exe, const fs::path& File)
{
	CTempDirectory Dir;
	const auto DB = Dir.path / "two-slots.sqlite";
	{
		CServer Server(Exe, File, DB);
		CPeer First(Server), Second(Server);
		First.Create();
		Second.Create("p2");
		First.Sync();
		Prepare_AnchorSale(First, 1);
		Order(First, C2S_BUY{RequestId(2), "anchor"});
		Order(First, C2S_ENHANCE{RequestId(3), "anchor"});
		Order(Second, C2S_BUY{RequestId(4), "lens"});

		// 같은 캐릭터가 두 개를 제안하면 기본품이 먼저 빠지고 마지막 하나만 강화품이다.
		const auto iOpen = Open_Trade(First, Second);
		Second.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iOpen, {}, "lens", 0, "lens"});
		const auto A = Trade(First, Second, {TRADE_ACTION::OFFER, iOpen, {}, "anchor", 0, "anchor"}, TRADE_STATE::OPEN);
		CHECK(A.mine.enhancement == 0 && A.mine.enhancement2 == 1);
		const std::vector<INVENTORY_ENTRY> PublicSecond{{"lens", 1, 0}, {"potion", 10, 0}};
		CHECK(A.partnerItems == PublicSecond);
		const auto Pending = Trade(First, Second, {TRADE_ACTION::CONFIRM, A.revision}, TRADE_STATE::OPEN);
		CHECK(Pending.mine.confirmed);
		const auto B = Trade(Second, First, {TRADE_ACTION::OFFER, A.revision, {}, "potion", 0, "lens"}, TRADE_STATE::OPEN);
		const std::vector<INVENTORY_ENTRY> PublicFirst{{"anchor", 2, 1}, {"potion", 10, 0}};
		CHECK(B.partnerItems == PublicFirst && B.theirs == A.mine && !B.mine.confirmed && !B.theirs.confirmed);
		First.Denied(C2S_TRADE{TRADE_ACTION::CONFIRM, A.revision});

		const C2S_TRADE Finish{TRADE_ACTION::CONFIRM, B.revision};
		Trade(Second, First, Finish, TRADE_STATE::OPEN);
		Trade(First, Second, Finish, TRADE_STATE::CLOSED);
		CHECK(Count(First.Expect<S2C_STATE>().profile, "anchor") == 0);
		CHECK(Count(Second.Expect<S2C_STATE>().profile, "lens") == 0);
		Check_Stack(First, "lens", 1, 0);
		Check_Stack(First, "potion", 11, 0);
		Check_Stack(Second, "anchor", 3, 1);
		Check_Stack(Second, "potion", 9, 0);
		Second.Denied(Finish);

		// 첫 칸을 취소해 두 번째만 남긴 제안도 유효하다.
		const auto iNew = Open_Trade(First, Second);
		const auto Last = Trade(First, Second, {TRADE_ACTION::OFFER, iNew, {}, {}, 0, "lens"}, TRADE_STATE::OPEN);
		Trade(First, Second, {TRADE_ACTION::CONFIRM, Last.revision}, TRADE_STATE::OPEN);
		Trade(Second, First, {TRADE_ACTION::CONFIRM, Last.revision}, TRADE_STATE::CLOSED);
		CHECK(Count(First.Expect<S2C_STATE>().profile, "lens") == 0);
		CHECK(Count(Second.Expect<S2C_STATE>().profile, "lens") == 1);
		Server.Stop();
	}

	CServer Server(Exe, File, DB);
	CPeer First(Server), Second(Server);
	CHECK(Count(First.Login().profile, "potion") == 11);
	CHECK(Count(Second.Login("p2").profile, "lens") == 1);
	Check_Stack(Second, "anchor", 3, 1);
	Check_Stack(Second, "potion", 9, 0);
	Server.Stop();
}

static void Check_TradeLobby(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer First(Server), Second(Server);
	First.Create();
	Second.Create("p2");
	First.Sync();
	const C2S_TRADE Ask{TRADE_ACTION::INVITE, 0, Second.latest.profile.name};

	// 같은 채널이어도 보통 마을, 항구, 베누스는 다른 방이다. 같은 갑판으로 모일 때만 교환한다.
	CHECK(First.Request(C2S_VENUS{VENUS_ACTION::HARBOR_TRAVEL}).venus.harborLobby);
	Second.Sync();
	First.Denied(Ask);
	CHECK(Second.Request(C2S_VENUS{VENUS_ACTION::TRAVEL}).venus.lobby);
	First.Denied(Ask);
	Second.Request(C2S_VENUS{VENUS_ACTION::RETURN});
	CHECK(Second.Request(C2S_CHANGE_CHANNEL{8}).channel == 8);
	CHECK(Second.Request(C2S_VENUS{VENUS_ACTION::HARBOR_TRAVEL}).venus.harborLobby);
	First.Denied(Ask);
	CHECK(Second.Request(C2S_CHANGE_CHANNEL{7}).venus.harborLobby);
	First.Sync();
	Second.Sync();
	const auto iOpen = Open_Trade(First, Second);
	First.Denied(C2S_CHANGE_CHANNEL{8});
	Trade(Second, First, {TRADE_ACTION::CANCEL, iOpen}, TRADE_STATE::CLOSED);
	Server.Stop();
}

static void Check_EnhancedTransfer(const fs::path& Exe, const fs::path& File)
{
	CServer Server(Exe, File);
	CPeer First(Server), Second(Server);
	First.Create();
	Second.Create("p2");
	First.Sync();

	for (auto* pPlayer : {&First, &Second})
	{
		Prepare_AnchorSale(*pPlayer, 1);
		Order(*pPlayer, C2S_ENHANCE{RequestId(2), "anchor"});
	}

	// 등급이 같은 +1끼리도 두 개를 한 행에 저장하면 안 된다. 판매 중인 +1도 내 소유로 계산한다.
	const auto iOpen = Open_Trade(First, Second);
	First.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iOpen, {}, "anchor"});
	Trade(First, Second, {TRADE_ACTION::CANCEL, iOpen}, TRADE_STATE::CLOSED);
	Order(First, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(3), 0, "anchor", 50});

	const auto Row = First.Expect<S2C_AUCTION>().rows.at(0);
	CHECK(Row.enhancement == 1);
	Order(Second, C2S_AUCTION{AUCTION_ACTION::BUY, RequestId(4), Row.listing}, false);

	const auto iListed = Open_Trade(First, Second);
	Second.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iListed, {}, "anchor"});
	Trade(First, Second, {TRADE_ACTION::CANCEL, iListed}, TRADE_STATE::CLOSED);

	// 강화품이 경매에 있는 사이 기본품이 새로 들어와도 취소하면 +1 하나와 기본 하나가 된다.
	Order(First, C2S_BUY{RequestId(5), "anchor"});
	Check_Stack(First, "anchor", 1, 0);
	Order(First, C2S_ENHANCE{RequestId(6), "anchor"}, false);
	Order(First, C2S_AUCTION{AUCTION_ACTION::CANCEL, RequestId(7), Row.listing});
	CHECK(First.Expect<S2C_AUCTION>().total == 0);
	Check_Stack(First, "anchor", 2, 1);

	const auto iPlain = Open_Trade(First, Second);
	const auto Plain = Trade(First, Second, {TRADE_ACTION::OFFER, iPlain, {}, "anchor"}, TRADE_STATE::OPEN);
	CHECK(Plain.mine.enhancement == 0);
	Trade(First, Second, {TRADE_ACTION::CONFIRM, Plain.revision}, TRADE_STATE::OPEN);
	Trade(Second, First, {TRADE_ACTION::CONFIRM, Plain.revision}, TRADE_STATE::CLOSED);
	First.Expect<S2C_STATE>();
	Second.Expect<S2C_STATE>();
	Check_Stack(First, "anchor", 1, 1);
	Check_Stack(Second, "anchor", 2, 1);

	// 다른 품목으로 마지막 강화품 한 개를 넘긴다. 상대의 같은 기본 장비는 그대로 남는다.
	Order(First, C2S_BUY{RequestId(8), "iron_anchor"});
	Order(First, C2S_ENHANCE{RequestId(9), "iron_anchor"});
	Order(Second, C2S_BUY{RequestId(10), "iron_anchor"});

	const auto iLast = Open_Trade(First, Second);
	const auto Last = Trade(First, Second, {TRADE_ACTION::OFFER, iLast, {}, "iron_anchor"}, TRADE_STATE::OPEN);
	CHECK(Last.mine.enhancement == 1);
	Trade(First, Second, {TRADE_ACTION::CONFIRM, Last.revision}, TRADE_STATE::OPEN);
	Trade(Second, First, {TRADE_ACTION::CONFIRM, Last.revision}, TRADE_STATE::CLOSED);
	CHECK(Count(First.Expect<S2C_STATE>().profile, "iron_anchor") == 0);
	Second.Expect<S2C_STATE>();
	Check_Stack(Second, "iron_anchor", 2, 1);
	Server.Stop();
}

static void Check_TradeLifetime(const fs::path& Exe, json Data)
{
	CTempDirectory Dir;
	Data["market"]["tradeTimeoutTicks"] = 100;

	CServer Server(Exe, WriteCatalog(Dir, Data));
	CPeer First(Server);
	First.Create("p1", 0, 0, "첫모험가");

	{
		CPeer Second(Server);
		Second.Create("p2", 0, 0, "둘째모험가");
		First.Sync();

		// 수동 틱으로 만료 직전까지 이동한다. 이때 새 제안을 보냈으므로 그때부터 100틱을 다시 센다.
		const auto iOpen = Open_Trade(First, Second);
		Server.Step(99);
		First.Sync();
		Second.Sync();
		Trade(Second, First, {TRADE_ACTION::OFFER, iOpen, {}, "", 5}, TRADE_STATE::OPEN);
		Server.Step(99);
		First.Sync();
		Second.Sync();
		Server.Step(1);
		CHECK(First.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
		CHECK(Second.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
		First.Sync();
		Second.Sync();

		// 다른 방으로 이동할 때는 종료 알림이 먼저, 새 방의 상태가 그 뒤에 도착한다.
		Open_Trade(First, Second);
		Second.Send(C2S_ENTER{ROOM_MODE::DUNGEON});
		CHECK(Second.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
		CHECK(Second.Expect<S2C_STATE>().phase == "loading");
		CHECK(First.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
		First.Sync();
		First.Denied(C2S_TRADE{TRADE_ACTION::INVITE, 0, "둘째모험가"});
		Order(First, C2S_GIFT{RequestId(1), "둘째모험가", "pony_c"}, false);
		CHECK(Second.Request(C2S_RETURN_TOWN{}).phase == "town");
		First.Sync();
		Open_Trade(First, Second);
	}

	// 소켓이 닫힌 참가자는 다음 제안에서 참조할 수 없다. 남은 사람은 즉시 다른 주문을 할 수 있다.
	CHECK(First.Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
	First.Sync();
	First.Denied(C2S_TRADE{TRADE_ACTION::INVITE, 0, "둘째모험가"});
	Order(First, C2S_GIFT{RequestId(2), "둘째모험가", "pony_c"}, false);
	Order(First, C2S_BUY{RequestId(3), "potion"});
	CHECK(First.latest.profile.gold == 485);
	Server.Stop();
}

static void Check_TradeFee(const fs::path& Exe, const fs::path& File)
{
	CHECK(Trade_GoldFee(1'000'000, "weapon") == 0);
	CHECK(Trade_GoldFee(1'000'001, "potion") == 30'000);
	CHECK(Trade_GoldFee(1'000'001, "accessory") == 50'000);
	CHECK(Trade_GoldFee(1'000'001, "potion", "weapon") == 50'000);
	CHECK(Trade_GoldFee(100'000'000, "weapon") == 5'000'000);

	CTempDirectory Dir;
	const auto DB = Dir.path / "fee.sqlite";
	CServer Server(Exe, File, DB);
	CPeer First(Server), Second(Server);
	First.Create();
	Second.Create("p2");
	First.Sync();
	Prepare_AnchorSale(First, 1);

	// 잔액을 동일하게 맞춘 임시 DB에서 같은 골드를 양쪽으로 보낸다.
	// 무기를 판 첫째만 5%, 골드만 보낸 둘째는 3%가 빠져야 한다.
	CDatabase Saved(DB);
	Saved.Exec("UPDATE character SET gold=2000000 WHERE owner IN ('p1/0','p2/0')");

	const auto iOpen = Open_Trade(First, Second);
	const auto Left = Trade(First, Second, {TRADE_ACTION::OFFER, iOpen, {}, "potion", 1'000'001, "anchor"}, TRADE_STATE::OPEN);
	const auto Right = Trade(Second, First, {TRADE_ACTION::OFFER, Left.revision, {}, {}, 1'000'001}, TRADE_STATE::OPEN);
	Trade(First, Second, {TRADE_ACTION::CONFIRM, Right.revision}, TRADE_STATE::OPEN);
	Trade(Second, First, {TRADE_ACTION::CONFIRM, Right.revision}, TRADE_STATE::CLOSED);
	CHECK(First.Expect<S2C_STATE>().profile.gold == 1'950'000);
	CHECK(Second.Expect<S2C_STATE>().profile.gold == 1'970'000);
	Check_Stack(Second, "anchor", 2, 0);
	Server.Stop();
}

static void Check_TradeRollback(const fs::path& Exe, const fs::path& File)
{
	CTempDirectory Dir;
	const auto DB = Dir.path / "trade.sqlite";
	CServer Server(Exe, File, DB);
	CPeer First(Server), Second(Server);
	First.Create();
	Second.Create("p2");
	First.Sync();
	Order(First, C2S_BUY{RequestId(1), "potion"});

	const auto iOpen = Open_Trade(First, Second);
	const auto Offer = Trade(First, Second, {TRADE_ACTION::OFFER, iOpen, {}, "potion", 10, "potion"}, TRADE_STATE::OPEN);
	const C2S_TRADE Finish{TRADE_ACTION::CONFIRM, Offer.revision};
	Trade(First, Second, Finish, TRADE_STATE::OPEN);

	// 가방 이동이 끝난 뒤 골드 쓰기를 실패시켜 양쪽 가방과 두 사람의 골드가 함께 복구되는지 확인한다.
	CDatabase Saved(DB);
	Saved.Exec(
		"CREATE TRIGGER deny_trade BEFORE UPDATE OF gold ON character BEGIN SELECT RAISE(ABORT,'fixture'); END;");
	Second.Send(Finish);

	for (auto* pPlayer : {&First, &Second})
	{
		CHECK(!pPlayer->Expect<S2C_NOTICE>().message.empty());
		CHECK(pPlayer->Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
	}

	CHECK(Saved.Number("SELECT gold FROM character WHERE owner='p1/0'") == 485);
	CHECK(Saved.Number("SELECT gold FROM character WHERE owner='p2/0'") == 500);
	CHECK(Saved.Number("SELECT qty FROM bag WHERE owner='p1/0' AND item='potion'") == 11);
	CHECK(Saved.Number("SELECT qty FROM bag WHERE owner='p2/0' AND item='potion'") == 10);
	CHECK(Saved.Number("SELECT COUNT(*) FROM bag WHERE owner='p2/0'") == 2);
	CHECK(Saved.Number("SELECT qty FROM bag WHERE owner='p2/0' AND item='anchor' AND enhancement=0") == 1);
	Saved.Exec("DROP TRIGGER deny_trade");

	// 마지막 확인 직전에 기본 보상이 들어온 상황을 임시 DB에 재현한다.
	// 제안한 +1 대신 기본품을 보내거나 +1을 복제하는 대신 양쪽 확인을 무효화해야 한다.
	Prepare_AnchorSale(First, 2);
	Order(First, C2S_ENHANCE{RequestId(3), "anchor"});

	const auto iNext = Open_Trade(First, Second);
	const auto Last = Trade(First, Second, {TRADE_ACTION::OFFER, iNext, {}, "potion", 0, "anchor"}, TRADE_STATE::OPEN);
	CHECK(Last.mine.enhancement2 == 1);
	Trade(First, Second, {TRADE_ACTION::CONFIRM, Last.revision}, TRADE_STATE::OPEN);
	Saved.Exec("UPDATE bag SET qty=qty+1 WHERE owner='p1/0' AND item='anchor'");
	Second.Send(C2S_TRADE{TRADE_ACTION::CONFIRM, Last.revision});

	for (auto* pPlayer : {&First, &Second})
	{
		CHECK(!pPlayer->Expect<S2C_NOTICE>().message.empty());
		CHECK(pPlayer->Expect<S2C_TRADE>().state == TRADE_STATE::CLOSED);
	}

	CHECK(Saved.Number("SELECT qty FROM bag WHERE owner='p1/0' AND item='anchor' AND enhancement=1") == 2);
	CHECK(Saved.Number("SELECT COUNT(*) FROM bag WHERE owner='p2/0'") == 2);
	CHECK(Saved.Number("SELECT qty FROM bag WHERE owner='p2/0' AND item='anchor' AND enhancement=0") == 1);
	Server.Stop();
}

static void Check_Gift(const fs::path& Exe, const fs::path& File)
{
	CTempDirectory Dir;
	const auto DB = Dir.path / "gift.sqlite";
	const C2S_GIFT Gift{RequestId(20), "수신자", "pony_c"};
	S2C_RECEIPT Receipt;

	{
		CServer Server(Exe, File, DB);
		CPeer Sender(Server), Target(Server), OtherJob(Server), OtherRealm(Server);
		Sender.Create("p1", 0, 0, "발신자");
		Target.Create("p2", 0, 0, "수신자");
		OtherJob.Create("p3", 0, 1, "다른직업");
		OtherRealm.Create("p4", 0, 0, "외지인", "bakal");
		Sender.Sync();
		Target.Sync();
		OtherJob.Sync();

		// 대상은 같은 마을에 접속한 같은 서버의 다른 캐릭터 이름으로만 찾는다.
		Sender.Denied(C2S_TRADE{TRADE_ACTION::INVITE, 0, "발신자"});
		Sender.Denied(C2S_TRADE{TRADE_ACTION::INVITE, 0, "외지인"});
		Order(Sender, C2S_GIFT{{}, "수신자", "pony_c"}, false);
		Order(Sender, C2S_GIFT{RequestId(1), "발신자", "pony_c"}, false);
		Order(Sender, C2S_GIFT{RequestId(2), "외지인", "pony_c"}, false);
		Order(Sender, C2S_GIFT{RequestId(3), "다른직업", "pony_c"}, false);
		Order(Sender, C2S_GIFT{RequestId(4), "p2", "pony_c"}, false);
		Order(Sender, C2S_GIFT{RequestId(5), "수신자", "anchor"}, false);
		Order(OtherJob, C2S_BUY{RequestId(6), "pony_c"}, false);
		Order(OtherJob, C2S_GIFT{RequestId(7), "수신자", "pony_c"}, false);

		// 수신자의 가방에 기록할 수 없으면 발신자의 세라도 보존된다. 같은 번호로 다시 요청한다.
		CDatabase Saved(DB);
		Saved.Exec("CREATE TRIGGER deny_gift BEFORE INSERT ON bag BEGIN SELECT RAISE(ABORT,'fixture'); END;");
		Order(Sender, Gift, false);

		// 선물 기록이 실패하면 네 명의 생성 무기와 포션만 남아야 한다.
		CHECK(Saved.Number("SELECT COUNT(*) FROM bag") == 8);
		CHECK(Saved.Number("SELECT COUNT(*) FROM bag WHERE item='potion' AND qty=10") == 4);
		CHECK(
			Saved.Number(
				"SELECT COUNT(*) FROM bag JOIN character USING(owner) "
				"WHERE item=weapon AND qty=1 AND enhancement=0") == 4);
		CHECK(Saved.Number("SELECT COUNT(*) FROM wallet WHERE sera<>12400") == 0);
		Saved.Exec("DROP TRIGGER deny_gift");
		Receipt = Order(Sender, Gift);
		CHECK(Sender.latest.profile.sera == 6200 && Count(Sender.latest.profile, "pony_c") == 0);
		CHECK(Target.Expect<S2C_STATE>().profile.sera == 12400);
		Check_Stack(Target, "pony_c", 1, 0);
		CHECK(Order(Sender, Gift) == Receipt && Sender.latest.profile.sera == 6200);
		Order(Sender, C2S_GIFT{Gift.requestId, "수신자", "layer_a"}, false);
		Order(Sender, C2S_BUY{RequestId(19), "pony_a"});
		CHECK(Sender.latest.profile.sera == 0);
		Order(Sender, C2S_GIFT{RequestId(21), "수신자", "layer_a"}, false);

		// 받은 헤어는 장착 가능하지만 경매와 개인 교환에는 내놓지 못한다.
		Order(Target, C2S_AUCTION{AUCTION_ACTION::REGISTER, RequestId(22), 0, "pony_c", 10}, false);

		const auto iOpen = Open_Trade(Target, Sender);
		Target.Denied(C2S_TRADE{TRADE_ACTION::OFFER, iOpen, {}, "pony_c"});
		Trade(Target, Sender, {TRADE_ACTION::CANCEL, iOpen}, TRADE_STATE::CLOSED);
		CHECK(Target.Request(C2S_EQUIP{"pony_c"}).profile.hair == "pony_c");
		Order(Target, C2S_BUY{RequestId(23), "layer_a"});
		CHECK(Target.latest.profile.sera == 6200);
		Server.Stop();
	}

	// 이미 전달한 주문은 수신자가 접속하기 전에 재전송해도 같은 응답을 돌려주고 한 개만 지급한다.
	CServer Server(Exe, File, DB);
	CPeer Sender(Server), Target(Server);
	CHECK(Sender.Login().profile.sera == 0);
	CHECK(Order(Sender, Gift) == Receipt);
	CHECK(Target.Login("p2").profile.hair == "pony_c");
	Check_Stack(Target, "pony_c", 1, 0);
	Check_Stack(Target, "layer_a", 1, 0);
	Server.Stop();
}

int Run_Market(const fs::path& Exe, const fs::path& File)
{
	// SQL 재시작과 실패 복구에는 각 검사 전용 임시 DB를 쓰고 나머지 서버는 메모리에서만 동작한다.
	// 수수료와 거래 제한을 고정해 개인 작업 중인 게시 데이터의 값을 변경하지 않는다.
	CTempDirectory Dir;
	auto Data = Catalog(File);
	Data["market"] = {{"maxPrice", 100000000}, {"feePercent", 3}, {"listingLimit", 10}, {"tradeTimeoutTicks", 1200}};
	Data["enhancement"][0]["chance"] = 10000;
	Data["enhancement"][1]["chance"] = 10000;

	const auto TestFile = WriteCatalog(Dir, Data);
	Check_MarketReplication();
	Check_OfflineSale(Exe, TestFile);
	Check_AuctionPages(Exe, TestFile);
	std::puts("auction OK: registration, cancellation, paging, filters, fee, restart and settlement");
	Check_TradeExchange(Exe, TestFile);
	Check_TwoSlotTrade(Exe, TestFile);
	Check_TradeLobby(Exe, TestFile);
	Check_EnhancedTransfer(Exe, TestFile);
	Check_TradeLifetime(Exe, Data);
	Check_TradeFee(Exe, TestFile);
	Check_TradeRollback(Exe, TestFile);
	std::puts("trade OK: lobby, two slots, receiving fees, revision, confirmation, restart, timeout, disconnect and rollback");
	Check_Gift(Exe, TestFile);
	std::puts("market OK: gift, retry, job and server isolation");

	return 0;
}

NS_END
