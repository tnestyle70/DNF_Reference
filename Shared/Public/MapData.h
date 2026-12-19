#pragma once

#include "Shared_Defines.h"
#include "../../External/nlohmann/json.hpp"

NS_BEGIN(Shared)

using namespace nlohmann;

// 게시한 맵의 rows[y][x]는 Client의 벽 그림과 Server의 이동 판정이 함께 읽는 칸이다.
// 에디터도 같은 크기와 문자 규칙으로 저장본을 확인한다. 어느 칸으로 이동할 수 있는지는 Server가 정한다.
inline constexpr int32_t g_iMapWidth = 24;
inline constexpr int32_t g_iMapHeight = 12;

// runtime.json의 maps 객체를 받는다. 한 행이라도 잘못되면 도중에 읽은 맵을 호출자에게 넘기지 않는다.
MAP_ROWS_BY_ID Read_MapRows(const json& Maps);

NS_END
