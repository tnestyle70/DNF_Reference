#include "GameRoom.h"
#include "World.h"
#include "PlayerStore.h"

NS_BEGIN(Server)

// 편집기의 메모리 방은 실제 판정 코드를 한 번 통과한 뒤 정지한다. 빈 ID는 해당 외형의 한 주기다.
bool CGameRoom::Set_PracticeVenusPattern(uint8_t iGate, uint8_t iPhase, const string& strID)
{
	const auto& Branches = m_World.Catalog.VenusPatterns;
	const auto Branch = Branches.find({iGate, iPhase});

	if (!m_World.store.Is_InMemory() || map != "vault" || !m_Boss || Branch == Branches.end() ||
		m_Enemies.empty() || m_Enemies.front().at("kind") != "warden")
	{
		return false;
	}

	int32_t iEnd{};
	for (const auto& Pattern : Branch->second)
	{
		if (strID.empty() || Pattern.strID == strID)
		{
			const auto iLast = Pattern.iStartTick + Pattern.iWindupTicks + max(8, Pattern.iLogicDurationTicks);
			iEnd = max(iEnd, strID.empty() ? max(iLast, Pattern.iPeriodTicks) : iLast);
		}
	}

	if (!iEnd)
	{
		return false;
	}

	m_Navigation.Load(vector<string>(Shared::g_iMapHeight, string(Shared::g_iMapWidth, '.')));
	m_iVenusGate = iGate;
	m_iVenusDifficulty = 1;
	m_iPracticeVenusPhase = iPhase;
	m_strPracticeVenusID = strID;
	m_strRewardBoss.clear();
	auto& Boss = m_Enemies.front();
	Boss["maxHp"] = 4000;
	Boss["hp"] = 4000 - (iPhase - 1) * 1000;
	Set_PracticePattern(iEnd);
	return true;
}

// 레이드별 대기실은 별개 방이다. 파티 생성, 초대, 수락과 출발 검증은 같은 경로를 거친다.
// 클라이언트가 보내는 것은 행동과 초대 대상, 출발 난이도뿐이다. 참가자 명단은 서버가 정한다.
void CWorld::Handle_Venus(Session& Player, const Shared::C2S_VENUS& Request)
{
	auto& Room = *Player.room;

	if (!Room.Contains(Player) || ((Request.action == Shared::VENUS_ACTION::INVITE) != !Request.target.empty()) ||
		(Request.action == Shared::VENUS_ACTION::START
			? Request.difficulty < 1 || Request.difficulty > 3
			: Request.difficulty != 0))
	{
		return Player.Notice("레이드 요청 정보를 확인하세요.");
	}

	const bool bHarbor = Room.Is_HarborLobby();
	const bool bLobby = bHarbor || Room.Is_VenusLobby();

	if (Request.action == Shared::VENUS_ACTION::RETURN && (bLobby || Room.Is_VenusBattle() || Room.map == "harbor"))
	{
		m_Market.Leave(Player);
		return m_Rooms.Enter({&Player}, "dock", bLobby ? "normal" : Room.Town_Mode());
	}

	if (Room.map != "dock" || Room.phase != "town")
	{
		return Player.Notice("마을에서만 레이드 입장을 준비할 수 있습니다.");
	}

	if (!bLobby)
	{
		if (Request.action != Shared::VENUS_ACTION::TRAVEL && Request.action != Shared::VENUS_ACTION::HARBOR_TRAVEL)
		{
			return Player.Notice("레이드 대기 마을로 먼저 이동하세요.");
		}

		m_Market.Leave(Player);
		return m_Rooms.Enter({&Player}, "dock", Request.action == Shared::VENUS_ACTION::HARBOR_TRAVEL ? "harbor" : "venus");
	}

	if (bHarbor && Request.action == Shared::VENUS_ACTION::START && Request.difficulty != 1)
	{
		return Player.Notice("항구 레이드는 기본 난이도로 출발합니다.");
	}

	// 마지막 참가자가 나가면 기존 마을 방이 소멸할 수 있다. 명단을 복사해 받은 뒤 방을 전환한다.
	auto Party = Room.Handle_VenusParty(Player, Request);
	if (Party.empty())
	{
		return;
	}

	// 파티장이 출발한 경우에도 모든 참가자의 이전 마을 교환·초대 상태를 먼저 종료한다.
	for (auto* pMember : Party)
	{
		m_Market.Leave(*pMember);
	}

	m_Rooms.Enter(move(Party), bHarbor ? "harbor" : "vault", bHarbor ? "harborParty" : "venus", Request.difficulty);
}

