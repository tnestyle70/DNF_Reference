#pragma once

#include "Core_Macro.h"

NS_BEGIN(DnfUI)

// 게임과 채팅 전용이다. 편집기 ImGui는 StudioMain에서 별도 서체를 고른다.
// 한 파일의 바탕·바탕체·궁서·궁서체 중 바탕체를 지정한다.
inline constexpr wchar_t DefaultPath[] = L"Resource/Font/batang.ttc";
inline constexpr wchar_t DefaultFamily[] = L"BatangChe";

NS_END
