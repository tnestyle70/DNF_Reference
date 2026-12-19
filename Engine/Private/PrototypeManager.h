#pragma once

#include "Prototype.h"

NS_BEGIN(Engine)

class CPrototypeManager final
{
public:
	// 레벨 하나가 태그마다 원형 하나를 소유한다. 같은 태그를 다시 등록하면 실패한다.
	using SLOT = map<wstring, unique_ptr<CPrototype>, less<>>;

public:
	explicit CPrototypeManager(uint32_t count) : m_Levels(count) {}

public:
	bool_t Has_Index(uint32_t index) const;
	HRESULT Add_Prototype(uint32_t index, const wstring& tag, unique_ptr<CPrototype> item);
	// 맵에서 원형을 찾은 뒤 해당 형식의 Clone을 호출한다. 레이어와 렌더러는 반환된 사본을 공유한다.
	shared_ptr<CPrototype> Clone_Prototype(uint32_t index, wstring_view tag, void* arg);

public:
	// 레벨 초기화 중에는 원형 맵 전체를 교체해 이전 레벨의 태그와 충돌하지 않게 한다.
	void Swap_Slot(uint32_t index, SLOT& slot);
	void Clear(uint32_t index);

private:
	// 레벨 번호로 먼저 범위를 좁힌다. 다른 레벨과 같은 태그를 쓸 수 있다.
	vector<SLOT> m_Levels;
};

NS_END