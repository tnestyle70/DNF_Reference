#pragma once

#include "ServerTypes.h"

NS_BEGIN(Server)

class CWorld;

// 월드 스레드가 방의 수명과 매칭 대기열을 소유한다. 방 이동 중에는 세션 자체가 살아 있다.
class CRoom_Manager final
{
public:
	// 생성과 소멸
	explicit CRoom_Manager(CWorld& world);
	~CRoom_Manager();

public:
	// 결투 방은 매 프레임, 일반 방은 월드 틱마다 판정을 진행하고 상태를 전송한다.
	void Advance_Frame(int64_t iTick, bool bServerTick, bool bContentTick);

	// 외부에서 조회하는 매칭 상태
	bool Queued(const Session& session) const;
	bool Duel_Queued(const Session& Player) const;
	size_t QueueSize(const Session& Player) const;

	// 방 입장과 퇴장
	void Enter(vector<Session*> sessions, const string& map, const string& mode = "normal", uint8_t iDifficulty = 0);
	bool Enter_Paradox(Session& Player, uint8_t iGate);
	void Handle_TownEntry(Session& session, const string& mode);
	void Disconnect(Session& session);

private:
	// 대기열 관리와 빈 방 정리
	void Match_Duel(Session& Player);
	void Remove_FromQueues(Session& Player);
	void Remove_EmptyRooms();

private:
	// 대기 중인 세션을 참조하고 실제 방은 이 관리자가 소유한다.
	CWorld& m_World;
	// 같은 서버의 여러 채널에서 신청한 네 명을 접수 순서대로 보낸다.
	map<string, vector<Session*>> m_RaidQueues;
	// 같은 서버 두 번째 신청자가 들어오는 즉시 대결한다. 대기자는 서버마다 한 명만 남는다.
	map<string, Session*> m_DuelQueue;
	vector<unique_ptr<CGameRoom>> m_Rooms;

private:
	// 마을 생성과 초기화
	CGameRoom& Ready_Town(const Session& Player, const string& strMode);
};

NS_END