// 파티장부터 배치해야 마을 표시 순서와 전투의 첫 번째 배우가 같다.
vector<Session*> CGameRoom::Venus_Members(const string& strLeader) const
{
	vector<Session*> Party;

	if (strLeader.empty())
	{
		return Party;
	}

	for (auto* pMember : clients)
	{
		if (pMember->strVenusLeader != strLeader)
		{
			continue;
		}

		if (pMember->account == strLeader)
		{
			Party.insert(Party.begin(), pMember);
		}
		else
		{
			Party.push_back(pMember);
		}
	}

	return Party;
}

// 명시적 탈퇴, 대기 마을 이탈, 소켓 종료가 같은 정리를 거친다. 파티장이 떠나면 초대도 함께 취소한다.
void CGameRoom::Leave_VenusParty(Session& Player)
{
	if (Player.strVenusLeader == Player.account)
	{
		for (auto* pOther : clients)
		{
			if (pOther->strVenusInvite == Player.account)
			{
				pOther->strVenusInvite.clear();
			}

			if (pOther->strVenusLeader == Player.account)
			{
				pOther->strVenusLeader.clear();
			}
		}
	}

	Player.strVenusLeader.clear();
	Player.strVenusInvite.clear();
}

vector<Session*> CGameRoom::Handle_VenusParty(Session& Player, const Shared::C2S_VENUS& Request)
{
	const auto Deny = [&Player](const char* pReason)
	{
		Player.Notice(pReason);

		return vector<Session*>{};
	};

	const auto Find = [this](const string& strID) -> Session*
	{
		for (auto* pOther : clients)
		{
			if (pOther->account == strID && pOther->room == this && !pOther->closing)
			{
				return pOther;
			}
		}

		return nullptr;
	};

	switch (Request.action)
	{
	case Shared::VENUS_ACTION::CREATE:
		if (!Player.strVenusLeader.empty() || !Player.strVenusInvite.empty())
		{
			return Deny("이미 가입한 파티 또는 받은 초대가 있습니다.");
		}

		Player.strVenusLeader = Player.account;
		break;
	case Shared::VENUS_ACTION::INVITE:
	{
		if (Player.strVenusLeader != Player.account || Venus_Members(Player.account).size() >= 4)
		{
			return Deny("빈자리가 있는 파티의 파티장만 초대할 수 있습니다.");
		}

		auto* pGuest = Find(Request.target);

		if (!pGuest || pGuest == &Player || !pGuest->strVenusLeader.empty() || !pGuest->strVenusInvite.empty())
		{
			return Deny("같은 대기 마을에서 파티에 속하지 않은 모험가를 선택하세요.");
		}

		pGuest->strVenusInvite = Player.account;
		break;
	}
	case Shared::VENUS_ACTION::ACCEPT:
	case Shared::VENUS_ACTION::DECLINE:
	{
		if (Player.strVenusInvite.empty() || !Player.strVenusLeader.empty())
		{
			return Deny("응답할 파티 초대가 없습니다.");
		}

		auto* pLeader = Find(Player.strVenusInvite);

		Player.strVenusInvite.clear();

		if (!pLeader || pLeader->strVenusLeader != pLeader->account)
		{
			return Deny("이미 종료된 파티입니다.");
		}

		if (Request.action == Shared::VENUS_ACTION::ACCEPT)
		{
			const auto iSize = Venus_Members(pLeader->account).size();

			if (iSize >= 4)
			{
				return Deny("파티에 빈자리가 없습니다.");
			}

			Player.strVenusLeader = pLeader->account;

			if (iSize == 3)
			{
				for (auto* pGuest : clients)
				{
					if (pGuest->strVenusInvite == pLeader->account)
					{
						pGuest->strVenusInvite.clear();
					}
				}
			}
		}
		else
		{
			pLeader->Notice(Player.profile.at("name").get<string>() + " 님이 파티 초대를 거절했습니다.");
		}

		break;
	}
	case Shared::VENUS_ACTION::LEAVE:
		if (Player.strVenusLeader.empty())
		{
			return Deny("현재 가입한 파티가 없습니다.");
		}

		Leave_VenusParty(Player);
		break;
	case Shared::VENUS_ACTION::START:
	{
		// 항구에서 혼자 출발할 때만 파티 생성 단계를 생략한다. 초대에 응답 중인 사람은 먼저 거절한다.
		if (Is_HarborLobby() && Player.strVenusLeader.empty() && Player.strVenusInvite.empty())
		{
			return {&Player};
		}

		if (Player.strVenusLeader != Player.account)
		{
			return Deny("파티장만 레이드를 시작할 수 있습니다.");
		}

		auto Party = Venus_Members(Player.account);

		if (Party.empty() || Party.size() > 4 || Party.front() != &Player)
		{
			return Deny("파티 구성을 확인하세요.");
		}

		for (auto* pMember : Party)
		{
			if (pMember->closing || pMember->room != this || pMember->strServerID != strServerID ||
				pMember->iChannel != iChannel || m_World.Queued(*pMember))
			{
				return Deny("모든 파티원이 같은 대기 마을에 있어야 합니다.");
			}
		}

		return Party;
	}
	default:
		return Deny("대기 마을에서 실행할 수 없는 요청입니다.");
	}

	Publish_VenusState();

	return {};
}

