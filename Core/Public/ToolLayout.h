#pragma once

#include "Core_Macro.h"

#include <windows.h>
#include <algorithm>

NS_BEGIN(DnfTools)

// 도구 패널 사이의 여백이다. 게임 HWND에 적용하지 않는다.
// 바탕 화면의 작업 영역을 기준으로 계산하므로 왼쪽 보조 모니터의 음수 원점도 유지한다.
inline RECT PreviewArea(RECT work, bool composition = false)
{
	const LONG width = work.right - work.left;
	const LONG height = work.bottom - work.top;
	const LONG preferred = composition ? width * 23 / 100 : width / 5;
	const LONG column = (std::min)(width / 4, (std::clamp)(preferred, 278L, 500L));
	const LONG available = width - 2 * column;

	// 시퀀서의 다섯 트랙과 전송 버튼이 아래쪽에 함께 보이도록 기본 높이를 확보한다.
	const LONG previewHeight = (std::min)(height * 63 / 100, available * 9 / 16 + 30);

	return {work.left + column, work.top, work.right - column, work.top + previewHeight};
}

NS_END
