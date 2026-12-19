#include "UIInventory.h"
#include "CharacterStats.h"
#include "GameInstance.h"
#include "PlayerController.h"
#include "PotionQuick.h"

NS_BEGIN(Client)

static constexpr uint32_t g_iPanelPaper = 0xF2EFE4;
static constexpr uint32_t g_iPanelSoft = 0xACBDC8;
static constexpr uint32_t g_iPanelGold = 0xFFD287;
static constexpr uint32_t g_iPanelMint = 0x86DBC5;
struct WEAPON_LABEL final
{
	const wchar_t* pName;
	uint32_t iColor;
};

static WEAPON_LABEL Weapon_Label(Shared::WEAPON_GRADE eGrade)
{
	using G = Shared::WEAPON_GRADE;

	switch (eGrade)
	{
	case G::RARE:
		return {L"레어", 0xB98BFE};
	case G::UNIQUE:
		return {L"유니크", 0xFF82DA};
	case G::LEGENDARY:
		return {L"레전더리", 0xFF882D};
	case G::EPIC:
		return {L"에픽", 0xFFCE38};
	case G::PRIME:
		return {L"태초", 0x54E6CF};
	default:
		return {L"일반", 0xB3B6BB};
	}
}

static wstring Read_Name(const json& Row)
{
	return CSpriteAsset::To_Wide(Row.at("name").get<string>());
}

// 원본 인벤토리 픽셀을 1280×720 논리 화면의 같은 배율로 옮긴다.
// 그림과 포인터가 이 변환을 공유하므로 마지막 행·열도 보이는 자리에서 잡힌다.
static constexpr WINDOW_RECT Inventory_Rect(f32_t x, f32_t y, f32_t w, f32_t h)
{
	constexpr f32_t fScale = .70f;

	return {738.f + x * fScale, 75.f + y * fScale, w * fScale, h * fScale};
}

static constexpr int g_iBagColumns = 8;
static constexpr int g_iBagRows = 6;
static constexpr int g_iEquipmentDrag = g_iBagColumns * g_iBagRows;
static constexpr int g_iQuickDrag = g_iEquipmentDrag + 1;
// 확대된 창의 그림과 클릭 영역을 같은 기준으로 잡는다. 장비 슬롯은 화면의 부위 순서다.
static constexpr WINDOW_RECT g_WeaponSlot = Inventory_Rect(299, 81, 44, 41);
static constexpr WINDOW_RECT g_EquipmentSlot = Inventory_Rect(349, 172, 44, 41);
static constexpr WINDOW_RECT g_HairSlot = Inventory_Rect(235, 149, 44, 44);
static constexpr WINDOW_RECT g_BagTitle = Inventory_Rect(0, 0, 414, 29);
static constexpr WINDOW_RECT g_BagClose = Inventory_Rect(382, 0, 29, 29);
static constexpr WINDOW_RECT g_BagPanel = Inventory_Rect(0, 0, 414, 793);
static constexpr WINDOW_RECT g_EquipmentDisplay[] = {
	Inventory_Rect(24, 81, 44, 41),   Inventory_Rect(74, 81, 44, 41),   Inventory_Rect(24, 126, 44, 41),
	Inventory_Rect(74, 126, 44, 41),  Inventory_Rect(24, 172, 44, 41),  Inventory_Rect(349, 81, 44, 41),
	Inventory_Rect(299, 126, 44, 41), Inventory_Rect(349, 126, 44, 41), Inventory_Rect(299, 172, 44, 41),
	Inventory_Rect(299, 217, 44, 41), Inventory_Rect(349, 217, 44, 41)};
static_assert(size(g_EquipmentDisplay) == Shared::EPIC_COUNT);

static WINDOW_RECT Bag_Cell(int iIndex)
{
	return Inventory_Rect(20.f + (iIndex % g_iBagColumns) * 47, 364.f + (iIndex / g_iBagColumns) * 43, 44, 41);
}

static int Find_Cell(POINT Pt)
{
	for (int i = 0; i < g_iBagColumns * g_iBagRows; ++i)
	{
		if (Bag_Cell(i).Contains(Pt))
		{
			return i;
		}
	}

	return -1;
}

static int Find_ItemIndex(const json& Items, const string& strId)
{
	for (int i = 0; i < static_cast<int>(Items.size()); ++i)
	{
		if (Items.at(i).at("id") == strId)
		{
			return i;
		}
	}

	return -1;
}

static WINDOW_RECT Quick_Cell(int slot)
{
	// 1900×1195 겨울 HUD 원본의 왼쪽 첫 칸(391,1140)부터 50픽셀 간격이다.
	return {263.f + slot * 34.f, 687.f, 32.f, 29.f};
}

static int Find_QuickCell(POINT Pt)
{
	for (int i = 0; i < 6; ++i)
	{
		if (Quick_Cell(i).Contains(Pt))
		{
			return i;
		}
	}
	return -1;
}

CUIInventory::CUIInventory(CLevelWorld& field) : CUIWindow(field), m_BagItems(m_Data.at("items"))
{
	// 일반 접속과 편집기 실습에서 같은 재료를 본다. 장착 명령의 인덱스와 거래 목록을 유지하도록
	// 가방에만 정의를 덧붙인다. 수량은 항상 서버나 실습 세션에서 받은 프로필을 따른다.
	if (Find_ItemIndex(m_BagItems, Shared::PARADOX_BOX) < 0)
	{
		m_BagItems.push_back({{"id", Shared::PARADOX_BOX}, {"name", "미궁 레전더리 무기 상자"}, {"kind", "material"}, {"price", 0}});
	}

	if (Find_ItemIndex(m_BagItems, Shared::VENUS_BOX) < 0)
	{
		m_BagItems.push_back({{"id", Shared::VENUS_BOX}, {"name", "베누스 에픽 무기 상자"}, {"kind", "material"}, {"price", 0}});
	}

	if (Find_ItemIndex(m_BagItems, "venus_silk") < 0)
	{
		m_BagItems.push_back({{"id", "venus_silk"}, {"name", "조각난 찬사의 비단"}, {"kind", "material"}, {"price", 0}});
	}

	// 귀속 세트는 일반 거래 품목에 넣지 않고 서버의 부위별 장착 비트로 가방 표시 여부를 정한다.
	for (int i = 0; i < static_cast<int>(Shared::EPIC_COUNT); ++i)
	{
		m_BagItems.push_back({{"id", "dragon:" + to_string(i)}, {"epic", i}, {"kind", "set"}});
	}
}

// 사용자 그림 중 창틀·도구만 읽는다. 캐릭터, 튜토리얼 말풍선, 예시 수량은 사용하지 않는다.
void CUIInventory::Draw_Skin(WINDOW_RECT Target, WINDOW_RECT Source, f32_t fAlpha)
{
	const float4_t vUV{Source.x / 514.f, Source.y / 805.f, Source.w / 514.f, Source.h / 805.f};

	Sprite("UI/Inventory/BagPanel.png", Place_BagRect(Target), fAlpha, VTXTEX_PASS::POINT_SPRITE, vUV);
}

bool_t CUIInventory::Dim_Field() const
{
	return false;
}

