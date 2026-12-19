#pragma once
#include "Navigation.h"

// Assets/Bosses/Venus/Patterns/Tide.json의 배치다. 실제 방에서는 보행 가능한 칸만 쓴다.
namespace Server
{
inline constexpr MapCell VenusGems[] = {
	{3, 2},
	{7, 1},
	{11, 2},
	{15, 1},
	{19, 2},
	{5, 5},
	{9, 5},
	{14, 5},
	{18, 5},
	{2, 8},
	{6, 9},
	{10, 8},
	{14, 9},
	{19, 8},
};
}
