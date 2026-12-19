#pragma once

#include "Timer.h"

NS_BEGIN(Engine)

class CTimerManager final
{
public:
	void Update_TimeDelta(wstring_view tag);
	f32_t Get_TimeDelta(wstring_view tag) const;

public:
	HRESULT Add_Timer(const wstring& tag);

private:
	// 태그별로 마지막 측정 시각을 보관해 각 타이머의 경과 시간을 독립적으로 계산한다.
	map<wstring, CTimer, less<>> m_Timers;
};

NS_END