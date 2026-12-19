#pragma once

#include "SpriteAsset.h"
#include "StateMessages.h"

NS_BEGIN(Client)

// 서버의 드롭 목록에서 가까운 획득 후보를 찾고 같은 칸을 그리기용 사각형으로 바꾼다.
class CDropItem final
{
public:
	static const Shared::STATE_DROP* Nearest(const Shared::S2C_STATE& state);
	static Engine::SPRITE_RECT Get_Rect(const Shared::STATE_DROP& drop);
};

NS_END
