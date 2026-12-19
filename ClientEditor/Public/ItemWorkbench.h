#pragma once

#include "Studio_Defines.h"

NS_BEGIN(DnfStudio)

struct Studio;

// 저작본을 게임과 같은 서버 규칙으로 검사한다. 가방과 주문 영수증은 이 도구의 메모리 DB에서만 유지한다.
void Focus_ItemWorkbench(Studio& Doc);
void Draw_ItemWorkbench(Studio& Doc);
void Check_ItemWorkbench(const Json& Game);

NS_END
