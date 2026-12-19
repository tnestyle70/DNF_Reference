#pragma once

#include "Core_Macro.h"

NS_BEGIN(Engine)

// ENGINE_DESC로 넘기는 창 모드. FULL은 DXGI 전체 화면이다.
enum class WINMODE
{
	FULL,
	WIN,
	END
};

// Renderer가 그리는 순서. 조명·그림자가 없는 2D라 수업의 SHADOW·NONBLEND·NONLIGHT·BLEND 대신 넷을 둔다.
// PRIORITY 배경 → WORLD 캐릭터·몬스터(발밑 Y 정렬) → EFFECT → UI(정렬 층).
enum class RENDERGROUP
{
	PRIORITY,
	WORLD,
	EFFECT,
	UI,
	END
};

// CTransform 월드 행렬의 네 행.
enum class STATE
{
	RIGHT,
	UP,
	LOOK,
	POSITION,
	END
};

// CPipeLine이 보관하는 시점·투영 행렬.
enum class D3D_TRANSFORM
{
	VIEW,
	PROJ,
	END
};

// CInputDevice의 마우스 버튼과 이동 축. 휠은 버튼이 아니라 축이다.
enum class MOUSE_BUTTON
{
	LB,
	RB,
	MB,
	END
};
enum class MOUSE_AXIS
{
	X,
	Y,
	WHEEL,
	END
};

// Draw_Text의 가로 정렬. 기준점은 TEXT_DESC::vPosition이다.
enum class TEXT_ALIGN
{
	LEFT,
	CENTER,
	RIGHT,
	END
};

// Shader_VtxTex.hlsl의 pass 순서와 같다. 순서를 바꾸면 셰이더도 함께 바꾼다.
enum class VTXTEX_PASS
{
	DEFAULT,
	ALPHA_BLEND,
	ADDITIVE,
	COLOR,
	POINT_SPRITE,
	ELLIPSE,
	SCREEN_EFFECT,
	SPRITE_DESATURATE,
	SPRITE_BLOOM,
	SPRITE_EDGE_SCALE,
	SPRITE_TRAIL,
	SPRITE_GHOST,
	SPRITE_CUTIN,
	SPRITE_MIRROR,
	REPLAY_ALPHA,
	REPLAY_LIGHT,
	TRIAL_PORTRAIT,
	END
};

// Shader_ScreenEffect.hlsli가 같은 순서로 화면 연산을 고른다. OFF는 화면 복사도 하지 않는다.
enum class SCREEN_EFFECT
{
	OFF,
	GRAY,
	SEPIA,
	RETRO,
	BLUR,
	WAVE,
	RADIAL_BLUR,
	DARK,
	GLITCH,
	DISSOLVE,
	SCENE_TRANSITION,
	HSBC,
	COLOR_CORRECTION,
	END
};

NS_END
