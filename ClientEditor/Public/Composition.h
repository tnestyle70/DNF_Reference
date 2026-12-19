#pragma once

#include "CompositionWorkbenchTypes.h"
#include "imgui.h"
#include "../../Shared/Public/Shared_Defines.h"

NS_BEGIN(DnfStudio)

// 리소스 선택과 박스 추가, 시간표가 같은 다섯 분류를 쓴다. 저장 키는 기존 문서 그대로 유지한다.
struct COMPOSITION_LANE
{
	const char* kind;
	const char* label;
	ImU32 color;
	COMPOSITION_TRACK track;
};

// 보스·캐릭터·원본 시트에서 같은 종류는 항상 같은 박스와 제목 색을 쓴다.
NS_BEGIN(CompositionTimeline)
inline constexpr ImU32 StageColor = IM_COL32(96, 96, 112, 255);
inline constexpr ImU32 AnimationColor = IM_COL32(72, 128, 200, 255);
inline constexpr ImU32 LogicColor = IM_COL32(196, 118, 64, 255);
inline constexpr ImU32 SceneColor = IM_COL32(156, 108, 196, 255);
inline constexpr ImU32 EffectColor = IM_COL32(94, 165, 151, 255);
inline constexpr ImU32 EffectLabel = IM_COL32(180, 210, 200, 255);
inline constexpr ImU32 AnimationLabel = IM_COL32(240, 188, 98, 255);
inline constexpr ImU32 LogicLabel = IM_COL32(236, 170, 110, 255);
inline constexpr ImU32 SceneLabel = IM_COL32(200, 170, 240, 255);
NS_END

inline constexpr array<COMPOSITION_LANE, 5> lanes{{
	{"actor", "Animation", CompositionTimeline::AnimationColor, COMPOSITION_TRACK::ANIMATION},
	{"effect", "Effect", CompositionTimeline::EffectColor, COMPOSITION_TRACK::EFFECT},
	{"collider", "Collider", CompositionTimeline::EffectColor, COMPOSITION_TRACK::COLLIDER},
	{"sound", "Sound", CompositionTimeline::EffectColor, COMPOSITION_TRACK::SOUND},
	{"stage", "Logic", CompositionTimeline::LogicColor, COMPOSITION_TRACK::LOGIC}
}};

// stage는 기존 판정 키다. STAGE 머리글은 애니메이션의 구간에서 따로 구한다.
inline constexpr array<COMPOSITION_LANE, 7> sequenceLanes{{
	lanes[0], lanes[4], {"scene", "Scene Profile", CompositionTimeline::SceneColor, COMPOSITION_TRACK::SCENE_PROFILE},
	lanes[1], lanes[3], lanes[2], {"cinematic", "Cinematic", CompositionTimeline::EffectColor, COMPOSITION_TRACK::SCREEN_POST}
}};

constexpr COMPOSITION_TRACK Track_Of(string_view kind)
{
	for (const auto& lane : sequenceLanes)
	{
		if (kind == lane.kind)
		{
			return lane.track;
		}
	}
	return COMPOSITION_TRACK::COUNT;
}

static_assert(Track_Of("stage") == COMPOSITION_TRACK::LOGIC);
static_assert([] {
	for (size_t i = 1; i < sequenceLanes.size(); ++i)
	{
		if (sequenceLanes[i - 1].track >= sequenceLanes[i].track)
		{
			return false;
		}
	}
	return true;
}());

// 배경과 컷인의 리소스 탭은 각각 Animation, Effect와 공유한다.
int RowIndex(string_view kind);

// 같은 시간의 두 효과를 한 칸에 겹쳐 놓으면 밑에 있는 박스를 선택할 수 없다.
// 화면용 행 번호만 분리하며 재생 순서를 정하는 원래 tracks 배열은 정렬하지 않는다.
struct TIMELINE_ROWS
{
	array<vector<int>, lanes.size()> ends;
	vector<int> offsets;
};

NS_BEGIN(CompositionTimeline)

inline constexpr ImU32 CursorColor = IM_COL32(255, 222, 90, 255);
inline constexpr ImU32 SelectedColor = IM_COL32(255, 224, 92, 255);

// 화면에 표시하는 시각만 ms로 바꾼다. 저작본의 start/end, 마우스 이동과 서버 판정은 틱 단위다.
int Milliseconds(int iTick);

// 보기 상태만 보관한다. 초당 픽셀 수는 재생 배속, 문서의 틱 또는 시트 표본 수와 무관하다.
struct TIME_SCALE
{
	void Draw_Zoom();
	bool Wheel(float fDelta);
	float Resolve(float fTrackWidth, float fSeconds);

	float fPixelsPerSecond = 90.f;
	bool bFitRequested = true;
};

float LabelWidth(float fTotalWidth);
float BoxHeight();
float RowHeight();
float RulerHeight();
ImU32 TrackColor(string_view kind, bool label = false);

void Draw_Label(ImDrawList* pDraw, ImVec2 Corner, float fWidth, float fHeight,
					   const char* pText, ImU32 Color);

void Draw_Lane(ImDrawList* pDraw, size_t iLane, ImVec2 Corner, float fWidth,
					  float fLabels, float fHeight, ImU32 labelColor = 0, const char* pTitle = nullptr);

// 두 시간표가 같은 픽셀 배율로 눈금을 정한다. 확대·가로 스크롤 중에는 보이는 구간만 그린다.
void Draw_Ruler(ImDrawList* pDraw, ImVec2 Origin, float fLabelWidth, float fHeight,
					   float fBottom, int iDuration, float fPixelsPerTick, float fUnitsPerSecond = float(Dnf::TicksPerSecond));

void Draw_Bar(ImDrawList* pDraw, int iLane, ImVec2 Begin, ImVec2 End,
					 const char* pLabel, bool bSelected, bool bEditable, ImU32 boxColor = 0);

void Draw_Cursor(ImDrawList* pDraw, float x, float fTop, float fBottom);

NS_END
NS_END
