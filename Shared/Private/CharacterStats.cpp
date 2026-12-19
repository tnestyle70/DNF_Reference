#include "CharacterStats.h"

NS_BEGIN(Shared)

static constexpr array<string_view, 3> Starters{"anchor", "blue_beam", "steel_katana"};
static constexpr array<string_view, 3> Legends{"jade_anchor", "legend_beam", "legend_katana"};
static constexpr array<string_view, 3> Epics{"tide_anchor", "epic_beam", "epic_katana"};
static constexpr array<string_view, 3> Primes{"flare_anchor", "prime_beam", "prime_katana"};

int32_t& CHARACTER_STATS::operator[](STAT eKey)
{
	return values[static_cast<size_t>(eKey)];
}

int32_t CHARACTER_STATS::operator[](STAT eKey) const
{
	return values[static_cast<size_t>(eKey)];
}

string Starter_Weapon(int32_t iJob)
{
	return size_t(iJob) < Starters.size() ? string(Starters[iJob]) : string{};
}

string Box_Weapon(string_view strBox, int32_t iJob)
{
	if (size_t(iJob) >= Legends.size())
	{
		return {};
	}

	if (strBox == PARADOX_BOX)
	{
		return string(Legends[iJob]);
	}

	return strBox == VENUS_BOX ? string(Epics[iJob]) : string{};
}

static bool Contains_Weapon(const array<string_view, 3>& IDs, string_view strID)
{
	return ranges::find(IDs, strID) != IDs.end();
}

int32_t WEAPON_INFO::Skill_Bonus() const
{
	return iLevel > 1 ? iLevel - 1 : 0;
}

WEAPON_INFO Weapon_Info(string_view strID, int32_t iEnhancement)
{
	const int32_t iBonus = 20 * clamp(iEnhancement, 0, 255);

	if (Contains_Weapon(Starters, strID))
	{
		return {WEAPON_GRADE::COMMON, 1, iBonus};
	}

	if (Contains_Weapon(Legends, strID))
	{
		return {WEAPON_GRADE::LEGENDARY, 105, 1200 + iBonus};
	}

	if (Contains_Weapon(Epics, strID))
	{
		return {WEAPON_GRADE::EPIC, 115, 2000 + iBonus};
	}

	if (Contains_Weapon(Primes, strID))
	{
		return {WEAPON_GRADE::PRIME, 125, 3000 + iBonus};
	}

	if (strID == "iron_anchor")
	{
		return {WEAPON_GRADE::RARE, 30, 250 + iBonus};
	}

	if (strID == "odyssey")
	{
		return {WEAPON_GRADE::UNIQUE, 90, 800 + iBonus};
	}

	return {};
}

// 인덱스는 장착 비트와 아이콘의 순서다. 같은 부위의 품질 차이 중 목걸이는 사용자 캡처를 따른다.
// 부위별 공개 수치 출처와 참고본에서 채운 값은 Docs/장비와_내정보.md에 기록한다.
const array<EPIC_ITEM, EPIC_COUNT>& Epic_Items()
{
	static constexpr array<EPIC_ITEM, EPIC_COUNT> Items{{
	    {L"용왕의 불을 뿜는 갑주", L"상의", 1300, 215, 144,144,144,144, 1729,0, 318900,5610,
	     0,0,0,0,-1,0,L"HP MAX / MP MAX +15%"},
	    {L"용왕의 태풍을 부르는 어깨", L"머리어깨", 1300, 215, 135,135,135,135, 1153,0, 318900,7170,
	     0,0,0,0,-1,0,L"공격 속도 / 캐스팅 속도 +40%"},
	    {L"용왕의 벼락 치는 각반", L"하의", 1300, 215, 144,144,144,144, 1441,0, 318900,5610,
	     0,0,0,0,-1,0,L"물리 / 마법 피해 감소 +10%"},
	    {L"용왕의 대지를 가르는 허리", L"벨트", 1300, 215, 127,127,127,127, 576,0, 318900,5610,
	     0,0,0,0,-1,0,L"모든 상태 이상 내성 +35%"},
	    {L"용왕의 하늘을 찢는 발톱", L"신발", 1300, 215, 127,127,127,127, 865,0, 318900,6650,
	     0,0,0,0,-1,0,L"이동 속도 +44%"},
	    {L"용왕의 피를 머금은 흉아", L"팔찌", 1300, 215, 153,100,232,100, 0,6970, 318900,5610, 50},
	    {L"용왕의 공포를 심는 포효", L"목걸이", 1300, 215, 86,0,0,0, 0,10155, 318900,4570,
	     40,35,27104,400,28,196},
	    {L"용왕의 숨겨둔 역린", L"보조장비", 1300, 215, 152,152,152,152, 0,0, 318900,4570,
	     0,0,0,0,-1,0,L"물리 / 마법 크리티컬 +30%"},
	    {L"용왕의 재해를 막는 비늘", L"반지", 1300, 215, 179,179,100,100, 0,4646, 318900,4570, 40},
	    {L"용왕의 솟구친 뿔", L"귀걸이", 1300, 215, 278,278,278,278, 0,0, 318900,4570},
	    {L"용왕의 영롱한 여의주", L"마법석", 1300, 215, 178,178,178,178, 0,0, 318900,3530,
	     0,0,0,0,-1,0,L"스킬 쿨타임 감소 +15%"}
	}};

	return Items;
}

