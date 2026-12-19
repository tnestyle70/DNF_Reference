#pragma once

#include "Shared_Defines.h"

NS_BEGIN(Shared)

// DB와 전송 순서를 공유한다. 기존 번호는 유지하고 새 항목은 END 바로 앞에 붙인다.
// 비율 값은 0.01% 단위다. 예를 들어 방어율 38.7%는 3870으로 저장한다.
enum class STAT : uint8_t
{
	SCORE,
	HP,
	MAX_HP,
	MP,
	MAX_MP,
	PHYSICAL_DEFENSE_RATE,
	MAGIC_DEFENSE_RATE,
	STRENGTH,
	INTELLIGENCE,
	VITALITY,
	SPIRIT,
	PHYSICAL_ATTACK,
	MAGIC_ATTACK,
	INDEPENDENT_ATTACK,
	PHYSICAL_CRITICAL,
	MAGIC_CRITICAL,
	ATTACK_SPEED,
	CAST_SPEED,
	MOVE_SPEED,
	FIRE,
	WATER,
	LIGHT,
	DARK,
	ATTACK_INCREASE,
	ATTACK_AMPLIFY,
	FINAL_DAMAGE,
	FIRE_DAMAGE,
	WATER_DAMAGE,
	LIGHT_DAMAGE,
	DARK_DAMAGE,
	BLEED_DAMAGE,
	POISON_DAMAGE,
	BURN_DAMAGE,
	SHOCK_DAMAGE,
	BLEED_CONVERT,
	POISON_CONVERT,
	BURN_CONVERT,
	SHOCK_CONVERT,
	OBJECT_DAMAGE,
	FINAL_COOLDOWN,
	COOLDOWN_REDUCTION,
	COOLDOWN_RECOVERY,
	HIT_RATE,
	PHYSICAL_DEFENSE,
	MAGIC_DEFENSE,
	PHYSICAL_REDUCTION,
	MAGIC_REDUCTION,
	FIRE_RESIST,
	WATER_RESIST,
	LIGHT_RESIST,
	DARK_RESIST,
	EVASION,
	HP_REGEN,
	MP_REGEN,
	BLEED_RESIST,
	POISON_RESIST,
	BURN_RESIST,
	SHOCK_RESIST,
	FREEZE_RESIST,
	STUN_RESIST,
	SLOW_RESIST,
	CURSE_RESIST,
	BLIND_RESIST,
	PETRIFY_RESIST,
	SLEEP_RESIST,
	CONFUSION_RESIST,
	BIND_RESIST,
	BREAK_RESIST,
	STIFFNESS,
	HIT_RECOVERY,
	DAMAGE_BONUS,
	CRITICAL_BONUS,
	EXTRA_DAMAGE,
	ALL_ATTACK_BONUS,
	PHYSICAL_BONUS,
	MAGIC_BONUS,
	INDEPENDENT_BONUS,
	STRENGTH_BONUS,
	INTELLIGENCE_BONUS,
	DOT_BONUS,
	SET_POINTS,
	FAME,
	END
};

inline constexpr size_t STAT_COUNT = static_cast<size_t>(STAT::END);
inline constexpr size_t EPIC_COUNT = 11;
inline constexpr uint16_t ALL_EPICS = (1u << EPIC_COUNT) - 1;
inline constexpr uint8_t CHANNEL_COUNT = 8;
inline constexpr uint8_t DEFAULT_CHANNEL = 7;

struct CHARACTER_STATS final
{
	// 서버 집계와 클라이언트 조회가 같은 인덱스를 사용한다.
	int32_t& operator[](STAT eKey);
	int32_t operator[](STAT eKey) const;
	bool operator==(const CHARACTER_STATS&) const = default;

	array<int32_t, STAT_COUNT> values{};
	uint16_t epicMask{};
};

// 11개 영구 보유 장비의 공통 정의. 캐릭터별로는 착용 여부만 따로 저장한다.
struct EPIC_ITEM final
{
	const wchar_t* name{};
	const wchar_t* slot{};
	int32_t fame{}, points{};
	int32_t strength{}, intelligence{}, vitality{}, spirit{};
	int32_t physicalDefense{}, magicDefense{};
	int32_t attackIncrease{}, finalDamage{};
	int32_t element{}, enchant{};
	int32_t price{}, weightGrams{}, quality{-1}, bonusFame{};
	const wchar_t* option{};
};

// 해제할 무기 ID를 덧붙인다. 도착이 늦어진 요청이 교체한 무기를 벗기지 않게 한다.
inline constexpr char UNEQUIP_WEAPON[] = "unequip:weapon:";
inline constexpr char UNEQUIP_ACCESSORY[] = "unequip:accessory:";
inline constexpr char UNEQUIP_HAIR[] = "unequip:hair:";
inline constexpr char PARADOX_BOX[] = "paradox_legend_box";
inline constexpr char VENUS_BOX[] = "venus_epic_box";
inline constexpr int32_t PARADOX_POTIONS = 3;
inline constexpr int32_t VENUS_POTIONS = 5;

// 공격력과 강화 단계별 보너스는 게시된 아이템 표에서 읽는다. 등급과 명성은 장착한 한 자루에만 적용한다.
enum class WEAPON_GRADE : uint8_t
{
	COMMON,
	RARE,
	UNIQUE,
	LEGENDARY,
	EPIC,
	PRIME
};

struct WEAPON_INFO final
{
	// 0.1% 단위. 기본 무기와 빈 슬롯은 레벨 보정이 없다.
	int32_t Skill_Bonus() const;

	WEAPON_GRADE eGrade{};
	int32_t iLevel{};
	int32_t iFame{};
};

string Starter_Weapon(int32_t iJob);
string Box_Weapon(string_view strBox, int32_t iJob);
WEAPON_INFO Weapon_Info(string_view strID, int32_t iEnhancement = 0);

// 장비 조회와 서버 계산
const array<EPIC_ITEM, EPIC_COUNT>& Epic_Items();
CHARACTER_STATS Calculate_Stats(
	const CHARACTER_STATS& Base,
	int32_t iGearPower,
	int32_t iHP,
	int32_t iMaxHP);

// 서버는 시전 시점, UI는 최신 상태에 같은 PvE 환산식을 적용한다. 스킬 표의 위력은 그대로 둔다.
int32_t Pve_Damage(
	const CHARACTER_STATS& Stats,
	uint8_t iJob,
	string_view strWeapon,
	int32_t iSkillDamage);

// 신규 캐릭터 및 기존 DB의 첫 로드에서 초기화한다.
CHARACTER_STATS Base_Stats(uint8_t iJob);

NS_END
