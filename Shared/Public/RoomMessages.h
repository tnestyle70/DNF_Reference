#pragma once

#include "PacketType.h"
#include "CharacterStats.h"

NS_BEGIN(Shared)

class CPacketReader;
class CPacketWriter;

enum class ROOM_MODE : uint8_t
{
	PRACTICE,
	DUNGEON,
	RAID,
	MATCH,
	DUEL,
	// 구형 예약값 5~14는 계속 거절한다. 지도 조회에는 입장이나 재화 차감이 없다.
	PARADOX_MAP = 15,
	PARADOX_FIRST = 16,
	PARADOX_LAST = 23,
	PARADOX_ROUTE = 24,
	HARBOR = 25
};

inline constexpr uint8_t PARADOX_PAGE_COUNT = 50;
inline constexpr uint8_t PARADOX_FLOOR_COUNT = 5;
inline constexpr uint8_t PARADOX_GATE_COUNT = PARADOX_PAGE_COUNT * PARADOX_FLOOR_COUNT;
inline constexpr uint16_t PARADOX_TICKS = 4 * 60 * TICKS_PER_SECOND;

inline constexpr bool Is_RoomMode(ROOM_MODE eMode)
{
	return eMode <= ROOM_MODE::DUEL || (eMode >= ROOM_MODE::PARADOX_MAP && eMode <= ROOM_MODE::HARBOR);
}

// 관문 번호는 1부터 시작한다. 0은 마을의 지도 조회 응답이다.
inline constexpr uint8_t Paradox_Gate(ROOM_MODE eMode)
{
	return eMode >= ROOM_MODE::PARADOX_FIRST && eMode <= ROOM_MODE::PARADOX_LAST
		? static_cast<uint8_t>(static_cast<uint8_t>(eMode) - static_cast<uint8_t>(ROOM_MODE::PARADOX_MAP)) : 0;
}

// 구역과 층은 모두 1부터 센다. 기존 관문 1~8의 저장 비트를 보존하기 위해 두 구역의 5층만 9·10을 쓴다.
inline constexpr uint8_t Paradox_Id(uint8_t iPage, uint8_t iFloor)
{
	if (!iPage || iPage > PARADOX_PAGE_COUNT || !iFloor || iFloor > PARADOX_FLOOR_COUNT)
	{
		return 0;
	}

	if (iPage <= 2)
	{
		return static_cast<uint8_t>(iFloor == 5 ? 8 + iPage : (iPage - 1) * 4 + iFloor);
	}

	return static_cast<uint8_t>((iPage - 1) * PARADOX_FLOOR_COUNT + iFloor);
}

inline constexpr uint8_t Paradox_Page(uint8_t iGate)
{
	if (!iGate || iGate > PARADOX_GATE_COUNT)
	{
		return 0;
	}

	if (iGate <= 10)
	{
		return static_cast<uint8_t>(iGate <= 8 ? (iGate - 1) / 4 + 1 : iGate - 8);
	}

	return static_cast<uint8_t>((iGate - 1) / PARADOX_FLOOR_COUNT + 1);
}

inline constexpr uint8_t Paradox_Floor(uint8_t iGate)
{
	if (!iGate || iGate > PARADOX_GATE_COUNT)
	{
		return 0;
	}

	if (iGate <= 10)
	{
		return static_cast<uint8_t>(iGate <= 8 ? (iGate - 1) % 4 + 1 : 5);
	}

	return static_cast<uint8_t>((iGate - 1) % PARADOX_FLOOR_COUNT + 1);
}

// 모든 구역은 같은 층의 2구역 배치를 재사용한다. DB와 전송에는 실제 관문 번호를 남긴다.
inline constexpr uint8_t Paradox_Template(uint8_t iGate)
{
	return Paradox_Id(2, Paradox_Floor(iGate));
}

// 1~8은 기존 비트, 9는 별도 체크, 순서대로 완료한 10~250은 마지막 완료 번호 하나로 보관한다.
struct PARADOX_PROGRESS final
{
	uint8_t legacy{};
	bool fifth{};
	uint8_t last{};

	// 예전 저장에 열려 있던 1·2구역의 분기만 보존한다. 새 계정은 첫 층부터 순서대로 진행한다.
	bool legacyRules{};

	// 앞 관문을 건너뛰고 돌파한 곳만 별도로 기록한다. 아직 깨지 않은 중간 층까지 완료로 만들지 않는다.
	array<uint8_t, (PARADOX_GATE_COUNT + 7) / 8> individual{};

	constexpr PARADOX_PROGRESS() = default;
	constexpr PARADOX_PROGRESS(uint8_t iLegacy)
		: legacy(iLegacy), legacyRules(iLegacy != 0) {}
	constexpr PARADOX_PROGRESS(uint8_t iLegacy, bool bFifth, uint8_t iLast, bool bLegacyRules = false)
		: legacy(iLegacy), fifth(bFifth), last(iLast), legacyRules(bLegacyRules) {}

