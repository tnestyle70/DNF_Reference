#include "PlayerStore.h"
#include "PlayerSql.h"
#include "TradeFee.h"

NS_BEGIN(Server)

// 공개하는 가방과 제안 검사에서 같은 제외 조건을 쓴다. 장착품의 소유권은 교환으로 바뀌지 않는다.
static string_view Check_TradeItem(const GAME_CATALOG& Catalog, const Json& Profile, const string& strItem)
{
	const auto Item = Catalog.Items.find(strItem);

	if (Item == Catalog.Items.end() || !Profile.at("items").contains(strItem))
	{
		return "가방에 교환할 물품이 없습니다.";
	}

	const auto& Kind = Item->second.strKind;

	if (Kind != "weapon" && Kind != "accessory" && Kind != "potion")
	{
		return "무기, 장신구, 포션만 거래할 수 있습니다.";
	}

	if (Profile.at("equipped") == strItem || Profile.at("weapon") == strItem)
	{
		return "장착 중인 장비는 거래할 수 없습니다.";
	}

	return {};
}

vector<Shared::INVENTORY_ENTRY> CPlayerStore::Trade_Items(const Session& Player) const
{
	vector<Shared::INVENTORY_ENTRY> Items;

	for (const auto& [strItem, Stack] : Player.profile.at("items").items())
	{
		if (Check_TradeItem(m_Catalog, Player.profile, strItem).empty())
		{
			Items.push_back({strItem, Stack.at("quantity").get<uint64_t>(), Stack.at("enhancement").get<uint8_t>()});
		}
	}

	return Items;
}

// 제출 시 직업과 수령 가능한 강화품까지 확인한다. 한쪽이라도 문제가 있으면 제안을 통째로 거절한다.
string CPlayerStore::Check_Offer(const Session& From, const Session& To, Shared::TRADE_OFFER& Offer)
{
	auto strReason = Check_Give(From, Offer);

	if (strReason.empty() && !Offer.item.empty())
	{
		strReason = Check_Receive(To, Offer.item, Offer.enhancement);
	}

	if (strReason.empty() && !Offer.item2.empty())
	{
		strReason = Check_Receive(To, Offer.item2, Offer.enhancement2);
	}

	return strReason;
}

// 마지막 확인 직전에 두 사람의 상태를 다시 읽는다. 둘 중 어느 한쪽이라도 달라지면 처음부터 아무것도 옮기지 않는다.
string CPlayerStore::Exchange(const Session& First, const Shared::TRADE_OFFER& FirstOffer,
	const Session& Second, const Shared::TRADE_OFFER& SecondOffer)
{
	if (First.owner == Second.owner || First.strServerID != Second.strServerID ||
		!FirstOffer.confirmed || !SecondOffer.confirmed)
	{
		return "교환 대상과 양쪽 확인을 다시 확인하세요.";
	}

	if (FirstOffer.Empty() && SecondOffer.Empty())
	{
		return "교환할 물품이나 골드를 넣으세요.";
	}

	PlayerSql::CTransaction Order(m_Database.get());
	auto Left = FirstOffer;
	auto Right = SecondOffer;
	auto strReason = Check_Offer(First, Second, Left);

	if (strReason.empty())
	{
		strReason = Check_Offer(Second, First, Right);
	}

	if (!strReason.empty())
	{
		return strReason;
	}

	// 보상 지급 등으로 수량이 달라지면 이번에 넘길 한 개의 등급도 달라질 수 있다.
	// 두 사람이 화면에서 확인한 등급과 다르면 아래 차감에 진입하지 않는다.
	if (Left != FirstOffer || Right != SecondOffer)
	{
		return "확인한 뒤 강화 단계가 변경되었습니다.";
	}

	// 각자 제안한 전액을 먼저 보유해야 한다. 차액만 정산하면 양쪽이 같은 금액을 제시할 때
	// 수수료가 누락되므로 한 트랜잭션 안에서 두 수령액을 따로 계산한다.
	Take_Item(First.owner, Left.item);
	Take_Item(First.owner, Left.item2);
	Take_Item(Second.owner, Right.item);
	Take_Item(Second.owner, Right.item2);
	Give_Item(Second.owner, Left.item, Left.enhancement);
	Give_Item(Second.owner, Left.item2, Left.enhancement2);
	Give_Item(First.owner, Right.item, Right.enhancement);
	Give_Item(First.owner, Right.item2, Right.enhancement2);

	const auto Kind = [&](const string& strItem) -> string_view
	{
		if (strItem.empty())
		{
			return {};
		}

		return m_Catalog.Items.at(strItem).strKind;
	};

	if (Left.gold > 0)
	{
		Move_Gold(First.owner, Second.owner, Left.gold, Shared::Trade_GoldFee(Left.gold, Kind(Right.item), Kind(Right.item2)));
	}

	if (Right.gold > 0)
	{
		Move_Gold(Second.owner, First.owner, Right.gold, Shared::Trade_GoldFee(Right.gold, Kind(Left.item), Kind(Left.item2)));
	}

	Order.Commit();

	return {};
}

