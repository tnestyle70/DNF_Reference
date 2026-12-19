#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

class CTimer final
{
public:
	void Update();
	f32_t Get_TimeDelta() const;

private:
	// 초당 카운트와 직전 측정값을 기억한다. Update에서 두 시각의 차이를 초 단위로 바꾼다.
	LARGE_INTEGER m_Frequency{}, m_Last{};
	f32_t m_Delta{};

public:
	bool_t Start();
};

NS_END