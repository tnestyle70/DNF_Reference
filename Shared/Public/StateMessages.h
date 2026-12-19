#pragma once

#include "LobbyMessages.h"
#include "CharacterStats.h"
#include "RoomMessages.h"

NS_BEGIN(Shared)

class CPacketReader;
class CPacketWriter;

struct CELL_POSITION final
{
	int32_t x{};
	int32_t y{};
	bool operator==(const CELL_POSITION&) const = default;
};

void Write_Record(CPacketWriter& writer, const CELL_POSITION& message);
bool Read_Record(CPacketReader& reader, CELL_POSITION& message);

struct STATE_SKILL final
{
	optional<string> id{};
	string name{};
	int32_t damage{};
	double range{};
	uint32_t cooldown{};
	optional<string> iconId{};
	optional<string> effectId{};
	bool operator==(const STATE_SKILL&) const = default;
};

void Write_Record(CPacketWriter& writer, const STATE_SKILL& message);
bool Read_Record(CPacketReader& reader, STATE_SKILL& message);

// PvE 기본 각성기는 원본 시연의 전체 길이를 20Hz 전투 틱에 맞춘다.
// 전용 화면과 음원을 쓰므로 일반기 시연 표에서는 분리한다.
inline constexpr int32_t BREAKER_CTRL_TICKS = 119;
inline constexpr int32_t BREAKER_ALT_TICKS = 134;
inline constexpr int32_t WEAPON_MASTER_CTRL_TICKS = 120;
inline constexpr int32_t GHOST_BLADE_CTRL_TICKS = 74;

// 체험과 수련장은 같은 키 배치를 쓴다. 전송할 기술·시전과 클라이언트의 자세·효과가 같은 표를 참조한다.
// 원본 슬롯 ID가 다른 분기나 사용자가 바꾼 연출은 덮어쓰지 않는다. 시간 단위는 서버 틱이다.
struct BREAKER_PRACTICE final
{
	size_t iSlot;
	const char* pKey;
	const char* pName;
	const char* pIcon;
	const char* pMotion;
	const char* pSound;
	int32_t iDuration;
	int32_t iHitDelay;
};

inline constexpr BREAKER_PRACTICE g_BreakerPractice[]{
	{1,  "q", "언바운드 템페스트", "pilot.practice.q", "practiceQ", "breaker.practice.q", 59, 7},
	{3,  "w", "선체 파괴",         "t",                "practiceW", "breaker.t",          31, 10},
	{4,  "e", "피어스 임팩트",     "d",                "practiceE", "breaker.practice.e", 22, 6},
	{5,  "r", "웨이브 브레이커",   "y",                "practiceR", "breaker.practice.r", 36, 14},
	{6,  "a", "역조연격",          "h",                "practiceA", "breaker.h",          42, 4},
	{7,  "s", "타이드 피어서",     "pilot.practice.s", "practiceS", "breaker.practice.s", 13, 3},
	{8,  "d", "교룡아",            "pilot.practice.d", "practiceD", "breaker.practice.d", 43, 25},
	{9,  "f", "게일 슬래시",       "r",                "practiceF", "breaker.r",          36, 4},
	{10, "g", "드레드폴 배러지",   "pilot.practice.g", "practiceG", "breaker.practice.g", 45, 21},
	{12, "t", "마엘스트롬",        "pilot.practice.t", "practiceT", "breaker.practice.t", 37, 6},
	{13, "y", "타이드 바운드",     "e",                "practiceY", "breaker.e",          30, 7},
	{14, "h", "딥 워터 콜",        "g",                "practiceH", "breaker.g",          88, 11}
};

inline constexpr const BREAKER_PRACTICE* Find_BreakerPractice(uint8_t iJob, size_t iSlot, std::string_view strEffect)
{
	if (iJob == 0)
	{
		for (const auto& Entry : g_BreakerPractice)
		{
			if (iSlot == Entry.iSlot && (strEffect.empty() || strEffect == Entry.pKey))
			{
				return &Entry;
			}
		}
	}

	return nullptr;
}

// 검술의 판정은 즉시 적용한다. 서버가 보내는 시전 길이와 편집기의 전체 재생에는 같은 잔광 종료 틱을 쓴다.
struct SWORD_PLAYBACK final
{
	size_t iSlot;
	std::string_view strEffect;
	int32_t iDuration;
};
inline constexpr SWORD_PLAYBACK g_WeaponMasterPlayback[]{
	{1, "weaponmaster.q", 15}, {3, "weaponmaster.w", 92}, {4, "weaponmaster.e", 37},
	{5, "weaponmaster.r", 38}, {6, "weaponmaster.a", 32}, {7, "weaponmaster.s", 18},
	{8, "weaponmaster.d", 36}, {9, "weaponmaster.f", 23}, {10, "weaponmaster.g", 28},
	{12, "weaponmaster.t", 37}, {13, "weaponmaster.y", 58}
};

