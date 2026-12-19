#pragma once

#include "Engine_StdDefines.h"

NS_BEGIN(Engine)

// enum class 값을 배열 첨자로 바꾼다. 수업의 ETOUI 매크로와 달리 enum이 아닌 값을 넣으면 컴파일이 멈춘다.
template <typename T>
constexpr uint32_t To_Index(T eValue)
{
	static_assert(is_enum_v<T>, "To_Index accepts enum types only.");
	return static_cast<uint32_t>(eValue);
}

NS_END