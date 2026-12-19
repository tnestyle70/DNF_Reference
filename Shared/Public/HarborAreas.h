#pragma once

#include "MapData.h"
#include "StateMessages.h"

NS_BEGIN(Shared)

// 항구는 독립된 두 전투를 같은 맵 키로 전송한다. 처치 틱부터 적이 목록에서 빠지므로
// 결과창에서는 다음 관문이 있는지로 구분하고 로딩 중에는 새 방의 실제 배우를 읽는다.
inline uint8_t Harbor_Gate(const S2C_STATE& State)
{
	if (State.map != "harbor")
	{
		return 0;
	}

	return State.phase == "victory" || (!State.enemies.empty() && State.enemies.front().id == "selgeiper") ? 2 : 1;
}

enum class HARBOR_SHAPE
{
	LANE,
	CROSS,
	CIRCLE,
	OUTSIDE,
	WALL
};

struct HARBOR_PATTERN final
{
	uint8_t gate;
	const char* actor;
	const char* id;
	const char* name;
	int start, windup, tail, damage;
	double radius;
	HARBOR_SHAPE shape;
	int period = 720;
};

// 녹화에서 확인한 공격 순서를 20Hz 전투에 맞춘 기본값이다. 게시 문서에서 시간과 피해·반경만 바꾼다.
inline constexpr HARBOR_PATTERN HarborPatterns[]{
	{1, "rubra", "harbor.rubra.lanes", "가로 검선", 40, 36, 16, 16, 1., HARBOR_SHAPE::LANE},
	{1, "rubra", "harbor.rubra.cross", "교차 검선", 132, 40, 18, 18, 1., HARBOR_SHAPE::CROSS},
	{1, "rubra", "harbor.rubra.donut", "안팎 폭발", 218, 42, 16, 20, 4.5, HARBOR_SHAPE::CIRCLE},
	{1, "rubra", "harbor.rubra.tether", "구체 연결", 348, 52, 18, 18, 1., HARBOR_SHAPE::CROSS},
	{1, "rubra", "harbor.rubra.rain", "연쇄 낙하", 450, 40, 16, 16, 2., HARBOR_SHAPE::CIRCLE},
	{1, "rubra", "harbor.rubra.dive", "날개 강습", 572, 70, 22, 26, 3.5, HARBOR_SHAPE::CIRCLE},
	{2, "selgeiper", "harbor.selgeiper.phantom", "분신 소환", 40, 48, 18, 18, 3.5, HARBOR_SHAPE::CIRCLE},
	{2, "selgeiper", "harbor.selgeiper.whirlpool", "구체 소용돌이", 160, 52, 18, 20, 3., HARBOR_SHAPE::CIRCLE},
	{2, "selgeiper", "harbor.selgeiper.sweep", "가로 쓸기", 270, 42, 18, 20, 1.5, HARBOR_SHAPE::LANE},
	{2, "selgeiper", "harbor.selgeiper.abyss", "심연의 파도", 366, 42, 18, 22, 4.5, HARBOR_SHAPE::CIRCLE},
	{2, "selgeiper", "harbor.selgeiper.cage", "구체 감금", 494, 44, 20, 18, 2.5, HARBOR_SHAPE::CIRCLE},
	{2, "selgeiper", "harbor.selgeiper.wall", "밀려오는 장벽", 588, 62, 24, 26, 1.5, HARBOR_SHAPE::WALL}
};

inline constexpr const HARBOR_PATTERN* Find_HarborPattern(string_view strID)
{
	for (const auto& Pattern : HarborPatterns)
	{
		if (strID == Pattern.id)
		{
			return &Pattern;
		}
	}
	return nullptr;
}

inline constexpr int Harbor_Delay(const HARBOR_PATTERN& Pattern)
{
	const string_view ID = Pattern.id;
	if (ID == "harbor.rubra.donut" || ID == "harbor.selgeiper.abyss")
	{
		return 36;
	}
	return ID == "harbor.rubra.rain" ? 24 : 0;
}

// 한 번에 한 패턴만 시전한다. 마지막 원의 잔상까지 다음 동작 전이나 주기 끝에 닫혀야 한다.
inline constexpr bool Valid_HarborPatterns(span<const HARBOR_PATTERN> Patterns)
{
	if (Patterns.size() != size(HarborPatterns))
	{
		return false;
	}

	for (size_t i = 0; i < Patterns.size(); ++i)
	{
		const auto& Pattern = Patterns[i];
		const auto& Fixed = HarborPatterns[i];
		if (string_view(Pattern.id) != Fixed.id || Pattern.gate != Fixed.gate || Pattern.period != Fixed.period ||
			Pattern.start < 0 || Pattern.start >= Pattern.period || Pattern.windup < 12 || Pattern.windup > 120 ||
			Pattern.tail < 4 || Pattern.tail > 60 || Pattern.damage < 1 || Pattern.damage > 200 ||
			!(Pattern.radius >= 0.5 && Pattern.radius <= 8.))
		{
			return false;
		}

		const int iNext = i + 1 < Patterns.size() && Patterns[i + 1].gate == Pattern.gate ?
			Patterns[i + 1].start : Pattern.period;
		if (Pattern.start + Pattern.windup + Pattern.tail + Harbor_Delay(Pattern) > iNext)
		{
			return false;
		}
	}

	return true;
}