void CUIInventory::Draw_Content()
{
	Sync_BagLayout();

	const WINDOW_RECT panel = Place_BagRect(g_BagPanel);

	Fill(panel, 0x07090B, .96f);
	Frame(panel, 0x524C40);
	Fill(Place_BagRect(Inventory_Rect(11, 65, 392, 639)), 0x020303);
	Frame(Place_BagRect(Inventory_Rect(11, 65, 392, 639)), 0x34302A);

	if (avatar)
	{
		Sprite("invheader", Place_BagRect(g_BagTitle));
		Text(L"아바타 인벤토리(U)", Place_BagRect(g_BagTitle), 12, g_iPanelPaper, TEXT_ALIGN::CENTER);
	}
	else
	{
		// 고정 핀과 닫기 아이콘은 두고, 제목 자리만 옆의 빈 파란 띠로 이어 붙인다.
		Draw_Skin(Inventory_Rect(0, 0, 140, 29), {26, 20, 140, 29});
		Draw_Skin(Inventory_Rect(140, 0, 134, 29), {166, 20, 4, 29});
		Draw_Skin(Inventory_Rect(274, 0, 140, 29), {300, 20, 140, 29});
		Text(L"장비 인벤토리(I)", Place_BagRect(g_BagTitle), 12, g_iPanelPaper, TEXT_ALIGN::CENTER);
	}

	const auto Close = Place_BagRect(g_BagClose);

	if (Close.Contains(m_Mouse))
	{
		Frame(Close, g_iPanelGold);
	}

	m_Buttons.push_back({Close, WINDOW_ACTION::CLOSE_PANEL});

	Draw_Domains();
	Draw_Equipment();
	Draw_Categories();
	int iUsed{};
	const int iHover = Draw_BagCells(iUsed);

	if (m_iSelectedEpic >= 0)
	{
		Draw_EpicSelection();
	}
	else
	{
		Draw_SourceFilter();
	}

	Draw_Balance(iUsed);

	if (m_iDragCell >= 0 && !m_strSelectedItem.empty())
	{
		if (abs(m_Mouse.x - m_DragStart.x) + abs(m_Mouse.y - m_DragStart.y) >= 6)
		{
			const int i = Find_ItemIndex(m_BagItems, m_strSelectedItem);
			if (i >= 0)
			{
				if (m_strSelectedItem == "potion" && !g_BagPanel.Contains(Bag_LocalPoint(m_Mouse)))
				{
					for (int slot = 0; slot < 6; ++slot)
					{
						const auto Cell = Quick_Cell(slot);
						Frame(Cell, Cell.Contains(m_Mouse) ? g_iPanelGold : g_iPanelMint);
					}
				}
				Draw_BagIcon(m_BagItems.at(i), {m_Mouse.x - 13.f, m_Mouse.y - 13.f, 27, 27}, .87f);
			}
		}
	}
	else if (!m_bDraggingBag)
	{
		if (iHover >= 0)
		{
			const auto& Item = Get_BagItems().at(iHover);
			if (Item.contains("epic"))
			{
				Draw_EpicTooltip(Item.at("epic").get<int>(), m_Mouse);
			}
			else
			{
				Draw_ItemDetail(Item, false);
			}
		}
		else
		{
			Draw_EquippedDetail();
		}
	}
}

void CUIInventory::Command(WINDOW_ACTION action, int index)
{
	if (action == WINDOW_ACTION::SELECT_EPIC)
	{
		if (!avatar && index >= 0 && index < static_cast<int>(Shared::EPIC_COUNT))
		{
			m_iSelectedEpic = index;
			m_strSelectedItem.clear();
		}
	}
	else if (action == WINDOW_ACTION::TOGGLE_EPIC)
	{
		if (!avatar && index == m_iSelectedEpic)
		{
			Toggle_Epic(index);
		}
	}
	else if (action == WINDOW_ACTION::BAG_DOMAIN)
	{
		avatar = index != 0;
		m_iSelectedEpic = -1;
		m_eCategory = BAG_CATEGORY::ALL;
		m_eSource = BAG_SOURCE::ALL;
		m_strSelectedItem.clear();
		m_iDragCell = -1;
		m_bDraggingBag = false;
	}
	else if (action == WINDOW_ACTION::BAG_TAB)
	{
		m_iSelectedEpic = -1;

		if (index >= SOURCE_BUTTON)
		{
			m_eSource = static_cast<BAG_SOURCE>(index - SOURCE_BUTTON);
		}
		else
		{
			// 소모품과 재료 화면에는 하단 필터가 없으므로 이전 획득처를 넘기지 않는다.
			m_eCategory = static_cast<BAG_CATEGORY>(index);
			m_eSource = BAG_SOURCE::ALL;
		}

		m_iDragCell = -1;
		m_strSelectedItem.clear();
	}
	else
	{
		CUIWindow::Command(action, index);
	}
}

bool_t CUIInventory::Pointer()
{
	auto& game = Engine::CGameInstance::Get();

	if (game.Is_MouseDown(Engine::MOUSE_BUTTON::RB))
	{
		return Try_BagRightClick(m_Mouse);
	}

	if (game.Is_MouseDown(Engine::MOUSE_BUTTON::LB))
	{
		return Begin_BagDrag(m_Mouse);
	}

	if (game.Is_MouseUp(Engine::MOUSE_BUTTON::LB))
	{
		return End_BagDrag(m_Mouse);
	}

	if (game.Is_MousePressing(Engine::MOUSE_BUTTON::LB))
	{
		Update_BagDrag(m_Mouse);
	}
	else
	{
		m_iDragCell = -1;
		m_bDraggingBag = false;
	}

	return false;
}

bool_t CUIInventory::Key(int key)
{
	if (key == (avatar ? 'U' : 'I'))
	{
		Switch({});
		return true;
	}

	if (key == 'I' || key == 'U')
	{
		Command(WINDOW_ACTION::BAG_DOMAIN, key == 'U');
		return true;
	}

	return CUIWindow::Key(key);
}

// "kind"가 없는 기존 반지·팔찌·목걸이는 장신구다. 가격은 획득처만 가리키므로 종류를 고르는 데 쓰지 않는다.
CUIInventory::BAG_CATEGORY CUIInventory::Get_Category(const json& Item)
{
	const auto Kind = Item.value("kind", string("accessory"));

	if (Kind == "weapon")
	{
		return BAG_CATEGORY::WEAPON;
	}

	if (Kind == "potion")
	{
		return BAG_CATEGORY::POTION;
	}

	if (Kind == "hair")
	{
		return BAG_CATEGORY::HAIR;
	}

	if (Kind == "material")
	{
		return BAG_CATEGORY::MATERIAL;
	}

	return BAG_CATEGORY::ACCESSORY;
}

// 그리기·우클릭·드래그가 같은 기준을 써야 필터로 숨긴 물건을 실수로 장착하거나 덮어쓰지 않는다.
bool_t CUIInventory::Show_InTab(const json& Item) const
{
	const auto Category = Get_Category(Item);

	if (avatar || Category == BAG_CATEGORY::HAIR)
	{
		return avatar && Category == BAG_CATEGORY::HAIR;
	}

	if (m_eCategory != BAG_CATEGORY::ALL && Category != m_eCategory)
	{
		return false;
	}

	// 획득처는 카탈로그의 판매 구분이다. 베누스 재료에는 상점이 없다.
	if (m_eSource == BAG_SOURCE::ALL)
	{
		return true;
	}

	const bool_t bLoot = Item.value("shop", string("loot")) == "loot";

	return m_eSource == BAG_SOURCE::LOOT ? bLoot : !bLoot;
}

