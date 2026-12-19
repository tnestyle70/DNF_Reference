#include "Room_Manager.h"
#include "GameRoom.h"
#include "PlayerStore.h"
#include "World.h"

NS_BEGIN(Server)

CRoom_Manager::CRoom_Manager(CWorld& world)
	: m_World(world)
{
}

CRoom_Manager::~CRoom_Manager() = default;

void CRoom_Manager::Advance_Frame(int64_t iTick, bool bServerTick, bool bContentTick)
{
	for (auto& room : m_Rooms)
	{
		try
		{
			// 결투는 60Hz로 판정하고 두 프레임마다 전송한다. 시전·피격·승패가 바뀌면 바로 보낸다.
			// 일반 방은 30Hz로 위치를 확정하고 전투는 20Hz로 진행한다. 이동·시전 시 10Hz 정기 전송을 기다리지 않는다.
			bool bSend{};
			bool bStartedCast{};

			if (room->Is_Duel())
			{
				bSend = room->Advance_Duel();
			}
			else if (bServerTick || bContentTick)
			{
				bool bMoved{};

				bStartedCast = room->Tick(bServerTick, bContentTick, bMoved);
				bSend = (bContentTick && iTick % 2 == 0) || bStartedCast || bMoved;
			}

			if (bSend)
			{
				for (auto* session : room->clients)
				{
					auto State = room->Snapshot(*session);

					// 새 시전은 경과 0틱에 전송한다. 수련장 검술의 추가 타격만 이전 동작을 이어 보낸다.
					// 이계로 분리된 다른 참가자의 시전은 이 수신자의 표본에 들어가지 않는다.
					assert(!bStartedCast || (room->Is_VenusBattle() && State.players.size() < room->clients.size()) ||
						std::any_of(State.casts.begin(), State.casts.end(),
						[&State](const Shared::STATE_CAST& Cast)
						{
							return Cast.left == Cast.total || (State.practice && Cast.skill == 7 &&
								((Cast.job == 1 && Cast.effectId == "weaponmaster.s") ||
								 (Cast.job == 2 && Cast.effectId == "ghostblade.s")) && Cast.left > 0 && Cast.left < Cast.total);
						}));
					session->Send_Message(move(State));
				}
			}
		}
		catch (const exception& e)
		{
			cerr << "판정 중단 " << e.what() << '\n';
			room->Abort();

			for (auto* session : room->clients)
			{
				session->Notice("전투를 중단했습니다. 저장소와 서버 로그를 확인해 주세요.");
			}
		}
	}
}

bool CRoom_Manager::Queued(const Session& session) const
{
	const auto It = m_RaidQueues.find(session.strServerID);

	return Duel_Queued(session) || (It != m_RaidQueues.end() &&
		find(It->second.begin(), It->second.end(), &session) != It->second.end());
}

bool CRoom_Manager::Duel_Queued(const Session& Player) const
{
	const auto It = m_DuelQueue.find(Player.strServerID);

	return It != m_DuelQueue.end() && It->second == &Player;
}

size_t CRoom_Manager::QueueSize(const Session& Player) const
{
	const auto It = m_RaidQueues.find(Player.strServerID);

	return It == m_RaidQueues.end() ? 0 : It->second.size();
}

void CRoom_Manager::Enter(vector<Session*> sessions, const string& map, const string& mode, uint8_t iDifficulty)
{
	// 기존 방과 대기열에서 빼기 전에 명단 전체를 확인한다.
	if (sessions.empty())
	{
		return;
	}

	const auto& strServerID = sessions.front()->strServerID;

	for (const auto* pMember : sessions)
	{
		if (strServerID.empty() || pMember->strServerID != strServerID)
		{
			return sessions.front()->Notice("같은 서버의 캐릭터만 입장할 수 있습니다.");
		}
	}

	for (auto* session : sessions)
	{
		Remove_FromQueues(*session);
		session->destination = nullptr;

		if (session->room)
		{
			session->room->Leave(*session);
		}
	}

	Remove_EmptyRooms();

	if (map == "dock")
	{
		for (auto* session : sessions)
		{
			Ready_Town(*session, mode).Join_Town(*session);
		}
	}
	else
	{
		m_Rooms.emplace_back(make_unique<CGameRoom>(m_World, sessions, map, mode, iDifficulty));
	}

	for (auto* session : sessions)
	{
		session->Send_Message(session->room->Snapshot(*session));
	}
}

