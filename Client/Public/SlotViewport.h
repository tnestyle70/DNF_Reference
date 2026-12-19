#pragma once

#include "UIInputRouter.h"

NS_BEGIN(Client)

// 슬롯 번호와 생성 여부는 서버가 관리한다. 이 객체는 휠 목표와 화면에 도달한 행 위치만 보관한다.
class CSlotViewport final
{
public:
	static constexpr int Columns = 7;
	static constexpr f32_t FooterTop = 984.f;

	void Update(f32_t seconds);

	void Reset();
	void On_Wheel(int delta, int slotCount);
	void Go_ToRow(int row, int slotCount);

	static int Row_Count(int slotCount);
	f32_t Get_Position() const;
	f32_t Get_Target() const;
	UI_RECT Get_Clip() const;
	UI_RECT Get_Card(int slot) const;
	UI_RECT Get_FocusCard() const;
	f32_t Get_ForestOffset() const;
	int First_VisibleRow() const;
	static UI_RECT Intersect(UI_RECT a, UI_RECT b);

private:
	// 휠은 목표 행만 바꾸고 Update가 화면의 현재 위치를 목표까지 보간한다.
	f32_t m_fPosition = 0.f;
	f32_t m_fTarget = 0.f;
};

NS_END
