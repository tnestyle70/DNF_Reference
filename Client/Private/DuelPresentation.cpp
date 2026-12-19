#include "DuelPresentation.h"

NS_BEGIN(Client)

const Shared::DUEL_FIGHTER* Find_DuelFighter(const Shared::S2C_STATE& State, const string& strID)
{
	if (State.duel)
	{
		for (const auto& Fighter : State.duel->fighters)
		{
			if (Fighter.id == strID)
			{
				return &Fighter;
			}
		}
	}

	return nullptr;
}

f32_t Duel_ExtraFrames(f32_t fExtraTicks)
{
	return clamp(fExtraTicks * Shared::DUEL_FRAMES_PER_TICK, 0.f, 2.f);
}

f32_t Duel_CastFrame(const Shared::STATE_CAST& Cast, f32_t fExtraTicks)
{
	const f32_t fElapsed = f32_t(Cast.total - Cast.left) + Duel_ExtraFrames(fExtraTicks);

	return clamp(fElapsed, 0.f, f32_t((max)(Cast.total - 1, 0)));
}

NS_END
