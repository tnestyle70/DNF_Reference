#include "UIShop.h"
#include "CharacterStats.h"

NS_BEGIN(Client)

static constexpr uint32_t g_iPanelInk = 0x101825;
static constexpr uint32_t g_iPanelPaper = 0xF2EFE4;
static constexpr uint32_t g_iPanelSoft = 0xACBDC8;
static constexpr uint32_t g_iPanelGold = 0xFFD287;
static constexpr uint32_t g_iPanelMint = 0x86DBC5;
static wstring Read_Name(const json& Row)
{
	return CSpriteAsset::To_Wide(Row.at("name").get<string>());
}

static wstring Number(const json& Row, const char* pKey)
{
	return to_wstring(Row.at(pKey).get<int>());
}

static const array<string, 8> g_HairIds{"pony_a",  "pony_b",  "pony_c",  "pony_d",
										"layer_a", "layer_b", "layer_c", "layer_d"};

static WINDOW_RECT Npc_PanelRect(f32_t x, f32_t y, f32_t width, f32_t height)
{
	return {494.f + x, 160.f + y, width, height};
}

static wstring Shop_Amount(uint64_t iValue)
{
	auto strValue = to_wstring(iValue);
	for (int i = static_cast<int>(strValue.size()) - 3; i > 0; i -= 3)
	{
		strValue.insert(i, L",");
	}

	return strValue;
}

bool_t CUIShop::Dim_Field() const
{
	return false;
}

void CUIShop::Draw_Content()
{
	if (m_bShopTyping)
	{
		m_ShopInput = CUIInputRouter::Get().Get_Text();
	}

	const bool_t shop = tab >= 0;

	if (shop && tab == 3)
	{
		Render_AvatarShop();
		return;
	}

	const auto& items = m_Data.at("items");
	const auto& profile = State().profile;
	const char* shopId = tab == 0 ? "optics" : tab == 1 ? "machine" : "arms";
	const char* category = m_iShopPage == 0 ? "accessory" : "weapon";
	const wchar_t* title = shop ? (tab == 0 ? L"모에" : tab == 1 ? L"엘리브" : L"르이르") : L"무기고";

	Sprite(shop ? "shop/npc-shop" : "shop/npc-equipment", Npc_PanelRect(0, 0, 291, 380));

	const WINDOW_RECT close = Npc_PanelRect(268, 5, 15, 15);

	Sprite("shop/npc-close", close);
	m_Buttons.push_back({close, WINDOW_ACTION::CLOSE_PANEL, 0});
	Text(title, Npc_PanelRect(106, 23, 141, 20), 14, g_iPanelGold);

	if (!shop)
	{
		Draw_ArmoryTabs();

		if (m_iShopPage == 2)
		{
			Draw_EpicSet();
			return;
		}
	}

	// 7열×6행의 슬롯 선은 IMG에 들어 있다. 선택한 상품 ID로 상세 칸과 구매 대상을 함께 정한다.
	vector<int> displayed;

	for (int i = 0; i < static_cast<int>(items.size()); ++i)
	{
		const auto& item = items.at(i);
		const string kind = item.value("kind", string("accessory"));

		// 슬롯 번호가 아니라 서버와 공유한 직업 번호로 거른다. 다른 직업 장비는 구매와 강화 대상이 아니다.
		if (kind == "weapon" && item.at("job").get<int>() != State().job)
		{
			continue;
		}

		if ((shop && item.value("shop", string{}) != shopId) || (!shop && kind != category))
		{
			continue;
		}

		if (tab == 2 && ((m_eNpcCategory == NPC_CATEGORY::WEAPON && kind != "weapon") ||
						 (m_eNpcCategory == NPC_CATEGORY::POTION && kind != "potion")))
		{
			continue;
		}

		const int cell = static_cast<int>(displayed.size());

		if (cell >= 42)
		{
			break;
		}

		displayed.push_back(i);

		const WINDOW_RECT rect = Npc_PanelRect(25.f + (cell % 7) * 32, 134.f + (cell / 7) * 32, 30, 30);
		const string id = item.at("id");

		// 장신구도 장착 버튼까지 이동하다 이웃 칸을 스칠 수 있다. 모든 대상을 클릭으로 고정한다.
		m_Buttons.push_back({rect, WINDOW_ACTION::SELECT_WEAPON, i});
		Sprite(id, {rect.x + 1, rect.y + 1, 28, 28}, shop || Owned(profile, id) > 0 ? 1.f : .4f);

		const auto copies = Owned(profile, id);

		if (copies > 1)
		{
			Text(to_wstring(copies), {rect.x + 3, rect.y + 15, 24, 14}, 10, g_iPanelPaper, Engine::TEXT_ALIGN::RIGHT);
		}
	}

	if (displayed.empty())
	{
		return;
	}

	int selected = displayed.front(), slot = 0;

	for (int i = 0; i < static_cast<int>(displayed.size()); ++i)
	{
		if (items.at(displayed[i]).at("id") == m_strSelectedItem)
		{
			selected = displayed[i];
			slot = i;
			break;
		}
	}

	const auto& item = items.at(selected);
	const string id = item.at("id");
	const string kind = item.value("kind", string("accessory"));

	Frame(Npc_PanelRect(25.f + (slot % 7) * 32, 134.f + (slot / 7) * 32, 30, 30), g_iPanelGold, 1);
	Sprite(id, Npc_PanelRect(37, 36, 52, 52));
	Text(Read_Name(item), Npc_PanelRect(106, 43, 147, 31), 12, g_iPanelPaper);

	const wstring detail = shop ? Number(item, "price") + L" 골드" : L"보유 " + to_wstring(Owned(profile, id)) + L"개";

	Text(detail, Npc_PanelRect(106, 75, 146, 22), 13, g_iPanelGold);

	const bool_t equipped = id == State().profile.equipped || id == State().profile.weapon;
	const bool_t available =
		Can_Order() && (shop ? profile.gold >= item.at("price").get<uint64_t>() : Owned(profile, id) > 0 && !equipped);

	if (shop)
	{
		Draw_NpcItem(item);
	}
	else if (kind == "weapon")
	{
		Draw_Enhancement(selected);
	}

	const WINDOW_RECT action = shop ? Npc_PanelRect(97, 333, 38, 18) : Npc_PanelRect(168, 332, 50, 21);
	const bool_t hover = available && action.Contains(m_Mouse);

	Sprite(hover ? "shop/npc-button-hover" : "shop/npc-button", action, available ? 1.f : .5f);
	Text(shop ? L"구입" : equipped ? L"장착 중" : L"장착", action, 11, g_iPanelInk, Engine::TEXT_ALIGN::CENTER);

	if (available)
	{
		m_Buttons.push_back({action, shop ? WINDOW_ACTION::BUY : WINDOW_ACTION::EQUIP, selected});
	}

	if (shop)
	{
		const WINDOW_RECT cancel = Npc_PanelRect(139, 333, 38, 18);

		Sprite(cancel.Contains(m_Mouse) ? "shop/npc-button-hover" : "shop/npc-button", cancel);
		Text(L"닫기", cancel, 11, g_iPanelInk, Engine::TEXT_ALIGN::CENTER);
		m_Buttons.push_back({cancel, WINDOW_ACTION::CLOSE_PANEL, 0});
	}

	Text(L"보유 골드   " + to_wstring(State().profile.gold), Npc_PanelRect(47, 354, 197, 20), 12, g_iPanelGold,
		 Engine::TEXT_ALIGN::CENTER);
}

