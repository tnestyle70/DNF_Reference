#pragma once

#include "Studio_Defines.h"
#include "LevelWorld.h"

NS_BEGIN(DnfStudio)

struct Studio;

// 게임 갱신이 끝난 프레임에서만 참조한다. 레벨을 넘겨 보관할 포인터는 없다.
struct FIELD_VIEW final
{
	const Client::CLevelWorld* pLevel{};
	const Shared::S2C_STATE* pState{};
	Engine::float2_t vFeet{};
	bool bOpen{};
};

optional<FIELD_VIEW> Read_FieldView();
Engine::float2_t Preview_Feet(Engine::float2_t vPlayer, float fZoom);
void Draw_NavigationControls(Studio& Doc);
void Draw_Navigation(const Studio& Doc);
void Check_FieldPreview();

NS_END
