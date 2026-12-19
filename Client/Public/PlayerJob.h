#pragma once

#include "Client_Defines.h"
#include "StateMessages.h"

NS_BEGIN(Client)

// 서버가 보낸 STATE_ACTOR.slot과 STATE_CAST.job을 해석한다. 로비의 캐릭터 저장 칸과는 별개다.
enum class PLAYER_JOB : uint8_t
{
	BREAKER = 0,       // 제국기사
	WEAPON_MASTER = 1, // 귀검사
	GHOST_BLADE = 2    // 귀검사
};

// 파티원의 직업은 내 기술 목록과 다르므로 시전자가 보낸 직업·슬롯·시전 길이로 구분한다.
// 구형 서버의 8틱 시전과 편집기에서 별도로 배치한 동작, 결투장에는 새 시연을 씌우지 않는다.
const Shared::BREAKER_PRACTICE* Find_BreakerReplay(const Shared::S2C_STATE& State, const Shared::STATE_CAST& Cast);

bool_t Uses_SeaBane(const Shared::S2C_STATE& State, const Shared::STATE_CAST& Cast);

// 몸과 효과에 같은 변위를 적용한다. 한 칸 앞 표적에도 회전할 공간을 두고 반전은 여기서 한 번만 한다.
float2_t Get_CastTravel(const Shared::STATE_CAST& Cast);

NS_END