// 서버에 있는 인벤토리와 아바타 및 무기고만 클릭을 등록한다.
void CUIInventory::Draw_Domains()
{
	constexpr auto Inventory = Inventory_Rect(12, 32, 76, 32);
	constexpr auto Avatar = Inventory_Rect(169, 32, 77, 32);

	Draw_Skin(Inventory_Rect(12, 32, 392, 38), {38, 52, 392, 38});

	constexpr const wchar_t* Names[]{L"인벤토리", L"서랍", L"아바타", L"크리처"};
	constexpr WINDOW_RECT Tabs[]{Inventory, Inventory_Rect(90, 32, 77, 32), Avatar, Inventory_Rect(247, 32, 72, 32)};
	for (size_t i = 0; i < size(Names); ++i)
	{
		const bool_t bActive = i == (avatar ? 2u : 0u);
		const auto Rect = Place_BagRect(Tabs[i]);
		Fill(Rect, 0x09080B);

		if (bActive)
		{
			Sprite("invtabon", Rect);
		}

		Text(Names[i], Rect, 11, bActive ? g_iPanelGold : 0xA99C87, TEXT_ALIGN::CENTER);
	}

	if (avatar)
	{
		Fill(Place_BagRect(Inventory_Rect(12, 64, 76, 6)), 0x09080B);
	}

	m_Buttons.push_back({Place_BagRect(Inventory), WINDOW_ACTION::BAG_DOMAIN, 0});
	m_Buttons.push_back({Place_BagRect(Avatar), WINDOW_ACTION::BAG_DOMAIN, 1});

	// 48칸 가방의 여섯째 줄만큼 하단 도구와 화폐 표시가 내려간다.
	const auto Armory = Inventory_Rect(414, 387, 63, 77);
	const bool_t bTown = State().phase == "town" && !State().trial;

	// 옆 메뉴의 그림은 이름과 NEW 띠 사이만 가져온다. 무기고 외에는 기존대로 입력을 받지 않는다.
	const auto Shortcut = [&](f32_t y, f32_t h, const wchar_t* pName, bool_t bNew, f32_t fAlpha)
	{
		const f32_t fTop = bNew ? 18.f : 0.f;
		const f32_t fIcon = h - fTop - 24.f;
		Fill(Place_BagRect(Inventory_Rect(414, y, 63, h)), 0x151417, fAlpha);
		Draw_Skin(Inventory_Rect(414, y + fTop, 63, fIcon), {440, y + 20 + fTop, 63, fIcon}, fAlpha);
		if (bNew)
		{
			const auto Badge = Place_BagRect(Inventory_Rect(421, y + 1, 39, 17));
			Fill(Badge, 0x073A21);
			Frame(Badge, 0x248653);
			Text(L"NEW", Badge, 9, 0xACFF5A, TEXT_ALIGN::CENTER, fAlpha);
		}

		Text(pName, Place_BagRect(Inventory_Rect(414, y + h - 24, 63, 23)), 10, g_iPanelPaper, TEXT_ALIGN::CENTER, fAlpha);
	};
	Shortcut(323, 64, L"백과사전", false, .68f);
	Shortcut(387, 77, L"무기고", true, bTown ? 1.f : .58f);
	Shortcut(464, 77, L"장비사전", true, .68f);
	Shortcut(553, 66, L"모험도감", false, .68f);

	if (bTown)
	{
		const auto Rect = Place_BagRect(Armory);

		if (Rect.Contains(m_Mouse))
		{
			Frame(Rect, g_iPanelGold);
		}

		m_Buttons.push_back({Rect, WINDOW_ACTION::ARMORY});
	}
}

void CUIInventory::Draw_Equipment()
{
	const auto& job = m_Data.at("classes").at(State().job);
	const auto& equipped = State().profile.equipped;
	const auto& weapon = State().profile.weapon;
	const auto& hair = State().profile.hair;
	const WINDOW_RECT portrait = Place_BagRect(Inventory_Rect(12, 69, 392, 254));
	const WINDOW_RECT actor =
		Place_BagRect(avatar ? Inventory_Rect(-2, 93, 239, 239) : Inventory_Rect(86, 69, 244, 244));

	if (avatar)
	{
		Fill(portrait, 0x030609);
		Sprite("avatar-light", Place_BagRect(Inventory_Rect(18, 80, 170, 127)));
		Sprite("avatar-stage", Place_BagRect(Inventory_Rect(24, 157, 161, 172)));
	}
	else
	{
		Sprite("UI/Inventory/forest.png", portrait);
		Sprite("avatar-light", Place_BagRect(Inventory_Rect(104, 69, 210, 146)), .86f);
		Frame(portrait, 0x423B33);
	}

	Draw_Appearance(job.at("id").get<string>(), actor, weapon, hair);

	if (avatar)
	{
		Text(L"아바타", Place_BagRect(Inventory_Rect(186, 100, 193, 41)), 14, g_iPanelGold, Engine::TEXT_ALIGN::CENTER);
		const auto Slots = Place_BagRect(Inventory_Rect(186, 149, 193, 147));
		Sprite("avatar-slots", Slots);
		const WINDOW_RECT hairBox = Place_BagRect(g_HairSlot);
		const bool_t bHair = !hair.empty() && hair != "default" && Find_ItemIndex(Get_BagItems(), hair) >= 0;

		// 131×100 원본의 테두리는 보존하고, 각 칸 안쪽을 글자 없는 세로 한 줄로 채운다.
		constexpr const wchar_t* Parts[]{L"무기", L"머리", L"모자", L"얼굴", L"오라", L"가슴",
										 L"상의", L"허리", nullptr, L"하의", L"신발", L"스킨"};
		const f32_t sx = Slots.w / 131.f, sy = Slots.h / 100.f;
		for (int i = 0; i < static_cast<int>(size(Parts)); ++i)
		{
			if (!Parts[i])
			{
				continue;
			}

			const f32_t x = 2.f + 33.f * (i % 4), y = 2.f + 34.f * (i / 4);
			const WINDOW_RECT Inner{Slots.x + x * sx, Slots.y + y * sy, 28.f * sx, 28.f * sy};
			Sprite("avatar-slots", Inner, 1.f, VTXTEX_PASS::POINT_SPRITE, {2.f / 131, 2.f / 100, 1.f / 131, 28.f / 100});
			if (i != 1 || !bHair)
			{
				Text(Parts[i], Inner, 11, 0x8B8A89, TEXT_ALIGN::CENTER);
			}
		}

		if (bHair)
		{
			Sprite(hair, hairBox);
		}

		if (m_iDragCell >= 0 && hairBox.Contains(m_Mouse))
		{
			Frame(hairBox, g_iPanelGold, 2);
		}

		const auto strHair = bHair ? Get_ItemName(hair)
							 : State().job == 0 ? wstring(L"기본 머리") : wstring(L"머리 아바타 미지원");

		Text(strHair, Place_BagRect(Inventory_Rect(184, 301, 198, 33)), 12, g_iPanelPaper, Engine::TEXT_ALIGN::CENTER);
	}
	else
	{
		for (int i = 0; i < static_cast<int>(Shared::EPIC_COUNT); ++i)
		{
			const WINDOW_RECT rect = Place_BagRect(g_EquipmentDisplay[i]);

			Draw_EpicSlot(rect, i, i == m_iSelectedEpic);
			m_Buttons.push_back({rect, WINDOW_ACTION::SELECT_EPIC, i});
		}

		const WINDOW_RECT ringBox = Place_BagRect(g_EquipmentSlot);
		const WINDOW_RECT weaponBox = Place_BagRect(g_WeaponSlot);

		// 미장착 칸에는 장비 등급 테두리나 미리보기 아이콘을 남기지 않는다.
		Fill(ringBox, 0x080C12);
		Fill(weaponBox, 0x080C12);
		Sprite(equipped.empty() ? "invcell" : "invgear", ringBox);
		Sprite(weapon.empty() ? "invcell" : "invgear", weaponBox);

		if (!equipped.empty())
		{
			Sprite(equipped, ringBox);
		}

		const auto iEnhancement = Enhancement(State().profile, weapon);
		const auto Info = Shared::Weapon_Info(weapon, iEnhancement);
		const auto Label = Weapon_Label(Info.eGrade);
		const auto Caption = Place_BagRect(Inventory_Rect(88, 286, 238, 30));
		const auto strLevel = weapon.empty() ? L"무기 미장착" : format(L"장비 Lv.{}", Info.iLevel);

		Fill(Caption, 0x07090B, .85f);
		Text(format(L"{}  ·  명성 {}", strLevel, State().stats[Shared::STAT::FAME]),
			 Caption, 11, Label.iColor, TEXT_ALIGN::CENTER);

		if (!weapon.empty())
		{
			Sprite(weapon, weaponBox);
			Frame(weaponBox, weaponBox.Contains(m_Mouse) ? g_iPanelMint : Label.iColor);

			if (iEnhancement > 0)
			{
				Text(L"+" + to_wstring(iEnhancement), {weaponBox.x, weaponBox.y, 29, 14}, 12, g_iPanelGold);
			}
		}
	}
}

