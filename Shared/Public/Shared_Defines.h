#pragma once

#include "../../Core/Public/Core_Macro.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <ratio>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

NS_BEGIN(Shared)

using namespace std;

// 방 스레드만 증가시키는 서버 틱 번호. 64비트라 서버 수명 안에 되돌아가지 않는다.
using SERVER_TICK = uint64_t;

// 연결마다 서버가 발급한다. 0은 '없음'이며 한 프로세스 안에서 재사용하지 않는다.
using SESSION_ID = uint32_t;

using TOKEN = array<uint8_t, 16>;

using MAP_ROWS = vector<string>;
using MAP_ROWS_BY_ID = map<string, MAP_ROWS>;

// 클라이언트가 구매·물약 요청마다 새로 만드는 128비트 값이다.
// 같은 값을 다시 보내면 서버는 바뀐 행 없이 첫 결과를 다시 돌려준다.
struct REQUEST_ID final
{
	array<uint8_t, 16> Bytes{};

	bool operator==(const REQUEST_ID&) const = default;
};

inline constexpr uint16_t DEFAULT_TCP_PORT = 17840;
inline constexpr uint16_t DEFAULT_UDP_PORT = 17841;

// 서버는 초당 30번 위치를 확정한다. 기존 전투·연출 파일과 패킷 tick은 1/20초 단위다.
inline constexpr intmax_t SERVER_TICKS_PER_SECOND = 30;
inline constexpr intmax_t CONTENT_TICKS_PER_SECOND = 20;
inline constexpr intmax_t TICKS_PER_SECOND = CONTENT_TICKS_PER_SECOND;
using SERVER_TICK_DURATION = chrono::duration<int64_t, ratio<1, SERVER_TICKS_PER_SECOND>>;
using TICK_DURATION = chrono::duration<int64_t, ratio<1, TICKS_PER_SECOND>>;

NS_END

// 이전 판의 서버·편집기와 G09까지 유지하는 Client도 같은 틱과 포트 값을 읽는다.
NS_BEGIN(Dnf)

inline constexpr auto DefaultTcpPort = Shared::DEFAULT_TCP_PORT;
inline constexpr auto DefaultUdpPort = Shared::DEFAULT_UDP_PORT;
inline constexpr int TicksPerSecond = static_cast<int>(Shared::TICKS_PER_SECOND);
inline constexpr int MillisecondsPerTick = 1000 / TicksPerSecond;

NS_END
