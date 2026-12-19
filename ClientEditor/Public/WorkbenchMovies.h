#pragma once

#include "Studio_Defines.h"

NS_BEGIN(DnfStudio)

struct Studio;

// 현재 ImGui 패널 안에서 전직·생성 영상을 열고 닫는다. 게임 레벨의 재생 핸들은 사용하지 않는다.
void Draw_WorkbenchMovies(Studio& s);

NS_END
