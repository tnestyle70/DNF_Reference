#pragma once

#include "Client_Defines.h"

NS_BEGIN(Client)

// 한 칸을 1로 쓰는 서버의 발 위치다. 두 표본 모두 소수 부분을 유지한다.
struct ACTOR_POSITION final
{
	f32_t x, y;
};
struct ACTOR_POSE final
{
	f32_t x, y, progress;
	bool_t walking;
};

class CActorMotion final
{
public:
	// 매 프레임 표시 시각이 속한 구간을 찾아 발의 위치와 보행 진행률을 계산한다.
	ACTOR_POSE Sample(ACTOR_POSITION current, f64_t displayMs) const;

	static f64_t Clock_Ms();
	void Accept(
		ACTOR_POSITION from,
		ACTOR_POSITION to,
		int64_t oldTick,
		int64_t newTick,
		f64_t receivedMs,
		int stepTicks,
		bool_t bLocal = false);

private:
	struct SEGMENT final
	{
		ACTOR_POSITION from, to;
		f64_t start, finish;
	};
	// 새 구간은 뒤에 붙이고 보간이 끝난 오래된 구간부터 앞에서 뺀다.
	deque<SEGMENT> m_Segments;
};

NS_END