bool CRoom_Manager::Enter_Paradox(Session& Player, uint8_t iGate)
{
	auto* pTown = Player.room;
	if (!pTown || pTown->phase != "town" || Player.strServerID.empty() || !Shared::Paradox_Page(iGate))
	{
		return false;
	}

	// 방 생성자는 세션의 배우와 room을 갱신한다. 방과 차감이 모두 준비될 때까지 마을 명단을 유지한다.
	const auto* pMap = Shared::Paradox_Floor(iGate) <= 2 ? "ruins" : "reef";
	auto TownActor = Player.actor;
	unique_ptr<CGameRoom> pBattle;
	try
	{
		m_Rooms.reserve(m_Rooms.size() + 1);
		pBattle = make_unique<CGameRoom>(m_World, vector<Session*>{&Player}, pMap, "paradox", iGate);
		if (!m_World.store.Pay_Paradox(Player, iGate))
		{
			Player.room = pTown;
			Player.actor = move(TownActor);
			Player.Notice("미궁 입장에 필요한 골드가 부족합니다.");
			return false;
		}
	}
	catch (const exception& e)
	{
		Player.room = pTown;
		Player.actor = move(TownActor);
		cerr << "미궁 입장 실패 " << e.what() << '\n';
		Player.Notice("미궁 입장을 준비하지 못했습니다.");
		return false;
	}

	pTown->Leave(Player);
	Player.destination = nullptr;
	Player.room = m_Rooms.emplace_back(move(pBattle)).get();
	Remove_EmptyRooms();
	return true;
}

void CRoom_Manager::Handle_TownEntry(Session& session, const string& mode)
{
	if (mode == "duel")
	{
		return Match_Duel(session);
	}

	if (mode == "dungeon" || mode == "practice")
	{
		return Enter({&session}, "reef", mode == "practice" ? mode : "normal");
	}

	if (mode == "raid")
	{
		return Enter({&session}, "vault", mode);
	}

	if (mode == "harbor")
	{
		return Enter({&session}, "harbor", mode);
	}

	if (mode == "match")
	{
		auto& Queue = m_RaidQueues[session.strServerID];
		Queue.push_back(&session);
		session.actor["move"] = nullptr;
		session.destination = nullptr;

		if (Queue.size() == 4)
		{
			// Enter가 원래 대기열을 비우므로 명단은 값으로 전달한다.
			return Enter(Queue, "vault");
		}

		return session.Send_Message(session.room->Snapshot(session));
	}

	session.Notice("현재 상태에서 실행할 수 없는 요청입니다.");
}

void CRoom_Manager::Disconnect(Session& session)
{
	Remove_FromQueues(session);

	if (session.room)
	{
		session.room->Leave(session);
		session.room = nullptr;
		Remove_EmptyRooms();
	}
}

void CRoom_Manager::Match_Duel(Session& Player)
{
	// 같은 서버의 첫 신청자가 항상 왼쪽에서 시작한다.
	const auto [It, bFirst] = m_DuelQueue.emplace(Player.strServerID, &Player);

	if (bFirst)
	{
		Player.actor["move"] = nullptr;
		Player.destination = nullptr;

		return Player.Send_Message(Player.room->Snapshot(Player));
	}

	Enter({It->second, &Player}, "arena", "duel");
}

void CRoom_Manager::Remove_FromQueues(Session& Player)
{
	// 다른 사람이 같은 서버를 떠나더라도 남은 신청은 지우지 않는다.
	const auto It = m_RaidQueues.find(Player.strServerID);

	if (It != m_RaidQueues.end())
	{
		erase(It->second, &Player);

		if (It->second.empty())
		{
			m_RaidQueues.erase(It);
		}
	}

	if (Duel_Queued(Player))
	{
		m_DuelQueue.erase(Player.strServerID);
	}
}

void CRoom_Manager::Remove_EmptyRooms()
{
	for (auto it = m_Rooms.begin(); it != m_Rooms.end();)
	{
		if ((*it)->clients.empty())
		{
			it = m_Rooms.erase(it);
		}
		else
		{
			++it;
		}
	}
}

// 같은 서버·채널에서도 일반 마을, 베누스 대기실, 항구 갑판은 각각 별도 방이다.
CGameRoom& CRoom_Manager::Ready_Town(const Session& Player, const string& strMode)
{
	for (const auto& pRoom : m_Rooms)
	{
		if (pRoom->map == "dock" && pRoom->strServerID == Player.strServerID &&
			pRoom->iChannel == Player.iChannel && pRoom->Town_Mode() == strMode)
		{
			return *pRoom;
		}
	}

	auto& pTown = m_Rooms.emplace_back(make_unique<CGameRoom>(m_World, vector<Session*>{}, "dock", strMode));
	pTown->iChannel = Player.iChannel;
	pTown->strServerID = Player.strServerID;

	return *pTown;
}

NS_END
