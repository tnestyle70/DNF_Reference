#include "EditorSession.h"
#include "GameRoom.h"
#include "DuelFrames.h"

NS_BEGIN(DnfStudio)

// F1으로 Town을 골라 만든 세션만 연습 대상으로 삼는다. 실서버 접속과 캐릭터 생성 체험에는 지급하지 않는다.
bool CEditorSession::Can_PracticeTown() const
{
	return m_bPracticeTown && m_Player.room && m_Player.room->phase == "town" &&
		m_Player.owner == "p1/0" && !m_Player.trial && !m_Player.closing && !m_World.Queued(m_Player);
}

bool CEditorSession::Grant_Currency(int32_t iGold, int32_t iSera)
{
	if (!Can_PracticeTown() || !m_Store.Grant_PracticeCurrency(m_Player.owner, iGold, iSera))
	{
		return false;
	}

	// HUD와 실제 주문은 같은 커밋 결과를 읽어야 한다. UI의 표시 숫자만 바꾸면 다음 틱에 원래 값이 돌아온다.
	m_Player.profile = m_Store.Load(m_Player.owner);
	m_Player.Send_Message(m_Player.room->Snapshot(m_Player));

	return true;
}

bool CEditorSession::Join_Partner()
{
	// 거래 버튼을 처음 누를 때만 준비한다. 결투를 먼저 했다면 마을로 돌아온 P2를 그대로 사용한다.
	const auto& Trade = m_Replication.Get_Trade();

	if (!Can_PracticeTown() || m_bMarketPrepared || (Trade && Trade->state != Shared::TRADE_STATE::CLOSED) ||
		!Ready_Partner())
	{
		return false;
	}

	// 실습용 매물도 실제 상점에서 구한다. 저작본에서 가격을 바꿔도 첫 매물을 준비할 비용은 확보한다.
	const auto iPrice = m_Catalog.Items.at("potion").iPrice;

	if (!m_Store.Grant_PracticeCurrency(m_Partner.owner, max(PRACTICE_GOLD, iPrice), 0))
	{
		return false;
	}

	Shared::C2S_BUY Buy;
	Buy.requestId.Bytes[0] = 1;
	Buy.item = "potion";
	Handle(m_Partner, Buy);
	Shared::C2S_AUCTION Sell;
	Sell.action = Shared::AUCTION_ACTION::REGISTER;
	Sell.requestId.Bytes[0] = 2;
	Sell.item = Buy.item;
	Sell.price = min(30u, m_Catalog.Market.iMaxPrice);
	Handle(m_Partner, Sell);

	// 주문을 보냈다는 사실만으로 버튼을 숨기면 등록 실패 때 다시 신청할 수 없다. 해당 영수증을 구분한다.
	for (const auto& Reply : m_PartnerReplies)
	{
		const auto* pReceipt = get_if<Shared::S2C_RECEIPT>(&Reply);

		if (pReceipt && pReceipt->requestId == Sell.requestId && pReceipt->ok)
		{
			m_bMarketPrepared = true;
			break;
		}
	}

	m_Player.Send_Message(m_Player.room->Snapshot(m_Player));

	return m_bMarketPrepared;
}

// P로 먼저 매칭을 신청한 경우도 허용한다. 이때 교환·지급은 여전히 Can_PracticeTown에서 거절한다.
bool CEditorSession::Can_StartDuel() const
{
	const auto& Trade = m_Replication.Get_Trade();

	if (Trade && Trade->state != Shared::TRADE_STATE::CLOSED)
	{
		return false;
	}

	return Can_PracticeTown() || (m_bPracticeTown && m_Player.room && !m_Player.closing && m_World.Duel_Queued(m_Player));
}

bool CEditorSession::Start_Duel()
{
	// 판단 1. P2가 이미 거래 연습에 참여했다면 계정, 물품과 지갑을 유지한다. 다른 방에 있다면 빼오지 않는다.
	if (!Can_StartDuel() || !Ready_Partner())
	{
		return false;
	}

	// 판단 2. 일반 결투장과 동일한 명령을 순서대로 보낸다. P로 신청한 사람을 다시 대기열에 넣지 않는다.
	const Shared::C2S_ENTER Enter{Shared::ROOM_MODE::DUEL};

	if (!m_World.Duel_Queued(m_Player))
	{
		Handle(Enter);
	}

	if (!m_World.Duel_Queued(m_Player))
	{
		return false;
	}

	Handle(m_Partner, Enter);

	if (!m_Player.room || m_Player.room != m_Partner.room || !m_Player.room->Is_Duel())
	{
		// P2 입장이 거절되었으면 상대 없는 대기열을 남기지 않는다.
		if (m_World.Duel_Queued(m_Player))
		{
			Handle(Shared::C2S_RETURN_TOWN{});
		}

		if (m_World.Duel_Queued(m_Partner))
		{
			Handle(m_Partner, Shared::C2S_RETURN_TOWN{});
		}

		return false;
	}

	m_iPartnerNextTick = m_World.tick;
	m_bPartnerLaunch = true;

	return true;
}

