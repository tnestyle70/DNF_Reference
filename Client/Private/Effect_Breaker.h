#pragma once

#include "Effect.h"

NS_BEGIN(Client)

inline constexpr uint64_t g_iBarrelTicks = 30;

// 시전 한 건에서 구한 월드 좌표와 정규화된 시각이다. 서버의 피해량, 대상, 시전 상태는 바꾸지 않는다.
struct BREAKER_CAST_VIEW final
{
	Engine::float2_t origin, target;
	f32_t progress{}, scale{}, alpha{};
	bool_t mirror{}, odyssey{};
	bool_t combo{};
	Engine::float2_t barrel{};
};

// 기존 스킬 시트에 겹치는 보조 레이어다. 카메라 이동과 확대는 필드가 다른 월드 효과와 함께 적용한다.
void Draw_BreakerLayers(const CEffect& effects, vector<FIELD_VISUAL>& draws, uint8_t slot, const BREAKER_CAST_VIEW& view);
void Draw_BreakerBarrel(vector<FIELD_VISUAL>& draws, Engine::float2_t feet, f32_t scale, f32_t alpha, f32_t angle);

NS_END
