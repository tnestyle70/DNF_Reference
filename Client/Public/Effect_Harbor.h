#pragma once

#include "Effect.h"

NS_BEGIN(Client)

// 항구 두 전투에서 서버가 보낸 보스의 위치와 판정별 시각을 시트의 동작으로 바꾼다.
class CEffect_Harbor final
{
public:
	static const wchar_t* Title(const Shared::S2C_STATE& State);
	static SPRITE_LAYER Body(const Shared::S2C_STATE& State, f32_t fExtraTicks,
		float2_t vFeet, bool_t bFlip, const CSpriteAsset& Assets);
	static void Evaluate(const Shared::S2C_STATE& State, f32_t fExtraTicks, vector<FIELD_VISUAL>& Out);
	static HRESULT Ready(CSpriteAsset& Assets, string_view strMap);
};

NS_END
