#include "SpriteAnimation.h"

NS_BEGIN(Engine)

// fFrame은 초에 초당 프레임 수를 곱한 재생 위치다. 2.9이면 세 번째 그림을 선택한다.
// 시트의 빈 클립은 로드 단계에서 제외하며 그림이 없는 호출자는 그리기를 건너뛴다.
size_t CSpriteAnimation::Sample_Frame(f64_t fFrame, size_t iFrameCount, SPRITE_PLAYBACK ePlayback)
{
	// 판단 1. 시작 전에는 첫 장을 유지한다. 한 장뿐인 클립에는 반복 구간이 필요 없다.
	if (iFrameCount <= 1 || fFrame <= 0. || !isfinite(fFrame))
	{
		return 0;
	}

	// 판단 2. 반복 경계는 다음 주기의 첫 장이다. 긴 시간도 정수로 바꾸기 전에 한 주기로 줄인다.
	if (ePlayback == SPRITE_PLAYBACK::LOOP)
	{
		return static_cast<size_t>(fmod(floor(fFrame), static_cast<f64_t>(iFrameCount)));
	}

	if (fFrame >= static_cast<f64_t>(iFrameCount))
	{
		return iFrameCount - 1;
	}

	return static_cast<size_t>(fFrame);
}

// 재생 길이가 바뀌는 동작은 전체 진행률을 같은 폭의 구간으로 나눈다. 100%에서도 마지막 장을 유지한다.
size_t CSpriteAnimation::Sample_Progress(f32_t fProgress, size_t iFrameCount)
{
	const f32_t fFrame = clamp(fProgress, 0.f, 1.f) * static_cast<f32_t>(iFrameCount);

	return Sample_Frame(fFrame, iFrameCount, SPRITE_PLAYBACK::HOLD_LAST);
}

NS_END
