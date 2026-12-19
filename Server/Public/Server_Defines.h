#pragma once

#include "Shared_Defines.h"
#include "../../External/nlohmann/json.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <charconv>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

NS_BEGIN(Server)

using namespace std;
using namespace nlohmann;

using Json = json;
using ServerClock = chrono::steady_clock;

using CLEAR_WEAPONS = map<string, string>;

NS_END

NS_BEGIN(Server::PlayerSql)

using Value = variant<string_view, int64_t>;

NS_END
