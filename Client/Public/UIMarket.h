#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

// 두 창이 공유하는 것은 가방 선택과 금액 입력이다. 실제 보관·이전은 서버 응답으로만 반영한다.
class CUIMarket : public CUIWindow
{
protected:
	using CUIWindow::CUIWindow;

protected:
	void Command(WINDOW_ACTION eAction, int iIndex) override;
	bool_t Key(int iKey) override;
	bool_t Pointer() override;

	void Draw_Bag(f32_t x, f32_t y, const wstring& strAmountLabel);
	void Draw_Draft(WINDOW_RECT Slot, WINDOW_RECT Target, const wchar_t* pHint);
	void Cancel_Drag();
	void Draw_Control(WINDOW_RECT Rect, const wstring& strText, WINDOW_ACTION eAction, int iIndex = 0,
					  bool_t bEnabled = true);
	void Draw_Balance(f32_t x, f32_t y);
	void Finish_Amount();
	bool_t Read_Amount(uint32_t& iGold) const;
	void Clear_Selection();
	uint8_t Transfer_Level(const string& strItem) const;
	wstring Item_Label(const string& strItem, uint8_t iEnhancement) const;

protected:
	virtual void Drop_Item(int iIndex);
	bool_t Can_Select(const json& Item) const;
	// 드래그 중에는 정렬에 따라 달라지는 가방 칸 대신 카탈로그 인덱스로 물품을 추적한다.
	int m_iDragItem{-1};
	WINDOW_RECT m_DropTarget{};

protected:
	// 초안은 창을 닫을 때 사라진다. 금액 미입력과 범위를 벗어난 입력을 구분한다.
	string m_strItem;
	wstring m_strAmount;
	bool_t m_bEditingGold{};
};

NS_END
