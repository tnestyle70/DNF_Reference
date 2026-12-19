#pragma once

#include "UIWindow.h"

NS_BEGIN(Client)

class CUIInventory final : public CUIWindow
{
public:
	explicit CUIInventory(CLevelWorld& field);

	// 매 프레임 · 화면 구성과 입력 처리
private:
	bool_t Dim_Field() const override;
	void Draw_Content() override;
	void Command(WINDOW_ACTION action, int index) override;
	bool_t Pointer() override;
	bool_t Key(int key) override;

	// 가방 분류와 획득처 필터
private:
	// 두 분류는 창을 열어 둔 동안만 유지한다. 가방 저장 파일에는 공통 48칸의 아이템 ID만 쓴다.
	enum class BAG_CATEGORY
	{
		ALL,
		WEAPON,
		ACCESSORY,
		POTION,
		MATERIAL,
		HAIR
	};
	enum class BAG_SOURCE
	{
		ALL,
		SHOP,
		LOOT
	};
	// BAG_TAB 명령에서 종류와 획득처가 같은 번호를 쓰지 않도록 분리한다.
	static constexpr int SOURCE_BUTTON = static_cast<int>(BAG_CATEGORY::HAIR) + 1;

	static BAG_CATEGORY Get_Category(const json& Item);
	bool_t Show_InTab(const json& Item) const;

	// 장착 칸과 가방 그리기
private:
	void Draw_Skin(WINDOW_RECT Target, WINDOW_RECT Source, f32_t fAlpha = 1.f);
	void Draw_Domains();
	void Draw_Equipment();
	void Draw_EpicSelection();
	void Draw_Categories();
	int Draw_BagCells(int& iUsed);
	void Draw_SourceFilter();
	void Draw_Balance(int iUsed);
	void Draw_EquippedDetail();
	void Draw_ItemDetail(const json& Item, bool_t bEquipped);

	// 소유 수량과 가방 배치 저장
private:
	uint64_t Bag_Quantity(const string& id) const;
	string Get_BagOwner() const;
	const json& Get_BagItems() const;
	void Sync_BagLayout();
	bool_t Save_BagLayout();

	// 창 이동과 아이템 드래그
private:
	WINDOW_RECT Place_BagRect(WINDOW_RECT rect) const;
	POINT Bag_LocalPoint(POINT point) const;
	string Equipped_At(POINT Local) const;
	bool_t Request_Unequip(const string& strItem, int iTo);
	void Draw_BagIcon(const json& Item, WINDOW_RECT Rect, f32_t fAlpha = 1.f);
	void Set_QuickSlot(int iSlot);
	bool_t Begin_BagDrag(POINT point);
	void Update_BagDrag(POINT point);
	bool_t Try_BagRightClick(POINT point);
	bool_t End_BagDrag(POINT point);

	// 외부 공개 · 창을 열 때 먼저 보여 줄 종류
public:
	bool_t avatar{};

	// 드래그 시작점과 대상 칸을 따로 기록해 창 이동과 아이템 이동을 구분한다.
private:
	BAG_CATEGORY m_eCategory{BAG_CATEGORY::ALL};
	BAG_SOURCE m_eSource{BAG_SOURCE::ALL};
	int m_iDragCell{-1};
	// 장착 칸에서 가방으로 놓으면 서버가 장착 해제를 확인한 뒤에만 그 위치를 저장한다.
	string m_strPendingItem;
	int m_iPendingCell{-1};
	uint64_t m_iPendingUntil{};
	bool_t m_bDraggingBag{};
	POINT m_BagOffset{}, m_BagGrab{}, m_DragStart{};
	string m_strBagOwner, m_strSelectedItem;
	array<string, 48> m_BagCells{};
	// 세트 장비는 고정 소유다. 미장착 부위만 가방에 표시한다.
	int m_iSelectedEpic{-1};
	json m_BagItems;
};

NS_END
