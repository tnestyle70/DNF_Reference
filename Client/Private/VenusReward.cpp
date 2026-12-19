#include "VenusReward.h"

NS_BEGIN(Client)

VENUS_WEAPON Read_VenusWeapon(const json& Data, int32_t iJob)
{
	const auto strID = Shared::Box_Weapon(Shared::VENUS_BOX, iJob);

	for (const auto& Item : Data.at("items"))
	{
		if (Item.at("id") == strID && Item.value("job", -1) == iJob && Item.value("kind", "") == "weapon")
		{
			return {strID, CSpriteAsset::To_Wide(Item.at("name").get<string>())};
		}
	}

	return {};
}

NS_END