void CUIShop::Command(WINDOW_ACTION action, int i)
{
	switch (action)
	{
	case WINDOW_ACTION::NPC_CATEGORY:
		if (tab == 2 && i >= 0 && i <= static_cast<int>(NPC_CATEGORY::POTION))
		{
			m_eNpcCategory = static_cast<NPC_CATEGORY>(i);
			m_strSelectedItem.clear();
		}
		break;
	case WINDOW_ACTION::BUY:
		if (tab == 3)
		{
			Confirm_HairOrder(action, i);
		}
		else
		{
			CUIWindow::Command(action, i);
		}
		break;
	case WINDOW_ACTION::HAIR_BUY_OPEN:
		Open_HairOrder(HAIR_ORDER::BUY, i);
		break;
	case WINDOW_ACTION::GIFT_OPEN:
		Open_HairOrder(HAIR_ORDER::GIFT, i);
		break;
	case WINDOW_ACTION::GIFT_TARGET:
		if (m_eHairOrder == HAIR_ORDER::GIFT && i >= 0 && static_cast<size_t>(i) < State().players.size())
		{
			const auto& Player = State().players.at(i);

			if (Is_GiftTarget(Player))
			{
				m_strGiftTarget = *Player.name;
			}
		}
		break;
	case WINDOW_ACTION::GIFT_SEND:
		Confirm_HairOrder(action, i);
		break;
	case WINDOW_ACTION::HAIR_BUY_BACK:
	case WINDOW_ACTION::GIFT_BACK:
		Close_HairOrder();
		break;
	case WINDOW_ACTION::SELECT_WEAPON:
		m_strSelectedItem = m_Data.at("items").at(i).at("id").get<string>();
		break;
	case WINDOW_ACTION::SELECT_EPIC:
		if (tab == -1 && m_iShopPage == 2 && i >= 0 && i < static_cast<int>(Shared::EPIC_COUNT))
		{
			m_iSelectedEpic = i;
		}
		break;
	case WINDOW_ACTION::TOGGLE_EPIC:
		if (tab == -1 && m_iShopPage == 2 && i == m_iSelectedEpic)
		{
			Toggle_Epic(i);
		}
		break;
	case WINDOW_ACTION::HAIR_PREVIEW:
		m_iHairPreview = clamp(i, 0, static_cast<int>(g_HairIds.size()) - 1);
		break;
	case WINDOW_ACTION::SHOP_PAGE:
		if (tab == -1)
		{
			m_iShopPage = clamp(i, 0, 2);
		}
		break;
	case WINDOW_ACTION::SHOP_CART:
		m_bShopCart = !m_bShopCart;
		break;
	case WINDOW_ACTION::SHOP_SORT:
		m_bShopSort = !m_bShopSort;
		break;
	case WINDOW_ACTION::SHOP_ADD_CART:
		Toggle_ShopCartItem(i);
		break;
	case WINDOW_ACTION::SHOP_SEARCH:
		if (i == 0)
		{
			m_bShopTyping = true;
			CUIInputRouter::Get().Edit_Text(m_ShopInput);
		}
		else
		{
			if (m_bShopTyping)
			{
				m_ShopInput = CUIInputRouter::Get().Get_Text();
			}

			if (i == 2)
			{
				m_ShopInput.clear();
			}

			Apply_ShopSearch();
			CUIInputRouter::Get().Enable_Text(false);
		}
		break;
	default:
		CUIWindow::Command(action, i);
		break;
	}
}

bool_t CUIShop::Key(int key)
{
	if (m_eHairOrder != HAIR_ORDER::NONE)
	{
		if (key == VK_ESCAPE)
		{
			Close_HairOrder();
		}

		return true;
	}

	if (!m_bShopTyping)
	{
		return CUIWindow::Key(key);
	}

	if (key == VK_ESCAPE || key == VK_RETURN)
	{
		m_ShopInput = CUIInputRouter::Get().Get_Text();

		if (key == VK_RETURN)
		{
			Apply_ShopSearch();
		}

		m_bShopTyping = false;
		CUIInputRouter::Get().Enable_Text(false);
	}

	return true;
}

// 주문을 저장한 뒤 영수증이 오기 전에는 두 번째 주문을 받지 않는다.
// 개인 교환이 열린 동안에는 서버가 양쪽 잔고와 물품을 확인하므로 상점 주문도 보류한다.
bool_t CUIShop::Can_Order() const
{
	const auto& Trade = IGameSession::Get().Get_Replication().Get_Trade();

	return State().phase == "town" && !State().trial && !Pending_Buy() &&
		   (!Trade || Trade->state != Shared::TRADE_STATE::OPEN);
}