// 장착 정보가 바뀌어도 선택은 부위에 남긴다. 다른 칸을 스쳐도 아래 버튼의 대상은 바뀌지 않는다.
void CUIInventory::Draw_EpicSelection()
{
	const WINDOW_RECT line = Place_BagRect(Inventory_Rect(20, 623, 374, 37));

	Fill(line, 0x141316);

	const auto mask = State().stats.epicMask;
	const bool_t equipped = (mask & (1u << m_iSelectedEpic)) != 0;
	const auto& item = Shared::Epic_Items()[m_iSelectedEpic];
	const bool_t allowed = State().phase == "town" && !State().trial;
	const auto label = allowed ? format(L"{}  ·  {}", item.slot, equipped ? L"장착 중" : L"미장착")
							   : format(L"{}  ·  마을에서 변경", item.slot);

	Text(label, {line.x + 6, line.y, 166, line.h}, 13, g_iPanelGold);
	Draw_Button({line.x + line.w - 72, line.y + 2, 70, line.h - 4}, equipped ? L"해제" : L"장착",
				WINDOW_ACTION::TOGGLE_EPIC, m_iSelectedEpic, false, allowed, "shop/button-skin");
}

void CUIInventory::Draw_Categories()
{
	if (avatar)
	{
		Text(L"머리 아바타", Place_BagRect(Inventory_Rect(11, 324, 392, 32)), 13, g_iPanelGold,
			 Engine::TEXT_ALIGN::CENTER);
		return;
	}

	const wchar_t* Names[] = {L"전체", L"무기", L"장신구", L"소모품", L"재료"};
	constexpr int iCount = static_cast<int>(size(Names));
	constexpr f32_t fStep = 392.f / iCount;

	for (int i = 0; i < iCount; ++i)
	{
		const auto Rect = Place_BagRect(Inventory_Rect(11.f + i * fStep, 324, fStep - 2, 32));
		const bool_t bActive = static_cast<int>(m_eCategory) == i;

		Fill(Rect, bActive ? 0x382610 : 0x090709);

		if (i)
		{
			Fill({Rect.x - 1, Rect.y + 3, 1, Rect.h - 6}, 0x352F29);
		}

		if (bActive)
		{
			Fill({Rect.x, Rect.y + Rect.h - 1, Rect.w, 1}, 0xFFC86B);
		}

		Text(Names[i], Rect, 11, bActive || Rect.Contains(m_Mouse) ? g_iPanelGold : 0xAB9E89, TEXT_ALIGN::CENTER);
		m_Buttons.push_back({Rect, WINDOW_ACTION::BAG_TAB, i});
	}
}

void CUIInventory::Draw_BagIcon(const json& Item, WINDOW_RECT Rect, f32_t fAlpha)
{
	if (Item.contains("epic"))
	{
		Draw_EpicIcon(Item.at("epic").get<int>(), Rect);
		Frame(Rect, g_iPanelGold);
		return;
	}
	Sprite(Item.at("id").get_ref<const string&>(), Rect, fAlpha);
}

// 반환값은 상세 설명에서 쓸 카탈로그 인덱스다. 사용 칸은 필터와 무관하게 모든 분류가 공유한다.
int CUIInventory::Draw_BagCells(int& iUsed)
{
	const auto& items = Get_BagItems();
	iUsed = 0;
	int hoverItem = -1;

	for (int i = 0; i < static_cast<int>(m_BagCells.size()); ++i)
	{
		const WINDOW_RECT rect = Place_BagRect(Bag_Cell(i));

		Sprite("invcell", rect);

		const string& id = m_BagCells[i];
		const int index = id.empty() ? -1 : Find_ItemIndex(items, id);

		if (index >= 0)
		{
			++iUsed;
		}

		if (index < 0 || !Show_InTab(items.at(index)))
		{
			if (m_iDragCell >= 0 && rect.Contains(m_Mouse))
			{
				Frame(rect, index >= 0 ? 0xD56755 : g_iPanelMint, 2);
			}

			continue;
		}

		Draw_BagIcon(items.at(index), {rect.x + 2, rect.y + 2, rect.w - 4, rect.h - 4}, i == m_iDragCell ? .62f : 1.f);

		const auto strReward = Shared::Box_Weapon(id, State().job);

		if (!strReward.empty() || Get_Category(items.at(index)) == BAG_CATEGORY::WEAPON)
		{
			const auto Info = Shared::Weapon_Info(strReward.empty() ? id : strReward);

			Frame(rect, Weapon_Label(Info.eGrade).iColor);
		}

		const auto level = id == State().profile.weapon ? 0 : Enhancement(State().profile, id);

		if (level > 0)
		{
			Text(L"+" + to_wstring(level), {rect.x, rect.y, rect.w, 14}, 12, g_iPanelGold);
		}

		const auto stack = Bag_Quantity(id);

		if (stack > 1)
		{
			Text(to_wstring(stack), {rect.x, rect.y + rect.h * .55f, rect.w - 2, rect.h * .45f}, 12, g_iPanelPaper,
				 Engine::TEXT_ALIGN::RIGHT);
		}

		if (rect.Contains(m_Mouse))
		{
			Frame(rect, g_iPanelMint);
			hoverItem = index;
		}
		else if (id == m_strSelectedItem)
		{
			Frame(rect, g_iPanelGold);
		}
	}

	return hoverItem;
}

