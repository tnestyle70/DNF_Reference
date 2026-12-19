#pragma once

#include "Layer.h"

NS_BEGIN(Engine)

class CObjectManager final
{
public:
	// 한 레벨 안에서는 레이어 태그로 찾는다. 같은 태그의 객체는 하나의 CLayer에 모인다.
	using SLOT = map<wstring, CLayer, less<>>;

public:
	explicit CObjectManager(uint32_t count) : m_Levels(count) {}

public:
	// GameInstance가 공용 0번과 현재 레벨 번호를 넘겨 각 레이어를 갱신한다.
	void Update_Priority(uint32_t index, f32_t elapsed);
	void Update(uint32_t index, f32_t elapsed);
	void Update_Late(uint32_t index, f32_t elapsed);

public:
	HRESULT Add_GameObject(uint32_t index, const wstring& layer, shared_ptr<CGameObject> item);
	CComponent* Find_Component(uint32_t index, wstring_view layer, wstring_view component,
							   uint32_t object) const;

public:
	// 레벨 변경 전에 기존 맵을 빼 두고, 새 레벨의 초기화가 실패하면 그대로 돌려놓는다.
	void Swap_Slot(uint32_t index, SLOT& slot);
	void Clear(uint32_t index);

private:
	// 레벨 수는 엔진 초기화 때 정해진다. 레벨 번호로 해당 레이어 맵에 바로 접근한다.
	vector<SLOT> m_Levels;
};

NS_END