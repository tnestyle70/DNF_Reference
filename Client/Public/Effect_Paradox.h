#pragma once

#include "Effect.h"

NS_BEGIN(Client)

// 서버 패턴의 시전·적중 구간을 4×4 시트의 두 구간에 대응한다. 미리보기도 같은 표본을 사용한다.
class CEffect_Paradox final
{
public:
	static optional<SPRITE_LAYER> Body(const Shared::S2C_STATE& State, f32_t fExtraTicks,
		float2_t vFeet, bool_t bFlip, const CSpriteAsset& Assets);
	static void Evaluate(const Shared::S2C_STATE& State, f32_t fExtraTicks, vector<FIELD_VISUAL>& Out);
	static HRESULT Ready(CSpriteAsset& Assets, uint8_t iGate = 0);
};

NS_END