void CUIInventory::Draw_SourceFilter()
{
	const auto Line = Place_BagRect(Inventory_Rect(20, 623, 374, 37));

	Draw_Skin(Inventory_Rect(20, 623, 374, 37), {47, 598, 150, 37});

	if (avatar || m_eCategory == BAG_CATEGORY::POTION || m_eCategory == BAG_CATEGORY::MATERIAL)
	{
		wstring Hint = format(L"레전더리 {} · 에픽 {} · 우클릭 개봉", Bag_Quantity(Shared::PARADOX_BOX), Bag_Quantity(Shared::VENUS_BOX));

		if (avatar)
		{
			Hint = State().job == 0 ? L"머리 칸에 드래그하거나 우클릭으로 장착" : L"현재 상품은 제국기사 전용입니다";
		}
		else if (m_eCategory == BAG_CATEGORY::POTION)
		{
			Hint = L"포션을 하단 숫자 칸으로 드래그";
		}

		Text(Hint, Line, 12, g_iPanelSoft, Engine::TEXT_ALIGN::CENTER);
		return;
	}

	const wchar_t* Names[] = {L"모든 경로", L"상점 판매", L"전리품"};

	for (int i = 0; i < 3; ++i)
	{
		const WINDOW_RECT Tab{Line.x + i * Line.w / 3, Line.y, Line.w / 3, Line.h};
		const bool_t bActive = static_cast<int>(m_eSource) == i;

		Text(Names[i], Tab, 11, bActive || Tab.Contains(m_Mouse) ? g_iPanelGold : 0xA99776, TEXT_ALIGN::CENTER);
		m_Buttons.push_back({Tab, WINDOW_ACTION::BAG_TAB, SOURCE_BUTTON + i});
	}
}

void CUIInventory::Draw_Balance(int iUsed)
{
	const f32_t fRatio = static_cast<f32_t>(iUsed) / m_BagCells.size();

	Text(L"사용", Place_BagRect(Inventory_Rect(23, 672, 41, 30)), 11, 0xBAA16F);

	const auto Bar = Place_BagRect(Inventory_Rect(66, 681, 193, 11));

	Frame(Bar, 0x624727);
	Draw_Bar({Bar.x + 1, Bar.y + 1, Bar.w - 2, Bar.h - 2}, fRatio, 0xA3370C);
	Text(format(L"{}/{}", iUsed, m_BagCells.size()), Place_BagRect(Inventory_Rect(65, 671, 195, 30)),
		 10, g_iPanelPaper, TEXT_ALIGN::CENTER);
	Draw_Skin(Inventory_Rect(299, 672, 94, 28), {325, 653, 94, 28});

	// 보유 수량과 재화는 캐릭터의 최신 수신 상태로 채운다.
	for (int i = 0; i < 4; ++i)
	{
		const f32_t x = 14.f + (i % 2) * 196, y = 714.f + (i / 2) * 36;

		Fill(Place_BagRect(Inventory_Rect(x, y, 191, 31)), 0x121711);

		const auto Icon = Inventory_Rect(x + 5, y + 3, 25, 25);

		if (i < 2)
		{
			Sprite(i == 0 ? Shared::PARADOX_BOX : Shared::VENUS_BOX, Place_BagRect(Icon));
		}
		else
		{
			Draw_Skin(Icon, i == 2 ? WINDOW_RECT{43, 729, 28, 26} : WINDOW_RECT{241, 729, 31, 26});
		}

		const uint64_t iAmount = i == 0 ? Bag_Quantity(Shared::PARADOX_BOX) : i == 1 ? Bag_Quantity(Shared::VENUS_BOX)
								 : i == 2 ? State().profile.sera : State().profile.gold;
		const auto* pUnit = i == 0 ? L" 레전더리" : i == 1 ? L" 에픽" : i == 2 ? L" 세라" : L" 골드";

		Text(to_wstring(iAmount) + pUnit, Place_BagRect(Inventory_Rect(x + 28, y, 155, 31)),
			 11, 0xC4A97A, TEXT_ALIGN::RIGHT);
	}
}

void CUIInventory::Draw_EquippedDetail()
{
	const auto& Profile = State().profile;

	// 장착 칸에서 가리킨 물품은 가방 수량에서 뺀 한 개다. 같은 ID의 여분과 구분해 표시한다.
	const auto Pt = Bag_LocalPoint(m_Mouse);

	if (!avatar)
	{
		for (int i = 0; i < static_cast<int>(Shared::EPIC_COUNT); ++i)
		{
			if (g_EquipmentDisplay[i].Contains(Pt) && (State().stats.epicMask & (1u << i)))
			{
				Draw_EpicTooltip(i, m_Mouse);
				return;
			}
		}
	}

	const string* pEquipped = nullptr;

	if (avatar && g_HairSlot.Contains(Pt))
	{
		pEquipped = &Profile.hair;
	}
	else if (!avatar && g_WeaponSlot.Contains(Pt))
	{
		pEquipped = &Profile.weapon;
	}
	else if (!avatar && g_EquipmentSlot.Contains(Pt))
	{
		pEquipped = &Profile.equipped;
	}

	if (pEquipped && !pEquipped->empty())
	{
		const auto& items = Get_BagItems();
		const int iItem = Find_ItemIndex(items, *pEquipped);

		if (iItem >= 0)
		{
			Draw_ItemDetail(items.at(iItem), true);
			return;
		}
	}

	// 선택한 장비의 설명은 창 옆에 고정해 장착 버튼을 가리지 않는다.
	if (!avatar && m_iSelectedEpic >= 0)
	{
		const auto panel = Place_BagRect(g_BagPanel);
		const f32_t x = panel.x >= 340 ? panel.x - 328 - 6 : panel.x + panel.w + 6;

		Draw_EpicTooltip(m_iSelectedEpic, {LONG(x - 18), LONG(panel.y + 42)});
	}
}

