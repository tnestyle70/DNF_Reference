#pragma once

#include "Shared_Defines.h"

NS_BEGIN(Shared)

// 서버 틱과 게시본의 판정 시각을 같은 60Hz 시계에서 독립적으로 계산한다.
inline constexpr uint32_t DUEL_FPS = 60;
inline constexpr uint32_t SERVER_FRAMES_PER_TICK = DUEL_FPS / SERVER_TICKS_PER_SECOND;
static_assert(DUEL_FPS % SERVER_TICKS_PER_SECOND == 0);
inline constexpr uint32_t DUEL_FRAMES_PER_TICK = DUEL_FPS / TICKS_PER_SECOND;
static_assert(DUEL_FPS % TICKS_PER_SECOND == 0);

// 직업과 슬롯이 결정하면 시전 도중 변하지 않는 값이다. 캐릭터별 진행 시각과 적중 여부는 서버 방이 보관한다.
struct DUEL_SKILL final
{
	uint16_t startup, active, recovery; // 준비, 접촉 가능, 회수 프레임
	uint16_t damage, hitStun;           // 기본 피해와 지상 피격 경직 프레임
	uint16_t airFrames, peak;           // 띄우기 지속 프레임과 최고점(px). 둘 다 0이면 지상기
	uint16_t reach, lane, hitHeight;    // 전방 칸, 깊이 허용 칸, 공중 접촉 상한(px)
	uint16_t cooldown;                  // 기존 HUD와 공유하는 20Hz 틱
	uint16_t contactPose;               // 해당 클립 안의 접촉 그림 순번. 첫 그림은 0

	constexpr uint16_t Duration() const
	{
		return static_cast<uint16_t>(startup + active + recovery);
	}

	constexpr bool Is_Active(uint32_t iFrame) const
	{
		return iFrame >= startup && iFrame < uint32_t(startup) + active;
	}
};

const DUEL_SKILL& Get_DuelSkill(size_t iJob, size_t iSlot);
double Duel_Height(double fFrame, uint16_t iTotal, uint16_t iPeak);
size_t Duel_PoseIndex(const DUEL_SKILL& Skill, size_t iCount, uint32_t iFrame);

NS_END
