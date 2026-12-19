#include "LevelManager.h"

NS_BEGIN(Engine)

void CLevelManager::Update_Priority(f32_t elapsed)
{
	if (m_Current)
	{
		m_Current->Update_Priority(elapsed);
	}
}

void CLevelManager::Update(f32_t elapsed)
{
	if (m_Current)
	{
		m_Current->Update(elapsed);
	}
}

HRESULT CLevelManager::Render()
{
	return m_Current ? m_Current->Render() : S_OK;
}

HRESULT CLevelManager::Request_Level(uint32_t index, unique_ptr<CLevel> level)
{
	if (!index || !level || m_Pending)
	{
		return E_INVALIDARG;
	}

	m_Pending = move(level);
	m_PendingIndex = index;

	return S_OK;
}

HRESULT CLevelManager::Apply_PendingLevel()
{
	if (!m_Pending)
	{
		return S_FALSE;
	}

	// 대상 번호의 별도 Layer·Prototype 저장소에 초기화한다. 실패는 GameInstance가 해당 저장소와 함께 폐기한다.
	HRESULT hr = E_FAIL;

	try
	{
		hr = m_Pending->Initialize();
	}
	catch (const bad_alloc&)
	{
		hr = E_OUTOFMEMORY;
	}
	catch (const exception&)
	{
		hr = E_FAIL;
	}

	if (SUCCEEDED(hr))
	{
		m_Current = move(m_Pending);
		m_CurrentIndex = m_PendingIndex;
	}
	else
	{
		m_Pending.reset();
	}

	return hr;
}

bool_t CLevelManager::Has_PendingLevel() const
{
	return m_Pending != nullptr;
}

bool_t CLevelManager::Has_CurrentLevel() const
{
	return m_Current != nullptr;
}

uint32_t CLevelManager::Get_PendingLevelIndex() const
{
	return m_PendingIndex;
}

const CLevel* CLevelManager::Get_CurrentLevel() const
{
	return m_Current.get();
}

uint32_t CLevelManager::Get_CurrentLevelIndex() const
{
	return m_CurrentIndex;
}

NS_END