// 무기와 포션을 함께 파는 르이르에게만 분류 버튼을 둔다. 다른 상점은 실제 판매 품목을 그대로 보여 준다.
void CUIShop::Draw_NpcItem(const json& Item)
{
	const auto& Id = Item.at("id").get_ref<const string&>();
	const auto& Profile = State().profile;
	const auto iPrice = Item.at("price").get<uint64_t>();
	const auto iOwned = Owned(Profile, Id);
	const bool_t bEquipped = Id == Profile.equipped || Id == Profile.weapon;

	Draw_Card({798, 160, 282, tab == 2 ? 207.f : 158.f});

	const WINDOW_RECT Row{815, 177, 248, 57};

	Sprite(Row.Contains(m_Mouse) ? "market/shop-hover" : "market/shop-row", Row);
	Sprite(Id, {819, 181, 28, 28});
	Text(Read_Name(Item), {855, 180, 201, 24}, 13, g_iPanelPaper);
	Text(format(L"{} 골드   ·   보유 {}개", iPrice, iOwned), {855, 205, 201, 22}, 13, g_iPanelGold);
	Text(bEquipped ? L"같은 장비를 장착 중 · 거래 불가" : L"미장착 물품은 개인 교환 및 경매 가능", {815, 244, 248, 24},
		 13, g_iPanelSoft);

	if (Profile.gold < iPrice)
	{
		Text(format(L"{} 골드 부족", iPrice - Profile.gold), {815, 271, 248, 24}, 14, 0xFF8770);
	}
	else
	{
		Text(format(L"구매 후 {} 골드", Profile.gold - iPrice), {815, 271, 248, 24}, 14, g_iPanelMint);
	}

	if (tab == 2)
	{
		const wchar_t* Names[] = {L"전체", L"무기", L"포션"};

		for (int i = 0; i < 3; ++i)
		{
			const WINDOW_RECT Rect{815.f + 84 * i, 310, 80, 35};
			const bool_t bActive = i == static_cast<int>(m_eNpcCategory);

			Draw_Button(Rect, Names[i], WINDOW_ACTION::NPC_CATEGORY, i, bActive, true, "shop/button-skin");

			if (bActive)
			{
				Frame(Rect, g_iPanelGold);
			}
		}
	}
}

// 무기고 바탕의 네 개 버튼 홈을 가리고, 세 가지 분류와 장착·닫기를 한 줄에 배치한다.
void CUIShop::Draw_ArmoryTabs()
{
	Fill(Npc_PanelRect(21, 329, 245, 26), 0x141311);

	const wchar_t* names[]{L"장신구", L"무기", L"세트"};

	for (int i = 0; i < 3; ++i)
	{
		const WINDOW_RECT rect = Npc_PanelRect(24.f + i * 47, 332, 45, 21);
		const bool_t selected = i == m_iShopPage;

		Sprite(selected ? "invtabon" : "invtab", rect);
		Text(names[i], rect, 12, selected || rect.Contains(m_Mouse) ? g_iPanelGold : g_iPanelPaper,
			 Engine::TEXT_ALIGN::CENTER);

		if (selected)
		{
			Fill({rect.x + 2, rect.y + rect.h - 2, rect.w - 4, 2}, g_iPanelGold);
		}

		m_Buttons.push_back({rect, WINDOW_ACTION::SHOP_PAGE, i});
	}

	const WINDOW_RECT cancel = Npc_PanelRect(221, 332, 43, 21);

	Sprite(cancel.Contains(m_Mouse) ? "shop/npc-button-hover" : "shop/npc-button", cancel);
	Text(L"닫기", cancel, 11, g_iPanelInk, Engine::TEXT_ALIGN::CENTER);
	m_Buttons.push_back({cancel, WINDOW_ACTION::CLOSE_PANEL, 0});
}

void CUIShop::Draw_EpicSet()
{
	const auto& stats = State().stats;
	const int count = popcount(static_cast<uint16_t>(stats.epicMask & Shared::ALL_EPICS));
	constexpr auto center = Engine::TEXT_ALIGN::CENTER;

	Text(L"용투장의 난 세트", Npc_PanelRect(106, 46, 147, 25), 15, 0xFFBD23);
	Text(format(L"세트 포인트  {}", stats[Shared::STAT::SET_POINTS]), Npc_PanelRect(106, 73, 147, 25), 13, 0xB4E930);
	Fill(Npc_PanelRect(25, 24, 76, 77), 0x121017, .97f);
	Frame(Npc_PanelRect(25, 24, 76, 77), 0x856643);
	Text(L"장착", Npc_PanelRect(25, 28, 76, 24), 13, g_iPanelSoft, center);
	Text(format(L"{} / {}", count, Shared::EPIC_COUNT), Npc_PanelRect(25, 50, 76, 30), 18, g_iPanelPaper, center);
	Draw_Bar(Npc_PanelRect(34, 86, 58, 5), f32_t(count) / f32_t(Shared::EPIC_COUNT), 0xFFB820);
	Text(format(L"기본 지급 장비 {}부위", Shared::EPIC_COUNT), Npc_PanelRect(23, 103, 240, 24), 12,
		 g_iPanelSoft, center);

	// 5개 방어구와 6개 장신구·특수 장비를 두 묶음으로 배치한다. 빈 칸에는 클릭 영역이 없다.
	Fill(Npc_PanelRect(23, 131, 240, 195), 0x08090B);
	constexpr int order[3][4] = {{0, 1, 5, 6}, {2, 3, 7, 8}, {4, -1, 9, 10}};
	int hover = -1;

	for (int row = 0; row < 3; ++row)
	{
		for (int col = 0; col < 4; ++col)
		{
			const int index = order[row][col];

			if (index < 0)
			{
				continue;
			}

			const auto rect = Npc_PanelRect(34.f + col * 59, 135.f + row * 64, 41, 41);

			Draw_EpicSlot(rect, index, m_iSelectedEpic == index, true);

			const WINDOW_RECT hit{rect.x - 7, rect.y, 55, 60};
			const bool_t active = hit.Contains(m_Mouse);

			if (active)
			{
				hover = index;
			}

			Text(Shared::Epic_Items()[index].slot, {hit.x, rect.y + 41, hit.w, 19}, 11,
				 active || index == m_iSelectedEpic ? g_iPanelGold : g_iPanelSoft, center);
			m_Buttons.push_back({hit, WINDOW_ACTION::SELECT_EPIC, index});
		}
	}

	// 오른쪽은 마우스가 가리킨 장비를 먼저 보여 준다. 장착 버튼은 클릭으로 고정한 부위에만 적용한다.
	const bool_t selected = m_iSelectedEpic >= 0;
	const bool_t equipped = selected && (stats.epicMask & (1u << m_iSelectedEpic)) != 0;
	const bool_t available = selected && State().phase == "town" && !State().trial;
	const auto toggle = Npc_PanelRect(168, 332, 50, 21);

	Sprite(available && toggle.Contains(m_Mouse) ? "shop/npc-button-hover" : "shop/npc-button", toggle,
		   available ? 1.f : .5f);
	Text(equipped ? L"해제" : L"장착", toggle, 11, g_iPanelInk, center);

	if (available)
	{
		m_Buttons.push_back({toggle, WINDOW_ACTION::TOGGLE_EPIC, m_iSelectedEpic});
	}

	const auto hint = !selected  ? wstring(L"장비를 클릭해 선택하세요")
					  : !available ? wstring(L"장비는 마을에서 변경할 수 있습니다")
								   : format(L"선택  ·  {}  ({})", Shared::Epic_Items()[m_iSelectedEpic].slot,
											equipped ? L"장착 중" : L"미장착");

	Text(hint, Npc_PanelRect(30, 354, 228, 20), 12, g_iPanelGold, center);

	if (hover >= 0 || selected)
	{
		Draw_EpicTooltip(hover >= 0 ? hover : m_iSelectedEpic, {780, 160});
	}
}

