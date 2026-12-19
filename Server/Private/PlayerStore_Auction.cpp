#include "PlayerStore.h"
#include "PlayerSql.h"
#include "ServerPackets.h"

NS_BEGIN(Server)

// 같은 서버의 최신 매물부터 살핀다. 종류와 이름은 현재 카탈로그에서 읽고, 검색에 맞는 행을 센 뒤
// 페이지를 자른다. 구매와 취소는 이 배열의 순서가 아니라 SQLite에서 발급한 고유 번호로 요청한다.
Shared::S2C_AUCTION CPlayerStore::List_Auction(const Session& Player, const Shared::C2S_AUCTION& Request) const
{
	Shared::S2C_AUCTION Result;
	PlayerSql::CStatement Rows(m_Database.get(), "SELECT a.listing,a.owner,c.name,a.item,a.price,a.enhancement "
		"FROM auction a JOIN character c ON c.owner=a.owner WHERE a.server=? ORDER BY a.listing DESC",
		{Player.strServerID});

	while (Rows.Next())
	{
		const bool bMine = Rows.Text(1) == Player.owner;
		const auto strItem = Rows.Text(3);
		const auto Item = m_Catalog.Items.find(strItem);

		if (Item == m_Catalog.Items.end())
		{
			continue;
		}

		const auto& Definition = Item->second;

		if ((Request.filter == Shared::AUCTION_FILTER::MINE && !bMine) ||
			(Request.filter == Shared::AUCTION_FILTER::WEAPON && Definition.strKind != "weapon") ||
			(Request.filter == Shared::AUCTION_FILTER::ACCESSORY && Definition.strKind != "accessory") ||
			(Request.filter == Shared::AUCTION_FILTER::POTION && Definition.strKind != "potion") ||
			Definition.strName.find(Request.search) == string::npos)
		{
			continue;
		}

		// 요청한 페이지가 매진되었다면 직전의 마지막 페이지를 남긴다. 전체 결과는 보관하지 않는다.
		const auto iPage = Result.total / Shared::AUCTION_PAGE_SIZE;

		++Result.total;

		if (iPage > Request.page)
		{
			continue;
		}

		if (Result.page != iPage)
		{
			Result.page = iPage;
			Result.rows.clear();
		}

		auto& Row = Result.rows.emplace_back();
		Row.listing = static_cast<uint64_t>(Rows.Int(0));
		Row.seller = Rows.Text(2);
		Row.item = strItem;
		Row.price = static_cast<uint32_t>(Rows.Int(4));
		Row.enhancement = static_cast<uint8_t>(Rows.Int(5));
		Row.mine = bMine;
	}

	return Result;
}

Json CPlayerStore::Order_Auction(const Session& Player, const Shared::C2S_AUCTION& Request, string& strPaidOwner)
{
	strPaidOwner.clear();

	const auto strID = Encode_Id(Request.requestId.Bytes);
	// 페이지와 검색 조건은 조회용이다. 등록 금액이나 매물 번호가 바뀌면 같은 주문으로 인정하지 않는다.
	const auto strOrder = Json::array({static_cast<uint8_t>(Request.action), Request.listing,
		Request.item, Request.price}).dump();
	PlayerSql::CTransaction Order(m_Database.get());

	if (const auto Prior = Find_Receipt(Player, strID, strOrder, "auction"))
	{
		return *Prior;
	}

	Json Answer{{"op","receipt"}, {"id",strID}, {"ok",false}, {"message","경매장 요청을 확인하세요."}};

	if (Request.action == Shared::AUCTION_ACTION::REGISTER)
	{
		Register_Auction(Player, Request, Answer);
	}
	else if (Request.action == Shared::AUCTION_ACTION::BUY || Request.action == Shared::AUCTION_ACTION::CANCEL)
	{
		Finish_Auction(Player, Request, Answer, strPaidOwner);
	}

	Save_Receipt(Player, strID, strOrder, "auction", Answer);
	Order.Commit();

	return Answer;
}

Json CPlayerStore::Gift(const Session& Player, const Session* pTarget,
	const Shared::C2S_GIFT& Request, bool& bDelivered)
{
	// 첫 지급 이후 상대가 접속을 끊어도 같은 번호와 같은 이름으로 보낸 재시도는 원래 결과를 돌려준다.
	bDelivered = false;

	const auto strID = Encode_Id(Request.requestId.Bytes);
	const auto strOrder = Json::array({Request.target, Request.item}).dump();
	PlayerSql::CTransaction Order(m_Database.get());

	if (const auto Prior = Find_Receipt(Player, strID, strOrder, "gift"))
	{
		return *Prior;
	}

	Json Answer{{"op","receipt"}, {"id",strID}, {"ok",false}, {"message","같은 마을의 다른 캐릭터를 선택하세요."}};

	Deliver_Gift(Player, pTarget, Request.item, Answer);
	Save_Receipt(Player, strID, strOrder, "gift", Answer);
	Order.Commit();
	bDelivered = Answer.at("ok").get<bool>();

	return Answer;
}

