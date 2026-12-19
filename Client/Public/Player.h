#pragma once

#include "Character.h"
#include "PlayerJob.h"

NS_BEGIN(Client)

// 플레이어의 피격·보행·시전 자세를 고른다. 직업별 부위는 같은 자세 첨자와 발 위치를 쓴다.
class CPlayer : public CCharacter
{
protected:
	CPlayer(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CPlayer(const CPlayer& Prototype);

public:
	~CPlayer() override = default;

	// 장비를 확인한 뒤에만 호출한다. 직업별 발밑 연출은 공통 빛 위에 쌓는다.
protected:
	void Add_Aura(const DRAW_POSE& Pose) override;

	// CCharacter::Compose가 준비한 위치와 방향에 부위 목록과 재생할 동작을 채운다.
private:
	void Select_Pose(const Shared::S2C_STATE& State, const SPRITE_MOTION& Motion,
					 f32_t fExtraTicks, DRAW_POSE& OutPose) const override;
	void Compose_Body(
		const Shared::S2C_STATE& State,
		const SPRITE_PROFILE& Profile,
		const SPRITE_MOTION& Motion,
		f32_t fExtraTicks,
		DRAW_POSE& Pose) override;

	virtual void Select_Parts(const SPRITE_MOTION& Motion, DRAW_POSE& OutPose) const = 0;
	void Select_PlayerAction(
		const Shared::S2C_STATE& State,
		const SPRITE_MOTION& Motion,
		f32_t fExtraTicks,
		DRAW_POSE& OutPose) const;

	bool_t Select_DuelReaction(
		const Shared::S2C_STATE& State,
		f32_t fExtraTicks,
		DRAW_POSE& OutPose) const;

	// 대기와 피격은 공통 사각형을 먼저 정하고 직업별로 대기 PNG를 붙인다.
private:
	void Add_PlayerIdle(const SPRITE_PROFILE& Profile, const DRAW_POSE& Pose);
	virtual void Add_IdleParts(
		const SPRITE_PROFILE& Profile,
		const DRAW_POSE& Pose,
		SPRITE_LAYER& Quad) = 0;
};

NS_END
