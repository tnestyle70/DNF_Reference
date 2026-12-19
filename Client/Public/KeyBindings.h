#pragma once

#include "Client_Defines.h"

NS_BEGIN(Client)

// 프로필 한 개의 이동·전투 슬롯에 대응하는 가상 키를 소유한다. 화면과 입력 처리는 같은 표를 읽는다.
class CKeyBindings final
{
public:
	static constexpr int g_iMovementKeys = 4, g_iCombatSlots = 15;
	using TABLE = array<int, g_iMovementKeys + g_iCombatSlots>;

	bool_t Try_Bind(int slot, int key);
	wstring Get_KeyName(int slot) const;
	const TABLE& Get_Keys() const;

private:
	// 앞 네 칸은 좌우·상하 이동이고 나머지는 기본 공격부터 시작하는 전투 슬롯이다.
	TABLE m_Keys{};
public:
	void Reset();
	void Load_Profile(int profile);
	bool_t Save_Profile(int profile) const;
	void Load(const json& saved);
};

NS_END
