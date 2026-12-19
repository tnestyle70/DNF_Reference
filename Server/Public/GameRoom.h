#pragma once

#include "MichaelaBrain.h"

NS_BEGIN(Server)

class CWorld;
struct GAME_CATALOG;
struct MONSTER_SPAWN;
struct PLAYER_HIT;

Json Create_Player(const string& strID, int32_t iJob, const GAME_CATALOG& Catalog);

class CGameRoom final
{
public:
	// 생성과 복사 제한
	CGameRoom(CWorld& world, const vector<Session*>& sessions, const string& map, const string& mode = "normal",
		uint8_t iDifficulty = 0);
	CGameRoom(const CGameRoom&) = delete;
	CGameRoom& operator=(const CGameRoom&) = delete;

public:
	// 결투는 매 프레임, 일반 전투와 마을은 월드 한 틱마다 진행한다.
	bool Advance_Duel();
	// 이번 틱에 시전이 시작됐는지 반환한다. 플레이어의 실제 위치 변화도 즉시 전송할 수 있게 구분한다.
	bool Tick(bool bServerTick, bool bContentTick, bool& bMoved);

private:
	// 마을과 전투가 공유하는 이동을 끝낸 뒤에만 전투 시간을 진행한다.
	bool Update_Movement(bool bServerTick, bool bContentTick);
	void Update_CastTails();
	void Update_Cooldowns();
	void Update_Casts();
	bool Update_PlayerAttacks();
	void Update_BattleResult();

	// 방 입장과 퇴장 간에는 Session이 소유한 배우를 참조한다.
public:
	void Leave(Session& session);
	void Join_Town(Session& session);
	void Abort();
	bool Revive(Session& Player);
	bool Contains(const Session& session) const;
	Shared::S2C_STATE Snapshot(const Session& Player) const;
	bool CanWalk(const Session& session, int x, int y);
	bool Is_Bound(const Session& Player) const;
	void Next_HarborGate(Session& Player);

	// 같은 서버·채널 안에서 마을과 파티를 구분한다. 방 교체 전에 마을 종류를 값으로 받는다.
public:
	string Town_Mode() const;
	bool Is_HarborLobby() const;
	bool Is_VenusLobby() const;
	bool Is_VenusBattle() const;
	vector<Session*> Handle_VenusParty(Session& Player, const Shared::C2S_VENUS& Request);
	void Next_VenusGate(Session& Player);

private:
	// 대기 파티는 같은 마을의 실제 세션으로만 구성한다.
	vector<Session*> Venus_Members(const string& strLeader) const;
	void Leave_VenusParty(Session& Player);
	void Write_VenusState(const Session& Player, Shared::S2C_STATE& State) const;
	void Publish_VenusState() const;

	// 월드는 명령만 전달한다. 결투 방이 조작 가능 여부와 60Hz 프레임별 전송 시점을 결정한다.
public:
	bool Is_Duel() const;
	bool Can_DuelAct(const Session& Player) const;
	void Queue_DuelAttack(Session& Player, uint8_t iSkill);

private:
	// 결투 전용 판정과 결과 전송
	bool Update_DuelReaction(size_t iPlayer);
	bool Update_DuelAction(size_t iPlayer);
	optional<uint8_t> Check_DuelHit(size_t iAttacker);
	void Apply_DuelHit(size_t iAttacker, uint8_t iSkill);
	void Finish_Duel(const string& strWinner, bool bForfeit);
	void Leave_Duel(Session& Player);
	void Write_DuelState(const Session& Player, Shared::S2C_STATE& State) const;

	// 전투에서 만든 아이템은 한 번만 저장하고 자기 방의 결과창에 표시한다.
public:
	void Record_ClearWeapon(const Session& Player, const string& strRoomID, const string& strItem);
	bool Pickup(Session& session, const string& id);

