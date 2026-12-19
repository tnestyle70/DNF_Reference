#pragma once

#include "Server_Defines.h"
#include "MapData.h"
#include "StateMessages.h"
#include "HarborAreas.h"

NS_BEGIN(Server)

// 누가 전조의 중심을 남기는지 정한다. 실제로 피해를 입는 사람은 판정 틱의 위치로 다시 검사한다.
enum class PATTERN_TARGET
{
	ALL_LIVING,
	FIRST_LIVING
};

// runtime.json의 patterns 한 행이 서버 수명 동안 유지되는 정의 하나가 된다.
// 반복할 때 달라지는 절대 시각, 발생 ID, 원의 중심은 CMichaelaBrain이 방마다 따로 기록한다.
struct BOSS_PATTERN final
{
	string strID;
	string strName;
	int32_t iStartTick{};     // 한 주기 안에서 전조가 시작되는 틱. 첫 틱은 0이다.
	int32_t iWindupTicks{};   // 전조가 시작된 뒤 판정을 열기까지 기다리는 틱 수다.
	int32_t iLogicDurationTicks{1}; // hit 로직 박스의 길이다. 구형 문서의 한 틱 판정을 기본값으로 둔다.
	PATTERN_TARGET eTarget{};
	double dRadius{};         // 맵 한 칸을 1로 둔 거리다. 화면 해상도나 이미지 크기에 영향을 받지 않는다.
	int32_t iDamage{};
	string strTelegraphEffectID;
	string strImpactEffectID;
	// 베누스의 외형별 판정은 전조를 만든 시점의 분기를 충격이 끝날 때까지 유지한다.
	string strSequenceID;
	string strFormation;
	int32_t iPeriodTicks{};
};

struct BOSS_SEQUENCE final
{
	int32_t iPeriodTicks{};
	vector<BOSS_PATTERN> Patterns;
};

// 착탄 위치는 시전 당시 대원의 발을 원점으로 한다. 빈 목록은 전방 띠 한 개다.
struct VANITAS_PATTERN final
{
	struct LANDING final
	{
		int32_t iX{}, iY{}, iDelay{};
	};
	string strID;
	int32_t iPeriod{}, iStart{}, iWindup{}, iTail{}, iDamage{};
	double dRadius{};
	vector<LANDING> Landings;
};

enum class PLAYER_HIT_ANCHOR
{
	CAST,
	ACTOR,
	TARGET
};

// 기준점은 셀 좌표이고 폭·높이는 전체 길이다. 방향을 바꿀 때 가로 오프셋만 반전한다.
struct PLAYER_HIT final
{
	int32_t iStart{}, iEnd{};
	PLAYER_HIT_ANCHOR eAnchor{};
	double dX{}, dY{}, dWidth{}, dHeight{};
	int32_t iPercent{};
};

// 같은 직업과 분기를 선택한 사람은 스킬 정의를 공유한다. 남은 대기시간과 시전 대상은 각 방에서 관리한다.
struct JOB_DATA final
{
	static string Hit_Key(size_t iJob, size_t iSkill, const Shared::STATE_SKILL& Skill);
	int32_t iMaxHP{};
	map<string, vector<Shared::STATE_SKILL>> SkillsByTree;
	map<string, vector<PLAYER_HIT>> HitsByEffect;
};

// 상점과 장비가 읽는 정적 수치다. 잔액과 가방의 수량은 CPlayerStore가 DB에서 읽는다.
struct ITEM_DATA final
{
	string strName;
	string strKind;
	int32_t iPrice{};
	int32_t iPower{};
	bool bUseSera{};
	// 무기와 헤어만 착용 직업을 제한한다. 장신구와 소모품은 공용이다.
	optional<int32_t> iJob;
};

// 인덱스 n은 +n에서 한 단계 올리는 주문이다. 공격력은 성공한 단계의 누적 보너스만 한 번 더한다.
struct ENHANCEMENT_STEP final
{
	int32_t iCost{};
	int32_t iChance{}; // 10000분율. 0은 반드시 실패, 10000은 반드시 성공한다.
	int32_t iPower{};
};

struct REWARD_WEAPON final
{
	string strItem;
	int32_t iWeight{};
};

// 게시본을 읽으면서 직업별 후보와 합계를 확정한다. 클리어 때는 해당 직업의 구간 안에서만 추첨한다.
struct WEAPON_POOL final
{
	vector<REWARD_WEAPON> Weapons;
	int64_t iTotalWeight{};
};

// 같은 종류의 적들이 공유하는 정의와 방 진입 시 한 번 적용할 배치 좌표를 분리한다.
struct MONSTER_DATA final
{
	int32_t iMaxHP{};
	int32_t iDamage{};
	int32_t iGold{};
	string strDropID;
};

struct MONSTER_SPAWN final
{
	string strKind;
	int32_t iX{};
	int32_t iY{};
};

// 게시본의 채팅 입력 제한만 월드 수명 동안 공유한다. 글꼴과 로그 표시 개수는 클라이언트가 정한다.
struct CHAT_RULES final
{
	int32_t iMaxCharacters{}; // UTF-8 바이트 길이와 별개로 유니코드 스칼라 하나를 한 글자로 센다.
	int32_t iCooldownTicks{}; // 승인한 메시지부터 다음 발신까지의 서버 틱 수다.
};

// 경제 정책은 모든 방에서 같은 게시본을 쓴다. 실제 제안과 남은 시간은 월드가 교환마다 따로 보관한다.
struct MARKET_RULES final
{
	uint32_t iMaxPrice{};
	uint32_t iFeePercent{};
	uint32_t iListingLimit{};
	int32_t iTradeTimeoutTicks{};
};

// CServerApp::Run이 모든 필드의 검증이 끝난 뒤 이 값 하나를 소유한다. 방에서는 원본 JSON을 다시 찾지 않는다.
struct GAME_CATALOG final
{
	// 슬롯 순서대로 조회할 기술 표는 카탈로그의 수명 동안 주소가 유지된다.
	const vector<Shared::STATE_SKILL>& Get_Skills(size_t iJob, const string& strTree) const;

	// 직업·강화 단계는 순서로 읽고 이름이 있는 아이템·보스·맵은 ID로 찾는다.
	vector<JOB_DATA> Jobs;
	map<string, ITEM_DATA> Items;
	vector<ENHANCEMENT_STEP> Enhancement;
	map<string, array<WEAPON_POOL, 3>> BossRewards;
	map<string, MONSTER_DATA> Monsters;
	Shared::MAP_ROWS_BY_ID RowsByMap;
	map<string, vector<MONSTER_SPAWN>> SpawnsByMap;
	BOSS_SEQUENCE Boss;
	map<pair<int32_t, int32_t>, vector<BOSS_PATTERN>> VenusPatterns;
	vector<VANITAS_PATTERN> Vanitas;
	array<Shared::HARBOR_PATTERN, size(Shared::HarborPatterns)> HarborPatterns = to_array(Shared::HarborPatterns);
	CHAT_RULES Chat;
	MARKET_RULES Market;
};

// 게시 파일과 편집기의 실행 사본을 같은 규칙으로 읽는다. 반환한 정의는 원본 JSON을 빌리지 않는다.
GAME_CATALOG Read_Catalog(const Json& Data);
GAME_CATALOG Load_Catalog(const filesystem::path& File);

NS_END
