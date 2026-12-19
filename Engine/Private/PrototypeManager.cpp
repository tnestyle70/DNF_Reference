#include "PrototypeManager.h"

NS_BEGIN(Engine)

bool_t CPrototypeManager::Has_Index(uint32_t index) const
{
	return index < m_Levels.size();
}

HRESULT CPrototypeManager::Add_Prototype(uint32_t index, const wstring& tag, unique_ptr<CPrototype> item)
{
	if (!Has_Index(index) || !item || tag.empty())
	{
		return E_INVALIDARG;
	}

	return m_Levels[index].emplace(tag, move(item)).second ? S_OK : HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
}

shared_ptr<CPrototype> CPrototypeManager::Clone_Prototype(uint32_t index, wstring_view tag, void* arg)
{
	if (!Has_Index(index))
	{
		return nullptr;
	}

	const auto it = m_Levels[index].find(tag);

	return it == m_Levels[index].end() ? nullptr : it->second->Clone(arg);
}

void CPrototypeManager::Swap_Slot(uint32_t index, SLOT& slot)
{
	m_Levels.at(index).swap(slot);
}

void CPrototypeManager::Clear(uint32_t index)
{
	m_Levels.at(index).clear();
}

NS_END