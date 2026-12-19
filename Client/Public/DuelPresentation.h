#pragma once

#include "Client_Defines.h"
#include "DuelFrames.h"
#include "StateMessages.h"

NS_BEGIN(Client)

// 수신한 한 표본 안에서만 참조한다. 결과 화면에서는 상대가 이미 나가 한 명만 남을 수 있다.
const Shared::DUEL_FIGHTER* Find_DuelFighter(const Shared::S2C_STATE& State, const string& strID);

// 20Hz 단위인 CLevelWorld::Elapsed_Ticks를 60Hz 단위로 바꾼다. 정기 표본 간격(2F)을 넘겨
// 미래의 회복이나 착지를 미리 그리지 않는다. 시전 그림과 이펙트가 이 보간값을 함께 사용한다.
f32_t Duel_ExtraFrames(f32_t fExtraTicks);

f32_t Duel_CastFrame(const Shared::STATE_CAST& Cast, f32_t fExtraTicks);

NS_END