string CPlayerStore::Check_Give(const Session& Player, Shared::TRADE_OFFER& Offer)
{
	const auto Profile = Load(Player.owner);

	if (!Profile.at("created").get<bool>() || Offer.gold > m_Catalog.Market.iMaxPrice ||
		Profile.at("gold").get<int64_t>() < Offer.gold)
	{
		return "제안한 골드가 한도 또는 현재 잔액을 넘습니다.";
	}

	// 가방 행에는 강화품이 최대 한 개만 있다. 같은 ID를 두 칸에 올리면 기본품부터 순서대로
	// 꺼내고, 마지막 한 개를 넘기는 칸에만 강화값을 표시한다.
	const auto CheckSlot = [&](const string& strItem, uint8_t iRequired, uint8_t& iLevel) -> string
	{
		iLevel = 0;
		if (strItem.empty())
		{
			return {};
		}

		const auto strReason = Check_TradeItem(m_Catalog, Profile, strItem);
		if (!strReason.empty())
		{
			return string(strReason);
		}

		const auto& Stack = Profile.at("items").at(strItem);
		const auto iCount = Stack.at("quantity").get<int64_t>();
		if (iCount < iRequired)
		{
			return "제안한 물품의 수량이 부족합니다.";
		}

		if (iCount == iRequired)
		{
			iLevel = Stack.at("enhancement").get<uint8_t>();
		}

		return {};
	};

	const auto strReason = CheckSlot(Offer.item, 1, Offer.enhancement);
	if (!strReason.empty())
	{
		return strReason;
	}

	return CheckSlot(Offer.item2, Offer.item2 == Offer.item ? 2 : 1, Offer.enhancement2);
}

string CPlayerStore::Check_Receive(const Session& Player, const string& strItem, uint8_t iLevel)
{
	const auto Item = m_Catalog.Items.find(strItem);

	if (Item == m_Catalog.Items.end())
	{
		return "등록되지 않은 물품입니다.";
	}

	const auto Profile = Load(Player.owner);

	if (!Profile.at("created").get<bool>() || (Item->second.iJob && Profile.at("job") != *Item->second.iJob))
	{
		return "받을 캐릭터의 직업이 맞지 않습니다.";
	}

	// 기본품은 수량만 늘린다. 강화품은 같은 등급이라도 둘을 한 칸에 기록할 수 없으므로
	// 현재 가방과 취소 시 돌아올 경매 등록분 모두에서 강화품이 없는지 확인한다.
	if (iLevel == 0)
	{
		return {};
	}

	const auto& Items = Profile.at("items");

	if (Items.contains(strItem) && Items.at(strItem).at("enhancement") != 0)
	{
		return "이미 같은 종류의 강화 장비를 보유하고 있습니다.";
	}

	PlayerSql::CStatement Pending(m_Database.get(), "SELECT 1 FROM auction WHERE owner=? AND item=? AND enhancement>0",
		{Player.owner, strItem});

	if (Pending.Next())
	{
		return "같은 종류의 강화 장비를 판매 중입니다.";
	}

	return {};
}

void CPlayerStore::Take_Item(const string& strOwner, const string& strItem)
{
	if (strItem.empty())
	{
		return;
	}

	auto* pDB = m_Database.get();

	if (!PlayerSql::Change(pDB, "DELETE FROM bag WHERE owner=? AND item=? AND qty=1", {strOwner, strItem}) &&
		!PlayerSql::Change(pDB, "UPDATE bag SET qty=qty-1 WHERE owner=? AND item=? AND qty>1", {strOwner, strItem}))
	{
		throw runtime_error("거래 물품 수량이 변경되었습니다.");
	}
}

void CPlayerStore::Give_Item(const string& strOwner, const string& strItem, uint8_t iLevel)
{
	if (strItem.empty())
	{
		return;
	}

	// 한쪽이 기본품일 때만 합친다. 새 한 개가 기본품이면 기존 단계를 유지하고,
	// 기본품만 있던 가방에 강화품을 받으면 그 단계 하나를 기록한다. 실패 시 호출자의 거래 전체가 취소된다.
	if (!PlayerSql::Change(m_Database.get(), "INSERT INTO bag(owner,item,qty,enhancement) VALUES(?,?,1,?) "
		"ON CONFLICT(owner,item) DO UPDATE SET qty=bag.qty+1, "
		"enhancement=CASE WHEN excluded.enhancement=0 THEN bag.enhancement ELSE excluded.enhancement END "
		"WHERE bag.enhancement=0 OR excluded.enhancement=0",
		{strOwner, strItem, iLevel}))
	{
		throw runtime_error("같은 종류의 강화 장비 두 개는 합칠 수 없습니다.");
	}
}

void CPlayerStore::Move_Gold(const string& strFrom, const string& strTo, int64_t iGold, int64_t iFee)
{
	auto* pDB = m_Database.get();

	if (!PlayerSql::Change(
		pDB,
		"UPDATE character SET gold=gold-? WHERE owner=? AND gold>=?",
		{iGold, strFrom, iGold}) ||
		!PlayerSql::Change(pDB, "UPDATE character SET gold=gold+? WHERE owner=?", {iGold - iFee, strTo}))
	{
		throw runtime_error("거래 잔액을 갱신하지 못했습니다.");
	}
}

NS_END
