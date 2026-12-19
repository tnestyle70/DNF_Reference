#pragma once

#include "ServerTypes.h"

NS_BEGIN(Server)

class CWorld;
class CLobby;

// 월드 스레드에서만 호출한다. 진행 중인 두 사람의 제안은 여기에, 이미 확정한 재산과 매물은 DB에 둔다.
class CMarket final
{
public:
	CMarket(CWorld& World, CLobby& Lobby);
	CMarket(const CMarket&) = delete;
	CMarket& operator=(const CMarket&) = delete;

public:
	// 월드 한 틱마다 만료된 거래를 닫는다. 퇴장한 사람의 거래는 그 즉시 닫는다.
	void Tick();
	void Leave(Session& Player);

	// 패킷을 경매, 선물, 양자 교환 중 하나로 보낸다.
	bool Handle(Session& Player, const Shared::TCP_MESSAGE& Command);

private:
	// 초대부터 종료까지 양쪽이 같은 변경 번호를 본다. 세션은 CWorld::Disconnect가 Leave를 호출할 때까지 빌린다.
	struct TRADE final
	{
		Session* pInviter{};
		Session* pGuest{};
		Shared::TRADE_OFFER InviterOffer;
		Shared::TRADE_OFFER GuestOffer;
		uint64_t iRevision{};
		int64_t iExpires{};
		bool bOpen{};
	};
	using TRADE_ITERATOR = list<TRADE>::iterator;

private:
	bool In_Town(const Session& Player) const;
	bool Same_Town(const Session& First, const Session& Second) const;
	Session* Find_Target(const Session& Player, const string& strName) const;
	void Refresh(Session& Player) const;
	void Reject_Order(Session& Player, const Shared::REQUEST_ID& ID, const string& strReason) const;
	void Handle_Auction(Session& Player, const Shared::C2S_AUCTION& Request);
	void Handle_Gift(Session& Player, const Shared::C2S_GIFT& Request);

	// 두 참가자를 찾아 제안의 변경 번호와 확인 상태를 검사한 뒤 결과를 양쪽에 알린다.
	TRADE_ITERATOR Find_Trade(const Session& Player);
	void Handle_Trade(Session& Player, const Shared::C2S_TRADE& Request);
	void Invite(Session& Player, const string& strTarget);
	void Change_Offer(TRADE& Trade, Session& Player, const Shared::C2S_TRADE& Request);
	void Confirm(TRADE_ITERATOR It, Session& Player);
	void Publish(TRADE& Trade, const string& strMessage, bool bChanged);
	void Send_Trade(const TRADE& Trade, const string& strMessage, bool bClosed) const;
	void Close_Trade(TRADE_ITERATOR It, const string& strMessage);

private:
	CWorld& m_World;
	CLobby& m_Lobby;
	// 한 거래를 닫아도 다른 거래를 가리키는 순회자가 유지된다.
	list<TRADE> m_Trades;
	uint64_t m_iRevision{};
};

NS_END