// 초당 네 번까지 같은 방의 서버 스냅샷을 보고 접근한다. 기술과 이동 모두 일반 패킷으로 제출하므로
// 피격·기상 중 입력 잠금, 공격 사거리와 재사용 대기시간은 제품 서버의 판정에 맡긴다.
void CEditorSession::Update_DuelPartner()
{
	auto* pRoom = m_Partner.room;

	if (!pRoom || pRoom != m_Player.room || !pRoom->Is_Duel() || pRoom->phase != "battle" ||
		m_World.tick < m_iPartnerNextTick || !pRoom->Can_DuelAct(m_Partner))
	{
		return;
	}

	m_iPartnerNextTick = m_World.tick + Shared::TICKS_PER_SECOND / 4;

	const auto State = pRoom->Snapshot(m_Partner);
	const Shared::STATE_ACTOR* pSelf = nullptr;
	const Shared::STATE_ACTOR* pTarget = nullptr;

	for (const auto& Actor : State.players)
	{
		if (Actor.id == State.me)
		{
			pSelf = &Actor;
		}
		else if (Actor.id == m_Player.account)
		{
			pTarget = &Actor;
		}
	}

	if (!pSelf || !pTarget)
	{
		return;
	}

	// 띄우기와 기본 공격을 번갈아 사용한다. 두 칸 거리를 남겨 사용자가 전방과 높이 판정을 관찰할 수 있게 한다.
	const uint8_t iSkill = m_bPartnerLaunch ? 6 : 0;

	if (iSkill >= State.cooldowns.size())
	{
		return;
	}

	const auto& Skill = Shared::Get_DuelSkill(State.job, iSkill);
	const int dx = pSelf->x - pTarget->x;
	const int dy = pSelf->y - pTarget->y;

	if (abs(dx) > Skill.reach || abs(dy) > Skill.lane)
	{
		const int x = pTarget->x + clamp(dx, -2, 2);

		Handle(m_Partner, Shared::C2S_WALK{x, pTarget->y});
		return;
	}

	if (!State.cooldowns[iSkill])
	{
		Handle(m_Partner, Shared::C2S_ATTACK{iSkill});
		m_bPartnerLaunch = !m_bPartnerLaunch;
		m_iPartnerNextTick = m_World.tick + Shared::TICKS_PER_SECOND;
	}
}

void CEditorSession::Update_Partner()
{
	// 서버가 보내는 상태는 이 상대의 화면에 그리지 않는다. 한 프레임의 마지막 교환 상태만 남겨
	// 이미 취소되거나 수정된 제안에 답하지 않도록 한다. 응답 중 큐가 다시 늘 수 있으므로 먼저 비운다.
	optional<Shared::S2C_TRADE> Last;

	for (const auto& Reply : m_PartnerReplies)
	{
		if (const auto* pTrade = get_if<Shared::S2C_TRADE>(&Reply))
		{
			Last = *pTrade;
		}
	}

	m_PartnerReplies.clear();

	// 결과창에서는 상대의 이름과 체력을 유지한다. 사용자가 기권 또는 귀환한 뒤에만 P2도 같은 명령으로 복귀한다.
	if (m_Partner.room->Is_Duel() && m_Player.room != m_Partner.room)
	{
		Handle(m_Partner, Shared::C2S_RETURN_TOWN{});

		if (m_Player.room && m_Player.room == m_Partner.room)
		{
			m_Player.Send_Message(m_Player.room->Snapshot(m_Player));
		}

		return;
	}

	if (!Last || !Can_PracticeTown())
	{
		return;
	}

	// 교환 신청을 받아 한 번 제안한다. 사용자가 최종 확인한 뒤에만 같은 변경 번호로 답한다.
	Shared::C2S_TRADE Response;
	Response.revision = Last->revision;

	if (Last->state == Shared::TRADE_STATE::INCOMING)
	{
		Response.action = Shared::TRADE_ACTION::ACCEPT;
	}
	else if (Last->state == Shared::TRADE_STATE::OPEN && Last->mine.gold == 0)
	{
		Response.action = Shared::TRADE_ACTION::OFFER;
		Response.gold = min(10u, m_Catalog.Market.iMaxPrice);
	}
	else if (Last->state == Shared::TRADE_STATE::OPEN && Last->theirs.confirmed && !Last->mine.confirmed)
	{
		Response.action = Shared::TRADE_ACTION::CONFIRM;
	}
	else
	{
		return;
	}

	Handle(m_Partner, Response);
}

// 입장 목적과 무관하게 같은 메모리 계정 하나만 사용한다. 로그인만으로는 재화·매물에 손대지 않는다.
bool CEditorSession::Ready_Partner()
{
	if (!Has_Partner())
	{
		if (!m_Store.Create("p2/0", PRACTICE_PARTNER, "base", 0))
		{
			return false;
		}

		Handle(m_Partner, Shared::C2S_HELLO{Shared::PROTOCOL_VERSION});
		Handle(m_Partner, Shared::C2S_LOGIN{"p2", "cain", 0});
	}

	return m_Partner.room && m_Partner.room == m_Player.room && !m_Partner.closing && !m_World.Queued(m_Partner);
}

NS_END
