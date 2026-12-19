#pragma once

#include "UIMarket.h"

NS_BEGIN(Client)

class CUIAuction final : public CUIMarket
{
public:
	explicit CUIAuction(CLevelWorld& field);
	bool_t Allows_Chat() const override;

private:
	void Draw_Content() override;
	void Command(WINDOW_ACTION eAction, int iIndex) override;
	bool_t Key(int iKey) override;

	void Draw_Search();
	void Draw_Piece(WINDOW_RECT Rect, WINDOW_RECT Source, f32_t fAlpha = 1.f);
	void Draw_Action(WINDOW_RECT Rect, WINDOW_RECT Source, WINDOW_ACTION eAction, int32_t iIndex, bool_t bEnabled);
	void Draw_Page();
	void Draw_Listing();
	void Draw_Register();
	void Draw_Confirmation();
	// 검색을 마칠 때 목록을 요청하고 주문할 때 선택한 매물 번호를 보낸다.
	void Search(uint32_t iPage);
	void Finish_Search();
	void Submit_Order();
private:
	// 화면에 그린 목록을 복사한다. 수신 도중 순서가 바뀌어도 클릭한 행의 매물 번호로 주문한다.
	Shared::S2C_AUCTION m_Page;
	optional<Shared::AUCTION_ROW> m_Selected;
	uint64_t m_iRevision{};
	Shared::AUCTION_FILTER m_eFilter{};
	wstring m_strSearch;
	bool_t m_bEditingSearch{};
	bool_t m_bWaiting{};
	bool_t m_bConfirm{};
	bool_t m_bRegister{};
	bool_t m_bShowBag{};
	uint32_t m_iPrice{};
};

NS_END
