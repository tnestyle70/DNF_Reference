#include "Navigation.h"

NS_BEGIN(Server)

// 클라이언트의 Pick_Cell처럼 칸 중심에서 반 칸을 넘을 때만 판정 칸이 바뀐다.
static MapCell Cell_At(double x, double y)
{
	return {static_cast<int>(round(x)), static_cast<int>(round(y))};
}

MapCell Cell_Of(const Json& actor)
{
	return Cell_At(actor.at("x").get<double>(), actor.at("y").get<double>());
}

double Distance(MapCell a, MapCell b)
{
	return hypot(double(a.x) - b.x, double(a.y) - b.y);
}

int Step_Ticks(const Json& actor)
{
	const string kind = actor.value("kind", "");

	if (kind == "warden")
	{
		return 11;
	}

	if (kind == "wisp")
	{
		return 6;
	}

	if (kind == "crab")
	{
		return 7;
	}

	return actor.value("id", "").starts_with("b") ? 5 : 4;
}

bool CNavigation::Walkable(MapCell cell) const
{
	return cell.x >= 0 && cell.y >= 0 && cell.x < Width() && cell.y < Height() && m_Rows[cell.y][cell.x] != '#';
}

bool CNavigation::Visible(MapCell from, MapCell target) const
{
	// 셀 중심을 잇는 선이 모서리를 지날 때는 양쪽 이웃을 모두 검사해 벽 너머 공격을 막는다.
	const int dx = target.x - from.x, dy = target.y - from.y;
	const int sx = (0 < dx) - (dx < 0), sy = (0 < dy) - (dy < 0);
	int i = 1, j = 1;

	while (from != target)
	{
		const int tx = i * abs(dy), ty = j * abs(dx);

		if (tx == ty && (!Walkable({from.x + sx, from.y}) || !Walkable({from.x, from.y + sy})))
		{
			return false;
		}

		if (tx <= ty)
		{
			from.x += sx;
			i += 2;
		}

		if (tx >= ty)
		{
			from.y += sy;
			j += 2;
		}

		if (!Walkable(from))
		{
			return false;
		}
	}

	return true;
}

optional<MapCell> CNavigation::Next(MapCell from, MapCell target) const
{
	if (!Walkable(from) || !Walkable(target))
	{
		return nullopt;
	}

	if (from == target)
	{
		return target;
	}

	// 네 이웃의 이동 비용은 1이다. f가 같은 경우 먼저 넣은 칸을 꺼내 이동 재현 순서를 고정한다.
	const int width = Width(), start = from.y * width + from.x, goal = target.y * width + target.x;
	vector<int> cost(width * Height(), numeric_limits<int>::max());
	vector<int> parent(cost.size(), -1);
	vector<SEARCH_NODE> open = {{start, 0, 0}};

	cost[start] = 0;

	const MapCell offsets[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

	while (!open.empty())
	{
		auto best = open.begin();

		for (auto it = open.begin(); it != open.end(); ++it)
		{
			if (it->iEstimatedTotal < best->iEstimatedTotal)
			{
				best = it;
			}
		}

		const SEARCH_NODE Node = *best;

		open.erase(best);

		if (cost[Node.iCell] != Node.iCost)
		{
			continue;
		}

		if (Node.iCell == goal)
		{
			int next = goal;

			while (parent[next] != start)
			{
				next = parent[next];
			}

			return MapCell{next % width, next / width};
		}

		for (const MapCell offset : offsets)
		{
			const MapCell cell{Node.iCell % width + offset.x, Node.iCell / width + offset.y};

			if (!Walkable(cell))
			{
				continue;
			}

			const int next = cell.y * width + cell.x, g = Node.iCost + 1;

			if (cost[next] <= g)
			{
				continue;
			}

			cost[next] = g;
			parent[next] = Node.iCell;
			open.push_back({next, g, g + abs(cell.x - target.x) + abs(cell.y - target.y)});
		}
	}

	return nullopt;
}

// 한 틱에 한 칸보다 짧게 이동한다. 열린 바닥에서는 두 축을 함께 적분하고,
// 벽에 닿은 경우에만 막히지 않은 축으로 미끄러진다. 모서리 두 벽 사이를 뚫을 수 없다.
void CNavigation::Move(Json& actor, double dx, double dy, double distance) const
{
	const double length = hypot(dx, dy);

	if (length == 0.)
	{
		return;
	}

	// 1/6칸을 여러 번 더하면 마지막 걸음에 반올림 오차가 남는다.
	// 잔여 거리가 이번 걸음과 같을 때는 도착점을 정확히 써서 목적지를 즉시 비운다.
	constexpr double dArrivalTolerance = 1e-10;
	const double scale = length <= distance + dArrivalTolerance ? 1. : distance / length;
	const double x = actor.at("x"), y = actor.at("y");
	double nextX = clamp(x + dx * scale, 0., double(Width() - 1));
	double nextY = clamp(y + dy * scale, 0., double(Height() - 1));
	const MapCell from = Cell_At(x, y);

	if (!Visible(from, Cell_At(nextX, nextY)))
	{
		if (!Walkable(Cell_At(nextX, y)))
		{
			nextX = x;
		}

		if (!Walkable(Cell_At(x, nextY)) || !Walkable(Cell_At(nextX, nextY)))
		{
			nextY = y;
		}
	}

	actor["x"] = nextX;
	actor["y"] = nextY;
}

// 결투의 판정 프레임과 한 칸 이동 규칙은 그대로 유지한다.
void CNavigation::Move_Duel(Json& actor, int dx, int dy, int64_t step) const
{
	const MapCell from = Cell_Of(actor);
	MapCell offsets[] = {{dx, 0}, {0, dy}};

	if (step % 2 == 0)
	{
		swap(offsets[0], offsets[1]);
	}

	for (const MapCell offset : offsets)
	{
		const MapCell next{from.x + offset.x, from.y + offset.y};

		if (next != from && Walkable(next))
		{
			actor["x"] = next.x;
			actor["y"] = next.y;

			return;
		}
	}
}

int CNavigation::Width() const
{
	return static_cast<int>(m_Rows.front().size());
}

int CNavigation::Height() const
{
	return static_cast<int>(m_Rows.size());
}

void CNavigation::Load(const vector<string>& Rows)
{
	// 방을 시작할 때 검증을 마친 24×12 격자를 복사한다. 이후 경로 탐색에는 JSON이 필요 없다.
	m_Rows = Rows;
}

NS_END
