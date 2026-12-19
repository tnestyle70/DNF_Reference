#include "Replication.h"

NS_BEGIN(Client)

// 메시지에서 필요한 값을 옮긴 뒤 해당 목록의 갱신 번호만 올린다. 화면은 이 번호로 이전 표본과 구분한다.
bool_t CReplication::Apply(Shared::TCP_MESSAGE& message)
{
	if (auto* servers = get_if<Shared::S2C_SERVER_LIST>(&message))
	{
		m_Servers = move(servers->servers);
		++m_ServerRevision;
	}
	else if (auto* slots = get_if<Shared::S2C_SLOT_LIST>(&message))
	{
		m_Slots = move(*slots);
		++m_SlotRevision;
	}
	else if (auto* welcome = get_if<Shared::S2C_WELCOME>(&message))
	{
		if (!m_ChatMessages.empty())
		{
			m_ChatMessages.clear();
			++m_ChatRevision;
		}

		m_NoticeHistory.clear();
		++m_iNoticeRevision;
		m_Notice.clear();
		m_NoticeUntil = {};
		m_Token = welcome->token;
		m_State.reset();
		++m_StateRevision;
	}
	else if (auto* state = get_if<Shared::S2C_STATE>(&message))
	{
		if (!m_Token)
		{
			return false;
		}

		// 다른 채널에서도 마을 맵 이름은 dock이다. 이전 방의 대화를 함께 표시하지 않는다.
		if (m_State && (m_State->map != state->map || m_State->channel != state->channel ||
						m_State->venus.lobby != state->venus.lobby || m_State->venus.harborLobby != state->venus.harborLobby ||
						m_State->practice != state->practice))
		{
			m_ChatMessages.clear();
			++m_ChatRevision;
		}

		m_State = move(*state);
		++m_StateRevision;
	}
	else if (auto* chat = get_if<Shared::S2C_CHAT>(&message))
	{
		// 수신한 한 줄을 deque가 소유한다. 새 줄이 들어온 뒤에만 가장 오래된 줄을 비운다.
		// 같은 프레임의 전투 표본과 거래 알림은 그대로 유지하므로 채팅이 이들의 표시 시간을 바꾸지 않는다.
		m_ChatMessages.push_back(move(*chat));

		if (m_ChatMessages.size() > MAX_CHAT_MESSAGES)
		{
			m_ChatMessages.pop_front();
		}

		++m_ChatRevision;
	}
	else if (auto* reject = get_if<Shared::S2C_REJECT>(&message))
	{
		Show_Notice(move(reject->message));
	}
	else if (auto* notice = get_if<Shared::S2C_NOTICE>(&message))
	{
		Show_Notice(move(notice->message));
	}
	else if (auto* receipt = get_if<Shared::S2C_RECEIPT>(&message))
	{
		Show_Notice(receipt->message);
		m_Receipt = move(*receipt);
	}
	else if (auto* auction = get_if<Shared::S2C_AUCTION>(&message))
	{
		// 같은 페이지를 다시 받아도 판매·취소된 행이 있을 수 있으므로 수신한 목록 전체를 교체한다.
		m_Auction = move(*auction);
		++m_AuctionRevision;
	}
	else if (auto* trade = get_if<Shared::S2C_TRADE>(&message))
	{
		// CLOSED는 서버가 보낸 종료 결과다. 거래창이 사유를 읽을 수 있도록 다음 응답 또는 Reset까지 보관한다.
		m_Trade = move(*trade);
		++m_TradeRevision;
	}
	else
	{
		return false;
	}

	return true;
}

void CReplication::Reset()
{
	m_State.reset();
	m_Slots.reset();
	m_Token.reset();
	m_Servers.clear();
	m_ChatMessages.clear();
	m_NoticeHistory.clear();
	++m_iNoticeRevision;
	m_Notice.clear();
	m_NoticeUntil = {};
	m_Receipt.reset();

	// 캐릭터를 다시 고를 때 이전 접속의 매물과 상대방 확인 상태가 남지 않게 한다.
	m_Auction.reset();
	m_Trade.reset();
	++m_AuctionRevision;
	++m_TradeRevision;
	++m_StateRevision;
	++m_SlotRevision;
	++m_ServerRevision;

	// 같은 HUD를 재사용할 때 이전 계정의 문장이 다시 보이지 않도록 비운 목록도 갱신으로 알린다.
	++m_ChatRevision;
}

const Shared::S2C_STATE* CReplication::Get_State() const
{
	return m_State ? &*m_State : nullptr;
}

uint64_t CReplication::Get_StateRevision() const
{
	return m_StateRevision;
}

const deque<Shared::S2C_CHAT>& CReplication::Get_ChatMessages() const
{
	return m_ChatMessages;
}

uint64_t CReplication::Get_ChatRevision() const
{
	return m_ChatRevision;
}

const vector<Shared::SERVER_LIST_ENTRY>& CReplication::Get_Servers() const
{
	return m_Servers;
}

const Shared::S2C_SLOT_LIST* CReplication::Get_Slots() const
{
	return m_Slots ? &*m_Slots : nullptr;
}

const optional<Shared::TOKEN>& CReplication::Get_Token() const
{
	return m_Token;
}

uint64_t CReplication::Get_ServerRevision() const
{
	return m_ServerRevision;
}

uint64_t CReplication::Get_SlotRevision() const
{
	return m_SlotRevision;
}

const optional<Shared::S2C_RECEIPT>& CReplication::Get_Receipt() const
{
	return m_Receipt;
}

const optional<Shared::S2C_AUCTION>& CReplication::Get_Auction() const
{
	return m_Auction;
}

uint64_t CReplication::Get_AuctionRevision() const
{
	return m_AuctionRevision;
}

const optional<Shared::S2C_TRADE>& CReplication::Get_Trade() const
{
	return m_Trade;
}

uint64_t CReplication::Get_TradeRevision() const
{
	return m_TradeRevision;
}

string_view CReplication::Get_RecentNotice() const
{
	return chrono::steady_clock::now() < m_NoticeUntil ? string_view(m_Notice) : string_view{};
}

const deque<string>& CReplication::Get_NoticeHistory() const
{
	return m_NoticeHistory;
}

uint64_t CReplication::Get_NoticeRevision() const
{
	return m_iNoticeRevision;
}

const string& CReplication::Get_Notice() const
{
	return m_Notice;
}

void CReplication::Clear_Notice()
{
	m_Notice.clear();
}

void CReplication::Show_Notice(string message)
{
	if (!message.empty())
	{
		m_NoticeHistory.push_back(message);

		if (m_NoticeHistory.size() > 50)
		{
			m_NoticeHistory.pop_front();
		}

		++m_iNoticeRevision;
	}

	m_Notice = move(message);
	m_NoticeUntil = chrono::steady_clock::now() + chrono::seconds(3);
}

NS_END
