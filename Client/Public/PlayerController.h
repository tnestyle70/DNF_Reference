#pragma once

#include "KeyBindings.h"

NS_BEGIN(Client)

// 프로필별 가상 키를 DirectInput 스캔 코드에 대응시킨다. 게임 레벨에서만 읽거나 공격을 제출한다.
class CPlayerController final
{
public:
	static CPlayerController& Get();

	// 이동은 매 프레임, 일반 스킬은 새로 누를 때, 수련장 검술은 공통 후딜이 끝날 때도 읽는다.
	Engine::float2_t Read_Movement() const;
	void Submit_Attacks();

	void Select_Profile(int profile);
	int Get_Profile() const;
	const CKeyBindings& Get_Bindings() const;
	// 변경한 표를 파일에 저장한 뒤 성공한 경우에만 현재 키를 교체한다.
	bool_t Reset_Bindings();
	bool_t Bind(int slot, int key);

private:
	static uint8_t Scan(int key);

private:
	CKeyBindings m_Bindings;
	int m_Profile{1};
	// 같은 서버 틱을 여러 프레임 그려도 연속 공격은 한 번만 보낸다. 로컬 연습은 0틱부터 시작한다.
	optional<uint64_t> m_iLastAttackTick;
};

NS_END
