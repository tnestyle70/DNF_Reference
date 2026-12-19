#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

// 걷기처럼 마지막 그림 뒤에서 처음으로 돌아가거나, 단발 연출처럼 마지막 그림에 멈춘다.
enum class SPRITE_PLAYBACK
{
	LOOP,
	HOLD_LAST
};

// 애니메이션의 현재 시각은 호출자가 결정한다. 매 프레임 커서를 더하지 않아 같은 시각을 다시 요청하거나
// 편집기에서 되감아도 같은 순번을 돌려준다. 실제로 읽을 시트 번호와 부위별 UV는 클립이 소유한다.
class ENGINE_DLL CSpriteAnimation final
{
private:
	CSpriteAnimation() = delete;

public:
	// 경과 시간으로 재생하는 동작은 프레임 위치, 시전 시간이 정해진 기술은 진행률을 전달한다.
	static size_t Sample_Frame(f64_t fFrame, size_t iFrameCount, SPRITE_PLAYBACK ePlayback);
	static size_t Sample_Progress(f32_t fProgress, size_t iFrameCount);
};

NS_END