// 금액은 상점의 판매가다. 경매장 등록가나 교환을 승인할 수 있는지는 서버가 실제 요청 시 검사한다.
void CUIInventory::Draw_ItemDetail(const json& Item, bool_t bEquipped)
{
	const auto Panel = Place_BagRect(g_BagPanel);
	constexpr f32_t fWidth = 276.f;
	const f32_t x = Panel.x > fWidth + 5.f ? Panel.x - fWidth - 4.f : Panel.x + Panel.w + 4.f;
	const auto& strID = Item.at("id").get_ref<const string&>();
	const auto strReward = Shared::Box_Weapon(strID, State().job);
	const bool_t bBox = !strReward.empty();
	const bool_t bWeapon = Get_Category(Item) == BAG_CATEGORY::WEAPON;
	const auto strOrigin = bWeapon || bBox ? wstring{} : Get_ItemOrigin(strID);
	const f32_t fHeight = bWeapon || bBox ? 225.f : strOrigin.empty() ? 122.f : 145.f;
	const f32_t y = clamp(static_cast<f32_t>(m_Mouse.y), 5.f, 714.f - fHeight);

	Draw_Card({x, y, fWidth, fHeight});

	const auto& Profile = State().profile;

	// 저장 단계는 무기 한 개에만 붙는다. 착용 중인 강화품을 제외한 가방의 여분은 모두 기본품이다.
	const bool_t bSpare = !bEquipped && strID == Profile.weapon;
	const auto iLevel = bSpare ? 0 : Enhancement(Profile, strID);
	const auto iCount = bEquipped ? 1 : Bag_Quantity(strID);
	auto strName = Read_Name(Item);

	if (iLevel > 0)
	{
		strName = L"+" + to_wstring(iLevel) + L" " + strName;
	}

	const auto& strTarget = bBox ? strReward : strID;
	const auto Info = Shared::Weapon_Info(strTarget, iLevel);
	const auto Label = Weapon_Label(Info.eGrade);

	Text(strName, {x + 12, y + 6, 252, 27}, 14, bBox || bWeapon ? Label.iColor : g_iPanelGold);

	wstring strType;
	wstring strAction;

	// 서버는 장착한 개수와 별개로 같은 ID의 스택 전체를 잠근다. 가방에 남은 여분에도 같은 제한을 표시한다.
	const bool_t bLocked = strID == Profile.weapon || strID == Profile.equipped;
	wstring strTrade = bLocked ? L"같은 장비를 장착 중 · 거래 불가" : L"마을에서 개인 교환 및 경매 가능";

	switch (Get_Category(Item))
	{
	case BAG_CATEGORY::WEAPON:
		strType = format(L"{}  ·  장비 Lv.{}", Label.pName, Info.iLevel);
		if (bSpare)
		{
			strAction = format(L"가방에 남은 기본 무기 {}개", iCount);
		}
		else if (iLevel > 0 && iCount > 1)
		{
			strAction = format(L"강화품 1개 · 기본품 {}개", iCount - 1);
		}
		else
		{
			strAction = L"마을에서 우클릭 장착 · 무기고에서 강화";
		}
		break;
	case BAG_CATEGORY::ACCESSORY:
		strType = L"장신구";
		strAction = L"마을에서 우클릭으로 장착";
		break;
	case BAG_CATEGORY::POTION:
		strType = L"소모품";
		strAction = L"우클릭 사용 · 숫자 퀵슬롯에 드래그";
		break;
	case BAG_CATEGORY::HAIR:
		strType = L"머리 아바타";
		strAction = L"마을에서 우클릭으로 장착";
		strTrade = L"세라샵 선물 전용 · 개인 교환 및 경매 불가";
		break;
	case BAG_CATEGORY::MATERIAL:
		strType = L"재료  ·  보유 " + to_wstring(iCount) + L"개";
		strAction = bBox ? L"마을에서 우클릭하여 개봉" : L"베누스 레이드 클리어 보상";
		strTrade = L"장착 및 거래 불가";
		break;
	default:
		return;
	}

	if (bWeapon || bBox)
	{
		// 같은 ID의 여분과 상자에서 나올 새 무기는 강화 보너스를 받지 않는다.
		const auto Power = [&](const string& strWeapon, size_t iStep)
		{
			const int iIndex = Find_ItemIndex(Get_BagItems(), strWeapon);

			if (iIndex < 0)
			{
				return 0;
			}

			const auto& Steps = m_Data.at("enhancement");
			const size_t iApplied = min(iStep, Steps.size());
			const int iBonus = iApplied ? Steps.at(iApplied - 1).at("power").get<int>() : 0;

			return Get_BagItems().at(iIndex).value("power", 0) + iBonus;
		};
		const auto iCurrent = Enhancement(Profile, Profile.weapon);
		const auto Equipped = Shared::Weapon_Info(Profile.weapon, iCurrent);
		const int iPower = Power(strTarget, iLevel);
		const int iDelta = iPower - Power(Profile.weapon, iCurrent);
		const int iFameDelta = Info.iFame - Equipped.iFame;
		const bool_t bJob = bBox || Item.value("job", -1) == State().job;

		Frame({x, y, fWidth, fHeight}, Label.iColor);
		Sprite(strTarget, {x + 13, y + 38, 38, 38});
		Text(bBox ? Get_ItemName(strTarget) : strType, {x + 61, y + 34, 205, 23}, 13, Label.iColor);

		const auto strHint = bBox ? format(L"장비 Lv.{}  ·  확정 지급 1개", Info.iLevel) :
			bEquipped ? L"현재 장착 중" : bSpare ? L"장착한 무기의 여분" : L"장착 무기와 비교";

		Text(strHint, {x + 61, y + 56, 205, 21}, 12, g_iPanelSoft);
		Fill({x + 12, y + 84, 252, 1}, 0x57462E);

		const auto Line = [&](f32_t yOffset, const wchar_t* pTitle, int iValue, int iChange, bool_t bPercent = false)
		{
			const auto strValue = bPercent ? format(L"{:.1f}%", iValue / 10.) : to_wstring(iValue);

			Text(pTitle, {x + 14, y + yOffset, 90, 21}, 13, g_iPanelPaper);
			Text(strValue, {x + 92, y + yOffset, 67, 21}, 13, g_iPanelPaper, TEXT_ALIGN::RIGHT);

			if (bJob && !bEquipped && !bSpare)
			{
				const auto strDelta = bPercent ? format(L"{:+.1f}%p", iChange / 10.) : format(L"{:+}", iChange);

				Text(strDelta, {x + 171, y + yOffset, 90, 21}, 13,
					 iChange > 0 ? g_iPanelMint : iChange < 0 ? 0xFF8078 : g_iPanelSoft, TEXT_ALIGN::RIGHT);
			}
		};

		Line(90, L"무기 공격력", iPower, iDelta);
		Line(112, L"모험가 명성", Info.iFame, iFameDelta);
		Line(134, L"스킬 위력 증가", Info.Skill_Bonus(), Info.Skill_Bonus() - Equipped.Skill_Bonus(), true);
		Fill({x + 12, y + 161, 252, 1}, 0x57462E);
		Text(!bJob ? L"다른 직업의 무기입니다" : bEquipped ? L"마을에서 우클릭 해제 · 무기고에서 강화" : strAction,
			 {x + 12, y + 168, 252, 22}, 12, g_iPanelPaper);
		Text(bBox ? format(L"보유 {}개  ·  개봉 후 가방에서 장착", iCount) : strTrade,
			 {x + 12, y + 192, 252, 22}, 12, g_iPanelSoft);
		return;
	}

	const int iPrice = Item.at("price").get<int>();

	if (iPrice > 0)
	{
		strType += L"  ·  상점가 " + to_wstring(iPrice);
		strType += Item.value("currency", string("gold")) == "sera" ? L" 세라" : L" 골드";
	}
	else
	{
		strType += L"  ·  전리품";
	}

	Text(strType, {x + 12, y + 34, 252, 22}, 13, g_iPanelSoft);
	Text(bEquipped ? L"우클릭 또는 가방으로 끌어 해제" : strAction, {x + 12, y + 59, 252, 24}, 13, g_iPanelPaper);
	Text(strTrade, {x + 12, y + 86, 252, 25}, 12, g_iPanelMint);

	if (!strOrigin.empty())
	{
		Text(strOrigin, {x + 12, y + 112, 252, 22}, 13, g_iPanelSoft);
	}
}

// 서버 소유량은 장착한 사본까지 센다. 같은 ID의 여분만 가방에 표시한다.
uint64_t CUIInventory::Bag_Quantity(const string& id) const
{
	if (id.starts_with("dragon:"))
	{
		const int i = Find_ItemIndex(m_BagItems, id);
		return i >= 0 && !(State().stats.epicMask & (1u << m_BagItems.at(i).at("epic").get<int>()));
	}

	const auto& profile = State().profile;
	auto count = Owned(profile, id);

	if (count && (id == profile.equipped || id == profile.weapon || id == profile.hair))
	{
		--count;
	}

	return count;
}

// DB에서 받은 소유 수량과 별도로 사용자가 정한 칸 순서를 복원한다.
// 신규 전리품은 첫 빈 칸을 차지하고, 동일 아이템을 추가로 주우면 기존 스택을 쓴다.
string CUIInventory::Get_BagOwner() const
{
	if (IGameSession::Is_Local())
	{
		return State().me + "-editor-" + to_string(State().profile.slotIndex);
	}

	const auto* slots = IGameSession::Get().Get_Replication().Get_Slots();

	const string server = slots ? slots->server : "cain";

	return State().me + (server == "cain" ? "" : "-" + server) + "-" + to_string(State().profile.slotIndex);
}

