#include "Slayer.h"

NS_BEGIN(Client)

CSlayer::CSlayer(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext) : CPlayer(pDevice, pContext)
{
}

CSlayer::CSlayer(const CSlayer& Prototype) : CPlayer(Prototype)
{
}

const CCharacter::SPRITE_PROFILE* CSlayer::Find_Profile() const
{
	// 마을 대기 94~97은 미장착과 세 등급 모두 같은 발을 기준으로 잘랐다.
	static constexpr SPRITE_PROFILE WeaponMaster{"diver", 130, 131, 67, 130};
	static constexpr SPRITE_PROFILE GhostBlade{"keeper", 128, 129, 64, 128};

	switch (static_cast<PLAYER_JOB>(m_Actor.slot.value()))
	{
	case PLAYER_JOB::WEAPON_MASTER:
		return &WeaponMaster;
	case PLAYER_JOB::GHOST_BLADE:
		return &GhostBlade;
	default:
		return nullptr;
	}
}

void CSlayer::Select_Parts(const SPRITE_MOTION&, DRAW_POSE& OutPose) const
{
	OutPose.Parts = {OutPose.pWeapon ? OutPose.pWeapon->strPart : OutPose.bUnarmed ? "body_unarmed" : "body"};
}

void CSlayer::Add_IdleParts(const SPRITE_PROFILE& Profile, const DRAW_POSE& Pose, SPRITE_LAYER& Quad)
{
	if (Pose.Parts.empty())
	{
		return;
	}

	// 전투 시트와 같은 부위를 선택한다. body는 접미사가 없는 기존 에픽 외형이다.
	Quad.strTexture = string("Actor/") + Profile.pId + Pose.Parts.front().substr(4) + ".png";
	Add_Quad(move(Quad));
}

unique_ptr<CSlayer> CSlayer::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	auto pInstance = unique_ptr<CSlayer>(new CSlayer(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CSlayer::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CSlayer>(new CSlayer(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
