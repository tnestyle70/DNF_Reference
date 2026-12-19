#include "Timer.h"

NS_BEGIN(Engine)

void CTimer::Update()
{
	LARGE_INTEGER now{};

	if (QueryPerformanceCounter(&now))
	{
		m_Delta = static_cast<f32_t>(static_cast<f64_t>(now.QuadPart - m_Last.QuadPart) /
									 static_cast<f64_t>(m_Frequency.QuadPart));
		m_Last = now;
	}
}

f32_t CTimer::Get_TimeDelta() const
{
	return m_Delta;
}

bool_t CTimer::Start()
{
	return QueryPerformanceFrequency(&m_Frequency) && m_Frequency.QuadPart && QueryPerformanceCounter(&m_Last);
}

NS_END