// 무기고 오른쪽에 현재 공격력과 다음 단계의 조건을 함께 표시한다.
// 비용과 확률은 게시본의 안내값이다. 실제 시도는 서버가 DB를 다시 읽고 결정한다.
void CUIShop::Draw_Enhancement(int iItem)
{
	const auto& Item = m_Data.at("items").at(iItem);
	const auto& ID = Item.at("id").get_ref<const string&>();
	const auto& Profile = State().profile;
	const auto& Steps = m_Data.at("enhancement");
	const size_t iLevel = Enhancement(Profile, ID);
	const auto iOwned = Owned(Profile, ID);
	const bool_t bOwned = iOwned != 0;
	const int iBase = Item.at("power").get<int>();

	// 게시본 상한을 낮춰도 저장 단계는 유지한다. 서버 Get_EquipmentPower가 적용하는 마지막 단계까지만 더한다.
	const size_t iApplied = min(iLevel, Steps.size());
	const int iBonus = iApplied > 0 ? Steps.at(iApplied - 1).at("power").get<int>() : 0;

	Draw_Card({798, 160, 288, 376});
	Text(L"무기 강화", {816, 174, 249, 24}, 18, g_iPanelGold);

	if (const auto strOrigin = Get_ItemOrigin(ID); !strOrigin.empty())
	{
		Text(strOrigin, {898, 174, 169, 24}, 12, g_iPanelSoft, Engine::TEXT_ALIGN::RIGHT);
	}

	Sprite(ID, {816, 211, 44, 44}, bOwned ? 1.f : .5f);
	Text(format(L"+{}  {}", iLevel, Read_Name(Item)), {869, 207, 205, 45}, 14, g_iPanelPaper);
	Text(format(L"무기 공격력  {}  (기본 {} + 강화 {})", iBase + iBonus, iBase, iBonus), {816, 264, 253, 23}, 14,
		 g_iPanelPaper);
	wstring Source = Item.at("shop") == "arms" ? L"르이르 무기 상점  ·  " + Number(Item, "price") + L" 골드"
											 : L"레이드 전리품";

	if (ID == Shared::Box_Weapon(Shared::PARADOX_BOX, State().job))
	{
		Source = L"역설의 미궁 · 레전더리 무기 상자";
	}
	else if (ID == Shared::Box_Weapon(Shared::VENUS_BOX, State().job))
	{
		Source = L"베누스 3관문 · 에픽 무기 상자";
	}
	else if (ID == Shared::Starter_Weapon(State().job))
	{
		Source = L"캐릭터 생성 시 기본 장착";
	}

	Text(Source, {816, 447, 254, 22}, 13, g_iPanelGold);

	const auto Info = Shared::Weapon_Info(ID, static_cast<int32_t>(iLevel));

	Text(format(L"장비 Lv.{}  ·  명성 +{}", Info.iLevel, Info.iFame), {816, 471, 254, 22}, 13, g_iPanelPaper);

	if (!bOwned)
	{
		Text(L"미보유 · 획득 후 강화 가능", {816, 302, 250, 24}, 15, g_iPanelSoft);
		return;
	}

	const auto Copies = iLevel > 0 ? format(L"강화품 1개 · 기본품 {}개", iOwned - 1)
								  : format(L"기본품 {}개 · 1개만 강화", iOwned);

	Text(Copies, {816, 349, 254, 23}, 13, g_iPanelSoft);

	if (iLevel >= Steps.size())
	{
		Text(iLevel > iApplied ? format(L"현재 적용 상한 +{} · 저장 단계 유지", iApplied) : L"최대 강화 단계입니다.",
			 {816, 302, 250, 24}, 14, g_iPanelMint);
		return;
	}

	const auto& Step = Steps.at(iLevel);
	const int iCost = Step.at("cost").get<int>();
	const f64_t fChance = Step.at("chance").get<int>() / 100.;
	const int iPower = iBase + Step.at("power").get<int>();

	Text(format(L"+{} 성공 시 공격력 {}   ·   {:.2f}%", iLevel + 1, iPower, fChance), {816, 296, 254, 24}, 14,
		 g_iPanelMint);
	Text(L"실패해도 단계 유지 · 골드 소모", {816, 326, 254, 23}, 13, g_iPanelSoft);

	const bool_t bReady = Can_Order() && Profile.gold >= iCost;

	Draw_Button({816, 391, 252, 40}, format(L"+{} 강화   ·   {} 골드", iLevel + 1, iCost), WINDOW_ACTION::ENHANCE,
				iItem, false, bReady);
}

