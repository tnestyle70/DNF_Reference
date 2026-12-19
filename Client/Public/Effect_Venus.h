#pragma once

#include "Effect.h"

NS_BEGIN(Client)

// 같은 서버 표본을 다시 그리면 같은 위치와 밝기가 나오는 베누스 관문 연출이다.
// 월드의 패턴과 캔버스의 초상은 같은 전조 시계를 사용한다.
class CEffect_Venus final
{
public:
	enum class KIND : uint8_t
	{
		MIRROR, RIBBON, JEWEL, SPARKS, WAVE, DOME, RIFT, BURST, VENUS_GEM
	};
	enum class ANCHOR : uint8_t
	{
		TARGET, BOSS
	};
	struct CUE final
	{
		KIND type{};
		const char* name{};
		ANCHOR anchor{};
		f32_t x{}, y{};              // 기준점에서 떨어진 월드 픽셀
		f32_t start{}, duration{};   // 패턴 시작부터 20Hz 기준 틱
		f32_t scale{1.f};
		bool_t once{};                 // 한 패턴이 여러 원을 만들 때 첫 원에만 표시
	};

	struct CUT_IN final
	{
		const char* pTexture{};
		const wchar_t* pLine{};
		f32_t fOpacity{};
		f32_t fWidth{};
		const wchar_t* pPattern{};
		f32_t fProgress{};
		uint32_t iRemainingMs{};
	};

	// 매 프레임 전투 연출과 초상 대사 조회
public:
	static void Evaluate(const Shared::S2C_STATE& State, f32_t fExtraTicks, const CSpriteAsset& Assets,
						 const CEffect& Effects, vector<FIELD_VISUAL>& Out, optional<Engine::float2_t> vFeet = nullopt);
	static optional<CUT_IN> Get_CutIn(const Shared::S2C_STATE& State, f32_t fExtraTicks);

	// 편집기와 게임이 같은 표를 읽는다. Draw_Cue의 fLocalTick은 시작 지연을 뺀 재생 시간이다.
public:
	static uint8_t Get_Phase(const Shared::STATE_BOSS_CUE& Event, uint8_t iGate);
	static const json* Find_Branch(const CSpriteAsset& Assets, const Shared::STATE_BOSS_CUE& Event, uint8_t iGate);
	static void Draw_Branch(const json& Row, f32_t fTick, Engine::float2_t vTarget, Engine::float2_t vBoss,
							uint32_t iCircle, vector<FIELD_VISUAL>& Out);
	// 실습 화면은 방을 기다리지 않고 전조 시작부터 동일한 연출을 훑는다.
	static bool_t Draw_Preview(const json& Row, f32_t fTick, Engine::float2_t vTarget, Engine::float2_t vBoss,
							   const CSpriteAsset& Assets, vector<FIELD_VISUAL>& Out, size_t* pLineStart = nullptr);
	static f32_t Get_BindLift(const Shared::S2C_STATE& State, string_view strActor, f32_t fExtraTicks);
	static int Get_WindupTicks(uint8_t iGate, string_view strPattern);
	static span<const CUE> Get_Pattern(uint8_t iGate, string_view strPattern);
	static void Draw_Cue(const CUE& Cue, f32_t fLocalTick, Engine::float2_t vTarget, Engine::float2_t vBoss,
						 f32_t fRadius, const CSpriteAsset& Assets, const CEffect& Effects, vector<FIELD_VISUAL>& Out);

	// 레이드 첫 입장 때 초상과 분기 시트를 함께 준비한다.
public:
	// 관문별 텍스처는 필드가 소유하므로 전조마다 다시 만들지 않는다.
	static HRESULT Ready_CutIns(CSpriteAsset& Assets);
};

NS_END