	constexpr bool Has_Individual() const { return individual != decltype(individual){}; }
	constexpr explicit operator bool() const { return legacy || fifth || last || Has_Individual(); }
	bool operator==(const PARADOX_PROGRESS&) const = default;
};

inline constexpr bool Is_ParadoxCleared(uint8_t iGate, const PARADOX_PROGRESS& Cleared)
{
	if (!iGate || iGate > PARADOX_GATE_COUNT)
	{
		return false;
	}

	if ((Cleared.individual[(iGate - 1) / 8] & (1u << ((iGate - 1) % 8))) != 0)
	{
		return true;
	}

	if (iGate <= 8)
	{
		return (Cleared.legacy & (1u << (iGate - 1))) != 0;
	}

	return iGate == 9 ? Cleared.fifth : iGate <= Cleared.last;
}

// 0은 지도 조회다. 입장 시 서버에서 캐릭터의 골드와 계정의 실제 진도를 다시 확인한다.
inline constexpr int32_t Paradox_EntryCost(uint8_t iGate, const PARADOX_PROGRESS& Cleared)
{
	return iGate && iGate <= PARADOX_GATE_COUNT && !Is_ParadoxCleared(iGate, Cleared) ? 1 : 0;
}

// 순차 진행을 추천할 때만 개별 완료를 제외한다. 확장 경로에서는 이 순서 밖의 관문도 선택할 수 있다.
inline constexpr bool Can_EnterParadox(uint8_t iGate, PARADOX_PROGRESS Cleared)
{
	if (!iGate || iGate > PARADOX_GATE_COUNT)
	{
		return false;
	}

	if (iGate >= 11)
	{
		return Cleared.last >= 10 && Cleared.last <= PARADOX_GATE_COUNT && iGate <= Cleared.last + 1;
	}

	Cleared.individual = {};
	if (!Cleared.legacyRules)
	{
		// 1구역 5층의 ID는 9이므로 관문 ID에서 1을 빼면 이전 층을 찾을 수 없다.
		const auto iPage = Paradox_Page(iGate);
		const auto iFloor = Paradox_Floor(iGate);
		const auto iPrevious = iFloor == 1 ? Paradox_Id(iPage - 1, PARADOX_FLOOR_COUNT) :
			Paradox_Id(iPage, iFloor - 1);

		return !iPrevious || Is_ParadoxCleared(iPrevious, Cleared);
	}

	if (iGate <= 8)
	{
		// 1·2 완료 후 5 진입, 6보다 7을 먼저 깬 계정의 재입장은 유지한다.
		constexpr uint8_t Required[] = {0, 1, 1, 3, 3, 19, 51, 51};
		const auto iMask = iGate == 7 && Is_ParadoxCleared(7, Cleared) ? 19 : Required[iGate - 1];

		return (Cleared.legacy & iMask) == iMask;
	}

	return iGate == 9 ? Is_ParadoxCleared(4, Cleared) :
		Is_ParadoxCleared(7, Cleared) && Is_ParadoxCleared(8, Cleared);
}

inline constexpr bool Valid_ParadoxProgress(PARADOX_PROGRESS Cleared)
{
	if (Cleared.last && (Cleared.last < 10 || Cleared.last > PARADOX_GATE_COUNT))
	{
		return false;
	}

	if (Cleared.Has_Individual())
	{
		const auto All = Cleared;
		Cleared.individual = {};

		// 251~256번 비트, 순차 진도와 중복되는 비트, 이미 순차 진도로 합칠 수 있는 비트는 허용하지 않는다.
		if (All.individual.back() >> (PARADOX_GATE_COUNT % 8))
		{
			return false;
		}

		for (uint8_t iGate = 1; iGate <= PARADOX_GATE_COUNT; ++iGate)
		{
			if ((All.individual[(iGate - 1) / 8] & (1u << ((iGate - 1) % 8))) &&
				(Is_ParadoxCleared(iGate, Cleared) || Can_EnterParadox(iGate, Cleared)))
			{
				return false;
			}
		}
	}

	// 기존 비트열은 이전 판에서 순서가 달랐으므로 신규 진도의 순차 검사에서 제외한다.
	for (uint8_t iGate = Cleared.legacyRules ? 9 : 1; iGate <= 10; ++iGate)
	{
		if (Is_ParadoxCleared(iGate, Cleared) && !Can_EnterParadox(iGate, Cleared))
		{
			return false;
		}
	}

	return true;
}

struct C2S_ENTER final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_ENTER;
	ROOM_MODE mode{};
	// 이전 mode 15~23의 길이는 유지하고 24에서만 관문 번호를 추가한다. 0은 지도 조회다.
	uint8_t gate{};
	bool operator==(const C2S_ENTER&) const = default;
};

