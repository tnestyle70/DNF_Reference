#include "ObjectManager.h"

NS_BEGIN(Engine)

void CObjectManager::Update_Priority(uint32_t index, f32_t elapsed)
{
	for (auto& layer : m_Levels.at(index))
	{
		layer.second.Update_Priority(elapsed);
	}
}

void CObjectManager::Update(uint32_t index, f32_t elapsed)
{
	for (auto& layer : m_Levels.at(index))
	{
		layer.second.Update(elapsed);
	}
}

void CObjectManager::Update_Late(uint32_t index, f32_t elapsed)
{
	for (auto& layer : m_Levels.at(index))
	{
		layer.second.Update_Late(elapsed);
	}
}

HRESULT CObjectManager::Add_GameObject(uint32_t index, const wstring& layer, shared_ptr<CGameObject> item)
{
	if (index >= m_Levels.size() || layer.empty() || !item)
	{
		return E_INVALIDARG;
	}

	m_Levels[index][layer].Add(move(item));

	return S_OK;
}

CComponent* CObjectManager::Find_Component(uint32_t index, wstring_view layer, wstring_view component,
										   uint32_t object) const
{
	if (index >= m_Levels.size())
	{
		return nullptr;
	}

	const auto it = m_Levels[index].find(layer);

	return it == m_Levels[index].end() ? nullptr : it->second.Find_Component(object, component);
}

void CObjectManager::Swap_Slot(uint32_t index, SLOT& slot)
{
	m_Levels.at(index).swap(slot);
}

void CObjectManager::Clear(uint32_t index)
{
	m_Levels.at(index).clear();
}

NS_END