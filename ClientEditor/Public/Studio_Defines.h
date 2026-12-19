#pragma once

#include "../../Core/Public/Core_Macro.h"
#include "../../External/nlohmann/json.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

NS_BEGIN(DnfStudio)

using namespace std;
using namespace nlohmann;
using Microsoft::WRL::ComPtr;
using Json = json;
namespace fs = std::filesystem;

// ImGui와 JSON에서 받은 UTF-8 바이트를 Windows의 시스템 코드 페이지로 해석하면 한글 경로를 열 수 없다.
// C++20의 char8_t 문자열로 인코딩을 표시하고 파일 시스템의 기본 경로 형식으로 변환한다.
inline fs::path Path_FromUtf8(string_view text)
{
	return fs::path(u8string(text.begin(), text.end()));
}

NS_END
