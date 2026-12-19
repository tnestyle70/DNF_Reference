#include "DropItem.h"

NS_BEGIN(Client)

const Shared::STATE_DROP* CDropItem::Nearest(const Shared::S2C_STATE& state)
{
	const Shared::STATE_ACTOR* local = nullptr;

	for (const auto& actor : state.players)
	{
		if (actor.id == state.me)
		{
			local = &actor;
		}
	}

	if (!local)
	{
		return nullptr;
	}

	const Shared::STATE_DROP* best = nullptr;
	f64_t distance = numeric_limits<f64_t>::max();

	for (const auto& drop : state.drops)
	{
		const f64_t dx = f64_t(drop.x) - local->x, dy = f64_t(drop.y) - local->y;
		const f64_t square = dx * dx + dy * dy;

		if (square < distance)
		{
			distance = square;
			best = &drop;
		}
	}

	return best;
}
Engine::SPRITE_RECT CDropItem::Get_Rect(const Shared::STATE_DROP& drop)
{
	return {42.f + 50 * drop.x, 225.f + 30 * drop.y, 46, 48};
}

NS_END
