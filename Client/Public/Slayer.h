#pragma once

#include "Player.h"

NS_BEGIN(Client)

// 귀검사 두 전직은 장비가 포함된 한 장을 쓴다. 직업에 따라 대기 그림과 발 기준점이 다르다.
class CSlayer final : public CPlayer
{
private:
	CSlayer(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CSlayer(const CSlayer& Prototype);

public:
	~CSlayer() override = default;

private:
	// 서버의 직업 번호로 대기 그림과 발 좌표를 정한다.
	const SPRITE_PROFILE* Find_Profile() const override;
	void Select_Parts(const SPRITE_MOTION& Motion, DRAW_POSE& OutPose) const override;
	void Add_IdleParts(const SPRITE_PROFILE& Profile, const DRAW_POSE& Pose, SPRITE_LAYER& Quad) override;

public:
	static unique_ptr<CSlayer> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END
