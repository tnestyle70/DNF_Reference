#pragma once

#include "../../Core/Public/Core_Macro.h"

// 채팅창에서만 쓰는 표준 타입과 GDI+ 선언이다. 게임과 공유하는 메모리 배치에는 포함하지 않는다.
#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <Windows.h>
#include <objidl.h>

// NOMINMAX를 사용하는 Win32 코드와 함께 쓸 때 GDI+ 헤더 내부의 한정되지 않은 호출에 필요하다.
NS_BEGIN(Gdiplus)
using std::max;
using std::min;
NS_END

#include <gdiplus.h>

NS_BEGIN(Chat)

using std::array;
using std::vector;
using std::wstring;
using std::wstring_view;

NS_END
