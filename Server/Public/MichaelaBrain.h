#pragma once

#include "Navigation.h"

NS_BEGIN(Server)

class CGameRoom;
struct BOSS_PATTERN;

class CMichaelaBrain
{
public:
	// 이번 틱의 행동과 패턴 진행을 먼저 결정하고 수신자용 경고와 동작을 기록한다.
	void Update_Action(CGameRoom& room, Json& boss, Json* target);
	void Update_Sequence(CGameRoom& room);
	void Write_Snapshot(int64_t iTick, Shared::S2C_STATE& OutState) const;
	bool Is_Bound(const string& strActorID) const;
	const Json* Prison_Target(const string& strActorID) const;
	Json* Prison_Target(const string& strActorID);
	void Leave(const string& strActorID);
	void Clear(bool bResetPhase = true);

private:
	struct AREA
	{
		MapCell Center;
		int32_t iDelay{};
		int32_t iDuration{};
		uint32_t iStarIndex{};
	};

	// 한 패턴에서 만든 여러 원은 전조 시점의 중심을 공유하며, 피격 여부는 원마다 누적하지 않는다.
	struct Occurrence
	{
		// Run의 읽기 전용 카탈로그가 모든 방보다 오래 살아 있으므로 발생마다 정의를 복사하지 않는다.
		const BOSS_PATTERN* pDefinition{};
		string id;
		int64_t start{}, hit{}, logicEnd{}, end{};
		vector<AREA> Areas;
		// 이 발생에 피격된 배우의 ID를 종료까지 소유한다. 퇴장한 세션의 포인터나 교체되는 파티 순번을 남기지 않는다.
		set<string> HitActorIDs;
		map<string, MapCell> Bound;
	};

	// 자일은 본체와 다른 생명과 좌표를 가진다. 지연 시전의 표적 주소는 감금 해제 때 먼저 끊는다.
	struct PRISON
	{
		Json Target;
		double dReturnX{}, dReturnY{};
		int64_t iRelease{}, iShatter{};
		const BOSS_PATTERN* pDefinition{};
	};

private:
	// 전조가 처음 열린 틱의 좌표를 고정하고 판정 구간에서만 피격자를 찾는다.
	void Start_Pattern(CGameRoom& room, const BOSS_PATTERN& Pattern);
	void Update_Constellation(CGameRoom& room, Occurrence& Active);
	void Apply_Impact(CGameRoom& room, Occurrence& Active);
	void Update_Formation(CGameRoom& room, Json& Boss, const Occurrence& Active);
	void Enter_Prison(CGameRoom& room, const Occurrence& Active, Json& Actor);
	void Update_Prisons(CGameRoom& room, bool bCancel);

private:
	string m_Action = "idle";
	// 한 보스가 동시에 진행하는 패턴만 보관한다. 종료된 발생은 다음 순회 때 제거한다.
	vector<Occurrence> m_Occurrences;
	map<string, PRISON> m_Prisons;
	int32_t m_iPhase{};
	int64_t m_iPhaseStart{};
	int64_t m_LastSequenceTick = -1;
};

NS_END