// 피팅룸 번호와 구매 카탈로그 인덱스는 서로 다르다. 검색·정렬·장바구니에서도 같은 아이템 ID를 찾는다.
int CUIShop::Find_HairItem(int iPreview) const
{
	if (iPreview < 0 || iPreview >= static_cast<int>(g_HairIds.size()))
	{
		return -1;
	}

	const auto& Items = m_Data.at("items");

	for (int i = 0; i < static_cast<int>(Items.size()); ++i)
	{
		const auto& Item = Items.at(i);

		if (Item.at("id") == g_HairIds[iPreview] && Item.value("kind", "") == "hair" &&
			Item.value("currency", "") == "sera" && Item.at("price").get<int>() > 0)
		{
			return i;
		}
	}

	return -1;
}

void CUIShop::Apply_ShopSearch()
{
	m_ShopQuery = m_ShopInput;
	m_bShopTyping = false;
}

void CUIShop::Toggle_ShopCartItem(int index)
{
	if (index < 0 || index >= static_cast<int>(g_HairIds.size()))
	{
		return;
	}

	const auto found = find(m_ShopCart.begin(), m_ShopCart.end(), index);

	if (found == m_ShopCart.end())
	{
		m_ShopCart.push_back(index);
	}
	else if (m_bShopCart)
	{
		m_ShopCart.erase(found);
	}
}

void CUIShop::Render_AvatarShop()
{
	Sprite("shop/storefront", {0, 0, 1280, 720});
	Render_ShopMenu();
	Render_ShopOffers();
	Render_ShopFitting();
	Render_ShopWallet();

	if (m_eHairOrder != HAIR_ORDER::NONE)
	{
		Draw_HairOrder();
	}
}

void CUIShop::Render_ShopMenu()
{
	constexpr auto Center = Engine::TEXT_ALIGN::CENTER;
	Sprite("shop/top-bar", {0, 0, 1280, 46});
	Text(L"세라샵", {14, 1, 89, 42}, 18, g_iPanelGold, Center);
	// 원본의 금색 빛은 검은 바탕에 합성하는 그림이다. 상단 바의 색은 그대로 남긴다.
	Sprite("shop/top-glow", {105, 0, 144, 40}, 1.f, VTXTEX_PASS::ADDITIVE);
	Text(L"아바타", {105, 1, 144, 42}, 17, 0xFFE9BB, Center);

	const WINDOW_RECT search{871, 10, 239, 25}, searchButton{1116, 8, 43, 30}, reset{1163, 8, 32, 30},
		close{1229, 5, 40, 36};

	Fill(search, 0x050707);
	Frame(search, m_bShopTyping ? 0xD5A54D : 0x695333);
	auto strSearch = m_ShopInput + (m_bShopTyping ? CUIInputRouter::Get().Get_Composition() : L"");
	if (strSearch.size() > 16)
	{
		strSearch = L"…" + strSearch.substr(strSearch.size() - 15);
	}
	Text(strSearch.empty() && !m_bShopTyping ? L"검색어를 입력하세요" : strSearch,
		 {search.x + 5, search.y, search.w - 10, search.h}, 13, strSearch.empty() ? 0xAE9259 : 0xF2DBA1);
	Sprite("shop/button-skin", searchButton);
	Text(L"검색", searchButton, 14, 0xE6BE77, Engine::TEXT_ALIGN::CENTER);
	Sprite("shop/button-skin", reset);
	Sprite("shop/undo", {reset.x + 8, reset.y + 7, 17, 16});
	Sprite("shop/close", {close.x + 7, close.y + 5, 24, 25});
	m_Buttons.push_back({search, WINDOW_ACTION::SHOP_SEARCH, 0});
	m_Buttons.push_back({searchButton, WINDOW_ACTION::SHOP_SEARCH, 1});
	m_Buttons.push_back({reset, WINDOW_ACTION::SHOP_SEARCH, 2});
	m_Buttons.push_back({close, WINDOW_ACTION::CLOSE_PANEL, 0});

	Sprite("shop/category-bar", {0, 46, 1280, 36});
	Text(L"제국기사", {14, 47, 89, 34}, 14, 0xBAD6DD, Center);
	Sprite("shop/tab-skin", {147, 47, 59, 34});
	Text(L"머리", {147, 47, 59, 34}, 14, g_iPanelGold, Center);
	Text(State().job == 0 ? L"선물 가능  ·  거래 불가" : L"제국기사 전용  ·  미리보기만 가능",
		 {490, 47, 492, 34}, 13, g_iPanelPaper, Engine::TEXT_ALIGN::RIGHT);
	Text(L"피팅룸", {1001, 47, 279, 34}, 15, g_iPanelGold, Center);
}

