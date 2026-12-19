#pragma once

#include "Studio.h"
#include "MapGrid.h"
#include "imgui.h"

NS_BEGIN(DnfStudio)

// 드래그 표본은 현재 프레임과 직전 프레임 사이에서만 유효하다. 맵 문서에는 기록하지 않는다.
struct MAP_VIEW
{
	bool bDiamond = true;
	bool bWalkable = false;
	MAP_BRUSH eBrush = MAP_BRUSH::WALKABILITY;
	MAP_POINT Previous{};
	int32_t iLastFrame = -1;
};

// 같은 프레임의 그리기와 마우스 역변환에 동일한 화면 원점과 축척을 사용한다.
struct MAP_CANVAS
{
	ImVec2 vOrigin;
	float fScale;
	bool bDiamond;
};

void DrawMapTool(Studio& Document);

NS_END