static bool Has_EquipSlot(uint16_t iMask, size_t iSlot)
{
	return (iMask & (1u << iSlot)) != 0;
}

static int32_t Round_Stat(double fValue)
{
	return static_cast<int32_t>(std::clamp(std::round(fValue), -2147483648., 2147483647.));
}

// 장비 표의 합산 수치와 별개로 부위마다 한 번씩 반영하는 효과다.
static void Apply_SlotBonuses(CHARACTER_STATS& Gear, uint16_t iMask)
{
	if (Has_EquipSlot(iMask, 1))
	{
		Gear[STAT::ATTACK_SPEED] = Gear[STAT::CAST_SPEED] = 4000;
	}

	if (Has_EquipSlot(iMask, 2))
	{
		Gear[STAT::PHYSICAL_REDUCTION] = Gear[STAT::MAGIC_REDUCTION] = 1000;
	}

	if (Has_EquipSlot(iMask, 3))
	{
		for (auto i = size_t(STAT::BLEED_RESIST); i <= size_t(STAT::BREAK_RESIST); ++i)
		{
			Gear.values[i] = 3500;
		}
	}

	if (Has_EquipSlot(iMask, 4))
	{
		Gear[STAT::MOVE_SPEED] = 4400;
	}

	if (Has_EquipSlot(iMask, 7))
	{
		Gear[STAT::PHYSICAL_CRITICAL] = Gear[STAT::MAGIC_CRITICAL] = 3000;
	}

	if (Has_EquipSlot(iMask, 10))
	{
		Gear[STAT::COOLDOWN_REDUCTION] = 1500;
	}
}

// 장착 상태에서만 더하는 값이다. 이전 스냅샷의 합계에 누적하지 않는다.
static CHARACTER_STATS Compute_EquipmentStats(uint16_t iMask)
{
	CHARACTER_STATS Gear{};

	for (size_t i = 0; i < EPIC_COUNT; ++i)
	{
		if (!Has_EquipSlot(iMask, i))
		{
			continue;
		}

		const auto& Item = Epic_Items()[i];

		Gear[STAT::SCORE] += 85;
		Gear[STAT::FAME] += Item.fame + Item.bonusFame;
		Gear[STAT::SET_POINTS] += Item.points;
		Gear[STAT::STRENGTH] += Item.strength;
		Gear[STAT::INTELLIGENCE] += Item.intelligence;
		Gear[STAT::VITALITY] += Item.vitality;
		Gear[STAT::SPIRIT] += Item.spirit;
		Gear[STAT::PHYSICAL_DEFENSE] += Item.physicalDefense;
		Gear[STAT::MAGIC_DEFENSE] += Item.magicDefense;
		Gear[STAT::ATTACK_INCREASE] += Item.attackIncrease;

		for (auto eKey : {STAT::FIRE, STAT::WATER, STAT::LIGHT, STAT::DARK})
		{
			Gear[eKey] += Item.element + Item.enchant;
		}
	}

	Apply_SlotBonuses(Gear, iMask);

	return Gear;
}

static int32_t Compute_DefenseRate(int32_t iValue)
{
	const double fDefense = std::max(0, iValue);

	return Round_Stat(10000. * fDefense / (fDefense + 72586.));
}

