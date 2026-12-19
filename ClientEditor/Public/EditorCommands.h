#pragma once

#include "Studio_Defines.h"
#include "../../Client/Public/Client_Defines.h"

NS_BEGIN(DnfStudio)

// 베누스 완료 보상은 편집기 세션의 원장과 인벤토리가 같은 ID로 주고받는다.
inline constexpr char SILK_ITEM_ID[] = "venus_silk";
inline constexpr char SILK_ITEM_NAME[] = "조각난 찬사의 비단";

// F1 마을로 시작한 메모리 DB에만 적용한다. 아래 값은 게임 통신이나 저작 문서에 저장하지 않는다.
inline constexpr int32_t PRACTICE_GOLD = 10000;
inline constexpr int32_t PRACTICE_SERA = 12400;
inline constexpr char PRACTICE_PARTNER[] = "거래도우미";
// 슬롯 번호와 별개인 직업 번호다. 실습 계정은 어느 직업을 골라도 첫 칸만 채운다.
inline constexpr array PRACTICE_JOB_NAMES{"브레이커", "웨펀마스터", "검귀"};

enum class TOWN_ACTION
{
	NONE,
	GRANT_GOLD,
	GRANT_SERA,
	JOIN_PARTNER,
	START_DUEL
};

struct TOWN_PRACTICE final
{
	TOWN_ACTION eRequest{TOWN_ACTION::NONE};
	bool bAvailable{};
	bool bDuelAvailable{};
	bool bPartner{};
	bool bMarketPrepared{};
	uint64_t iGold{};
	uint64_t iSera{};
};

// NONE은 새 명령이 없는 프레임이다. DEFAULT는 레이드에 보스를 배치하고 전투 시계를 멈추는 명시적인 요청이다.
enum class RAID_PLAY
{
	NONE,
	DEFAULT,
	PREVIEW,
	COMPLETE,
	PATTERN
};

// ClientEditor 안에서만 쓰는 명령과 응답이다. ImGui는 레벨 객체를 소유하거나 렌더 중에 교체하지 않는다.
// Update_ChangeLevel이 다음 갱신에서 요청을 한 번 소비한 뒤 확정한 현재 레벨과 모드를 화면에 돌려준다.
struct EDITOR_COMMANDS
{
	Client::LEVEL current = Client::LEVEL::LOADING;
	Client::LEVEL destination = Client::LEVEL::END;
	string mapId;
	TOWN_PRACTICE Town;
	int iPracticeJob{};
	int iPracticePage = 1, iPracticeFloor = 1;
	int bossIndex = 0;
	// 레벨에서 확정한 보스의 발 위치다. 시퀀서가 640×360 기준 효과를 1280×720 게임 좌표에 붙일 때 쓴다.
	float bossX = 640.f;
	float bossY = 500.f;

	RAID_PLAY mode = RAID_PLAY::DEFAULT;
	RAID_PLAY request = RAID_PLAY::NONE;
	string patternId;
	int venusPhase{};
	string venusPattern;
	// 실행 버튼을 누른 시점의 판정 사본이다. 편집 도중 틱이나 판정이 바뀌지 않게 저작 문서와 분리한다.
	Json previewGame;
};

NS_END