inline constexpr C2S_ENTER Paradox_Enter(uint8_t iGate)
{
	return {ROOM_MODE::PARADOX_ROUTE, iGate};
}

void Write_Message(CPacketWriter& writer, const C2S_ENTER& message);
bool Read_Message(CPacketReader& reader, C2S_ENTER& message);

struct C2S_RETURN_TOWN final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_RETURN_TOWN;
	bool operator==(const C2S_RETURN_TOWN&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_RETURN_TOWN& message);
bool Read_Message(CPacketReader& reader, C2S_RETURN_TOWN& message);

struct C2S_NEXT_STAGE final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_NEXT_STAGE;
	bool operator==(const C2S_NEXT_STAGE&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_NEXT_STAGE& message);
bool Read_Message(CPacketReader& reader, C2S_NEXT_STAGE& message);

struct C2S_CHANGE_CHANNEL final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_CHANGE_CHANNEL;
	uint8_t channel{DEFAULT_CHANNEL};
	bool operator==(const C2S_CHANGE_CHANNEL&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_CHANGE_CHANNEL& message);
bool Read_Message(CPacketReader& reader, C2S_CHANGE_CHANNEL& message);

enum class VENUS_ACTION : uint8_t
{
	TRAVEL, RETURN, CREATE, INVITE, ACCEPT, DECLINE, LEAVE, START, HARBOR_TRAVEL
};

struct C2S_VENUS final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_VENUS;
	VENUS_ACTION action{VENUS_ACTION::TRAVEL};
	string target{};
	uint8_t difficulty{};
	bool operator==(const C2S_VENUS&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_VENUS& message);
bool Read_Message(CPacketReader& reader, C2S_VENUS& message);

struct C2S_WALK final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_WALK;
	int32_t x{};
	int32_t y{};
	bool operator==(const C2S_WALK&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_WALK& message);
bool Read_Message(CPacketReader& reader, C2S_WALK& message);

struct C2S_ATTACK final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_ATTACK;
	uint8_t skill{};
	bool operator==(const C2S_ATTACK&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_ATTACK& message);
bool Read_Message(CPacketReader& reader, C2S_ATTACK& message);

struct C2S_PICKUP final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_PICKUP;
	string dropId{};
	bool operator==(const C2S_PICKUP&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_PICKUP& message);
bool Read_Message(CPacketReader& reader, C2S_PICKUP& message);

struct C2S_PRACTICE_TARGETS final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_PRACTICE_TARGETS;
	bool enabled{};
	bool operator==(const C2S_PRACTICE_TARGETS&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_PRACTICE_TARGETS& message);
bool Read_Message(CPacketReader& reader, C2S_PRACTICE_TARGETS& message);

struct C2S_PRACTICE_RESET final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_PRACTICE_RESET;
	bool operator==(const C2S_PRACTICE_RESET&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_PRACTICE_RESET& message);
bool Read_Message(CPacketReader& reader, C2S_PRACTICE_RESET& message);

// 대상과 회복량은 서버가 현재 접속한 캐릭터와 전투 상태로 결정한다.
struct C2S_REVIVE final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_REVIVE;
	bool operator==(const C2S_REVIVE&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_REVIVE& message);
bool Read_Message(CPacketReader& reader, C2S_REVIVE& message);

// 패킷 길이는 UTF-8 바이트 수다. 입력창의 글자 수와 다르므로 클라이언트와 서버가 같은 한도를 쓴다.
inline constexpr size_t MAX_CHAT_TEXT_BYTES = 384;
inline constexpr size_t MAX_CHAT_SENDER_BYTES = 96;
inline constexpr size_t MAX_CHAT_MAP_BYTES = 96;

// 발신자의 이름과 현재 맵은 서버가 세션에서 정한다. 입력한 문장만 서버에 전달한다.
struct C2S_CHAT final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::C2S_CHAT;
	string text{};
	bool operator==(const C2S_CHAT&) const = default;
};

void Write_Message(CPacketWriter& writer, const C2S_CHAT& message);
bool Read_Message(CPacketReader& reader, C2S_CHAT& message);

// 한 번 전달할 대화는 주기적으로 덮어쓰는 S2C_STATE와 분리한다.
// 기록을 다시 펼쳤을 때도 전송 당시의 이름과 맵을 표시할 수 있도록 한 줄에 함께 담는다.
struct S2C_CHAT final
{
	static constexpr PACKET_TYPE Type = PACKET_TYPE::S2C_CHAT;
	string sender{};
	string text{};
	string map{};
	bool operator==(const S2C_CHAT&) const = default;
};

void Write_Message(CPacketWriter& writer, const S2C_CHAT& message);
bool Read_Message(CPacketReader& reader, S2C_CHAT& message);

NS_END
