#pragma once

#include "Catalog.h"
#include "Lobby.h"
#include "DatagramMessages.h"
#include "Room_Manager.h"
#include "RoomChat.h"
#include "Market.h"

NS_BEGIN(Server)

class CPlayerStore;

// CServerApp이 한 월드 스레드에서 세션별 명령과 시간을 순서대로 전달한다.
// 명령의 허용 시점은 이곳에서 검사하고 전투 판정은 방이, 저장 결과는 CPlayerStore가 확정한다.
class CWorld final
{
public:
	CWorld(const GAME_CATALOG& Catalog, CPlayerStore& playerStore);
	~CWorld();

public:
	// 실시간 루프는 60Hz 한 프레임, 수동 tick 명령은 게시본 한 틱만큼 같은 시계를 진행한다.
	void Advance_Frame();
	void Tick();
	uint64_t Frame() const;

	// 세션별 TCP 명령을 검사한 뒤 방과 저장소에 넘긴다. UDP 이동은 토큰으로 세션을 찾는다.
public:
	void Handle(Session& Player, const Shared::TCP_MESSAGE& Command);
	bool Move(const Shared::DATAGRAM_MOVE& move);

private:
	void Handle_Walk(Session& Player, const Shared::C2S_WALK& Request);
	void Handle_Pickup(Session& Player, const Shared::C2S_PICKUP& Request);
	void Handle_SkillTree(Session& Player, const Shared::C2S_SKILL_TREE& Request);
	void Handle_Buy(Session& Player, const Shared::C2S_BUY& Request);
	void Handle_Enhance(Session& Player, const Shared::C2S_ENHANCE& Request);
	void Handle_UsePotion(Session& Player, const Shared::C2S_USE_POTION& Request);
	void Handle_Equip(Session& Player, const Shared::C2S_EQUIP& Request);
	void Handle_Attack(Session& Player, const Shared::C2S_ATTACK& Request);
	void Handle_Venus(Session& Player, const Shared::C2S_VENUS& Request);

	// 방에 속한 세션과 매칭 대기열은 같은 스레드에서만 변경한다.
public:
	void Disconnect(Session& session);
	bool Queued(const Session& session) const;
	bool Duel_Queued(const Session& Player) const;
	size_t QueueSize(const Session& Player) const;
	// 메모리 DB에서만 쓰는 연습 입장이다. 네트워크 명령에 맵 지정 권한을 주지 않는다.
	void Enter_PracticeStage(Session& Player, const string& strMap);

	// 방이나 세션이 사라져도 보상 저장을 재시도할 수 있도록 식별자를 복사한다.
private:
	struct PENDING_REWARD final
	{
		string strAccount;
		string strOwner;
		string strRoomID;
		string strItem;
		string strMaterial;
		int64_t iRetryTick{};
	};

public:
	void Grant_BossReward(const Session& Player, const string& strRoomID, const string& strBoss);

private:
	bool Try_SaveReward(const PENDING_REWARD& Reward);
	void Retry_Rewards();

	// 게시본과 데이터베이스는 CServerApp이 월드보다 먼저 만든다.
public:
	const GAME_CATALOG& Catalog;
	CPlayerStore& store;
	int64_t tick = 0;

private:
	// 로비와 거래가 참조하는 방 관리자를 먼저 만들고 마지막에 정리한다.
	CRoom_Manager m_Rooms;
	CLobby m_Lobby;
	CRoomChat m_Chat;
	CMarket m_Market;
	// 성공한 항목을 순회 중 삭제해도 다음 보상의 위치는 유지한다.
	list<PENDING_REWARD> m_PendingRewards;
	uint64_t m_iFrame{};
};

NS_END
