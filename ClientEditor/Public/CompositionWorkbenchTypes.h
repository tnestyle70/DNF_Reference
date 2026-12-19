#pragma once

#include "Studio_Defines.h"

NS_BEGIN(DnfStudio)

// 편집기 내부의 분류다. 파일과 패킷에는 기존 문자열 ID를 유지한다.
// 모든 문서의 행 순서다. 각 문서는 실제로 배치할 수 있는 행만 표시한다.
enum class COMPOSITION_TRACK : uint8_t
{
	STAGE,
	ANIMATION,
	LOGIC,
	SUMMON,
	WORLD,
	SCENE_PROFILE,
	EFFECT,
	SOUND,
	CAMERA,
	COLLIDER,
	LIGHT,
	SUBTITLE,
	MATERIAL,
	TRANSFORM,
	TIME_CONTROL,
	SCREEN_POST,
	COMBAT_OBJECT,
	PATTERN,
	COUNT
};

inline constexpr size_t COMPOSITION_TRACK_COUNT = static_cast<size_t>(COMPOSITION_TRACK::COUNT);

// 문서 목록에서 고른 편집 대상이다. 전체 보기는 소유자가 없는 필터다.
enum class COMPOSITION_WORKBENCH_TARGET : uint8_t
{
	BOSS,
	CHARACTER,
	WORLD_OBJECT,
	SEQUENCE,
	MOVIE,
	EFFECT
};

// 현재 문서의 시각과 선택을 바꾼다. 로컬 레이드 입장 요청은 별도로 보낸다.
enum class COMPOSITION_WORKBENCH_ACTION : uint8_t
{
	PLAY_PREVIEW,
	STOP_PREVIEW,
	DELETE_SELECTION
};

// 도킹 위치와 무관한 공통 창의 역할이다.
enum class COMPOSITION_WORKBENCH_PANE : uint8_t
{
	SEQUENCER,
	ACTIONS,
	RESOURCES,
	DETAILS,
	PREVIEW,
	BOSS_PATTERN,
	TOOLBAR,
	COUNT
};

// 개별 전투의 주인이다. 미궁의 전투 표본은 카테고리로만 분류한다.
enum class COMPOSITION_WORKBENCH_BOSS : uint8_t
{
	MICHAELA,
	SEREINA,
	LUDIS,
	VENUS,
	RUBRA,
	SELGEIPER
};

// 같은 관문 묶음에서 여러 보스를 고를 수 있다.
enum class COMPOSITION_CATEGORY : uint8_t
{
	EFFECT,
	CHARACTER,
	BOSS_MICHAELA,
	BOSS_VENUS,
	BOSS_HARBOR,
	BOSS_PARADOX,
	WORLD_OBJECT,
	SEQUENCE,
	MOVIE,
	COUNT
};

inline constexpr size_t COMPOSITION_CATEGORY_COUNT = static_cast<size_t>(COMPOSITION_CATEGORY::COUNT);

NS_END
