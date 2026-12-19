#include "MapGrid.h"

NS_BEGIN(DnfStudio)

// 실제 배치는 CLevelWorld::Pick_Cell과 같은 1280×720 바닥이다. 마름모 보기에서는
// 열과 행을 각각 오른쪽 아래, 왼쪽 아래로 보낸다. 전체 36칸의 폭은 1200픽셀이다.
static constexpr double g_fHalfWidth = 1200.0 / (Shared::g_iMapWidth + Shared::g_iMapHeight);
static constexpr double g_fHalfHeight = g_fHalfWidth * .5;
static constexpr double g_fTopX = 40.0 + Shared::g_iMapHeight * g_fHalfWidth;
static constexpr double g_fTopY = 60.0;

MAP_POINT Project_Cell(MAP_POINT Cell, bool bDiamond)
{
	if (!bDiamond)
	{
		return {40.0 + Cell.fX * 50.0, 250.0 + Cell.fY * 30.0};
	}

	return {g_fTopX + (Cell.fX - Cell.fY) * g_fHalfWidth, g_fTopY + (Cell.fX + Cell.fY) * g_fHalfHeight};
}

MAP_POINT Unproject_Point(MAP_POINT Canvas, bool bDiamond)
{
	if (!bDiamond)
	{
		return {(Canvas.fX - 40.0) / 50.0, (Canvas.fY - 250.0) / 30.0};
	}

	const double fDifference = (Canvas.fX - g_fTopX) / g_fHalfWidth;
	const double fSum = (Canvas.fY - g_fTopY) / g_fHalfHeight;

	return {(fSum + fDifference) * .5, (fSum - fDifference) * .5};
}

bool Is_InsideGrid(MAP_POINT Cell)
{
	return Cell.fX >= 0 && Cell.fX < Shared::g_iMapWidth && Cell.fY >= 0 && Cell.fY < Shared::g_iMapHeight;
}

static Json::iterator Find_Spawn(Json& Spawns, int32_t iColumn, int32_t iRow)
{
	for (auto It = Spawns.begin(); It != Spawns.end(); ++It)
	{
		if (It->at("x") == iColumn && It->at("y") == iRow)
		{
			return It;
		}
	}

	return Spawns.end();
}

static bool Paint_Cell(Json& Map, int32_t iColumn, int32_t iRow, bool bWalkable)
{
	char& Tile = Map.at("rows").at(iRow).get_ref<string&>().at(iColumn);
	const char cBrush = bWalkable ? '.' : '#';

	if (Tile == cBrush)
	{
		return false;
	}

	// 시작점이나 몬스터 바로 아래를 막으면 저장 단계에서 거절된다.
	// 해당 칸만 보존하고 같은 획으로 지난 나머지 칸은 계속 칠한다.
	auto& Spawns = Map.at("spawns");

	if (!bWalkable && ((iColumn == 3 && iRow == 6) || Find_Spawn(Spawns, iColumn, iRow) != Spawns.end()))
	{
		return false;
	}

	Tile = cBrush;

	return true;
}

// 화면을 빠르게 가로질러도 이전 표본부터 이번 표본까지 통과한 각 셀을 한 번씩 방문한다.
// 다음 수직선과 수평선에 도착하는 선분 비율 중 작은 쪽으로 전진한다.
bool Paint_Path(Json& Map, MAP_POINT From, MAP_POINT To, bool bWalkable)
{
	if (!Is_InsideGrid(From) || !isfinite(To.fX) || !isfinite(To.fY))
	{
		return false;
	}

	int32_t iColumn = static_cast<int32_t>(From.fX);
	int32_t iRow = static_cast<int32_t>(From.fY);
	const double fDX = To.fX - From.fX;
	const double fDY = To.fY - From.fY;
	const int32_t iStepX = fDX > 0 ? 1 : -1;
	const int32_t iStepY = fDY > 0 ? 1 : -1;
	const double fEndX = floor(To.fX);
	const double fEndY = floor(To.fY);
	const double fNever = numeric_limits<double>::infinity();
	bool bChanged = false;

	while (iColumn >= 0 && iColumn < Shared::g_iMapWidth && iRow >= 0 && iRow < Shared::g_iMapHeight)
	{
		bChanged |= Paint_Cell(Map, iColumn, iRow, bWalkable);

		if (iColumn == fEndX && iRow == fEndY)
		{
			break;
		}

		const int32_t iEdgeX = iColumn + (iStepX > 0);
		const int32_t iEdgeY = iRow + (iStepY > 0);
		const double fCrossX = iColumn == fEndX ? fNever : (iEdgeX - From.fX) / fDX;
		const double fCrossY = iRow == fEndY ? fNever : (iEdgeY - From.fY) / fDY;

		// 꼭짓점을 정확히 지나면 두 축을 함께 넘는다. 점만 닿은 옆 칸은 건드리지 않는다.
		if (fCrossX <= fCrossY)
		{
			iColumn += iStepX;
		}

		if (fCrossY <= fCrossX)
		{
			iRow += iStepY;
		}
	}

	return bChanged;
}

bool Edit_Spawn(Json& Map, MAP_POINT Cell, MAP_BRUSH eBrush)
{
	if (!Is_InsideGrid(Cell))
	{
		return false;
	}

	const auto iX = static_cast<int32_t>(Cell.fX);
	const auto iY = static_cast<int32_t>(Cell.fY);
	auto& Spawns = Map.at("spawns");
	const auto Found = Find_Spawn(Spawns, iX, iY);

	if (eBrush == MAP_BRUSH::ERASE && Found != Spawns.end())
	{
		Spawns.erase(Found);
		return true;
	}

	// 파티원 시작 칸은 Tool/Publish.mjs에서도 몬스터 배치 후보에서 제외한다.
	if ((eBrush != MAP_BRUSH::CRAB && eBrush != MAP_BRUSH::WISP) ||
		(iX == 3 && (iY == 4 || iY == 5 || iY == 6 || iY == 8)) || Found != Spawns.end() || Spawns.size() >= 64 ||
		Map.at("rows").at(iY).get_ref<const string&>().at(iX) != '.')
	{
		return false;
	}

	Spawns.push_back({{"kind", eBrush == MAP_BRUSH::CRAB ? "crab" : "wisp"}, {"x", iX}, {"y", iY}});

	return true;
}

NS_END
