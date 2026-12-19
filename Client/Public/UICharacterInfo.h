#pragma once

// 내정보 창은 서버가 계산한 캐릭터 상태를 읽는다. 창을 열어 둔 동안에도 표시값을 다시 받는다.
#include "UIWindow.h"
#include "CharacterStats.h"

NS_BEGIN(Client)

class CUICharacterInfo final : public CUIWindow
{
	// 생성과 초기화는 CUIWindow::Create에서 현재 필드를 넘겨 준다.
public:
	using CUIWindow::CUIWindow;

	// 매 프레임 화면 구성과 입력 처리
private:
	bool_t Dim_Field() const override;
	void Draw_Content() override;
	void Command(WINDOW_ACTION action, int index) override;
	bool_t Key(int key) override;
	bool_t Pointer() override;
	void Wheel(int delta) override;

	// 캐릭터 그림, 능력치, 상세 목록과 마우스 설명
private:
	void Draw_Skin(WINDOW_RECT Source, f32_t fAlpha = 1.f);
	void Draw_Character();
	void Draw_Equipment();
	void Draw_Score();
	void Draw_Stats();
	void Draw_BasicDamage(WINDOW_RECT Rect);
	void Draw_Footer();
	void Draw_Details();
	void Draw_Stat(Shared::STAT stat, WINDOW_RECT rect, bool_t detail);
	void Draw_Tooltip();
	void Hover_Stat(Shared::STAT stat);

	// 화면에 표시한 사각형을 클릭과 드래그 판정에도 쓴다.
private:
	WINDOW_RECT Place(f32_t x, f32_t y, f32_t w, f32_t h) const;
	WINDOW_RECT Weapon_Slot() const;
	WINDOW_RECT Detail_Panel() const;
	WINDOW_RECT Scroll_Track() const;
	WINDOW_RECT Scroll_Thumb() const;
	void Scroll(int rows);

	// 창 위치와 현재 표시 상태만 저장한다. 장비와 스탯은 State()가 반환한 최신 서버 표본에서 읽는다.
private:
	enum class DRAG { NONE, TITLE, SCROLL };
	POINT m_Origin{270, 24}, m_Grab{};
	DRAG m_Drag{DRAG::NONE};
	bool_t m_bDetails{};
	int m_iFirstRow{};
	Shared::STAT m_Score{Shared::STAT::SCORE};
	int m_iHoveredSlot{-1};
	wstring m_TipTitle, m_TipText;
};

NS_END
