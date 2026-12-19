#pragma once

#include "UIInputRouter.h"

NS_BEGIN(Client)

// Level이 소유하는 표시 값. 위젯 사본은 같은 값을 읽어 렌더링과 피킹에 한 좌표를 사용한다.
struct UI_WIDGET_STATE
{
	UI_RECT rect;
	Engine::float4_t color{1, 1, 1, 1};
	Engine::float4_t uv{0, 0, 1, 1};
	ComPtr<ID3D11ShaderResourceView> movieView;
	wstring text;
	bool_t visible{true};
	optional<Engine::TEXT_CLIP> textClip{};
	bool_t bFitTextToWidth{};
};

NS_END
