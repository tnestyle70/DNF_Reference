#include "MapData.h"

NS_BEGIN(Shared)

MAP_ROWS_BY_ID Read_MapRows(const json& Maps)
{
	if (!Maps.is_object() || Maps.empty())
	{
		throw runtime_error("게시 데이터 오류 · maps에 맵이 없습니다.");
	}

	MAP_ROWS_BY_ID RowsByMap;

	for (const auto& [strMapID, Map] : Maps.items())
	{
		if (strMapID.empty() || !Map.contains("rows") || !Map.at("rows").is_array() ||
			Map.at("rows").size() != g_iMapHeight)
		{
			throw runtime_error("게시 데이터 오류 · maps." + strMapID + ".rows의 행 수를 확인하세요.");
		}

		const auto& Rows = Map.at("rows");
		MAP_ROWS Grid;
		Grid.reserve(g_iMapHeight);

		for (size_t iRow = 0; iRow < Rows.size(); ++iRow)
		{
			const auto& Row = Rows.at(iRow);

			if (!Row.is_string())
			{
				throw runtime_error("게시 데이터 오류 · " + strMapID + "의 각 행은 문자열이어야 합니다.");
			}

			// 이동 가능한 칸과 벽만 허용해야 그림과 충돌 판정이 같은 격자를 가리킨다.
			const auto& strCells = Row.get_ref<const string&>();

			if (strCells.size() != g_iMapWidth || strCells.find_first_not_of(".#") != string::npos)
			{
				throw runtime_error("게시 데이터 오류 · maps." + strMapID + ".rows[" +
					to_string(iRow) + "]의 열 수와 칸 문자를 확인하세요.");
			}

			Grid.push_back(strCells);
		}

		RowsByMap.emplace(strMapID, move(Grid));
	}

	return RowsByMap;
}

NS_END
