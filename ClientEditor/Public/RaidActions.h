#pragma once

#include "Studio.h"

NS_BEGIN(DnfStudio)

// F1, Boss Tool, 시뮬레이션에서 같은 순서를 사용한다. 디스크에는 인덱스 대신 owner와 patternId를 기록한다.
struct RAID_BOSS
{
	const char* owner;
	const char* title;
	const char* shortcut;
	COMPOSITION_WORKBENCH_BOSS boss;
};

inline constexpr array<RAID_BOSS, 4> raidBosses{{
	{"boss/warden", "무너진 성자 미카엘라", "미카엘라", COMPOSITION_WORKBENCH_BOSS::MICHAELA},
	{"boss/sereina", "자조하는 세레이나", "1 · 세레이나", COMPOSITION_WORKBENCH_BOSS::SEREINA},
	{"boss/ludis", "자신이 넘치는 루디스", "2 · 루디스", COMPOSITION_WORKBENCH_BOSS::LUDIS},
	{"boss/venus", "미의 여신 베누스", "3 · 베누스", COMPOSITION_WORKBENCH_BOSS::VENUS}
}};

constexpr COMPOSITION_CATEGORY Boss_Category(COMPOSITION_WORKBENCH_BOSS boss)
{
	using Boss = COMPOSITION_WORKBENCH_BOSS;
	switch (boss)
	{
	case Boss::MICHAELA: return COMPOSITION_CATEGORY::BOSS_MICHAELA;
	case Boss::SEREINA:
	case Boss::LUDIS:
	case Boss::VENUS: return COMPOSITION_CATEGORY::BOSS_VENUS;
	case Boss::RUBRA:
	case Boss::SELGEIPER: return COMPOSITION_CATEGORY::BOSS_HARBOR;
	}
	return COMPOSITION_CATEGORY::COUNT;
}

// 반환하는 포인터의 수명은 현재 프레임에서 목록을 추가하거나 삭제하기 전까지다.
// 프레임 사이의 선택은 Studio::selectedAction 한 곳에 문자열 ID로 보관한다.
vector<Json*> RaidPatterns(Studio& s, int boss);
Json* VenusPattern(Json& game, const Json& action);
bool AddRaidPattern(Studio& s, int boss, const string& name);
bool DeleteRaidPattern(Studio& s, const string& actionId);
bool IsRaidDraft(const Json& action);
bool CheckRaidTracks(const Studio& s, const Json& action, string& reason);
void DrawRaidDestinations(Studio& s);

NS_END
