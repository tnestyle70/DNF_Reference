#include "TimerManager.h"

NS_BEGIN(Engine)

void CTimerManager::Update_TimeDelta(wstring_view tag)
{
	const auto it = m_Timers.find(tag);

	if (it != m_Timers.end())
	{
		it->second.Update();
	}
}

f32_t CTimerManager::Get_TimeDelta(wstring_view tag) const
{
	const auto it = m_Timers.find(tag);

	return it == m_Timers.end() ? 0.f : it->second.Get_TimeDelta();
}

HRESULT CTimerManager::Add_Timer(const wstring& tag)
{
	CTimer timer;

	if (tag.empty() || !timer.Start())
	{
		return E_INVALIDARG;
	}

	return m_Timers.emplace(tag, timer).second ? S_OK : HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
}

NS_END