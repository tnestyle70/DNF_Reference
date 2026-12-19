#pragma once

#include "Studio_Defines.h"
#include "../../Shared/Public/MapData.h"

NS_BEGIN(DnfStudio)

// 편집기는 셀 경계를 포함한 실수 좌표를 사용한다. 저장할 때만 (열, 행)으로 내린다.
struct MAP_POINT
{
	double fX{}, fY{};
};

enum class MAP_BRUSH
{
	WALKABILITY,
	CRAB,
	WISP,
	ERASE
};

// 투영은 저작 화면의 선택이다. 서버가 읽는 rows 및 spawns에는 바뀐 셀만 남긴다.
MAP_POINT Project_Cell(MAP_POINT Cell, bool bDiamond);
MAP_POINT Unproject_Point(MAP_POINT Canvas, bool bDiamond);
bool Is_InsideGrid(MAP_POINT Cell);
bool Paint_Path(Json& Map, MAP_POINT From, MAP_POINT To, bool bWalkable);
bool Edit_Spawn(Json& Map, MAP_POINT Cell, MAP_BRUSH eBrush);

NS_END
