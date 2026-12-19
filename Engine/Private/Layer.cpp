#include "Layer.h"

NS_BEGIN(Engine)

void CLayer::Update_Priority(f32_t elapsed)
{
	for (const auto& item : m_Objects)
	{
		item->Update_Priority(elapsed);
	}
}

void CLayer::Update(f32_t elapsed)
{
	for (const auto& item : m_Objects)
	{
		item->Update(elapsed);
	}
}

void CLayer::Update_Late(f32_t elapsed)
{
	for (const auto& item : m_Objects)
	{
		item->Update_Late(elapsed);
	}
}

void CLayer::Add(shared_ptr<CGameObject> item)
{
	m_Objects.push_back(move(item));
}

CComponent* CLayer::Find_Component(uint32_t index, wstring_view tag) const
{
	if (index >= m_Objects.size())
	{
		return nullptr;
	}

	auto it = next(m_Objects.begin(), index);

	return (*it)->Find_Component(tag);
}

NS_END