void CUIShop::Render_ShopOffers()
{
	const auto& items = m_Data.at("items");
	const auto sera = State().profile.sera;
	const string& preview = g_HairIds[m_iHairPreview];
	const bool_t bCanBuy = Can_OrderHair();
	constexpr auto Center = Engine::TEXT_ALIGN::CENTER;
	constexpr WINDOW_RECT SortRect{779, 99, 134, 26}, Count{920, 99, 64, 26};

	Text(m_bShopCart ? L"장바구니" : L"머리 아바타", {19, 98, 260, 28}, 16, 0xFFE2A6);
	Sprite("shop/sort-back", SortRect);
	Text(m_bShopSort ? L"기본순  |  이름순 ▲" : L"기본순  |  이름순 ↕", SortRect, 13, 0xCDE8E9, Center);
	m_Buttons.push_back({SortRect, WINDOW_ACTION::SHOP_SORT, 0});

	// 목록의 순서는 제국기사 카탈로그에서 찾는다. 표시 순서를 바꾸어도 구매에는 원래 아이템 번호를 제출한다.
	vector<pair<wstring, int>> visible;

	for (int i = 0; i < static_cast<int>(g_HairIds.size()); ++i)
	{
		const wstring name = Get_ItemName(g_HairIds[i]);

		if ((!m_bShopCart || find(m_ShopCart.begin(), m_ShopCart.end(), i) != m_ShopCart.end()) &&
			name.find(m_ShopQuery) != wstring::npos)
		{
			visible.emplace_back(name, i);
		}
	}

	if (m_bShopSort)
	{
		sort(visible.begin(), visible.end());
	}

	Sprite("shop/page-pill", Count);
	Text(to_wstring(visible.size()) + L"개", Count, 13, 0xC2DAD8, Center);

	// 1920×1080에서 원본 356×336 카드에 가까운 크기로 A~D 네 색상씩 두 벌을 모두 표시한다.
	// 가격 행만 남는 부분 스크롤을 없애고 그림과 클릭에 같은 카드 원점을 쓴다.
	constexpr WINDOW_RECT list{14, 144, 973, 482};

	for (int cell = 0; cell < static_cast<int>(visible.size()); ++cell)
	{
		const int index = visible[cell].second;
		const string& id = g_HairIds[index];
		const int itemIndex = Find_HairItem(index);

		if (itemIndex < 0)
		{
			continue;
		}

		const f32_t x = list.x + (cell % 4) * 245.f, y = list.y + (cell / 4) * 258.f;
		const WINDOW_RECT card{x, y, 238, 224};

		Sprite("shop/offer", card);

		if (id == preview)
		{
			Fill(card, 0x3989EF, .15f);
			Frame(card, 0x4EB9FF, 2);
		}
		else if (card.Contains(m_Mouse))
		{
			Frame(card, 0x80BDCB);
		}

		m_Buttons.push_back({{x, y, card.w, 175}, WINDOW_ACTION::HAIR_PREVIEW, index});
		Sprite(id, {x + 99.5f, y + 22, 39, 39});
		Text(visible[cell].first, {x + 3, y + 72, 232, 40}, 14, 0xF2F3EF, Center);

		const auto iOwned = Owned(State().profile, id);
		const bool_t bEquipped = id == State().profile.hair;
		const wstring Status = !bCanBuy ? L"미리보기 전용" : !iOwned ? L"미보유" :
			format(L"{}보유 {}개", bEquipped ? L"장착 중 · " : L"", iOwned);
		Text(Status, {x + 3, y + 125, 232, 28}, 14, bEquipped ? g_iPanelMint : 0xCBD8D7, Center);

		const WINDOW_RECT buy{x + 14, y + 179, 129, 36}, gift{x + 148, y + 179, 36, 36}, add{x + 189, y + 179, 36, 36};

		Sprite("shop/buy-skin", buy);
		Sprite("shop/cera", {buy.x + 8, buy.y + 9, 14, 19});

		const auto& item = items.at(itemIndex);
		const int price = item.at("price");

		Text(Shop_Amount(price), {buy.x + 23, buy.y, buy.w - 26, buy.h}, 18, 0xF9D779, Center);
		Sprite("shop/button-skin", gift);
		Sprite("shop/gift", {gift.x + 9, gift.y + 8, 18, 18});

		if (bCanBuy)
		{
			m_Buttons.push_back({gift, WINDOW_ACTION::GIFT_OPEN, index});

			if (gift.Contains(m_Mouse))
			{
				Frame(gift, g_iPanelGold, 1.5f);
			}
		}
		else
		{
			Fill(gift, 0x050913, .48f);
		}

		Sprite("shop/button-skin", add);
		Sprite("shop/add-cart", {add.x + 8, add.y + 8, 20, 20});

		const bool_t inCart = find(m_ShopCart.begin(), m_ShopCart.end(), index) != m_ShopCart.end();

		if (inCart || add.Contains(m_Mouse))
		{
			Frame(add, 0xF7D477, 1.5f);
		}

		if (bCanBuy && sera >= static_cast<uint64_t>(price))
		{
			m_Buttons.push_back({buy, WINDOW_ACTION::HAIR_BUY_OPEN, index});
			if (buy.Contains(m_Mouse))
			{
				Frame(buy, g_iPanelGold, 1.5f);
			}
		}
		else
		{
			Fill(buy, 0x050913, .48f);
		}

		m_Buttons.push_back({add, WINDOW_ACTION::SHOP_ADD_CART, index});
	}

	if (visible.empty())
	{
		Text(m_bShopCart ? L"장바구니가 비어 있습니다" : L"검색 결과가 없습니다", list, 17, 0xD5E2DB,
			 Engine::TEXT_ALIGN::CENTER);
	}
}

