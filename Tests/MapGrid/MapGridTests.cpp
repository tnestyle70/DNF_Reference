#include "MapGrid.h"

#include "../Test_Defines.h"

NS_BEGIN(DnfStudio)

static void Check_Projection(bool bDiamond)
{
	for (int32_t iY = 0; iY < Shared::g_iMapHeight; ++iY)
	{
		for (int32_t iX = 0; iX < Shared::g_iMapWidth; ++iX)
		{
			for (double fOffset : {.001, .5, .999})
			{
				const MAP_POINT Cell{iX + fOffset, iY + fOffset};
				const auto Canvas = Project_Cell(Cell, bDiamond);
				const auto Pick = Unproject_Point(Canvas, bDiamond);
				assert(Is_InsideGrid(Pick));
				assert(std::abs(Cell.fX - Pick.fX) < 1e-10);
				assert(std::abs(Cell.fY - Pick.fY) < 1e-10);
			}
		}
	}

	assert(!Is_InsideGrid(Unproject_Point({0, 0}, bDiamond)));
	assert(!Is_InsideGrid(Unproject_Point({1279, 719}, bDiamond)));
	assert(!Is_InsideGrid({24, 11}));
	assert(!Is_InsideGrid({23, 12}));
}

static void Check_Paint(Json Maps)
{
	auto& Dock = Maps.at("dock");

	// 사용자가 저장한 이동 영역에 의존하지 않도록 테스트 사본만 빈 격자로 시작한다.
	Dock.at("rows") = Shared::MAP_ROWS(Shared::g_iMapHeight, string(Shared::g_iMapWidth, '.'));

	const auto Original = Dock;
	auto& Rows = Dock.at("rows");

	// 한 프레임에 24칸을 건너뛴 입력과 반대 방향으로 지우는 입력을 검사한다.
	assert(Paint_Path(Dock, {.1, .3}, {23.9, .7}, false));
	assert(Rows.at(0) == string(24, '#'));
	assert(!Paint_Path(Dock, {.1, .3}, {23.9, .7}, false));
	assert(Paint_Path(Dock, {23.9, .7}, {.1, .3}, true));
	assert(Dock == Original);
	assert(!Paint_Path(Dock, {-1, 0}, {22, 0}, false));
	assert(!Paint_Path(Dock, {3.5, 6.5}, {3.5, 6.5}, false));
	assert(Paint_Path(Dock, {22.5, 11.5}, {22.5, -5}, false));

	for (const auto& Row : Rows)
	{
		assert(Row.is_string());
		assert(Row.get_ref<const string&>().at(22) == '#');
	}

	assert(Paint_Path(Dock, {22.5, .5}, {22.5, 11.5}, true));
	assert(Dock == Original);
	assert(Paint_Path(Dock, {.5, .5}, {4.5, 4.5}, false));

	for (int32_t iRow = 0; iRow < 5; ++iRow)
	{
		string strExpected(24, '.');
		strExpected.at(iRow) = '#';
		assert(Rows.at(iRow) == strExpected);
	}

	auto& Reef = Maps.at("reef");
	Reef.at("rows") = Original.at("rows");
	Reef.at("rows").at(1).get_ref<string&>().at(7) = '#';
	Reef.at("spawns") = Json::array({{{"kind", "crab"}, {"x", 11}, {"y", 3}}});

	const auto Spawns = Reef.at("spawns");
	assert(!Paint_Path(Reef, {11.1, 3.1}, {11.1, 3.1}, false));
	assert(!Edit_Spawn(Reef, {3.5, 4.5}, MAP_BRUSH::CRAB));
	assert(!Edit_Spawn(Reef, {7.5, 1.5}, MAP_BRUSH::CRAB));
	assert(Edit_Spawn(Reef, {4.5, 4.5}, MAP_BRUSH::WISP));
	assert(!Edit_Spawn(Reef, {4.5, 4.5}, MAP_BRUSH::CRAB));
	assert(Edit_Spawn(Reef, {4.5, 4.5}, MAP_BRUSH::ERASE));
	assert(Reef.at("spawns") == Spawns);

	const auto Reloaded = Shared::Read_MapRows(Json::parse(Maps.dump()));
	assert(Reloaded.at("dock").at(4).at(4) == '#');
	assert(Reloaded.at("reef").at(3).at(11) == '.');
}

NS_END

int main()
{
	std::ifstream File("Tool/Documents/game.json");
	DnfStudio::Check_Projection(true);
	DnfStudio::Check_Projection(false);
	DnfStudio::Check_Paint(DnfStudio::Json::parse(File).at("maps"));
	std::cout << "Map Tool projection, painting, spawns and Shared round trip OK\n";
}
