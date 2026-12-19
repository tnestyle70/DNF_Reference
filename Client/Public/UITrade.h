#pragma once

#include "UIMarket.h"

NS_BEGIN(Client)

class CUITrade final : public CUIMarket
{
public:
	using CUIMarket::CUIMarket;
	void Select_Player(const string& strID, float2_t vCursor);
	bool_t Allows_Chat() const override;

private:
	bool_t Dim_Field() const override;
	void Draw_Content() override;
	bool_t Pointer() override;
	void Drop_Item(int iIndex) override;
	void Add_Item(int iIndex, int iSlot);
	void Command(WINDOW_ACTION eAction, int iIndex) override;
	bool_t Key(int iKey) override;
	void Wheel(int iDelta) override;

	void Draw_PlayerMenu();
	void Draw_Partners();
	void Draw_Invitation();
	void Draw_Exchange();
	void Draw_Inventory(bool_t bMine);
	void Draw_Offer(const Shared::TRADE_OFFER& Offer, f32_t x, bool_t bMine, bool_t bDraft);
	void Draw_Slot(const string& strID, uint8_t iLevel, WINDOW_RECT Rect, int iSlot);
	bool_t Send_Trade(Shared::TRADE_ACTION eAction, const string& strTarget = {});
private:
	// 서버가 확정한 양측 제안과 아직 보내지 않은 내 초안을 구분한다.
	Shared::S2C_TRADE m_Displayed;
	string m_strItem2;
	// 한 번 고른 상대가 자리를 떠났을 때 새로 들어온 캐릭터에게 신청을 보내지 않는다.
	string m_strPlayerID;
	WINDOW_RECT m_PlayerMenu{};
	bool_t m_bAskInvite{};
	// 상대 목록에서 선택한 행을 초대할 캐릭터 ID로 바꾼다.
	vector<string> m_Partners;
	static constexpr int VISIBLE_PARTNERS = 4;
	int m_iFirstPartner{};
};

NS_END