	// 수련장 표적 교체와 메모리 DB를 쓰는 연습 월드의 단일 패턴 실행
public:
	bool Reset_Practice(Session& session);
	bool Set_PracticeTargets(Session& session, bool enabled);
	void Set_PracticePattern(int32_t iPatternTicks);
	bool Set_PracticeVenusPattern(uint8_t iGate, uint8_t iPhase, const string& strID);
	void Set_PracticeRewardBoss(const string& strBoss);
	bool Is_PracticePatternPlaying() const;

private:
	friend class CMichaelaBrain;
	// 시전 시작을 0틱으로 본다. 즉시 판정도 동작이 끝날 때까지 클라이언트에 시전 상태를 보낸다.
	struct CAST_TIMING final
	{
		int32_t iHitDelay{};
		int32_t iDuration{};
	};

	// 방이 시전 기록을 소유한다. 시전자는 세션에서, 대상은 방의 적 목록에서 빌려 온다.
	// 플레이어 퇴장, 수련장 표적 교체, 스테이지 전환 순서에서 포인터보다 이 기록을 먼저 지운다.
	struct ACTIVE_CAST final
	{
		Json* pActor{};
		Json* pTarget{};
		string strTree;
		string strEffectID;
		int32_t iSkill{};
		int32_t iDamage{};
		int32_t iCriticalRate{};
		int32_t iFacing{};
		int64_t iStartTick{};
		CAST_TIMING Timing{};
		MapCell Origin{};
		double dTargetX{};
		double dTargetY{};
		bool bUsesHitBoxes{};
	};

	// 같은 기술을 다시 시전해도 앞선 판정의 상대 시각과 적별 적중 이력을 분리한다.
	// 각 적의 비트 하나가 한 박스에 대응한다. 카탈로그는 방보다 오래 살아 있다.
	struct PLAYER_ATTACK final
	{
		ACTIVE_CAST Cast;
		const vector<PLAYER_HIT>* pBoxes{};
		std::map<string, uint32_t> HitMasks;
	};

	// 시전과 피격, 캐릭터창에서 같은 장비 효과를 적용한다.
	Shared::CHARACTER_STATS Get_Stats(const Session& Player, const Shared::CHARACTER_STATS& Base) const;
	void Set_AttackDamage(ACTIVE_CAST& Cast, const Session& Player, int32_t iSkillDamage) const;
	void Hit_Player(Json& Actor, int32_t iDamage, Shared::STAT eDefense) const;
	const vector<Shared::STATE_SKILL>& Get_Skills(const Session& Player) const;
	uint32_t Get_Cooldown(uint8_t iJob, size_t iSlot, const Shared::STATE_SKILL& Skill) const;
	// 원본 몬스터 수치는 변경하지 않고 이 방의 층과 구역에 적용할 값만 반환한다.
	int32_t Scale_Paradox(int32_t iBase, int32_t iRate, int32_t iFloorPercent = 100) const;
	void Spawn_Drops(const Json& enemy);

	// 공격을 예약한 뒤 정해진 적중 시각에만 피해와 시전 상태를 확정한다.
	static CAST_TIMING Get_CastTiming(int32_t iSkill);
	bool Can_Attack(const Json& Actor, int32_t iSkill) const;
	bool Attack(Session& Player, int32_t iSkill);
	Shared::STATE_CAST Get_CastState(const ACTIVE_CAST& Cast) const;
	bool Update_HitBoxes(PLAYER_ATTACK& Attack);
	bool Hit(const ACTIVE_CAST& Cast, Json& enemy, int32_t damage);

	// 적은 이번 틱에 가장 가까운 생존자를 찾는다.
	void Chase(Json& actor, const Json& target);
	void Update_Enemies();
	void Update_Vanitas();
	void Update_ParadoxBoss();
	void Write_ParadoxBoss(Shared::S2C_STATE& State) const;
	void Update_HarborBoss();
	void Write_HarborBoss(Shared::S2C_STATE& State) const;
	Json* Nearest_Enemy(const Json& actor, double range, bool requireSight);
	Json* Nearest_Player(const Json& actor);

private:
	// 결투 중 한 사람은 한 동작만 한다. 남은 재사용 시간은 서버에서 프레임으로 계산하고
	// 스냅샷을 만들 때만 기존 HUD가 읽는 20Hz 단위로 올림한다.
	struct DUEL_ACTION final
	{
		optional<Shared::STATE_CAST> Cast;
		vector<uint32_t> CooldownFrames;
		bool bHit{};
	};

