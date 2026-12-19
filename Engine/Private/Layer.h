#pragma once

#include "GameObject.h"

NS_BEGIN(Engine)

class CLayer final
{
public:
	void Update_Priority(f32_t elapsed);
	void Update(f32_t elapsed);
	void Update_Late(f32_t elapsed);

public:
	void Add(shared_ptr<CGameObject> item);
	CComponent* Find_Component(uint32_t index, wstring_view tag) const;

private:
	// 세 번의 갱신에서 등록 순서로 순회한다. 번호로 찾을 때도 첫 객체부터 해당 위치까지 이동한다.
	list<shared_ptr<CGameObject>> m_Objects;
};

NS_END