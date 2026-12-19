#pragma once

#include "../Core/Public/Core_Macro.h"

// 독립 검사에서 쓰는 표준 헤더만 모은다. 게임 객체와 장치 선언은 각 검사에서 직접 포함한다.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

NS_BEGIN(Harness)

namespace fs = std::filesystem;

NS_END
