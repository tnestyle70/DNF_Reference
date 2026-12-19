#pragma once

#include "Client_Defines.h"
#include "PacketMessages.h"

NS_BEGIN(Client)

// 네트워크 스레드가 없다. 프레임 시작에 받은 완성 메시지만 반영하고 각 화면은 다음 Tick 전까지 결과를 차용한다.
class CReplication final
{
public:
	// 완성된 메시지 한 건을 해당 종류의 보관함에 반영한다.
	bool_t Apply(Shared::TCP_MESSAGE& message);

	void Reset();

	const Shared::S2C_STATE* Get_State() const;
	uint64_t Get_StateRevision() const;

	// HUD는 수신 순서대로 읽는다. 가장 오래된 줄이 빠져도 개수는 같으므로 갱신 여부는 번호로 판단한다.
	const deque<Shared::S2C_CHAT>& Get_ChatMessages() const;
	uint64_t Get_ChatRevision() const;

	// 서버 선택과 캐릭터 선택은 서로 다른 목록의 갱신 번호를 쓴다.
	const vector<Shared::SERVER_LIST_ENTRY>& Get_Servers() const;
	const Shared::S2C_SLOT_LIST* Get_Slots() const;
	const optional<Shared::TOKEN>& Get_Token() const;
	uint64_t Get_ServerRevision() const;
	uint64_t Get_SlotRevision() const;

	// 거래 화면은 자기 응답이 바뀔 때에만 선택 중인 매물과 제안을 다시 대조한다.
	const optional<Shared::S2C_RECEIPT>& Get_Receipt() const;
	const optional<Shared::S2C_AUCTION>& Get_Auction() const;
	uint64_t Get_AuctionRevision() const;
	const optional<Shared::S2C_TRADE>& Get_Trade() const;
	uint64_t Get_TradeRevision() const;

	// 메인 스레드가 수신한 시점부터 3초 동안만 공통 필드 알림을 그린다.
	string_view Get_RecentNotice() const;

	// 한 프레임에 도착한 여러 공지도 순서대로 남긴다. HUD의 3초 표시와 수명을 나눈다.
	const deque<string>& Get_NoticeHistory() const;
	uint64_t Get_NoticeRevision() const;

	const string& Get_Notice() const;
	void Clear_Notice();

private:
	void Show_Notice(string message);

private:
	optional<Shared::S2C_STATE> m_State;
	optional<Shared::S2C_RECEIPT> m_Receipt;
	// 두 창은 서로 독립적으로 갱신된다. 수신 횟수와 서버가 제안 유효성 검사에 쓰는 revision을 구분한다.
	optional<Shared::S2C_AUCTION> m_Auction;
	optional<Shared::S2C_TRADE> m_Trade;
	uint64_t m_AuctionRevision{}, m_TradeRevision{};
	optional<Shared::S2C_SLOT_LIST> m_Slots;
	optional<Shared::TOKEN> m_Token;
	vector<Shared::SERVER_LIST_ENTRY> m_Servers;
	// 필드 레벨을 교체해도 같은 접속의 대화는 유지한다. Reset에서 다음 접속과 분리한다.
	static constexpr size_t MAX_CHAT_MESSAGES = 200;
	deque<Shared::S2C_CHAT> m_ChatMessages;
	uint64_t m_ChatRevision{};
	deque<string> m_NoticeHistory;
	uint64_t m_iNoticeRevision{};
	string m_Notice;
	chrono::steady_clock::time_point m_NoticeUntil{};
	uint64_t m_StateRevision{}, m_SlotRevision{}, m_ServerRevision{};
};

NS_END
