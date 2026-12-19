#pragma once

#include "ServerTypes.h"

NS_BEGIN(Server)

struct MapCell
{
	int x = 0;
	int y = 0;
	bool operator==(const MapCell&) const = default;
};

MapCell Cell_Of(const Json& actor);
int Step_Ticks(const Json& actor);
double Distance(MapCell a, MapCell b);

// 맵 진입 때 고정한 격자를 이동, 몬스터 추적, 시야 검사에서 함께 사용한다.
class CNavigation
{
public:
	// 같은 격자에서 목적지 접근과 직선 시야를 검사하고 다음 한 칸만 선택한다.
	bool Walkable(MapCell cell) const;
	bool Visible(MapCell from, MapCell target) const;
	optional<MapCell> Next(MapCell from, MapCell target) const;
	void Move(Json& actor, double dx, double dy, double distance) const;
	void Move_Duel(Json& actor, int dx, int dy, int64_t step) const;
	int Width() const;
	int Height() const;

private:
	// A* 탐색 한 번 동안 후보 칸과 시작점부터의 비용, 목표까지의 예상 총비용을 저장한다.
	struct SEARCH_NODE final
	{
		int32_t iCell{};
		int32_t iCost{};
		int32_t iEstimatedTotal{};
	};

	// 스테이지를 바꾸기 전까지 유지하는 행 배열이다. 후보 탐색 자료는 각 호출에서만 쓴다.
	vector<string> m_Rows;

public:
	// 입장할 때 카탈로그의 격자를 한 번 복사한다.
	void Load(const vector<string>& Rows);
};

NS_END
