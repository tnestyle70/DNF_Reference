#include "PlayerJob.h"

NS_BEGIN(Client)

const Shared::BREAKER_PRACTICE* Find_BreakerReplay(const Shared::S2C_STATE& State, const Shared::STATE_CAST& Cast)
{
	if (Cast.job != static_cast<uint8_t>(PLAYER_JOB::BREAKER) || State.map == "arena" ||
		(Cast.skill == 1 && (Cast.node == "focus" || Cast.node == "surge")))
	{
		return nullptr;
	}

	const auto* pSkill = Shared::Find_BreakerPractice(Cast.job, Cast.skill, Cast.effectId.value_or(""));

	return pSkill && (State.practice || pSkill->iDuration == Cast.total) ? pSkill : nullptr;
}

bool_t Uses_SeaBane(const Shared::S2C_STATE& State, const Shared::STATE_CAST& Cast)
{
	return Cast.job == static_cast<uint8_t>(PLAYER_JOB::BREAKER) && Cast.skill == 2 && State.map != "arena" &&
		   Cast.id == State.me && (State.practice || !State.skills.empty()) &&
		   (!Cast.effectId || *Cast.effectId == "awakening");
}

float2_t Get_CastTravel(const Shared::STATE_CAST& Cast)
{
	const f32_t fDirection = Cast.facing < 0 ? -1.f : 1.f;
	const f32_t fWidth = 50.f * abs(static_cast<f32_t>(Cast.x) - static_cast<f32_t>(Cast.originX));
	const f32_t fHeight = 30.f * (static_cast<f32_t>(Cast.y) - static_cast<f32_t>(Cast.originY));

	// 단공참과 섬단은 표적을 통과한다. 이펙트의 피격광은 이 거리를 미리 빼서 표적에 남긴다.
	const f32_t fBeyond = Cast.job == 1 && (Cast.skill == 8 || Cast.skill == 12) ? 120.f : 0.f;

	return {fDirection * (max(100.f, fWidth) + fBeyond), fHeight};
}

NS_END