void CUIShop::Render_ShopFitting()
{
	const string& preview = g_HairIds[m_iHairPreview];

	Sprite("shop/fitting-panel", {1001, 82, 279, 579});
	constexpr WINDOW_RECT Room{1007, 83, 267, 350};
	Sprite("shop/fitting-room", Room, 1.f, VTXTEX_PASS::ALPHA_BLEND);

	const auto& Profile = State().profile;
	const bool_t bPilot = State().job == 0;

	// 165×165 사본의 발 원점은 (94, 136)이다. 1920×1080에서는 원본 도트가 정확히 두 배가 된다.
	constexpr f32_t fScale = 4.f / 3.f;
	constexpr float2_t vFeet{Room.x + Room.w * .5f, Room.y + 269.f};
	Ellipse({vFeet.x - 42, vFeet.y - 7, 84, 15}, 0x2B1015, .32f);
	Draw_Appearance("pilot", {vFeet.x - 94 * fScale, vFeet.y - 136 * fScale, 165 * fScale, 165 * fScale},
		bPilot ? Profile.weapon : string{}, preview);

	// 미리 입은 스타일의 A~D 색상만 바꾼다. 실제 소유·장착 상태는 서버 응답을 받을 때까지 유지한다.
	Fill({Room.x, 386, Room.w, 47}, 0x081420, .83f);
	Text(Get_ItemName(preview), {Room.x, 386, Room.w, 25}, 15, g_iPanelGold, Engine::TEXT_ALIGN::CENTER);

	const auto iOwned = Owned(Profile, preview);
	const wstring Status = !bPilot ? L"제국기사 전용 · 미리보기만 가능"
						   : !iOwned ? L"미리보기 · 미보유"
									 : format(L"{} · 보유 {}개", preview == Profile.hair ? L"장착 중" : L"미리보기", iOwned);

	Text(Status, {Room.x, 410, Room.w, 21}, 13, g_iPanelPaper, Engine::TEXT_ALIGN::CENTER);

	const int iFirst = m_iHairPreview / 4 * 4;

	for (int i = 0; i < 4; ++i)
	{
		const bool_t bActive = iFirst + i == m_iHairPreview;
		const WINDOW_RECT Slot{1067.f + i * 40, 442, 27, 27};

		Sprite(bActive ? "market/avatar-tab-on" : "market/avatar-tab", Slot);
		Text(wstring(1, static_cast<wchar_t>(L'A' + i)), Slot, 14, bActive ? g_iPanelInk : g_iPanelPaper,
			 Engine::TEXT_ALIGN::CENTER);
		m_Buttons.push_back({Slot, WINDOW_ACTION::HAIR_PREVIEW, iFirst + i});
	}

	const int iCatalog = Find_HairItem(m_iHairPreview);
	const bool_t bCanEquip = iOwned && preview != Profile.hair && iCatalog >= 0 && Can_OrderHair();

	// 부위 이름과 테두리는 원본 74번 프레임에 있다. 72픽셀 간격 중 두 번째 칸을 미리보기로 덮는다.
	Sprite("shop/slot-grid", {1048, 478, 184, 206.f / 1.5f});
	constexpr WINDOW_RECT hairSlot{1097, 479, 38, 38};

	Sprite(preview, hairSlot);
	Sprite("shop/slot-focus", hairSlot);

	if (bCanEquip)
	{
		// 피팅 순번과 서버 장착에 쓰는 상품 번호는 다르다. 구매를 거치지 않고 보유품만 요청한다.
		Draw_Button({1012, 622, 122, 30}, L"아바타 장착", WINDOW_ACTION::EQUIP, iCatalog,
					false, true, "shop/button-skin");
	}

	const WINDOW_RECT addLook{bCanEquip ? 1142.f : 1077.f, 622, 127, 30};

	Sprite("shop/button-skin", addLook);

	const bool_t remove = m_bShopCart && find(m_ShopCart.begin(), m_ShopCart.end(), m_iHairPreview) != m_ShopCart.end();

	Text(remove ? L"장바구니에서 빼기" : L"장바구니에 담기", addLook, 13, 0xDEBC7B, Engine::TEXT_ALIGN::CENTER);
	m_Buttons.push_back({addLook, WINDOW_ACTION::SHOP_ADD_CART, m_iHairPreview});
}

void CUIShop::Render_ShopWallet()
{
	const auto& Profile = State().profile;

	Sprite("shop/bottom-bar", {0, 660, 1280, 60});
	Sprite("shop/cera", {25, 683, 19, 22});
	Sprite("shop/wallet-cell", {50, 677, 146, 36});
	Text(Shop_Amount(Profile.sera) + L" 세라", {52, 677, 134, 36}, 14, g_iPanelPaper, Engine::TEXT_ALIGN::RIGHT);
	Sprite("shop/gold", {219, 683, 22, 22});
	Sprite("shop/wallet-cell", {247, 677, 169, 36});
	Text(Shop_Amount(Profile.gold) + L" 골드", {249, 677, 157, 36}, 14, g_iPanelGold, Engine::TEXT_ALIGN::RIGHT);

	const WINDOW_RECT Cart{898, 672, 164, 40};

	Sprite("shop/button-skin", Cart);
	Sprite("shop/cart", {910, 680, 24, 25});

	const auto CartText = m_bShopCart ? L"상품 목록" : format(L"장바구니 ({})", m_ShopCart.size());

	Text(CartText, {935, 672, 119, 40}, 14, g_iPanelGold, Engine::TEXT_ALIGN::CENTER);
	m_Buttons.push_back({Cart, WINDOW_ACTION::SHOP_CART, 0});
	Draw_Button({1074, 672, 182, 40}, L"피팅 상품 선물하기", WINDOW_ACTION::GIFT_OPEN, m_iHairPreview, false,
				Can_OrderHair(), "shop/charge-skin");
}

// 서버의 Deliver_Gift는 양쪽 모두 해당 상품을 살 수 있는 직업인지 확인한다.
// 상점의 제국기사 전용 헤어도 같은 기준을 써야 미리보기가 실제 주문으로 이어지지 않는다.
bool_t CUIShop::Can_OrderHair() const
{
	return State().job == 0 && Can_Order();
}

bool_t CUIShop::Is_GiftTarget(const Shared::STATE_ACTOR& Player) const
{
	return Player.id != State().me && Player.name && !Player.name->empty() && Player.slot == 0;
}

void CUIShop::Open_HairOrder(HAIR_ORDER Order, int iPreview)
{
	if (tab != 3 || !Can_OrderHair() || Find_HairItem(iPreview) < 0)
	{
		return;
	}

	if (m_bShopTyping)
	{
		m_bShopTyping = false;
		CUIInputRouter::Get().Enable_Text(false);
	}

	m_iHairPreview = iPreview;
	m_strGiftTarget.clear();
	m_eHairOrder = Order;
}

void CUIShop::Close_HairOrder()
{
	m_eHairOrder = HAIR_ORDER::NONE;
	m_strGiftTarget.clear();
}

// 확인창을 연 다음에도 매칭·개인 교환이 시작되거나 잔액이 바뀔 수 있다.
// 버튼 활성화와 최종 클릭이 같은 조건을 사용하고, 선물은 수신자 이름을 현재 방에서 다시 찾는다.
bool_t CUIShop::Can_ConfirmHair(const json& Item) const
{
	if (!Can_OrderHair() || State().profile.sera < Item.at("price").get<uint64_t>())
	{
		return false;
	}

	if (m_eHairOrder == HAIR_ORDER::BUY)
	{
		return true;
	}

	if (m_eHairOrder != HAIR_ORDER::GIFT || m_strGiftTarget.empty())
	{
		return false;
	}

	for (const auto& Player : State().players)
	{
		if (Is_GiftTarget(Player) && *Player.name == m_strGiftTarget)
		{
			return true;
		}
	}

	return false;
}

