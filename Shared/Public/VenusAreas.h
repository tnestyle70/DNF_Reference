#pragma once

#include "Shared_Defines.h"

NS_BEGIN(Shared)

// 관문 전환의 첫 15틱은 컷인이다. 루디스 입장 80틱은 기존 패턴 시간표의 0~79틱을 쓴다.
inline constexpr int32_t VENUS_CUTIN_TICKS = 15;
inline constexpr int32_t LUDIS_ENTRY_TICKS = 80;

// 수선화 별자리의 기준 시간은 첫 전조가 열린 월드 틱이다. 네 번 기록한 발밑과 세로 세 점이
// 하나의 발생 ID를 공유한다. 처음 네 묶음은 파티원 4명씩, 횡단 열은 16번부터 사용한다.
inline constexpr int32_t VENUS_STAR_TICKS = 120;
inline constexpr int32_t VENUS_STAR_WINDUP = 20;
inline constexpr int32_t VENUS_STAR_COUNT = 4;
inline constexpr int32_t VENUS_STAR_STEP = 16;
inline constexpr int32_t VENUS_STAR_TAIL = 20;
inline constexpr uint32_t VENUS_STAR_LINE_INDEX = VENUS_STAR_COUNT * 4;
inline constexpr int32_t VENUS_STAR_LINE_Y[]{1, 5, 9};
inline constexpr int32_t VENUS_STAR_LINE_READY = VENUS_STAR_COUNT * VENUS_STAR_STEP;
inline constexpr int32_t VENUS_STAR_LINE_HIT = VENUS_STAR_LINE_READY + 16;
inline constexpr int32_t VENUS_STAR_LINE_END = VENUS_STAR_LINE_HIT + 30;
inline constexpr double VENUS_STAR_LINE_RADIUS_SCALE = .75;

// 패킷의 정수 격자와 별개로, 0~23칸을 이동 중인 실제 중심은 판정과 보간 양쪽에서 같은 식으로 구한다.
inline constexpr double Venus_StarLineX(double dElapsed)
{
	const double dTravel = VENUS_STAR_LINE_END - VENUS_STAR_LINE_HIT;
	return 23. * clamp((dElapsed - VENUS_STAR_LINE_HIT) / dTravel, 0., 1.);
}

// 순서는 원 번호다. 서버 판정과 방이 없는 편집기 미리보기가 같은 배치를 읽는다.
// delay는 첫 적중 이후의 지연, duration은 개별 판정 길이다. 0이면 전체 판정 종료까지 유지한다.
struct VENUS_AREA final
{
	int x{}, y{}, delay{}, duration{};
};

inline constexpr VENUS_AREA VenusPrison[]{{11, 6}};
inline constexpr VENUS_AREA VenusThreads[]{{12, 3, 0, 16}, {12, 8, 16, 16}};
inline constexpr VENUS_AREA VenusCorridor[]{{12, 2}, {12, 10}};
inline constexpr VENUS_AREA VenusArc[]{
	{3, 2, 0, 4}, {7, 1, 4, 4}, {11, 2, 8, 4}, {15, 1, 12, 4}, {19, 2, 16, 4},
	{5, 5, 0, 4}, {9, 5, 4, 4}, {14, 5, 8, 4}, {18, 5, 12, 4},
	{2, 8, 16, 4}, {6, 9, 0, 4}, {10, 8, 4, 4}, {14, 9, 8, 4}, {19, 8, 12, 4}};
inline constexpr VENUS_AREA VenusSpotlight[]{{3, 6}, {8, 10}, {16, 10}, {21, 6}};
inline constexpr VENUS_AREA VenusMirror[]{{4, 6}, {19, 6}};
// 구형 녹화의 문양과 정적 배치 예시다. 실전 별자리는 현재 생존자들의 발밑에서 시작한다.
inline constexpr VENUS_AREA VenusStars[]{{12, 1, 0, 8}, {16, 9, 8, 8}, {5, 4, 16, 8}, {19, 4, 24, 8}, {8, 9, 32, 8}};
inline constexpr VENUS_AREA VenusGemini[]{{6, 6}, {18, 6, 10}};
inline constexpr VENUS_AREA VenusVortex[]{{12, 6}};
inline constexpr VENUS_AREA VenusStomp[]{
	{12, 6, 0, 10}, {7, 6, 12, 16}, {17, 6, 12, 16}, {12, 2, 12, 16}, {12, 10, 12, 16}};

inline constexpr span<const VENUS_AREA> Venus_Areas(string_view strFormation)
{
	for (const auto& [strName, Areas] : initializer_list<pair<string_view, span<const VENUS_AREA>>>{
		{"prison", VenusPrison}, {"threads", VenusThreads}, {"corridor", VenusCorridor},
		{"gemArc", VenusArc}, {"spotlight", VenusSpotlight}, {"mirror", VenusMirror},
		{"constellation", VenusStars}, {"gemini", VenusGemini}, {"vortex", VenusVortex}, {"stomp", VenusStomp}})
	{
		if (strName == strFormation)
		{
			return Areas;
		}
	}
	return {};
}

NS_END
