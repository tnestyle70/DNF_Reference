#pragma once

#include "Effect.h"
#include "Sprite.h"

NS_BEGIN(Client)

// 연출 시계를 따로 누적하지 않고 현재 전투 표본에서 같은 자세와 효과를 구한다.
class CEffect_Vanitas final
{
public:
	static bool_t Is_Active(const Shared::S2C_STATE& State);
	static SPRITE_LAYER Body(const Shared::S2C_STATE& State, f32_t fExtraTicks,
		float2_t vFeet, bool_t bFlip, bool_t bWalk);
	static void Evaluate(const Shared::S2C_STATE& State, f32_t fExtraTicks, vector<FIELD_VISUAL>& Out);
	static HRESULT Ready(CSpriteAsset& Assets);
};

NS_END