inline constexpr SWORD_PLAYBACK g_GhostBladePlayback[]{
	{1, "ghostblade.q", 37}, {3, "ghostblade.w", 30}, {4, "ghostblade.e", 22},
	{5, "ghostblade.r", 13}, {6, "ghostblade.a", 33}, {7, "ghostblade.s", 42},
	{8, "ghostblade.d", 24}, {9, "ghostblade.f", 27}, {10, "ghostblade.g", 23},
	{12, "ghostblade.t", 51}, {13, "ghostblade.y", 51}, {14, "ghostblade.h", 33}
};

inline constexpr const SWORD_PLAYBACK* Find_SwordPlayback(uint8_t iJob, size_t iSlot, std::string_view strEffect)
{
	const auto Find = [&](const auto& Entries) -> const SWORD_PLAYBACK*
	{
		for (const auto& Entry : Entries)
		{
			if (iSlot == Entry.iSlot && strEffect == Entry.strEffect)
			{
				return &Entry;
			}
		}

		return nullptr;
	};

	return iJob == 1 ? Find(g_WeaponMasterPlayback) : iJob == 2 ? Find(g_GhostBladePlayback) : nullptr;
}

struct STATE_ACTOR final
{
	string id{};
	optional<string> name{};
	int32_t x{};
	int32_t y{};
	int32_t hp{};
	int32_t maxHp{};
	optional<uint8_t> slot{};
	optional<string> kind{};
	optional<string> weapon{};
	optional<string> hair{};
	int32_t facing{};
	uint32_t stepTicks{};
	// x, y는 길 찾기와 판정에 쓰는 칸이다. 서버가 확정한 발 위치는 칸 중심에서 벗어난 만큼을 더한다.
	double offsetX{};
	double offsetY{};
	double World_X() const;
	double World_Y() const;
	bool Has_ValidOffsets() const;
	bool operator==(const STATE_ACTOR&) const = default;
};

void Write_Record(CPacketWriter& writer, const STATE_ACTOR& message);
bool Read_Record(CPacketReader& reader, STATE_ACTOR& message);

struct STATE_DROP final
{
	string id{};
	string item{};
	uint32_t qty{};
	uint64_t gold{};
	int32_t x{};
	int32_t y{};
	bool operator==(const STATE_DROP&) const = default;
};

void Write_Record(CPacketWriter& writer, const STATE_DROP& message);
bool Read_Record(CPacketReader& reader, STATE_DROP& message);

struct STATE_CAST final
{
	string id{};
	uint8_t job{};
	int32_t facing{};
	int32_t originX{};
	int32_t originY{};
	uint8_t skill{};
	// 결투장에서는 한 동작의 판정 프레임을 구분하기 위해 total과 left만 60Hz 단위로 보낸다.
	// 기존 던전과 레이드에서는 둘 다 월드 틱(20Hz)을 유지한다.
	int32_t total{};
	int32_t left{};
	string node{};
	string targetId{};
	double x{};
	double y{};
	optional<string> effectId{};
	bool operator==(const STATE_CAST&) const = default;
};

void Write_Record(CPacketWriter& writer, const STATE_CAST& message);
bool Read_Record(CPacketReader& reader, STATE_CAST& message);

struct STATE_WARNING final
{
	int32_t x{};
	int32_t y{};
	double radius{};
	int32_t left{};
	int32_t total{};
	bool operator==(const STATE_WARNING&) const = default;
};

void Write_Record(CPacketWriter& writer, const STATE_WARNING& message);
bool Read_Record(CPacketReader& reader, STATE_WARNING& message);

struct STATE_BOSS_CUE final
{
	int32_t x{};
	int32_t y{};
	double radius{};
	string patternId{};
	string sequenceId{};
	string occurrenceId{};
	uint32_t circleIndex{};
	string stage{};
	string effectId{};
	uint64_t startTick{};
	uint64_t hitTick{};
	uint64_t endTick{};
	bool operator==(const STATE_BOSS_CUE&) const = default;
};

void Write_Record(CPacketWriter& writer, const STATE_BOSS_CUE& message);
bool Read_Record(CPacketReader& reader, STATE_BOSS_CUE& message);

// 현재 피격 반응의 한 구간이다. 구간이 바뀔 때마다 reactionFrame을 새 구간에서 다시 센다.
enum class DUEL_REACTION : uint8_t
{
	FREE,
	HIT,
	AIR,
	DOWN,
	RISE
};

