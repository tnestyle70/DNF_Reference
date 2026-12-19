#pragma once

#include "SpriteAsset.h"
#include "CharacterStats.h"

NS_BEGIN(Client)

// 결과 카드와 보상 책은 이번 처치에 지급된 같은 세 품목을 같은 순서로 표시한다.
struct VENUS_REWARD_ROW
{
	const char* pItem;
	uint64_t iCount;
	float4_t vColor;
};

inline constexpr VENUS_REWARD_ROW g_VenusRewards[] = {
	{Shared::VENUS_BOX, 1, {1, .84f, .38f, 1}},
	{"potion", Shared::VENUS_POTIONS, {.94f, .92f, .88f, 1}},
	{"venus_silk", 1, {.87f, .75f, 1, 1}}
};

// 지급할 무기는 서버와 같은 직업 표에서 고르고 이름은 현재 게시본에서 읽는다.
struct VENUS_WEAPON
{
	string strID;
	wstring strName;
};

VENUS_WEAPON Read_VenusWeapon(const json& Data, int32_t iJob);

NS_END