// 실습 캐릭터의 초기 원본. 브레이커의 전 부위 착용 결과를 첨부 화면에 맞춘다.
// 게임 서버의 HP 단위와 표시용 HP 단위는 다르므로 남은 비율로 변환한다.
CHARACTER_STATS Base_Stats(uint8_t iJob)
{
	CHARACTER_STATS Base{};
	Base.epicMask = ALL_EPICS;
	Base[STAT::SCORE] = 112;
	Base[STAT::MAX_HP] = 149160;
	Base[STAT::MAX_MP] = 118660;
	Base[STAT::STRENGTH] = 4334;
	Base[STAT::INTELLIGENCE] = 3510;
	Base[STAT::VITALITY] = 3784;
	Base[STAT::SPIRIT] = 3787;

	Base[STAT::PHYSICAL_ATTACK] = 2931;
	Base[STAT::MAGIC_ATTACK] = 2532;
	Base[STAT::INDEPENDENT_ATTACK] = 2946;
	Base[STAT::PHYSICAL_CRITICAL] = 7050;
	Base[STAT::MAGIC_CRITICAL] = 4050;
	Base[STAT::ATTACK_SPEED] = 100;
	Base[STAT::CAST_SPEED] = 1050;
	Base[STAT::MOVE_SPEED] = 1600;

	Base[STAT::FIRE] = 238;
	Base[STAT::WATER] = Base[STAT::LIGHT] = Base[STAT::DARK] = 235;
	Base[STAT::ATTACK_INCREASE] = 5775950;
	Base[STAT::ATTACK_AMPLIFY] = 4300;
	Base[STAT::FINAL_DAMAGE] = 146164580;

	Base[STAT::PHYSICAL_DEFENSE] = 45800;
	Base[STAT::MAGIC_DEFENSE] = 41722;
	Base[STAT::HP_REGEN] = 1452;
	Base[STAT::MP_REGEN] = 6886;
	Base[STAT::EVASION] = 400;
	Base[STAT::HIT_RATE] = 2300;
	Base[STAT::HIT_RECOVERY] = 1021;

	for (auto eKey : {STAT::FIRE_RESIST, STAT::WATER_RESIST, STAT::LIGHT_RESIST, STAT::DARK_RESIST})
	{
		Base[eKey] = 11;
	}

	for (auto i = size_t(STAT::BLEED_RESIST); i <= size_t(STAT::BREAK_RESIST); ++i)
	{
		Base.values[i] = -530;
	}

	// 장착과 해제를 반복해도 동일한 결과가 되도록 평면 합산 항목에서 초기 장비분을 뺀다.
	const auto Full = Compute_EquipmentStats(ALL_EPICS);

	for (auto eKey : {STAT::STRENGTH, STAT::INTELLIGENCE, STAT::VITALITY, STAT::SPIRIT, STAT::FIRE, STAT::WATER,
		STAT::LIGHT, STAT::DARK, STAT::ATTACK_INCREASE, STAT::PHYSICAL_DEFENSE, STAT::MAGIC_DEFENSE})
	{
		Base[eKey] -= Full[eKey];
	}

	if (iJob != 0)
	{
		// 두 귀검사 직업은 공통 기본 능력치에서 시작해 주공격과 이동 속도에 차이를 둔다.
		Base[STAT::PHYSICAL_ATTACK] += iJob == 2 ? 90 : 60;
		Base[STAT::MOVE_SPEED] += iJob == 2 ? 500 : 300;
	}

	return Base;
}

CHARACTER_STATS Calculate_Stats(
	const CHARACTER_STATS& Base,
	int32_t iGearPower,
	int32_t iHP,
	int32_t iMaxHP)
{
	auto Result = Base;
	Result.epicMask &= ALL_EPICS;

	const auto Gear = Compute_EquipmentStats(Result.epicMask);

	for (size_t i = 0; i < STAT_COUNT; ++i)
	{
		Result.values[i] = Round_Stat(double(Base.values[i]) + Gear.values[i]);
	}

	// 기존 무기 강화와 장신구의 실제 점수를 반영한다.
	for (auto eKey : {STAT::SCORE, STAT::PHYSICAL_ATTACK, STAT::MAGIC_ATTACK, STAT::INDEPENDENT_ATTACK})
	{
		Result[eKey] = Round_Stat(double(Result[eKey]) + iGearPower);
	}

	double fFinalFactor = 1. + Base[STAT::FINAL_DAMAGE] / 10000.;

	for (size_t i = 0; i < EPIC_COUNT; ++i)
	{
		if (!Has_EquipSlot(Result.epicMask, i))
		{
			fFinalFactor /= 1. + Epic_Items()[i].finalDamage / 10000.;
		}
	}

	Result[STAT::FINAL_DAMAGE] = Round_Stat((fFinalFactor - 1.) * 10000.);

	const double fHealth = iMaxHP > 0 ? std::clamp(double(iHP) / iMaxHP, 0., 1.) : 1.;
	const double fArmor = Has_EquipSlot(Result.epicMask, 0) ? 1.15 : 1.;

	Result[STAT::MAX_HP] = Round_Stat(Base[STAT::MAX_HP] * fArmor);
	Result[STAT::MAX_MP] = Round_Stat(Base[STAT::MAX_MP] * fArmor);
	Result[STAT::HP] = Round_Stat(fHealth * Result[STAT::MAX_HP]);
	Result[STAT::MP] = Result[STAT::MAX_MP];

	Result[STAT::PHYSICAL_DEFENSE_RATE] = Compute_DefenseRate(Result[STAT::PHYSICAL_DEFENSE]);
	Result[STAT::MAGIC_DEFENSE_RATE] = Compute_DefenseRate(Result[STAT::MAGIC_DEFENSE]);

	const double fRecovery = std::max(.01, 1. + Result[STAT::COOLDOWN_RECOVERY] / 10000.);

	Result[STAT::FINAL_COOLDOWN] = Round_Stat(10000. - (10000. - Result[STAT::COOLDOWN_REDUCTION]) / fRecovery);

	for (size_t i = 0; i < 4; ++i)
	{
		Result.values[size_t(STAT::FIRE_DAMAGE) + i] = Round_Stat(500. + 45. * Result.values[size_t(STAT::FIRE) + i]);
	}

	return Result;
}

