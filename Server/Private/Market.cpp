#include "Market.h"
#include "GameRoom.h"
#include "PlayerStore.h"
#include "World.h"

NS_BEGIN(Server)

CMarket::CMarket(CWorld& World, CLobby& Lobby)
	: m_World(World), m_Lobby(Lobby)
{
}

void CMarket::Tick()
{
	for (auto It = m_Trades.begin(); It != m_Trades.end();)
	{
		const auto Current = It++;

		if (m_World.tick >= Current->iExpires)
		{
			Close_Trade(Current, "교환 대기 시간이 지났습니다.");
		}
		else if (!Same_Town(*Current->pInviter, *Current->pGuest))
		{
			Close_Trade(Current, "같은 마을에 있을 때만 교환할 수 있습니다.");
		}
	}
}

void CMarket::Leave(Session& Player)
{
	const auto It = Find_Trade(Player);

	if (It != m_Trades.end())
	{
		Close_Trade(It, "참가자가 마을을 떠나 교환이 취소되었습니다.");
	}
}

// CWorld가 HELLO 검증 후 호출한다. 시장 입력을 처리했을 때만 true를 돌려 일반 전투 입력과 구별한다.
bool CMarket::Handle(Session& Player, const Shared::TCP_MESSAGE& Command)
{
	if (const auto* pTrade = get_if<Shared::C2S_TRADE>(&Command))
	{
		Handle_Trade(Player, *pTrade);

		return true;
	}

	if (const auto* pAuction = get_if<Shared::C2S_AUCTION>(&Command))
	{
		Handle_Auction(Player, *pAuction);
		return true;
	}

	if (const auto* pGift = get_if<Shared::C2S_GIFT>(&Command))
	{
		Handle_Gift(Player, *pGift);
		return true;
	}

	// 초대는 거절할 수 있으므로 수락한 뒤에만 가방과 잔액을 잠근다. 이동과 대화는 계속 허용한다.
	const auto* pBuy = get_if<Shared::C2S_BUY>(&Command);
	const auto* pEnhance = get_if<Shared::C2S_ENHANCE>(&Command);

	if (pBuy || pEnhance || holds_alternative<Shared::C2S_EQUIP>(Command) ||
		holds_alternative<Shared::C2S_CHANGE_CHANNEL>(Command) || holds_alternative<Shared::C2S_VENUS>(Command))
	{
		const auto It = Find_Trade(Player);

		if (It != m_Trades.end() && It->bOpen)
		{
			// 구매와 강화는 요청 번호가 일치하는 영수증이 와야 클라이언트의 재전송이 멈춘다.
			if (pBuy || pEnhance)
			{
				const auto& ID = pBuy ? pBuy->requestId : pEnhance->requestId;

				Reject_Order(Player, ID, "진행 중인 교환을 먼저 종료하세요.");
			}
			else
			{
				Player.Notice("진행 중인 교환을 먼저 종료하세요.");
			}

			return true;
		}
	}

	return false;
}

bool CMarket::In_Town(const Session& Player) const
{
	return Player.accepted && !Player.trial && !Player.closing && !Player.owner.empty() &&
		Player.room && Player.room->phase == "town" && Player.room->Contains(Player) && !m_World.Queued(Player);
}

// 채널이 같아도 일반 마을, 베누스 대기실, 항구 갑판은 서로 다른 방이다.
bool CMarket::Same_Town(const Session& First, const Session& Second) const
{
	return First.owner != Second.owner && First.strServerID == Second.strServerID &&
		First.iChannel == Second.iChannel && First.room == Second.room && In_Town(First) && In_Town(Second);
}

Session* CMarket::Find_Target(const Session& Player, const string& strName) const
{
	// 마을 방 하나를 여러 서버가 공유한다. 발신자가 보낸 이름만으로 다른 서버의 슬롯을 선택하지 않는다.
	if (strName.empty() || !In_Town(Player))
	{
		return nullptr;
	}

	for (auto* pOther : Player.room->clients)
	{
		if (Same_Town(Player, *pOther) && pOther->profile.at("name") == strName)
		{
			return pOther;
		}
	}

	return nullptr;
}

void CMarket::Refresh(Session& Player) const
{
	// 전투에 들어간 판매자에게도 확정한 잔액을 즉시 보낸다. 전투 공간이나 동작은 그대로 둔다.
	Player.profile = m_World.store.Load(Player.owner);
	Player.Send_Message(Player.room->Snapshot(Player));
}

void CMarket::Reject_Order(Session& Player, const Shared::REQUEST_ID& ID, const string& strReason) const
{
	if (!Player.room || Player.trial)
	{
		return Player.Notice(strReason);
	}

	Player.Send_Message(Shared::S2C_RECEIPT{ID, false, strReason});
	Player.Send_Message(Player.room->Snapshot(Player));
}

void CMarket::Handle_Auction(Session& Player, const Shared::C2S_AUCTION& Request)
{
	auto& Store = m_World.store;

	if (Request.action == Shared::AUCTION_ACTION::LIST)
	{
		if (!In_Town(Player))
		{
			return Player.Notice("마을에서 경매장을 이용하세요.");
		}

		return Player.Send_Message(Store.List_Auction(Player, Request));
	}

	const auto It = Find_Trade(Player);

	if (!In_Town(Player) || Request.requestId == Shared::REQUEST_ID{} || (It != m_Trades.end() && It->bOpen))
	{
		return Reject_Order(Player, Request.requestId, "마을에서 교환을 종료한 후 유효한 경매 주문을 보내세요.");
	}

	Json Answer;
	string strSeller;

	try
	{
		Answer = Store.Order_Auction(Player, Request, strSeller);
	}
	catch (const exception& Error)
	{
		cerr << "경매 저장 실패 " << Error.what() << '\n';

		return Reject_Order(Player, Request.requestId, "경매 저장에 실패했습니다. 새 주문으로 다시 시도하세요.");
	}

	Player.Send(Answer);
	Refresh(Player);

	if (Answer.at("ok") == true)
	{
		Shared::C2S_AUCTION List;
		List.page = Request.page;
		Player.Send_Message(Store.List_Auction(Player, List));
	}

	if (!strSeller.empty())
	{
		if (auto* pSeller = m_Lobby.Find_Owner(strSeller))
		{
			Refresh(*pSeller);
		}
	}
}

void CMarket::Handle_Gift(Session& Player, const Shared::C2S_GIFT& Request)
{
	const auto It = Find_Trade(Player);

	if (!In_Town(Player) || Request.requestId == Shared::REQUEST_ID{} || (It != m_Trades.end() && It->bOpen))
	{
		return Reject_Order(Player, Request.requestId, "마을에서 교환을 종료한 후 유효한 선물 요청을 보내세요.");
	}

	auto* pTarget = Find_Target(Player, Request.target);
	Json Answer;
	bool bDelivered{};

	try
	{
		Answer = m_World.store.Gift(Player, pTarget, Request, bDelivered);
	}
	catch (const exception& Error)
	{
		cerr << "선물 저장 실패 " << Error.what() << '\n';

		return Reject_Order(Player, Request.requestId, "선물 저장에 실패했습니다. 새 주문으로 다시 시도하세요.");
	}

	Player.Send(Answer);
	Refresh(Player);

	if (pTarget && bDelivered)
	{
		Refresh(*pTarget);
	}
}

NS_END