void CPlayerStore::Register_Auction(const Session& Player, const Shared::C2S_AUCTION& Request, Json& Answer)
{
	const auto& Rules = m_Catalog.Market;

	if (Request.item.empty() || !Request.price || Request.price > Rules.iMaxPrice || Request.listing)
	{
		Answer["message"] = "등록할 물품과 판매 가격을 확인하세요.";
		return;
	}

	auto* pDB = m_Database.get();

	{
		PlayerSql::CStatement Count(pDB, "SELECT COUNT(*) FROM auction WHERE owner=?", {Player.owner});

		if (!Count.Next() || Count.Int(0) >= Rules.iListingLimit)
		{
			Answer["message"] = "등록 가능한 매물 수를 초과했습니다.";
			return;
		}
	}

	Shared::TRADE_OFFER Offer;
	Offer.item = Request.item;

	const auto strReason = Check_Give(Player, Offer);

	if (!strReason.empty())
	{
		Answer["message"] = strReason;
		return;
	}

	// 등록하는 순간 가방에서 한 개를 분리한다. 다음 접속에도 판매가 유지되고 같은 물품을 두 번 쓸 수 없다.
	Take_Item(Player.owner, Offer.item);

	if (!PlayerSql::Change(pDB, "INSERT INTO auction(server,owner,item,enhancement,price) VALUES(?,?,?,?,?)",
		{Player.strServerID, Player.owner, Offer.item, Offer.enhancement, Request.price}))
	{
		throw runtime_error("매물을 등록하지 못했습니다.");
	}

	Answer["ok"] = true;
	Answer["message"] = "경매장 등록 완료";
}

void CPlayerStore::Finish_Auction(const Session& Player, const Shared::C2S_AUCTION& Request, Json& Answer,
	string& strPaidOwner)
{
	if (!Request.listing || Request.listing > INT64_MAX)
	{
		Answer["message"] = "매물 번호를 확인하세요.";
		return;
	}

	const auto iListing = static_cast<int64_t>(Request.listing);
	auto* pDB = m_Database.get();
	string strOwner;
	string strItem;
	uint8_t iLevel{};
	int64_t iPrice{};

	{
		// 기존 화면의 가격·판매자 이름을 신뢰하지 않는다. 현재 서버의 활성 매물 한 건만 거래 대상으로 삼는다.
		PlayerSql::CStatement Row(pDB, "SELECT owner,item,enhancement,price FROM auction WHERE listing=? AND server=?",
			{iListing, Player.strServerID});

		if (!Row.Next())
		{
			Answer["message"] = "판매가 종료되었거나 없는 매물입니다.";
			return;
		}

		strOwner = Row.Text(0);
		strItem = Row.Text(1);
		iLevel = static_cast<uint8_t>(Row.Int(2));
		iPrice = Row.Int(3);
	}

	const bool bCancel = Request.action == Shared::AUCTION_ACTION::CANCEL;

	if (bCancel != (strOwner == Player.owner))
	{
		Answer["message"] = bCancel ? "내 매물만 취소할 수 있습니다." : "내 매물은 구매할 수 없습니다.";
		return;
	}

	// 취소는 이미 소유한 매물을 돌려받는 동작이다. 구매자용 검사에 넣으면 자기 매물이
	// 두 번째 강화품으로 집계된다. 반환 시에도 Give_Item이 실제 가방의 중복 강화품을 차단한다.
	if (!bCancel)
	{
		const auto strReason = Check_Receive(Player, strItem, iLevel);

		if (!strReason.empty())
		{
			Answer["message"] = strReason;
			return;
		}

		if (Load(Player.owner).at("gold").get<int64_t>() < iPrice)
		{
			Answer["message"] = "구매 골드가 부족합니다.";
			return;
		}

		// 판매자 접속 여부와 관계없이 DB의 소유자 키에 바로 입금한다. 수수료는 판매 시에만 1골드 미만을 버린다.
		const int64_t iFee = iPrice * m_Catalog.Market.iFeePercent / 100;

		Move_Gold(Player.owner, strOwner, iPrice, iFee);
		strPaidOwner = strOwner;
	}

	Give_Item(Player.owner, strItem, iLevel);

	if (!PlayerSql::Change(pDB, "DELETE FROM auction WHERE listing=?", {iListing}))
	{
		throw runtime_error("이미 거래가 끝난 매물입니다.");
	}

	Answer["ok"] = true;
	Answer["message"] = bCancel ? "등록 취소 · 가방에 반환했습니다." : "경매장 구매 완료";
}

void CPlayerStore::Deliver_Gift(const Session& Player, const Session* pTarget,
	const string& strItem, Json& Answer)
{
	if (!pTarget || Player.owner == pTarget->owner || Player.strServerID != pTarget->strServerID)
	{
		return;
	}

	const auto Item = m_Catalog.Items.find(strItem);

	if (Item == m_Catalog.Items.end() || Item->second.strKind != "hair" ||
		!Item->second.bUseSera || Item->second.iPrice <= 0 || !Item->second.iJob ||
		Player.profile.at("job") != *Item->second.iJob)
	{
		Answer["message"] = "본인 직업에서 구매할 수 있는 세라샵 아바타만 선물할 수 있습니다.";
		return;
	}

	const auto strReason = Check_Receive(*pTarget, strItem, 0);

	if (!strReason.empty())
	{
		Answer["message"] = strReason;
		return;
	}

	// 계정 지갑 차감과 상대 슬롯의 가방 추가가 같은 트랜잭션에 속한다. 보내는 캐릭터의 가방은 거치지 않는다.
	auto* pDB = m_Database.get();

	const int32_t iPrice = Item->second.iPrice;

	PlayerSql::Change(
		pDB,
		"INSERT OR IGNORE INTO wallet(account,sera) VALUES(?,?)",
		{Player.account, PlayerSql::StartingSera});

	if (!PlayerSql::Change(
		pDB,
		"UPDATE wallet SET sera=sera-? WHERE account=? AND sera>=?",
		{iPrice, Player.account, iPrice}))
	{
		Answer["message"] = "세라가 부족합니다.";
		return;
	}

	Give_Item(pTarget->owner, strItem, 0);
	Answer["ok"] = true;
	Answer["message"] = "아바타 선물 완료";
}

NS_END