	// 참가자 순서는 매칭부터 결과까지 clients와 같다. 기권은 남은 한 사람의 결과만 유지한다.
	struct DUEL_ROUND final
	{
		Shared::DUEL_STATE State;
		array<DUEL_ACTION, 2> Actions;
		string strWinner;
	};

public:
	// 외부에서 확인하는 방 상태와 참가자 목록
	string map;
	string phase;
	bool practice;
	uint8_t iChannel{};
	string strServerID;
	vector<Session*> clients;

private:
	CWorld& m_World;
	CNavigation m_Navigation;
	string m_Id;
	string m_strTownMode{"normal"};
	// 저장 실패 등으로 중단된 방은 전멸 패배와 같은 화면을 쓰지만 다시 진행할 수 없다.
	bool m_bAborted{};
	// 레이드의 추가 보상표 ID다. 일반 던전과 베누스 중간 관문에는 표가 없다.
	string m_strRewardBoss;
	uint8_t m_iVenusGate{};
	uint8_t m_iVenusDifficulty{};
	// 결과창에서 시전 잔상이 진행되어도 미궁의 남은 시간은 정지한다.
	uint8_t m_iParadoxGate{};
	uint16_t m_iParadoxTicks{};
	// 고정한 전조 중심과 시각은 서버 판정과 패킷에서 함께 쓴다.
	bool m_bVanitas{};
	vector<Shared::STATE_BOSS_CUE> m_ParadoxCues;
	set<string> m_ParadoxHit;
	string m_strParadoxAction;
	int64_t m_iNantiaStart{};
	// 항구의 전조는 모든 참가자가 공유하고 피격·구속은 캐릭터마다 따로 기록한다.
	uint8_t m_iHarborGate{};
	vector<Shared::STATE_BOSS_CUE> m_HarborCues;
	string m_strHarborAction;
	std::map<string, uint64_t> m_HarborBoundUntil;
	set<string> m_HarborHit;
	// 결과창은 현재 방에서 커밋된 자기 무기만 표시한다. 이전에 갖고 있던 장비와 수량을 비교하지 않는다.
	CLEAR_WEAPONS m_ClearWeapons;
	int64_t m_Age = 0;
	// 세션이 소유한 배우만 입장 순서대로 참조한다. 이탈할 때 시전과 함께 제거한다.
	vector<Json*> m_Players;
	// 지연 시전은 적이 죽은 뒤에도 마지막 위치를 표시에 쓴다. 스테이지 종료까지 주소를 보존한다.
	list<Json> m_Enemies;
	list<Json> m_PracticeTargets;
	vector<ACTIVE_CAST> m_Casts;
	vector<PLAYER_ATTACK> m_PlayerAttacks;
	// 콤보는 공격자마다 따로 세고, 시전이 끝난 뒤에도 짧게 보관해 표본 사이의 타격을 놓치지 않는다.
	struct HIT_CHAIN
	{
		uint64_t iLastTick{};
		uint16_t iCount{};
		int32_t iCriticalMeter{};
	};
	uint64_t m_iHitID{};
	std::map<string, HIT_CHAIN> m_HitChains;
	vector<Shared::STATE_HIT> m_Hits;
	vector<Json> m_Drops;
	set<string> m_Defeated;
	optional<CMichaelaBrain> m_Boss;
	optional<DUEL_ROUND> m_Duel;
	// 음수는 일반 전투, 0은 대기, 양수는 선택한 패턴의 남은 실행 틱 수다.
	int32_t m_iPracticePatternTicks = -1;
	uint8_t m_iPracticeVenusPhase{};
	string m_strPracticeVenusID;

public:
	// 맵을 바꿀 때마다 지형과 배우 배치, 판정 시간을 새로 준비한다.
	void Start(const string& nextMap);

private:
	// 수련장, 결투장, 베누스 관문별 초기화
	vector<MONSTER_SPAWN> Practice_Spawns() const;
	void Start_Duel();
	void Ready_VenusGate();
};

NS_END