// 세 직업의 현재 PvE 표는 물리 공격 계열이다. 속성과 치명타 판정이 없는 단일 적중이므로
// 가장 높은 속성 피해와 치명타 기댓값을 쓴다. 모든 백분율은 0.01% 단위다.
static double Attack_Factor(const CHARACTER_STATS& Stats)
{
	const int32_t iElement = max({Stats[STAT::FIRE_DAMAGE], Stats[STAT::WATER_DAMAGE],
		Stats[STAT::LIGHT_DAMAGE], Stats[STAT::DARK_DAMAGE]});
	const double dCritical = clamp(Stats[STAT::PHYSICAL_CRITICAL], 0, 10000) / 10000.;
	const double dStrength = Stats[STAT::STRENGTH] * (1. + Stats[STAT::STRENGTH_BONUS] / 10000.);
	const double dIncrease = Stats[STAT::ATTACK_INCREASE] * (1. + Stats[STAT::ATTACK_AMPLIFY] / 10000.);
	double dFactor = max(1., 250. + dStrength) * max(1., 10000. + dIncrease);
	dFactor *= max(1., 10000. + iElement);
	dFactor *= max(1., 1. + dCritical * (.5 + Stats[STAT::CRITICAL_BONUS] / 10000.));

	for (const auto eKey : {STAT::FINAL_DAMAGE, STAT::DAMAGE_BONUS, STAT::EXTRA_DAMAGE,
		STAT::ALL_ATTACK_BONUS, STAT::PHYSICAL_BONUS})
	{
		dFactor *= max(1., 10000. + Stats[eKey]) / 10000.;
	}

	return dFactor;
}

int32_t Pve_Damage(
	const CHARACTER_STATS& Stats,
	uint8_t iJob,
	string_view strWeapon,
	int32_t iSkillDamage)
{
	// 직업별로 게시한 위력은 초기 11부위 기준이다. 비교 기준에는 현재 무기와 장신구를 넣지 않는다.
	static const auto Standards = []
	{
		array<CHARACTER_STATS, Starters.size()> Jobs{};
		for (size_t i = 0; i < Jobs.size(); ++i)
		{
			Jobs[i] = Calculate_Stats(Base_Stats(static_cast<uint8_t>(i)), 0, 1, 1);
		}
		return Jobs;
	}();
	const auto& Standard = Standards[iJob < Standards.size() ? iJob : 0];
	const double dExtraAttack = double(Stats[STAT::PHYSICAL_ATTACK]) - Standard[STAT::PHYSICAL_ATTACK];

	// 무기 1레벨을 넘는 레벨당 스킬 위력의 0.1%를 반영한다. 무기·강화·장신구 공격력은
	// 내 정보의 물리 공격력에 이미 들어 있으므로 한 번만 더하고, 마지막에 정수 피해로 바꾼다.
	const double dSkill = iSkillDamage * (1. + Weapon_Info(strWeapon).Skill_Bonus() / 1000.);
	const double dRatio = Attack_Factor(Stats) / Attack_Factor(Standard);

	return max(1, Round_Stat((dSkill + dExtraAttack) * dRatio));
}

NS_END
