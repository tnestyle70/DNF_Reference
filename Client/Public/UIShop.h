#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

class CUIShop final : public CUIWindow
{
public:
	using CUIWindow::CUIWindow;

	// 매 프레임 · 화면 구성과 입력 처리
private:
	bool_t Dim_Field() const override;
	void Draw_Content() override;
	void Command(WINDOW_ACTION action, int index) override;
	bool_t Key(int key) override;

	// NPC 상점의 분류와 주문
private:
	// 르이르의 실제 판매 목록에만 적용한다. 무기고의 장착 분류와 세라샵 상품 선택은 독립적이다.
	enum class NPC_CATEGORY
	{
		ALL,
		WEAPON,
		POTION
	};
	bool_t Can_Order() const;
	void Draw_NpcItem(const json& Item);

	// 무기고 · 장신구와 무기는 소지품, 세트는 고정 부위 번호로 선택한다.
private:
	void Draw_ArmoryTabs();
	void Draw_EpicSet();
	void Draw_Enhancement(int iItem);

	// 세라샵의 목록과 피팅룸
private:
	int Find_HairItem(int iPreview) const;
	void Apply_ShopSearch();
	void Toggle_ShopCartItem(int index);
	void Render_AvatarShop();
	void Render_ShopMenu();
	void Render_ShopOffers();
	void Render_ShopFitting();
	void Render_ShopWallet();

	// 아바타 구매와 선물
private:
	// 한 번에 하나의 확인창만 연다. 뒤로 가거나 제출하면 NONE으로 돌아간다.
	enum class HAIR_ORDER
	{
		NONE,
		BUY,
		GIFT
	};
	bool_t Can_OrderHair() const;
	bool_t Is_GiftTarget(const Shared::STATE_ACTOR& Player) const;
	void Open_HairOrder(HAIR_ORDER Order, int iPreview);
	void Close_HairOrder();
	bool_t Can_ConfirmHair(const json& Item) const;
	void Confirm_HairOrder(WINDOW_ACTION Action, int iIndex);
	void Draw_GiftTargets();
	void Draw_HairOrder();

	// 외부 공개 · 무기고는 -1, NPC 상점은 0~2, 세라샵은 3이다.
public:
	int tab{};

	// NPC의 품목 필터와 세라샵의 장바구니는 서로 다른 값을 사용한다.
private:
	NPC_CATEGORY m_eNpcCategory{NPC_CATEGORY::ALL};
	// 수신자는 선택한 캐릭터 이름으로만 보관한다. 다음 스냅샷에서 플레이어 배열의 순서가 달라질 수 있다.
	HAIR_ORDER m_eHairOrder{HAIR_ORDER::NONE};
	string m_strGiftTarget;
	int m_iShopPage{}, m_iHairPreview{};
	bool_t m_bShopTyping{}, m_bShopSort{}, m_bShopCart{};
	wstring m_ShopInput, m_ShopQuery;
	vector<int> m_ShopCart;
	string m_strSelectedItem;
	int m_iSelectedEpic{-1};
};

NS_END