// id로 같은 스냅샷의 STATE_ACTOR와 연결한다. 높이는 바닥 기준 캔버스 픽셀이고,
// combo와 comboDamage는 이 참가자가 상대에게 연속 적중시킨 횟수와 누적 피해량이다.
struct DUEL_FIGHTER final
{
	string id{};
	DUEL_REACTION reaction{};
	uint16_t reactionFrame{};
	uint16_t reactionTotal{};
	uint16_t height{};
	uint16_t peak{};
	uint16_t combo{};
	uint32_t comboDamage{};
	bool operator==(const DUEL_FIGHTER&) const = default;
};

void Write_Record(CPacketWriter& writer, const DUEL_FIGHTER& message);
bool Read_Record(CPacketReader& reader, DUEL_FIGHTER& message);

// 월드 틱 한 번에 결투는 세 프레임 진행한다. frame과 remaining은 60Hz로 센 경과·남은 프레임이다.
// 대기열은 참가자 목록이 비어 있고, 매칭되면 두 명, 도중에 상대가 나가면 한 명만 남을 수 있다.
struct DUEL_STATE final
{
	uint32_t frame{};
	uint32_t remaining{};
	vector<DUEL_FIGHTER> fighters{};
	bool forfeit{};
	bool operator==(const DUEL_STATE&) const = default;
};

void Write_Record(CPacketWriter& writer, const DUEL_STATE& message);
bool Read_Record(CPacketReader& reader, DUEL_STATE& message);

// 대기 마을과 전투의 파티는 서버가 결정한다. 인물은 players와 동일한 ID로 참조한다.
struct VENUS_STATE final
{
	bool lobby{};
	uint8_t gate{}, difficulty{};
	string leader{};
	vector<string> members{};
	string inviteFrom{};
	bool rewarded{};
	// 베누스와 항구는 파티 명단을 공유하지만 같은 채널에서도 다른 대기 마을이다.
	bool harborLobby{};
	bool operator==(const VENUS_STATE&) const = default;
};

struct PARADOX_STATE final
{
	uint8_t gate{};
	PARADOX_PROGRESS cleared{};
	uint16_t ticksLeft{};
	bool operator==(const PARADOX_STATE&) const = default;
};

// PvE 내부 체력 1칸을 전투 숫자 4만으로 읽는다. 보스의 체력과 적중에 같은 단위를 적용한다.
inline constexpr int64_t Pve_CombatValue(int32_t iUnits)
{
	return int64_t(iUnits) * 40'000;
}

inline constexpr uint64_t PVE_COMBO_TICKS = 40;
inline constexpr uint64_t PVE_HIT_TICKS = 10;

// 한 스냅샷 사이에 두 사람이 공격해도 타격과 공격자가 섞이지 않는다.
struct STATE_HIT final
{
	uint64_t id{};
	string source{}, target{};
	int32_t damage{};
	bool critical{};
	uint16_t combo{};
	int32_t x{}, y{};
	uint64_t tick{};
	bool operator==(const STATE_HIT&) const = default;
};

void Write_Record(CPacketWriter& writer, const STATE_HIT& message);
bool Read_Record(CPacketReader& reader, STATE_HIT& message);

struct S2C_STATE final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_STATE;
	PLAYER_PROFILE profile{};
	string phase{};
	bool trial{};
	optional<CELL_POSITION> destination{};
	uint64_t tick{};
	string map{};
	string me{};
	uint8_t job{};
	uint8_t slot{};
	uint16_t level{};
	vector<STATE_SKILL> skills{};
	bool practice{};
	vector<uint32_t> cooldowns{};
	uint32_t recoveryTicks{};
	uint16_t party{};
	vector<STATE_ACTOR> players{};
	vector<STATE_ACTOR> enemies{};
	vector<STATE_DROP> drops{};
	vector<STATE_CAST> casts{};
	optional<string> bossAction{};
	vector<STATE_WARNING> warnings{};
	vector<STATE_BOSS_CUE> bossCues{};
	// 서버가 이번 방에서 저장을 마친 개인 보상만 채운다. 미지급·다른 방에서는 빈 문자열이다.
	string clearWeapon{};
	CHARACTER_STATS stats{};
	uint8_t channel{DEFAULT_CHANNEL};
	VENUS_STATE venus{};
	// 대기열과 결투장에만 존재한다. 일반 방의 tick, stepTicks, cooldowns, recoveryTicks는 계속 20Hz다.
	optional<DUEL_STATE> duel{};
	// 미궁 지도를 요청한 세션과 미궁 방에서만 별도 꼬리를 붙인다.
	optional<PARADOX_STATE> paradox{};
	vector<STATE_HIT> hits{};
	bool operator==(const S2C_STATE&) const = default;
};

bool Can_Revive(const S2C_STATE& State);
void Write_Message(CPacketWriter& writer, const S2C_STATE& message);
bool Read_Message(CPacketReader& reader, S2C_STATE& message);

NS_END