void CGameRoom::Publish_VenusState() const
{
	for (auto* pMember : clients)
	{
		if (!pMember->closing)
		{
			pMember->Send_Message(Snapshot(*pMember));
		}
	}
}

void CGameRoom::Write_VenusState(const Session& Player, Shared::S2C_STATE& State) const
{
	auto& Venus = State.venus;
	Venus.lobby = Is_VenusLobby();
	Venus.harborLobby = Is_HarborLobby();
	Venus.gate = m_iVenusGate;
	Venus.difficulty = m_iVenusDifficulty;

	if (Venus.lobby || Venus.harborLobby)
	{
		Venus.leader = Player.strVenusLeader;
		Venus.inviteFrom = Player.strVenusInvite;

		for (const auto* pMember : Venus_Members(Venus.leader))
		{
			Venus.members.push_back(pMember->account);
		}

		State.party = static_cast<uint16_t>(Venus.members.empty() ? 1 : Venus.members.size());

		return;
	}

	// 전투 중 퇴장한 자리는 지원병으로 채우지 않는다. 남은 첫 참가자가 다음 관문을 연다.
	Venus.leader = clients.front()->account;

	for (const auto* pMember : clients)
	{
		Venus.members.push_back(pMember->account);
	}

	Venus.rewarded = m_iVenusGate == 3 && phase == "victory" && !State.clearWeapon.empty();
}

void CGameRoom::Next_VenusGate(Session& Player)
{
	if (clients.front() != &Player || phase != "roomClear" || m_iVenusGate >= 3)
	{
		return Player.Notice("파티장만 다음 관문을 열 수 있습니다.");
	}

	++m_iVenusGate;
	Start("vault");
	Publish_VenusState();
}

// 참고본용 난이도다. 각 관문에 진입한 인원과 난이도로 보스 체력을 한 번 정한다.
void CGameRoom::Ready_VenusGate()
{
	m_strRewardBoss = m_iVenusGate == 3 ? "venus" : "";

	const int64_t iGate = 20 + 10 * m_iVenusGate;
	const int64_t iPlayers = 100 + 50 * (static_cast<int64_t>(clients.size()) - 1);
	const int64_t iDifficulty = 100 + 25 * (m_iVenusDifficulty - 1);

	for (auto& Enemy : m_Enemies)
	{
		if (Enemy.at("kind") == "warden")
		{
			const int64_t iBase = m_World.Catalog.Monsters.at("warden").iMaxHP;
			const int32_t iHP = static_cast<int32_t>((iBase * iGate * iPlayers * iDifficulty + 999999) / 1000000);

			Enemy["hp"] = iHP;
			Enemy["maxHp"] = iHP;
		}
	}
}

NS_END