const json& CUIInventory::Get_BagItems() const
{
	return m_BagItems;
}

void CUIInventory::Sync_BagLayout()
{
	bool_t bMigrateLayout = false;
	const string strOwner = Get_BagOwner();

	if (m_strBagOwner != strOwner)
	{
		const auto* slots = IGameSession::Get().Get_Replication().Get_Slots();
		CPotionQuick::Get().Select(State(), slots ? slots->server : "cain");
		m_BagCells.fill("");
		m_iDragCell = -1;
		m_iSelectedEpic = -1;
		m_strSelectedItem.clear();
		m_strPendingItem.clear();
		m_strBagOwner = strOwner;

		const json Saved = Read_Json("Save/Bag-" + strOwner + ".json");

		// 5×3의 (행, 열)을 8×6에서도 같은 (행, 열)에 둔다. 잘못된 길이의 배열은 버린다.
		bMigrateLayout = Saved.is_array() && Saved.size() == 15;

		if (Saved.is_array() && (bMigrateLayout || Saved.size() == m_BagCells.size()))
		{
			for (size_t i = 0; i < Saved.size(); ++i)
			{
				if (Saved[i].is_string())
				{
					const size_t iCell = bMigrateLayout ? (i / 5) * g_iBagColumns + i % 5 : i;

					m_BagCells[iCell] = Saved[i].get<string>();
				}
			}
		}
	}

	const auto& Items = Get_BagItems();
	set<string> Placed;

	for (string& strId : m_BagCells)
	{
		if (Bag_Quantity(strId) == 0 || Find_ItemIndex(Items, strId) < 0 || !Placed.insert(strId).second)
		{
			strId.clear();
		}
	}

	for (const auto& Item : Items)
	{
		const string strId = Item.at("id");

		if (Bag_Quantity(strId) > 0 && !Placed.contains(strId))
		{
			const auto Empty = find(m_BagCells.begin(), m_BagCells.end(), "");

			if (Empty != m_BagCells.end())
			{
				*Empty = strId;
			}
		}
	}

	if (bMigrateLayout && !Save_BagLayout())
	{
		Show_Notice(L"기존 칸을 불러왔습니다. 가방 배치 파일에 저장할 수 없습니다.");
	}

	if (!m_strPendingItem.empty())
	{
		const auto& Profile = State().profile;
		const auto It = find(m_BagCells.begin(), m_BagCells.end(), m_strPendingItem);
		if (It != m_BagCells.end() && m_strPendingItem != Profile.weapon &&
			m_strPendingItem != Profile.equipped && m_strPendingItem != Profile.hair)
		{
			if (m_BagCells[m_iPendingCell].empty())
			{
				swap(*It, m_BagCells[m_iPendingCell]);
			}
			if (!Save_BagLayout())
			{
				Show_Notice(L"가방 배치를 저장하지 못했습니다.");
			}
			m_strPendingItem.clear();
		}
		else if (GetTickCount64() >= m_iPendingUntil)
		{
			m_strPendingItem.clear();
		}
	}

	if (m_iDragCell != g_iEquipmentDrag && Bag_Quantity(m_strSelectedItem) == 0)
	{
		m_strSelectedItem.clear();
	}
}

