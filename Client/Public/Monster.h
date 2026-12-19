#pragma once

#include "Character.h"

NS_BEGIN(Client)

// 편집기와 전투는 게시된 패턴 시간으로 지면에서 띄울 높이(월드 픽셀)를 구한다.
struct VENUS_FLIGHT final
{
	f32_t fElapsedTicks{}, fWindupTicks{}, fDurationTicks{};
};

f32_t Venus_FlightHeight(f32_t fElapsedTicks, f32_t fDurationTicks);
optional<VENUS_FLIGHT> Sample_VenusFlight(const Shared::S2C_STATE& State, const CSpriteAsset& Assets, f32_t fExtraTicks);

// 일반 몬스터와 보스의 보행·공격은 서버의 추적 상태와 전조 시각을 따른다.
class CMonster : public CCharacter
{
protected:
	CMonster(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CMonster(const CMonster& Prototype);

public:
	~CMonster() override = default;

	// 매 프레임 몬스터 동작 선택과 부위 합성
protected:
	const SPRITE_PROFILE* Find_Profile() const override;
	void Compose_Body(const Shared::S2C_STATE& State, const SPRITE_PROFILE& Profile, const SPRITE_MOTION& Motion,
					  f32_t fExtraTicks, DRAW_POSE& Pose) override;
	void Select_MonsterAction(const Shared::S2C_STATE& State, const SPRITE_MOTION& Motion, f32_t fExtraTicks,
							  DRAW_POSE& OutPose);

	// 관문별 외형을 직접 그릴 때는 이동 틱과 공격 시작 틱을 따로 읽는다.
private:
	void Compose_Boss(const Shared::S2C_STATE& State, const BOSS_LOOK& Look, const DRAW_POSE& Pose,
					  f32_t fExtraTicks, optional<VENUS_FLIGHT> Flight = nullopt);
	optional<f64_t> Sample_BossAttack(const Shared::S2C_STATE& State, f32_t fExtraTicks, f64_t fLeadSeconds);

	// 서버에서 한 틱만 오는 일반 타격도 시트의 마지막 프레임까지 재생한다.
private:
	uint8_t m_iGate{};
	bool_t m_bStriking{};
	optional<uint64_t> m_AttackTick;

	// 객체의 초기화 및 생성
public:
	static unique_ptr<CMonster> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END
