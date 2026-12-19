#pragma once

#include "Level.h"

NS_BEGIN(Engine)

class CLevelManager final
{
public:
	// 프레임 도중 들어온 전환 요청은 대기시킨다. 현재 레벨만 갱신하고 그린다.
	void Update_Priority(f32_t elapsed);
	void Update(f32_t elapsed);
	HRESULT Render();

public:
	HRESULT Request_Level(uint32_t index, unique_ptr<CLevel> level);
	HRESULT Apply_PendingLevel();
	bool_t Has_PendingLevel() const;
	bool_t Has_CurrentLevel() const;
	uint32_t Get_PendingLevelIndex() const;
	const CLevel* Get_CurrentLevel() const;
	uint32_t Get_CurrentLevelIndex() const;

private:
	// 새 레벨의 초기화가 끝날 때까지 현재 레벨을 유지한다. 대기 중인 요청은 하나만 받는다.
	unique_ptr<CLevel> m_Current, m_Pending;
	uint32_t m_CurrentIndex{}, m_PendingIndex{};
};

NS_END