bool_t CUIInventory::Save_BagLayout()
{
	const string strPath = "Save/Bag-" + m_strBagOwner + ".json";
	const string strTemp = strPath + "." + to_string(GetCurrentProcessId()) + ".tmp";
	error_code error;
	filesystem::create_directories("Save", error);

	if (error)
	{
		return false;
	}

	ofstream Output(strTemp, ios::binary | ios::trunc);
	Output << json(m_BagCells).dump(2);
	Output.close();

	if (Output && MoveFileExA(strTemp.c_str(), strPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		return true;
	}

	DeleteFileA(strTemp.c_str());

	return false;
}

WINDOW_RECT CUIInventory::Place_BagRect(WINDOW_RECT rect) const
{
	rect.x += static_cast<f32_t>(m_BagOffset.x);
	rect.y += static_cast<f32_t>(m_BagOffset.y);

	return rect;
}

POINT CUIInventory::Bag_LocalPoint(POINT pt) const
{
	return {pt.x - m_BagOffset.x, pt.y - m_BagOffset.y};
}

string CUIInventory::Equipped_At(POINT Local) const
{
	const auto& Profile = State().profile;
	if (avatar)
	{
		return g_HairSlot.Contains(Local) && Profile.hair != "default" ? Profile.hair : string{};
	}
	if (g_WeaponSlot.Contains(Local))
	{
		return Profile.weapon;
	}
	if (g_EquipmentSlot.Contains(Local))
	{
		return Profile.equipped;
	}
	for (int i = 0; i < static_cast<int>(Shared::EPIC_COUNT); ++i)
	{
		if (g_EquipmentDisplay[i].Contains(Local) && (State().stats.epicMask & (1u << i)))
		{
			return "dragon:" + to_string(i);
		}
	}
	return {};
}

bool_t CUIInventory::Request_Unequip(const string& strItem, int iTo)
{
	const auto& Profile = State().profile;
	const bool_t bSent = strItem == Profile.weapon ? Unequip_Weapon() :
						 strItem == Profile.equipped ? Request_Equipment(Shared::UNEQUIP_ACCESSORY + strItem) :
						 strItem == Profile.hair ? Request_Equipment(Shared::UNEQUIP_HAIR + strItem) :
						 strItem.starts_with("dragon:") && !Bag_Quantity(strItem) && Request_Equipment(strItem);
	if (bSent)
	{
		m_iSelectedEpic = -1;
		m_eCategory = BAG_CATEGORY::ALL;
		m_eSource = BAG_SOURCE::ALL;
		if (iTo >= 0)
		{
			m_strPendingItem = strItem;
			m_iPendingCell = iTo;
			m_iPendingUntil = GetTickCount64() + 5000;
		}
	}
	return bSent;
}

void CUIInventory::Set_QuickSlot(int iSlot)
{
	if (!CPotionQuick::Get().Assign(iSlot))
	{
		Show_Notice(L"퀵슬롯 등록을 저장하지 못했습니다.");
	}
}

bool_t CUIInventory::Begin_BagDrag(POINT pt)
{
	m_iDragCell = -1;
	m_bDraggingBag = false;

	const POINT local = Bag_LocalPoint(pt);

	if (g_BagTitle.Contains(local) && !g_BagClose.Contains(local))
	{
		m_bDraggingBag = true;
		m_BagGrab = local;
		return true;
	}

	Sync_BagLayout();

	m_DragStart = pt;
	if (const auto Equipped = Equipped_At(local); !Equipped.empty())
	{
		m_strSelectedItem = Equipped;
		m_iDragCell = g_iEquipmentDrag;
		return true;
	}

	const int iQuick = Find_QuickCell(pt);
	if (!g_BagPanel.Contains(local) && iQuick >= 0 && iQuick == CPotionQuick::Get().Get_Slot() && Bag_Quantity("potion"))
	{
		m_iDragCell = g_iQuickDrag;
		m_strSelectedItem = "potion";
		return true;
	}

	const int cell = Find_Cell(local);

	if (cell < 0)
	{
		return false;
	}

	const auto& items = Get_BagItems();
	const string& id = m_BagCells[cell];
	const int item = Find_ItemIndex(items, id);

	if (item < 0 || Bag_Quantity(id) == 0 || !Show_InTab(items.at(item)))
	{
		return false;
	}

	m_iDragCell = cell;
	m_iSelectedEpic = -1;
	m_strSelectedItem = id;

	return true;
}

// 캡처된 포인터와 헤더를 잡았을 때의 로컬 좌표 차이가 창의 이동량이다. 닫기 단추도 창 안에 유지한다.
void CUIInventory::Update_BagDrag(POINT pt)
{
	if (m_bDraggingBag)
	{
		m_BagOffset.x = clamp<LONG>(pt.x - m_BagGrab.x, static_cast<LONG>(-g_BagPanel.x),
									static_cast<LONG>(1280.f - g_BagPanel.x - g_BagPanel.w - 45.f));
		m_BagOffset.y = clamp<LONG>(pt.y - m_BagGrab.y, static_cast<LONG>(-g_BagPanel.y),
									static_cast<LONG>(720.f - g_BagPanel.y - g_BagPanel.h));
	}
}

bool_t CUIInventory::Try_BagRightClick(POINT pt)
{
	const POINT local = Bag_LocalPoint(pt);

	if (!g_BagPanel.Contains(local))
	{
		const int iSlot = Find_QuickCell(pt);
		if (iSlot >= 0 && iSlot == CPotionQuick::Get().Get_Slot())
		{
			Set_QuickSlot(-1);
			return true;
		}
		return false;
	}

	if (const auto Equipped = Equipped_At(local); !Equipped.empty())
	{
		Request_Unequip(Equipped, -1);
		return true;
	}

	Sync_BagLayout();

	const int cell = Find_Cell(local);

	if (cell >= 0)
	{
		const string& id = m_BagCells[cell];
		const auto& items = Get_BagItems();
		const int item = Find_ItemIndex(items, id);

		if (item >= 0 && Bag_Quantity(id) > 0 && Show_InTab(items.at(item)))
		{
			m_iSelectedEpic = -1;
			m_strSelectedItem = id;

			const auto Category = Get_Category(items.at(item));

			if (items.at(item).contains("epic"))
			{
				Request_Equipment(id);
			}
			else if (Category == BAG_CATEGORY::POTION)
			{
				Use_Potion();
			}
			else if (id == Shared::PARADOX_BOX || id == Shared::VENUS_BOX)
			{
				if (State().phase != "town" || State().trial)
				{
					Show_Notice(L"마을에서 상자를 개봉할 수 있습니다.");
				}
				else if (Pending_Buy() || !Orders().Buy(id))
				{
					Show_Notice(L"진행 중인 주문을 확인해 주세요.");
				}
			}
			else if (Category == BAG_CATEGORY::MATERIAL)
			{
				Show_Notice(L"레이드 재료는 장착할 수 없습니다.");
			}
			else
			{
				Command(WINDOW_ACTION::EQUIP, item);
			}
		}
	}

	return true;
}

// 놓는 순간의 서버 스택을 다시 읽는다. 가방 안에서는 표시 순서만 바꾸며,
// 장착 칸에서는 마을의 서버에 명령을 보낸 뒤 다음 스냅샷을 기다린다.
bool_t CUIInventory::End_BagDrag(POINT Pt)
{
	if (m_bDraggingBag)
	{
		Update_BagDrag(Pt);
		m_bDraggingBag = false;
		return true;
	}

	const POINT local = Bag_LocalPoint(Pt);

	if (m_iDragCell < 0)
	{
		return false;
	}

	const int iFrom = m_iDragCell;

	m_iDragCell = -1;

	if (m_strSelectedItem.empty())
	{
		return true;
	}

	const bool_t bDragged = abs(Pt.x - m_DragStart.x) + abs(Pt.y - m_DragStart.y) >= 6;
	const int iTo = Find_Cell(local);

	if (iFrom == g_iEquipmentDrag)
	{
		if (Equipped_At(Bag_LocalPoint(m_DragStart)) != m_strSelectedItem)
		{
			return true;
		}
		if (!bDragged)
		{
			// 짧은 클릭은 기존 부위별 상세 보기로 전달한다.
			return false;
		}
		if (iTo >= 0)
		{
			const auto& strTarget = m_BagCells[iTo];
			if (strTarget.empty() || strTarget == m_strSelectedItem)
			{
				Request_Unequip(m_strSelectedItem, iTo);
			}
			else
			{
				Show_Notice(L"가방의 빈 칸에 놓으세요.");
			}
		}
		return true;
	}
	if (!bDragged || !Bag_Quantity(m_strSelectedItem))
	{
		return true;
	}
	if (iFrom == g_iQuickDrag)
	{
		const int iQuick = Find_QuickCell(Pt);
		if (iTo >= 0)
		{
			Set_QuickSlot(-1);
		}
		else if (iQuick >= 0 && !g_BagPanel.Contains(local))
		{
			Set_QuickSlot(iQuick);
		}
		return true;
	}
	if (m_BagCells[iFrom] != m_strSelectedItem)
	{
		return true;
	}

	const auto& Items = Get_BagItems();
	const int selectedIndex = Find_ItemIndex(Items, m_strSelectedItem);

	if (selectedIndex < 0)
	{
		return true;
	}

	const auto Category = Get_Category(Items.at(selectedIndex));

	// 포션 칸은 고정 HUD 좌표, 가방 안의 칸은 창 기준 좌표를 쓴다.
	if (Category == BAG_CATEGORY::POTION)
	{
		const int iQuick = Find_QuickCell(Pt);
		if (iQuick >= 0 && !g_BagPanel.Contains(local))
		{
			Set_QuickSlot(iQuick);
			return true;
		}
	}

	const int iEpic = Items.at(selectedIndex).value("epic", -1);
	if (iEpic >= 0 && g_EquipmentDisplay[iEpic].Contains(local))
	{
		Request_Equipment(m_strSelectedItem);
		return true;
	}
	const bool_t targetMatches = (avatar && Category == BAG_CATEGORY::HAIR && g_HairSlot.Contains(local)) ||
							   (!avatar && Category == BAG_CATEGORY::WEAPON && g_WeaponSlot.Contains(local)) ||
							   (!avatar && iEpic < 0 && Category == BAG_CATEGORY::ACCESSORY && g_EquipmentSlot.Contains(local));

	if (targetMatches)
	{
		Command(WINDOW_ACTION::EQUIP, selectedIndex);
		return true;
	}

	for (const WINDOW_RECT& Display : g_EquipmentDisplay)
	{
		if (!avatar && Display.Contains(local))
		{
			Show_Notice(L"아이템과 맞는 장착 칸에 놓으세요.");
			return true;
		}
	}

	if (iTo < 0 || iTo == iFrom)
	{
		return true;
	}

	const int iExisting = Find_ItemIndex(Items, m_BagCells[iTo]);

	if (iExisting >= 0 && !Show_InTab(Items.at(iExisting)))
	{
		Show_Notice(L"다른 분류의 물품이 있는 칸입니다. 빈 칸에 놓으세요.");
		return true;
	}

	swap(m_BagCells[iFrom], m_BagCells[iTo]);

	if (!Save_BagLayout())
	{
		swap(m_BagCells[iFrom], m_BagCells[iTo]);
		Show_Notice(L"가방 배치를 저장하지 못했습니다. 이전 칸을 유지합니다.");
	}

	return true;
}

NS_END