// 상품 카드에서는 확인창만 연다. 클릭한 명령과 현재 확인창이 일치할 때만 한 번 주문한다.
void CUIShop::Confirm_HairOrder(WINDOW_ACTION Action, int iIndex)
{
	const int iItem = Find_HairItem(m_iHairPreview);
	const bool_t bGift = m_eHairOrder == HAIR_ORDER::GIFT && Action == WINDOW_ACTION::GIFT_SEND;
	const bool_t bBuy = m_eHairOrder == HAIR_ORDER::BUY && Action == WINDOW_ACTION::BUY && iIndex == iItem;

	if ((!bGift && !bBuy) || iItem < 0 || !Can_ConfirmHair(m_Data.at("items").at(iItem)))
	{
		Show_Notice(L"주문 대상과 세라 잔액을 다시 확인하세요.");
		return;
	}

	// 제출과 결제 완료는 다르다. 잔액과 가방은 서버가 확정한 다음 스냅샷에서만 갱신한다.
	const auto& Id = g_HairIds[m_iHairPreview];
	const bool_t bSubmitted = bGift ? Orders().Gift(m_strGiftTarget, Id) : Orders().Buy(Id);

	if (!bSubmitted)
	{
		Show_Notice(L"주문 요청을 저장하지 못했습니다.");
		return;
	}

	Close_HairOrder();
}

void CUIShop::Draw_GiftTargets()
{
	Text(L"같은 서버의 마을 캐릭터  ·  제국기사 전용", {432, 239, 418, 22}, 14, g_iPanelPaper);
	Text(L"다른 서버나 매칭 중이면 보낼 수 없습니다.", {432, 261, 418, 22}, 14, g_iPanelSoft);

	const auto& Players = State().players;
	int iRow = 0;
	bool_t bPresent = false;

	for (int i = 0; i < static_cast<int>(Players.size()); ++i)
	{
		const auto& Player = Players.at(i);

		if (Player.id == State().me || !Player.name || Player.name->empty())
		{
			continue;
		}

		const bool_t bAllowed = Is_GiftTarget(Player);
		const bool_t bSelected = bAllowed && *Player.name == m_strGiftTarget;
		const WINDOW_RECT Rect{432, 288.f + 42 * iRow, 416, 37};
		const auto Name = To_Wide(*Player.name) + (bAllowed ? L"" : L"  ·  다른 직업");

		Draw_Button(Rect, Name, WINDOW_ACTION::GIFT_TARGET, i, bSelected, bAllowed, "shop/button-skin");

		if (bSelected)
		{
			bPresent = true;
			Frame(Rect, g_iPanelGold, 2);
		}

		++iRow;
	}

	if (iRow == 0)
	{
		Text(L"마을에 다른 캐릭터가 없습니다.", {432, 320, 416, 32}, 15, g_iPanelSoft, Engine::TEXT_ALIGN::CENTER);
	}

	if (!bPresent)
	{
		m_strGiftTarget.clear();
	}

	const auto Recipient = bPresent ? L"받는 캐릭터  ·  " + To_Wide(m_strGiftTarget) : L"받는 캐릭터를 선택하세요.";

	Text(Recipient, {432, 423, 416, 28}, 16, g_iPanelPaper);
}

// 구매와 선물에서 상품·잔액·취소 버튼은 같다. 선물창만 수신자를 선택할 세 줄을 더 확보한다.
void CUIShop::Draw_HairOrder()
{
	const int iItem = Find_HairItem(m_iHairPreview);

	if (iItem < 0)
	{
		Close_HairOrder();
		return;
	}

	// Compose가 등록하기 전에 뒤에 깔린 상품·피팅룸 버튼을 제거해 결제 중 대상이 바뀌지 않게 한다.
	m_Buttons.clear();

	const bool_t bGift = m_eHairOrder == HAIR_ORDER::GIFT;
	const f32_t fTop = bGift ? 119.f : 218.f;
	const f32_t fBalanceY = bGift ? 456.f : 358.f;

	Fill({0, 0, 1280, 720}, 0x050913, .72f);
	Draw_Card({406, fTop, 468, bGift ? 482.f : 285.f});
	Sprite(bGift ? "shop/gift" : "shop/cart", {432, fTop + 23, 24, 24});
	Text(bGift ? L"아바타 선물" : L"아바타 구매 확인", {468, fTop + 18, 354, 33}, 20, g_iPanelGold);

	const auto& Item = m_Data.at("items").at(iItem);
	const auto iPrice = Item.at("price").get<uint64_t>();
	const auto iSera = State().profile.sera;

	Sprite("market/shop-slot", {434, fTop + 72, 44, 45});
	Sprite(g_HairIds[m_iHairPreview], {440, fTop + 78, 32, 32});
	Text(Read_Name(Item), {492, fTop + 65, 352, 29}, 16, g_iPanelPaper);
	Text(format(L"가격 {} 세라   ·   보유 {} 세라", Shop_Amount(iPrice), Shop_Amount(iSera)),
		{492, fTop + 95, 352, 25}, 14, g_iPanelGold);

	if (bGift)
	{
		Draw_GiftTargets();
	}

	if (iSera < iPrice)
	{
		Text(format(L"{} 세라 부족", Shop_Amount(iPrice - iSera)), {432, fBalanceY, 416, 25}, 15, 0xFF8770);
	}
	else
	{
		Text(format(L"결제 후 잔액  ·  {} 세라", Shop_Amount(iSera - iPrice)), {432, fBalanceY, 416, 25}, 15, g_iPanelMint);
	}

	const auto* pNotice = bGift ? L"선택한 캐릭터의 가방으로 바로 지급됩니다."
								: L"내 아바타 가방에 지급됩니다. 구매 후에는 거래할 수 없습니다.";

	Text(pNotice, {432, fBalanceY + 31, 416, 26}, 14, g_iPanelSoft);
	Draw_Button({432, fBalanceY + 79, 143, 42}, L"뒤로",
				bGift ? WINDOW_ACTION::GIFT_BACK : WINDOW_ACTION::HAIR_BUY_BACK, 0, false, true, "shop/button-skin");

	const auto Label = format(L"{} 세라로 {}", Shop_Amount(iPrice), bGift ? L"선물하기" : L"구매하기");

	Draw_Button({590, fBalanceY + 79, 258, 42}, Label, bGift ? WINDOW_ACTION::GIFT_SEND : WINDOW_ACTION::BUY,
				bGift ? 0 : iItem, false, Can_ConfirmHair(Item), "shop/buy-skin");
}

NS_END