static_assert(Valid_HarborPatterns(HarborPatterns));

inline constexpr HARBOR_SHAPE Harbor_Shape(const HARBOR_PATTERN& Pattern, uint32_t iIndex)
{
	if (iIndex)
	{
		const string_view ID = Pattern.id;
		if (ID == "harbor.rubra.donut" || ID == "harbor.selgeiper.abyss")
		{
			return HARBOR_SHAPE::OUTSIDE;
		}
		if (ID == "harbor.rubra.tether" || ID == "harbor.selgeiper.wall")
		{
			return HARBOR_SHAPE::LANE;
		}
		if (ID == "harbor.selgeiper.sweep")
		{
			return HARBOR_SHAPE::CIRCLE;
		}
	}
	return Pattern.shape;
}

// 좌표와 반경은 이동 격자의 칸 단위다. 바깥 파도는 경계선을 제외해 원 안쪽과 겹치지 않는다.
inline bool In_HarborArea(const HARBOR_PATTERN& Pattern, const STATE_BOSS_CUE& Cue, double x, double y)
{
	const double dx = x - Cue.x;
	const double dy = y - Cue.y;
	switch (Harbor_Shape(Pattern, Cue.circleIndex))
	{
	case HARBOR_SHAPE::LANE:
		return abs(dy) <= Cue.radius;
	case HARBOR_SHAPE::CROSS:
		return abs(abs(dx) - abs(dy)) <= Cue.radius;
	case HARBOR_SHAPE::CIRCLE:
		return hypot(dx, dy) <= Cue.radius;
	case HARBOR_SHAPE::OUTSIDE:
		return hypot(dx, dy) > Cue.radius;
	case HARBOR_SHAPE::WALL:
		return dx <= 0. || dy <= 0.;
	}
	return false;
}

// 처음 시전한 위치와 표적을 고정한다. 연속 낙하와 두 번째 파도는 원마다 전조·타격·종료가 함께 늦어진다.
inline vector<STATE_BOSS_CUE> Harbor_Cues(const HARBOR_PATTERN& Pattern,
	int iBossX, int iBossY, int iFacing, int iTargetX, int iTargetY, uint64_t iStart, const string& strOccurrence)
{
	vector<STATE_BOSS_CUE> Cues;
	const auto Add = [&](int x, int y, int iDelay = 0)
	{
		auto& Cue = Cues.emplace_back();
		Cue.x = clamp(x, 0, g_iMapWidth - 1);
		Cue.y = clamp(y, 0, g_iMapHeight - 1);
		Cue.radius = Pattern.radius;
		Cue.patternId = Cue.sequenceId = Pattern.id;
		Cue.occurrenceId = strOccurrence;
		Cue.circleIndex = static_cast<uint32_t>(Cues.size() - 1);
		Cue.stage = "telegraph";
		Cue.effectId = Cue.patternId + ".telegraph";
		Cue.startTick = iStart + iDelay;
		Cue.hitTick = Cue.startTick + Pattern.windup;
		Cue.endTick = Cue.hitTick + Pattern.tail;
	};

	const string_view ID = Pattern.id;
	if (ID == "harbor.rubra.lanes")
	{
		for (const int y : {2, 6, 10})
		{
			Add(12, y);
		}
	}
	else if (ID == "harbor.rubra.donut" || ID == "harbor.selgeiper.abyss")
	{
		Add(iBossX, iBossY);
		Add(iBossX, iBossY, Harbor_Delay(Pattern));
	}
	else if (ID == "harbor.rubra.tether")
	{
		Add(iTargetX, iTargetY);
		Add(iTargetX, iTargetY);
	}
	else if (ID == "harbor.rubra.rain")
	{
		Add(iTargetX, iTargetY);
		for (int i = 0; i < 8; ++i)
		{
			const int x = 3 + 6 * (i % 4);
			Add(iFacing < 0 ? g_iMapWidth - 1 - x : x, i < 4 ? 2 : 9, (i + 1) * Harbor_Delay(Pattern) / 8);
		}
	}
	else if (ID == "harbor.selgeiper.phantom")
	{
		Add(5, 4);
		Add(12, 8);
		Add(19, 4);
	}
	else if (ID == "harbor.selgeiper.whirlpool" || ID == "harbor.selgeiper.cage")
	{
		const int iInset = ID == "harbor.selgeiper.cage" ? 7 : 5;
		for (const int x : {iInset, g_iMapWidth - 1 - iInset})
		{
			Add(x, 3);
			Add(x, 9);
		}
	}
	else if (ID == "harbor.selgeiper.sweep")
	{
		Add(12, iTargetY);
		for (const int x : {4, 12, 20})
		{
			Add(x, 2);
			Add(x, 10);
		}
	}
	else if (ID == "harbor.selgeiper.wall")
	{
		Add(5, 3);
		Add(12, iTargetY);
	}
	else
	{
		Add(iTargetX, iTargetY);
	}

	return Cues;
}

NS_END
