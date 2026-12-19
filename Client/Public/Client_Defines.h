#pragma once

#include <bit>
#include <charconv>
#include <chrono>
#include <cstring>
#include <deque>
#include <format>
#include <set>
#include <system_error>
#include <thread>
#include <tuple>
#include <variant>

#include "Engine_Defines.h"
#include "json.hpp"

NS_BEGIN(Client)

// 수업의 타입과 표준 이름을 Client 안에서 함께 쓴다. 공통 헤더의 전역 범위에는 이름을 열지 않는다.
using namespace std;
using namespace Engine;
using namespace nlohmann;

// 레벨 번호는 원형·층 배열의 첨자다. END가 개수이므로 값을 직접 매기지 않는다.
// STATIC은 모든 레벨이 함께 쓰는 원형, LOADING은 레벨 사이의 로딩 화면이다.
enum class LEVEL
{
	STATIC,
	LOADING,
	LOBBY,
	CHARACTER_SELECT,
	VILLAGE,
	TRAINING,
	DUNGEON,
	RAID,
	CREATION_MOVIE,
	DUEL,
	END
};

// Engine은 0번 자리를 레벨 교체 때 비우지 않는다(4.6). STATIC의 순서를 바꾸면 여기서 컴파일이 멈춘다.
static_assert(Engine::To_Index(LEVEL::STATIC) == Engine::g_iStaticLevelIndex);

// Win32 창과 백 버퍼는 현재 모니터의 물리 픽셀로 측정한다. 아래 기준 좌표에는 DPI를 곱하지 않는다.
// UI 배치와 마우스 좌표의 기준 크기. 창 크기와 무관하게 이 좌표로 배치하고, Engine이 16:9 뷰포트에 맞춰 그린다.
constexpr int32_t g_iCanvasSizeX{1280};
constexpr int32_t g_iCanvasSizeY{720};

NS_END
// Client.cpp가 한 번 정의한다. Engine은 이 전역을 읽지 않고 ENGINE_DESC로 받는다.
extern HINSTANCE g_hInstance;
extern HWND g_hWnd;
