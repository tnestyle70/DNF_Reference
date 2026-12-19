#pragma once

#include "MapData.h"
#include "StateMessages.h"

NS_BEGIN(Shared)

// 1층은 게시된 Vanitas 두 파일을 쓴다. 나머지 층은 원본 동작별로 편집한 20Hz 시간표를 공유한다.
// FRONT와 DASH는 시전 당시의 방향, CROSS는 플레이어의 발을 지나는 두 대각선이다.
enum class PARADOX_SHAPE
{
	FRONT,
	CIRCLE,
	CROSS,
	DASH
};

struct PARADOX_PATTERN final
{
	uint8_t floor;
	const char* actor;
	const char* id;
	const char* name;
	int start, windup, tail, damage;
	double radius;
	PARADOX_SHAPE shape;
	int period = 240;
};

inline constexpr PARADOX_PATTERN ParadoxPatterns[]{
	{2, "florian", "paradox.florian.spear", "전방 창 찌르기", 88, 36, 14, 16, 1.5, PARADOX_SHAPE::FRONT},
	{2, "florian", "paradox.florian.sword", "회전 검격", 166, 38, 16, 20, 4., PARADOX_SHAPE::CIRCLE},
	{3, "disso_nantia", "paradox.disso_nantia.dash", "쌍둥이 돌진", 32, 32, 14, 16, 1.5, PARADOX_SHAPE::DASH},
	{3, "disso_nantia", "paradox.disso_nantia.slash", "겹쳐 베기", 132, 42, 16, 18, 2.5, PARADOX_SHAPE::CIRCLE},
	{3, "nantia", "paradox.nantia.cross", "교차하는 검선", 38, 62, 18, 22, 1.5, PARADOX_SHAPE::CROSS},
	{3, "nantia", "paradox.nantia.burst", "검기 폭발", 160, 38, 18, 18, 3., PARADOX_SHAPE::CIRCLE},
	{4, "pius", "paradox.pius.tentacle", "연쇄 촉수", 40, 38, 16, 16, 2., PARADOX_SHAPE::CIRCLE},
	{4, "pius", "paradox.pius.ball", "구체 낙하", 144, 46, 16, 20, 3., PARADOX_SHAPE::CIRCLE},
	{5, "vagus", "paradox.vagus.circle", "원형 참격", 52, 42, 18, 18, 5., PARADOX_SHAPE::CIRCLE},
	{5, "vagus", "paradox.vagus.line", "전방 검선", 150, 48, 18, 24, 2., PARADOX_SHAPE::FRONT}
};

inline constexpr const PARADOX_PATTERN* Find_ParadoxPattern(string_view strID)
{
	for (const auto& Pattern : ParadoxPatterns)
	{
		if (strID == Pattern.id)
		{
			return &Pattern;
		}
	}
	return nullptr;
}

// 최초 표적과 원점만 넘긴다. 실제 방과 미리보기는 같은 순서로 원 번호를 매기고 맵 밖의 착탄을 뺀다.
inline vector<STATE_BOSS_CUE> Paradox_Cues(const PARADOX_PATTERN& Pattern,
	int iBossX, int iBossY, int iFacing, int iTargetX, int iTargetY, uint64_t iStart, const string& strOccurrence)
{
	vector<STATE_BOSS_CUE> Cues;
	const auto Add = [&](int x, int y, int iDelay)
	{
		if (x < 0 || x >= g_iMapWidth || y < 0 || y >= g_iMapHeight)
		{
			return;
		}

		auto& Cue = Cues.emplace_back();
		Cue.x = x;
		Cue.y = y;
		Cue.radius = Pattern.radius;
		Cue.patternId = Cue.sequenceId = Pattern.id;
		Cue.occurrenceId = strOccurrence;
		Cue.circleIndex = static_cast<uint32_t>(Cues.size() - 1);
		Cue.stage = "telegraph";
		Cue.effectId = Cue.patternId + ".telegraph";
		Cue.startTick = iStart;
		Cue.hitTick = iStart + Pattern.windup + iDelay;
		Cue.endTick = Cue.hitTick + Pattern.tail;
	};

	const string_view ID = Pattern.id;
	if (Pattern.shape == PARADOX_SHAPE::FRONT || Pattern.shape == PARADOX_SHAPE::DASH ||
		ID == "paradox.florian.sword" || ID == "paradox.vagus.circle")
	{
		Add(iBossX, iBossY, 0);
	}
	else
	{
		Add(iTargetX, iTargetY, 0);
		if (ID == "paradox.pius.tentacle")
		{
			Add(iTargetX + iFacing * 4, iTargetY, 4);
			Add(iTargetX - iFacing * 4, iTargetY, 8);
		}
	}
	return Cues;
}

NS_END
