#include "ActorMotion.h"
#include "Shared_Defines.h"

NS_BEGIN(Client)

ACTOR_POSE CActorMotion::Sample(ACTOR_POSITION current, f64_t displayMs) const
{
	for (const auto& segment : m_Segments)
	{
		if (displayMs < segment.finish)
		{
			const f32_t t =
				static_cast<f32_t>(clamp((displayMs - segment.start) / (segment.finish - segment.start), 0., 1.));

			return {lerp(segment.from.x, segment.to.x, t), lerp(segment.from.y, segment.to.y, t), t, true};
		}
	}

	return {current.x, current.y, 1.f, false};
}

f64_t CActorMotion::Clock_Ms()
{
	using Clock = chrono::steady_clock;
	static const auto origin = Clock::now();

	return chrono::duration<f64_t, milli>(Clock::now() - origin).count();
}

void CActorMotion::Accept(
	ACTOR_POSITION from,
	ACTOR_POSITION to,
	int64_t oldTick,
	int64_t newTick,
	f64_t receivedMs,
	int stepTicks,
	bool_t bLocal)
{
	if (newTick < oldTick)
	{
		return;
	}

	// 연속 이동은 한 칸까지만 따라간다. 같은 20Hz 콘텐츠 틱에 서로 다른 30Hz 발 위치가 올 수 있다.
	// 경로 이동으로 바꿀 때는 칸 안의 발 위치에서 이웃 칸 중심까지 연결할 수 있다.
	const f32_t distance = hypot(to.x - from.x, to.y - from.y);
	const bool_t bContinuous = stepTicks == 1;
	const bool_t bAdjacent = abs(round(to.x) - round(from.x)) + abs(round(to.y) - round(from.y)) <= 1.f;

	if (newTick - oldTick > 4 || (bContinuous ? distance > 1.0001f : !bAdjacent) ||
		(!bContinuous && newTick == oldTick && distance != 0.f))
	{
		m_Segments.clear();
		return;
	}

	while (!m_Segments.empty() && m_Segments.front().finish <= receivedMs)
	{
		m_Segments.pop_front();
	}

	if (distance == 0.f)
	{
		return;
	}

	if (bContinuous)
	{
		// 방향이 바뀌면 직전 구간을 끝까지 기다리지 않는다. 화면에 보이는 발에서
		// 최신 확정 위치까지만 연결하므로 수신이 몰려도 걸음 대기가 쌓이지 않는다.
		const auto Pose = Sample(from, receivedMs);

		m_Segments.clear();
		m_Segments.push_back({{Pose.x, Pose.y}, to, receivedMs, receivedMs + 1000. / Shared::SERVER_TICKS_PER_SECOND});
		return;
	}

	if (m_Segments.size() >= 3)
	{
		m_Segments.clear();
		return;
	}

	const f64_t duration = clamp(stepTicks, 1, 20) * Dnf::MillisecondsPerTick;

	// 내 캐릭터는 수신한 시각부터 한 걸음 안에 확정 칸에 닿는다. 상대와 결투의 첫 구간만
	// 기존 40ms 여유를 둔다. 두 경우 모두 아직 받지 않은 다음 칸은 보간하지 않는다.
	if (!bLocal)
	{
		const bool_t bFirst = m_Segments.empty();
		const f64_t fStart = bFirst ? receivedMs : m_Segments.back().finish;

		m_Segments.push_back({from, to, fStart, fStart + duration + (bFirst ? 40. : 0.)});
		return;
	}

	// 수신이 몰려도 모서리를 가로지르지 않는다. 남은 경로가 반 걸음보다 길 때만
	// 현재 시각을 기준으로 양 끝을 함께 당겨 지금 보이는 발 위치와 진행률을 보존한다.
	if (!m_Segments.empty())
	{
		const f64_t fRemaining = m_Segments.back().finish - receivedMs;

		if (fRemaining > duration * .5)
		{
			const f64_t fRatio = duration * .5 / fRemaining;

			for (auto& Segment : m_Segments)
			{
				Segment.start = receivedMs + (Segment.start - receivedMs) * fRatio;
				Segment.finish = receivedMs + (Segment.finish - receivedMs) * fRatio;
			}
		}
	}

	const f64_t fStart = m_Segments.empty() ? receivedMs : m_Segments.back().finish;

	m_Segments.push_back({from, to, fStart, receivedMs + duration});
}

NS_END
