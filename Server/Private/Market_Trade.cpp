#include "Market.h"
#include "PlayerStore.h"
#include "World.h"

NS_BEGIN(Server)

CMarket::TRADE_ITERATOR CMarket::Find_Trade(const Session& Player)
{
	for (auto It = m_Trades.begin(); It != m_Trades.end(); ++It)
	{
		if (It->pInviter == &Player || It->pGuest == &Player)
		{
			return It;
		}
	}

	return m_Trades.end();
}

void CMarket::Handle_Trade(Session& Player, const Shared::C2S_TRADE& Request)
{
	if (Request.action == Shared::TRADE_ACTION::INVITE)
	{
		return Invite(Player, Request.target);
	}

	// 상대 이름은 초대할 때만 쓴다. 뒤의 요청은 발신자가 참여한 교환과 양쪽에 표시한 번호로만 찾는다.
	const auto It = Find_Trade(Player);

	if (It == m_Trades.end() || Request.revision != It->iRevision)
	{
		return Player.Notice("교환 내용이 변경되었습니다. 현재 제안을 확인하세요.");
	}

	if (Request.action == Shared::TRADE_ACTION::CANCEL)
	{
		return Close_Trade(It, "교환을 취소했습니다.");
	}

	if (!Same_Town(*It->pInviter, *It->pGuest))
	{
		return Close_Trade(It, "같은 서버와 마을에 있을 때만 교환할 수 있습니다.");
	}

	if (!It->bOpen)
	{
		if (Request.action != Shared::TRADE_ACTION::ACCEPT || It->pGuest != &Player)
		{
			return Player.Notice("초대를 받은 캐릭터가 수락해야 합니다.");
		}

		It->bOpen = true;

		return Publish(*It, "교환을 시작합니다.", true);
	}

	if (Request.action == Shared::TRADE_ACTION::OFFER)
	{
		return Change_Offer(*It, Player, Request);
	}

	if (Request.action == Shared::TRADE_ACTION::CONFIRM)
	{
		return Confirm(It, Player);
	}

	Player.Notice("현재 교환 단계에서 사용할 수 없는 요청입니다.");
}

void CMarket::Invite(Session& Player, const string& strTarget)
{
	auto* pGuest = Find_Target(Player, strTarget);

	if (!pGuest)
	{
		return Player.Notice("같은 마을의 다른 캐릭터를 선택하세요.");
	}

	if (Find_Trade(Player) != m_Trades.end() || Find_Trade(*pGuest) != m_Trades.end())
	{
		return Player.Notice("이미 진행 중인 교환이 있습니다.");
	}

	auto& Trade = m_Trades.emplace_back();
	Trade.pInviter = &Player;
	Trade.pGuest = pGuest;
	Publish(Trade, "교환 요청", true);
}

void CMarket::Change_Offer(TRADE& Trade, Session& Player, const Shared::C2S_TRADE& Request)
{
	const bool bInviter = Trade.pInviter == &Player;
	const auto& Other = bInviter ? *Trade.pGuest : *Trade.pInviter;
	Shared::TRADE_OFFER Offer;
	Offer.item = Request.item;
	Offer.item2 = Request.item2;
	Offer.gold = Request.gold;

	const auto strReason = m_World.store.Check_Offer(Player, Other, Offer);

	if (!strReason.empty())
	{
		// 거절된 입력으로 이전 제안이나 확인 상태를 덮지 않는다.
		return Player.Notice(strReason);
	}

	auto& Mine = bInviter ? Trade.InviterOffer : Trade.GuestOffer;
	Mine = move(Offer);
	Publish(Trade, "교환 내용을 확인하세요.", true);
}

void CMarket::Confirm(TRADE_ITERATOR It, Session& Player)
{
	auto& First = It->InviterOffer;
	auto& Second = It->GuestOffer;

	if (First.Empty() && Second.Empty())
	{
		return Player.Notice("한쪽 이상 물품이나 골드를 제안하세요.");
	}

	auto& Mine = It->pInviter == &Player ? First : Second;

	if (Mine.confirmed)
	{
		return Player.Notice("이미 확인한 제안입니다.");
	}

	Mine.confirmed = true;

	if (!First.confirmed || !Second.confirmed)
	{
		// 양쪽이 동시에 같은 화면을 보고 확인할 수 있도록 첫 확인만으로 변경 번호를 올리지 않는다.
		return Publish(*It, "다른 참가자의 확인을 기다립니다.", false);
	}

	auto& A = *It->pInviter;
	auto& B = *It->pGuest;
	string strError;

	try
	{
		strError = m_World.store.Exchange(A, First, B, Second);
	}
	catch (const exception& Error)
	{
		cerr << "교환 저장 실패 " << Error.what() << '\n';
		strError = "교환을 저장하지 못했습니다.";
	}

	if (!strError.empty())
	{
		A.Notice(strError);
		B.Notice(strError);

		return Close_Trade(It, strError);
	}

	// 확정된 기록을 먼저 닫는다. 이후 같은 번호의 확인이 다시 도착해도 DB를 두 번 갱신할 수 없다.
	Close_Trade(It, "교환 완료");
	Refresh(A);
	Refresh(B);
}

void CMarket::Publish(TRADE& Trade, const string& strMessage, bool bChanged)
{
	if (bChanged)
	{
		// 새 초대, 수락, 양쪽의 제안 변경은 서로 다른 번호를 쓴다. 이전 화면의 확인은 더 이상 유효하지 않다.
		Trade.iRevision = ++m_iRevision;
		Trade.InviterOffer.confirmed = false;
		Trade.GuestOffer.confirmed = false;
	}

	Trade.iExpires = m_World.tick + m_World.Catalog.Market.iTradeTimeoutTicks;
	Send_Trade(Trade, strMessage, false);
}

void CMarket::Send_Trade(const TRADE& Trade, const string& strMessage, bool bClosed) const
{
	auto& First = *Trade.pInviter;
	auto& Second = *Trade.pGuest;

	// 같은 제안도 수신자 화면에서 '내 물품'과 '상대 물품'의 순서는 반대다.
	const auto FirstState = bClosed ? Shared::TRADE_STATE::CLOSED
		: (Trade.bOpen ? Shared::TRADE_STATE::OPEN : Shared::TRADE_STATE::OUTGOING);
	const auto SecondState = bClosed ? Shared::TRADE_STATE::CLOSED
		: (Trade.bOpen ? Shared::TRADE_STATE::OPEN : Shared::TRADE_STATE::INCOMING);

	Shared::S2C_TRADE ForFirst{FirstState, Trade.iRevision, Second.profile.at("name").get<string>(),
		Trade.InviterOffer, Trade.GuestOffer, strMessage};
	Shared::S2C_TRADE ForSecond{SecondState, Trade.iRevision, First.profile.at("name").get<string>(),
		Trade.GuestOffer, Trade.InviterOffer, strMessage};

	if (Trade.bOpen && !bClosed)
	{
		ForFirst.partnerItems = m_World.store.Trade_Items(Second);
		ForSecond.partnerItems = m_World.store.Trade_Items(First);
	}

	First.Send_Message(ForFirst);
	Second.Send_Message(ForSecond);
}

void CMarket::Close_Trade(TRADE_ITERATOR It, const string& strMessage)
{
	Send_Trade(*It, strMessage, true);
	m_Trades.erase(It);
}

NS_END
