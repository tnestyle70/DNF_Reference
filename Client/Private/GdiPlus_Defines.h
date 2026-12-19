#pragma once

#include "Client_Defines.h"
#include <objidl.h>

// 프로젝트가 NOMINMAX를 사용하므로 GDI+ 헤더가 참조하는 두 이름만 제공한다.
NS_BEGIN(Gdiplus)
using std::min;
using std::max;
NS_END

#include <gdiplus.h>

#pragma comment(lib, "gdiplus.lib")
