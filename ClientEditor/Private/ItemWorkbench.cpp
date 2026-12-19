#include "ItemWorkbench.h"
#include "Studio.h"
#include "ImperialKnight.h"
#include "PlayerStore.h"
#include "imgui.h"

NS_BEGIN(DnfStudio)

// 상자와 재료는 장비 카탈로그에 없는 보상 ID다. 개봉 주문은 보유 상자 ID로 보낸다.
static const char* Box_Name(const string& strItem)
{
	if (strItem == Shared::PARADOX_BOX)
	{
		return "미궁 레전더리 무기 상자";
	}

	return strItem == Shared::VENUS_BOX ? "베누스 에픽 무기 상자" : nullptr;
}

// 카탈로그는 저작본을 다시 읽어도 같은 주소를 유지한다. 새 문서가 검사를 통과한 뒤에만
// 내용을 교체하므로 이전에 구입한 장비와 영수증을 유지한 채 가격·강화·확률을 비교할 수 있다.
class CItemPreview final
{
public:
	CItemPreview(const Json& Game, int iJob)
		: m_Catalog(Server::Read_Catalog(Game))
	{
		// 신규 캐릭터는 생성 거래 안에서 직업의 첫 무기를 바로 장착한다.
		m_Player.account = "p1";

		for (int i = 0; i < 3; ++i)
		{
			if (!m_Store.Create("p1/" + to_string(i), "연습" + to_string(i), "base", i))
			{
				throw runtime_error("연습 캐릭터 생성 실패");
			}
		}

		Select_Job(iJob);
	}
	CItemPreview(const CItemPreview&) = delete;
	CItemPreview& operator=(const CItemPreview&) = delete;

	void Apply(const Json& Game, int iJob)
	{
		m_Catalog = Server::Read_Catalog(Game);
		Select_Job(iJob);
	}

	const Json& Profile() const { return m_Player.profile; }
	const Shared::CHARACTER_STATS& Stats() const { return m_Stats; }
	const Shared::CHARACTER_STATS& Standard() const { return m_Standard; }
	int Power() const { return m_iPower; }
	int Damage() const { return m_iDamage; }
	const string& Result() const { return m_strResult; }
	bool Can_Retry() const { return !m_Last.strID.empty(); }

	void Grant()
	{
		if (!m_Store.Grant_PracticeCurrency(m_Player.owner, PRACTICE_GOLD, PRACTICE_SERA))
		{
			throw runtime_error("연습 잔고 추가 실패");
		}

		Finish("연습 재화 추가");
	}

	void Order(const string& strItem, bool bEnhance)
	{
		Execute({bEnhance ? ACTION::ENHANCE : ACTION::BUY, Next_ID(), strItem});
	}

	void Equip(const string& strItem)
	{
		const bool bOK = m_Store.Equip(m_Player.owner, strItem);

		Finish(bOK ? "장착 상태 변경 · " + strItem : "장착 거절 · 보유 수량과 직업을 확인하세요.");
	}

	void Collect(const string& strItem, int iGold = 0, const string& strMaterial = {})
	{
		Execute({ACTION::REWARD, Next_ID(), strItem, iGold, strMaterial});
	}

	string Draw_Reward(const string& strBoss)
	{
		// 서버와 같은 보상 원장을 쓴다. 포션은 상자를 지급한 거래에서 함께 들어온다.
		const string strItem = strBoss == "paradox" ? Shared::PARADOX_BOX :
			strBoss == "venus" ? Shared::VENUS_BOX : m_Store.Draw_Weapon(strBoss, m_iJob);

		Collect(strItem, 0, strBoss == "venus" ? SILK_ITEM_ID : "");

		return strItem;
	}

	void Retry()
	{
		if (Can_Retry())
		{
			const auto Before = Profile();

			Execute(m_Last);

			if (Profile() != Before)
			{
				throw runtime_error("재요청 후 잔고 또는 가방 변경");
			}

			m_strResult = "동일 번호 재요청 · 가방과 잔고 그대로";
		}
	}

private:
	enum class ACTION { BUY, ENHANCE, REWARD };
	struct REQUEST
	{
		ACTION eAction{};
		string strID, strItem;
		int iGold{};
		string strMaterial;
	};

	string Next_ID() { return format("{:032x}", ++m_iSerial); }

	void Execute(REQUEST Request)
	{
		string strMessage;

		if (Request.eAction == ACTION::REWARD)
		{
			const bool bAdded = m_Store.Collect(m_Player.owner, Request.strID, Request.strItem,
				Request.iGold, Request.strMaterial);
			const auto* pBox = Box_Name(Request.strItem);
			strMessage = bAdded ? "획득 · " + (pBox ? string(pBox) : m_Catalog.Items.at(Request.strItem).strName)
				: "이미 받은 보상";
		}
		else
		{
			const auto Receipt = Request.eAction == ACTION::BUY ?
				m_Store.Buy(m_Player, Request.strID, Request.strItem) :
				m_Store.Enhance(m_Player, Request.strID, Request.strItem);

			strMessage = Receipt.at("message").get<string>();
		}

		m_Last = move(Request);
		Finish(strMessage);
	}

	void Select_Job(int iJob)
	{
		if (m_iJob != iJob)
		{
			m_iJob = iJob;
			m_Player.owner = "p1/" + to_string(iJob);
			m_Last = {};
			m_strResult.clear();
		}

		Refresh();
	}

	void Refresh()
	{
		m_Player.profile = m_Store.Load(m_Player.owner, &m_Player.BaseStats);

		const auto iHP = m_Catalog.Jobs.at(m_iJob).iMaxHP;
		Shared::WEAPON_INFO Weapon{};

		m_iPower = m_Store.Get_EquipmentPower(Profile(), &Weapon);

		const auto Calculate = [&](const Shared::CHARACTER_STATS& Base)
		{
			auto Stats = Shared::Calculate_Stats(Base, m_iPower, iHP, iHP);
			Stats[Shared::STAT::FAME] += Weapon.iFame;
			return Stats;
		};

		m_Stats = Calculate(m_Player.BaseStats);
		m_Standard = Calculate(Shared::Base_Stats(static_cast<uint8_t>(m_iJob)));

		// 실제 방과 같은 직업·무기·능력치로 기본 공격 한 번을 비교한다.
		m_iDamage = Shared::Pve_Damage(
			m_Stats,
			static_cast<uint8_t>(m_iJob),
			Profile().at("weapon").get_ref<const string&>(),
			m_Catalog.Get_Skills(m_iJob, "base").at(0).damage);
	}

	void Finish(const string& strMessage)
	{
		const auto iBefore = Profile().at("gold").get<int64_t>();
		const auto Previous = Stats();
		const auto iOldDamage = Damage();

		Refresh();
		m_strResult = format("{}\n골드 {} → {}   장비 점수 {} → {}\n명성 {} → {}   기본 공격 피해 {} → {}",
			strMessage, iBefore, Profile().at("gold").get<int64_t>(), Previous[Shared::STAT::SCORE],
			Stats()[Shared::STAT::SCORE], Previous[Shared::STAT::FAME], Stats()[Shared::STAT::FAME], iOldDamage, Damage());
	}

	// 선언 역순으로 세션이 응답 큐보다 먼저, 저장소가 카탈로그보다 먼저 해제된다.
	Server::GAME_CATALOG m_Catalog;
	Server::CPlayerStore m_Store{":memory:", m_Catalog};
	vector<Shared::TCP_MESSAGE> m_Replies;
	Server::Session m_Player{m_Replies};
	Shared::CHARACTER_STATS m_Stats{}, m_Standard{};
	int m_iPower{}, m_iDamage{};
	int m_iJob{-1};
	uint64_t m_iSerial{};
	REQUEST m_Last;
	string m_strResult;
};

// 가방의 표시 순서와 필터는 저작본에 쓰지 않는다. 슬롯 인덱스는 현재 직업 한 명의 미리보기에만 유효하다.
struct ITEM_WORKBENCH final
{
	unique_ptr<CItemPreview> pPreview;
	string strItem = "anchor";
	string strError;
	array<array<string, 48>, 3> Cells;
	array<char, 96> Search{};
	int iJob{}, iCategory{}, iBoss{}, iMonster{};
	bool bFocus{}, bRefresh{true};
};

static ITEM_WORKBENCH& Get_Workbench(Studio& Doc)
{
	if (!Doc.itemWorkbench)
	{
		Doc.itemWorkbench = make_shared<ITEM_WORKBENCH>();
	}

	return *Doc.itemWorkbench;
}

void Focus_ItemWorkbench(Studio& Doc)
{
	Get_Workbench(Doc).bFocus = true;
}

static void Refresh_Preview(Studio& Doc, ITEM_WORKBENCH& Work)
{
	Work.bRefresh = false;

	try
	{
		if (!Work.pPreview)
		{
			Work.pPreview = make_unique<CItemPreview>(Doc.game, Work.iJob);
		}
		else
		{
			Work.pPreview->Apply(Doc.game, Work.iJob);
		}

		Work.strError.clear();
	}
	catch (const exception& Error)
	{
		Work.strError = Error.what();
	}
}

template<typename T>
static void Test_Command(Studio& Doc, ITEM_WORKBENCH& Work, T Action)
{
	Refresh_Preview(Doc, Work);

	if (Work.strError.empty())
	{
		try
		{
			Action(*Work.pPreview);
		}
		catch (const exception& Error)
		{
			Work.strError = Error.what();
		}
	}
}

static void Mark_Edit(Studio& Doc, ITEM_WORKBENCH& Work)
{
	Doc.dirtyGame = true;
	Work.bRefresh = true;
}

static void Edit_Number(Studio& Doc, ITEM_WORKBENCH& Work, const char* pLabel, Json& Field, int iMin, int iMax)
{
	int iValue = Field.get<int>();

	if (ImGui::DragInt(pLabel, &iValue, 1.f, iMin, iMax, "%d", ImGuiSliderFlags_AlwaysClamp))
	{
		Field = clamp(iValue, iMin, iMax);
		Mark_Edit(Doc, Work);
	}
}

static const string& Text_Field(const Json& Row, const char* pKey)
{
	return Row.at(pKey).get_ref<const string&>();
}

static Json* Find_Item(Studio& Doc, const string& strID)
{
	for (auto& Item : Doc.game.at("items"))
	{
		if (Item.at("id") == strID)
		{
			return &Item;
		}
	}

	return nullptr;
}

static string Item_Path(const string& strID)
{
	return "Item/" + strID + ".png";
}

static void Draw_Icon(Studio& Doc, const string& strID, float fSize)
{
	if (auto* pTexture = Doc.Texture(Item_Path(strID)))
	{
		ImGui::Image((ImTextureID)(uintptr_t)pTexture, {fSize, fSize});
	}
	else
	{
		ImGui::Dummy({fSize, fSize});
	}
}

static const char* Slot_Key(const Json& Item)
{
	const auto strKind = Item.value("kind", "accessory");

	if (strKind == "weapon")
	{
		return "weapon";
	}

	if (strKind == "hair")
	{
		return "hair";
	}

	if (strKind == "accessory")
	{
		return "equipped";
	}

	return nullptr;
}

static int Job_Index(const Json& Item)
{
	return Item.value("kind", "") == "hair" ? 0 : Item.value("job", -1);
}

static void Select_Item(ITEM_WORKBENCH& Work, const string& strID)
{
	Work.strItem = strID;
	Work.iCategory = 0;
	Work.Search.fill(0);
}

static void Draw_Catalog(Studio& Doc, ITEM_WORKBENCH& Work)
{
	const char* Categories[] = {"전체 품목", "무기", "장신구", "아바타", "소모품", "전리품"};
	const char* Kinds[] = {"", "weapon", "accessory", "hair", "potion"};
	ImGui::SetNextItemWidth(-1.f);
	ImGui::InputTextWithHint("##Search", "이름 또는 ID 검색", Work.Search.data(), Work.Search.size());
	ImGui::SetNextItemWidth(-1.f);
	ImGui::Combo("##Kind", &Work.iCategory, Categories, IM_ARRAYSIZE(Categories));

	for (const auto& Item : Doc.game.at("items"))
	{
		const auto& strID = Text_Field(Item, "id");
		const auto& strName = Text_Field(Item, "name");
		const int iJob = Job_Index(Item);

		if ((iJob >= 0 && iJob != Work.iJob) ||
			(strName.find(Work.Search.data()) == string::npos && strID.find(Work.Search.data()) == string::npos) ||
			(Work.iCategory == 5 && Item.at("shop") != "loot") ||
			(Work.iCategory > 0 && Work.iCategory < 5 && Item.value("kind", "accessory") != Kinds[Work.iCategory]))
		{
			continue;
		}

		ImGui::PushID(strID.c_str());
		Draw_Icon(Doc, strID, 32.f);
		ImGui::SameLine();

		if (ImGui::Selectable("##Select", Work.strItem == strID, 0, {0, 32.f}))
		{
			Work.strItem = strID;
		}

		ImGui::SetItemTooltip("%s\n%s", strName.c_str(), strID.c_str());

		const auto Pos = ImGui::GetItemRectMin();
		ImGui::GetWindowDrawList()->AddText({Pos.x + 4.f, Pos.y + 4.f}, ImGui::GetColorU32(ImGuiCol_Text), strName.c_str());
		ImGui::PopID();
	}
}

// 게임의 상점과 같은 291×380 배경에 7열로 배치한다. 편집 사본을 미리 보는 동안 슬롯 클릭은
// 선택만 바꾼다. 결제는 위쪽 구매 버튼에서 메모리 DB로 명시적으로 요청한다.
static void Draw_ShopPreview(Studio& Doc, ITEM_WORKBENCH& Work, const Json& Selected, const char* pShop)
{
	const auto& strShop = Text_Field(Selected, "shop");
	const bool bAvatar = strShop == "avatar";
	const bool bArmory = strShop == "loot";
	const float fWidth = bAvatar ? 238.f : 291.f;
	const float fHeight = bAvatar ? 225.f : 380.f;
	const float fScale = clamp(ImGui::GetContentRegionAvail().x / fWidth, .5f, 1.15f);
	ImGui::SeparatorText(bAvatar ? "세라샵 상품" : bArmory ? "무기고 배치" : "상점 배치 · 슬롯을 눌러 선택");

	const auto Pos = ImGui::GetCursorScreenPos();
	auto* pDraw = ImGui::GetWindowDrawList();
	const auto Point = [&](float x, float y) { return ImVec2{Pos.x + x * fScale, Pos.y + y * fScale}; };
	const auto Image = [&](const string& strPath, float x, float y, float w, float h)
	{
		if (auto* pTexture = Doc.Texture(strPath))
		{
			pDraw->AddImage((ImTextureID)(uintptr_t)pTexture, Point(x, y), Point(x + w, y + h));
		}
	};
	const auto Text = [&](const string& strValue, float x, float y, float fSize, ImU32 iColor)
	{
		pDraw->AddText(ImGui::GetFont(), fSize * fScale, Point(x, y), iColor, strValue.c_str());
	};

	ImGui::InvisibleButton("##ShopPreview", {fWidth * fScale, fHeight * fScale});
	constexpr ImU32 Gold = IM_COL32(255, 210, 135, 255);
	const auto& strID = Text_Field(Selected, "id");
	const auto& strName = Text_Field(Selected, "name");
	const int iPrice = Selected.at("price").get<int>();

	if (bAvatar)
	{
		Image("UI/Shop/offer.png", 0, 0, fWidth, fHeight);
		Image(Item_Path(strID), 99.5f, 18, 39, 39);
		Text(strName, 14, 72, 14, IM_COL32_WHITE);
		Text("제국기사 헤어", 14, 119, 13, Gold);
		Image("UI/Shop/buy-skin.png", 14, 179, 129, 36);
		Image("UI/Shop/cera.png", 22, 188, 14, 19);
		Text(to_string(iPrice), 58, 187, 18, Gold);
		return;
	}

	Image(bArmory ? "UI/Shop/npc-equipment.png" : "UI/Shop/npc-shop.png", 0, 0, fWidth, fHeight);
	Image(Item_Path(strID), 37, 36, 52, 52);
	Text(bArmory ? "무기고" : pShop, 106, 24, 14, Gold);
	pDraw->AddText(ImGui::GetFont(), 12 * fScale, Point(106, 43), IM_COL32_WHITE, strName.c_str(), nullptr, 148 * fScale);
	Text(bArmory ? "전리품" : to_string(iPrice) + " 골드", 106, 78, 13, Gold);

	const auto strKind = Selected.value("kind", "accessory");
	const auto Mouse = ImGui::GetMousePos();
	int iCell{};

	for (const auto& Item : Doc.game.at("items"))
	{
		if (Item.value("kind", "accessory") != strKind || (!bArmory && Item.at("shop") != strShop) ||
			(Job_Index(Item) >= 0 && Job_Index(Item) != Work.iJob))
		{
			continue;
		}

		const auto& strCandidate = Text_Field(Item, "id");
		const float x = 25.f + (iCell % 7) * 32.f, y = 134.f + (iCell / 7) * 32.f;
		const auto Min = Point(x, y), Max = Point(x + 30, y + 30);

		Image(Item_Path(strCandidate), x + 1, y + 1, 28, 28);

		if (ImGui::IsItemHovered() && Mouse.x >= Min.x && Mouse.x < Max.x && Mouse.y >= Min.y && Mouse.y < Max.y)
		{
			ImGui::SetTooltip("%s", Text_Field(Item, "name").c_str());

			if (ImGui::IsItemClicked())
			{
				Select_Item(Work, strCandidate);
			}
		}

		if (strID == strCandidate)
		{
			pDraw->AddRect(Min, Max, Gold);
		}

		if (++iCell == 42)
		{
			break;
		}
	}
}

static void Draw_Item(Studio& Doc, ITEM_WORKBENCH& Work)
{
	auto* pItem = Find_Item(Doc, Work.strItem);

	if (!pItem)
	{
		ImGui::TextUnformatted("목록에서 품목을 선택하세요.");
		return;
	}

	auto& Item = *pItem;
	const auto& strID = Work.strItem;
	const bool bWeapon = Item.value("kind", "") == "weapon";
	const bool bHair = Item.value("kind", "") == "hair";
	const auto* pSlot = Slot_Key(Item);

	Draw_Icon(Doc, strID, 54.f);
	ImGui::SameLine();
	ImGui::BeginGroup();
	ImGui::TextUnformatted(Text_Field(Item, "name").c_str());
	ImGui::TextDisabled("%s   ·   %s", strID.c_str(), pSlot ? pSlot : "potion");
	ImGui::EndGroup();
	ImGui::TextDisabled("%s", Item_Path(strID).c_str());

	// 게시기가 검사하는 UTF-16 길이 기준이다. 이름만 바꾸어도 장착 및 보상 참조 ID는 유지한다.
	array<char, 160> Name{};
	const auto& strName = Text_Field(Item, "name");
	strName.copy(Name.data(), Name.size() - 1);
	ImGui::SetNextItemWidth(-1);

	if (ImGui::InputText("##Name", Name.data(), Name.size()))
	{
		const int iLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Name.data(), -1, nullptr, 0);

		if (iLength > 1 && iLength <= 33 && string_view(Name.data()).find_first_not_of(" \t") != string_view::npos)
		{
			Item["name"] = Name.data();
			Mark_Edit(Doc, Work);
		}
	}

	ImGui::SetItemTooltip("표시 이름 · 32자 이내. 품목 ID는 유지합니다.");

	if (bWeapon && strID != "anchor" && strID != "odyssey")
	{
		bool bSold = Item.at("shop") == "arms";

		if (ImGui::Checkbox("르이르 무기 상점에서 판매", &bSold))
		{
			Item["shop"] = bSold ? "arms" : "loot";
			Item["price"] = bSold ? 1 : 0;
			Mark_Edit(Doc, Work);
		}
	}

	const auto& strShop = Text_Field(Item, "shop");
	const char* pShop = strShop == "optics" ? "모에" : strShop == "machine" ? "엘리브" :
		strShop == "arms" ? "르이르" : strShop == "avatar" ? "세라샵" : "전리품 전용";

	ImGui::Text("%s   ·   %s", pShop, Job_Index(Item) < 0 ? "공용" :
		Text_Field(Doc.game.at("classes").at(Job_Index(Item)), "name").c_str());
	ImGui::PushItemWidth(134.f);

	if (strShop != "loot")
	{
		Edit_Number(Doc, Work, bHair ? "가격 (세라)" : "가격 (G)", Item.at("price"), 1, 1000000);
	}

	if (bWeapon || Item.value("kind", "accessory") == "accessory")
	{
		Edit_Number(Doc, Work, "장비 위력", Item.at("power"), 0, 1000000);
	}

	ImGui::PopItemWidth();

	if (bWeapon)
	{
		const auto Info = Shared::Weapon_Info(strID);
		ImGui::Text("장착 레벨 %d   기본 명성 %+d", Info.iLevel, Info.iFame);
	}

	ImGui::SeparatorText("선택한 품목으로 시험");

	if (strShop != "loot" && ImGui::Button("구매"))
	{
		Test_Command(Doc, Work, [&](auto& Preview) { Preview.Order(strID, false); });
	}

	if (strShop != "loot")
	{
		ImGui::SameLine();
	}

	if (ImGui::Button("테스트 지급"))
	{
		Test_Command(Doc, Work, [&](auto& Preview) { Preview.Collect(strID); });
	}

	if (pSlot)
	{
		ImGui::SameLine();

		if (ImGui::Button("장착"))
		{
			Test_Command(Doc, Work, [&](auto& Preview) { Preview.Equip(strID); });
		}
	}

	if (bWeapon)
	{
		if (ImGui::Button("한 단계 강화"))
		{
			Test_Command(Doc, Work, [&](auto& Preview) { Preview.Order(strID, true); });
		}

		ImGui::SetItemTooltip("장착한 무기만 능력치에 반영합니다.");
	}

	ImGui::SeparatorText("획득 경로");
	bool bAny = false;

	for (const auto& [key, Monster] : Doc.game.at("monsters").items())
	{
		if (Monster.at("drop") == strID)
		{
			ImGui::Text("%s   +%d G", Text_Field(Monster, "name").c_str(), Monster.at("reward").get<int>());
			bAny = true;
		}
	}

	for (const auto* pBox : {Shared::PARADOX_BOX, Shared::VENUS_BOX})
	{
		if (Shared::Box_Weapon(pBox, Work.iJob) == strID)
		{
			ImGui::Text("%s 개봉", Box_Name(pBox));
			bAny = true;
		}
	}

	for (const auto& [key, Pool] : Doc.game.at("bossRewards").items())
	{
		if (key != "michaela")
		{
			continue;
		}

		int iWeight = 0, iTotal = 0;

		for (const auto& Row : Pool)
		{
			const auto& strWeapon = Text_Field(Row, "item");
			auto* pWeapon = Find_Item(Doc, strWeapon);

			if (pWeapon && Job_Index(*pWeapon) == Work.iJob)
			{
				iTotal += Row.at("weight").get<int>();

				if (strWeapon == strID)
				{
					iWeight = Row.at("weight").get<int>();
				}
			}
		}

		if (iWeight && iTotal)
		{
			ImGui::Text("미카엘라   %.2f%%", 100. * iWeight / iTotal);
			bAny = true;
		}
	}

	if (!bAny)
	{
		ImGui::TextDisabled("%s", strShop == "loot" ? "등록된 처치 보상 없음" : "상점 구매");
	}

	Draw_ShopPreview(Doc, Work, Item, pShop);
}

static int Bag_Count(const Json& Profile, const string& strID)
{
	if (!Profile.at("items").contains(strID))
	{
		return 0;
	}

	const int iCount = Profile.at("items").at(strID).at("quantity").get<int>();

	return iCount - int(Profile.at("weapon") == strID || Profile.at("equipped") == strID || Profile.at("hair") == strID);
}

// 드래그를 시작한 칸과 아이템 ID를 함께 보관한다. 직업 변경이나 장착으로 가방이 달라지면 무시한다.
struct ITEM_DRAG final
{
	int iJob, iCell;
	char szID[33];
};

static bool Is_BagSource(const ITEM_DRAG& Drag, int iJob, const array<string, 48>& Cells, const Json& Profile)
{
	return Drag.iJob == iJob && static_cast<size_t>(Drag.iCell) < Cells.size() &&
		Cells.at(Drag.iCell) == Drag.szID && Bag_Count(Profile, Drag.szID) > 0;
}

static void Draw_EquipmentSlot(Studio& Doc, ITEM_WORKBENCH& Work, const char* pKey, const char* pTitle)
{
	const auto& Profile = Work.pPreview->Profile();
	const auto& strID = Text_Field(Profile, pKey);
	const auto* pItem = Find_Item(Doc, strID);
	const auto* pPayload = ImGui::GetDragDropPayload();
	const ITEM_DRAG* pDrag = nullptr;

	if (pPayload && pPayload->IsDataType("ITEM_BAG") && pPayload->DataSize == sizeof(ITEM_DRAG))
	{
		const auto& Drag = *static_cast<const ITEM_DRAG*>(pPayload->Data);

		if (Is_BagSource(Drag, Work.iJob, Work.Cells.at(Work.iJob), Profile))
		{
			const auto* pSource = Find_Item(Doc, Drag.szID);
			const char* pSlot = pSource ? Slot_Key(*pSource) : nullptr;

			if (pSlot && string_view(pSlot) == pKey)
			{
				pDrag = &Drag;
			}
		}
	}

	const auto Pos = ImGui::GetCursorScreenPos();
	const float fHeight = max(32.f, ImGui::GetFrameHeight());

	if (ImGui::InvisibleButton(pKey, {max(40.f, ImGui::GetContentRegionAvail().x), fHeight}) && pItem)
	{
		Select_Item(Work, strID);
	}

	auto* pDraw = ImGui::GetWindowDrawList();
	const auto Color = pDrag ? IM_COL32(45, 94, 87, 255) : ImGui::GetColorU32(
		ImGui::IsItemHovered() ? ImGuiCol_HeaderHovered : ImGuiCol_FrameBg);

	pDraw->AddRectFilled(Pos, ImGui::GetItemRectMax(), Color, 3.f);
	string strName = "비어 있음";

	if (pItem)
	{
		if (auto* pTexture = Doc.Texture(Item_Path(strID)))
		{
			pDraw->AddImage((ImTextureID)(uintptr_t)pTexture, Pos, {Pos.x + fHeight, Pos.y + fHeight});
		}

		const int iLevel = Profile.at("items").at(strID).at("enhancement").get<int>();
		strName = (iLevel ? format("+{} ", iLevel) : string{}) + Text_Field(*pItem, "name");
	}

	const float y = Pos.y + (fHeight - ImGui::GetFontSize()) * .5f;
	pDraw->AddText({Pos.x + fHeight + 6, y}, IM_COL32_WHITE, pTitle);
	pDraw->AddText({Pos.x + fHeight + ImGui::GetFontSize() * 4 + 8, y},
		ImGui::GetColorU32(pItem || pDrag ? ImGuiCol_Text : ImGuiCol_TextDisabled), pDrag ? "놓아서 장착" : strName.c_str());

	if (pDrag && ImGui::BeginDragDropTarget())
	{
		if (ImGui::AcceptDragDropPayload("ITEM_BAG"))
		{
			Select_Item(Work, pDrag->szID);
			Test_Command(Doc, Work, [&](auto& Test) { Test.Equip(Work.strItem); });
		}

		ImGui::EndDragDropTarget();
	}
}

static void Draw_Equipment(Studio& Doc, ITEM_WORKBENCH& Work)
{
	const auto& Profile = Work.pPreview->Profile();
	const auto& Stats = Work.pPreview->Stats();
	const auto Pos = ImGui::GetCursorScreenPos();
	const float fSize = min(ImGui::GetContentRegionAvail().x * .39f, 126.f);
	ImGui::Dummy({fSize, fSize});
	auto* pDraw = ImGui::GetWindowDrawList();
	pDraw->AddRectFilled(Pos, {Pos.x + fSize, Pos.y + fSize}, IM_COL32(23, 30, 40, 255), 6.f);

	if (Work.iJob == 0)
	{
		const auto& strHair = Text_Field(Profile, "hair");
		const auto strAnchor = Client::CImperialKnight::Get_AnchorPart(Text_Field(Profile, "weapon"));
		struct REGION { float x, y, w, h; };

		for (const auto& Part : {string("base"), strHair.empty() ? string("default") : strHair, strAnchor})
		{
			const auto Rect = Client::CImperialKnight::Get_AnchorRect(REGION{Pos.x, Pos.y, fSize, fSize}, Part);

			if (auto* pImage = Doc.Texture("Appearance/" + Part + "0.png"))
			{
				pDraw->AddImage((ImTextureID)(uintptr_t)pImage, {Rect.x, Rect.y}, {Rect.x + Rect.w, Rect.y + Rect.h});
			}
		}
	}
	else
	{
		const auto strIdle = Client::CSpriteAsset::Equipped_IdleID(
			Work.iJob == 1 ? "diver" : "keeper", Text_Field(Profile, "weapon"));

		if (auto* pImage = Doc.Texture(Client::CSpriteAsset::Idle_Path(strIdle)))
		{
			pDraw->AddImage((ImTextureID)(uintptr_t)pImage, Pos, {Pos.x + fSize, Pos.y + fSize});
		}
	}

	ImGui::SameLine();
	ImGui::BeginGroup();
	ImGui::Text("장비 위력  %+d", Work.pPreview->Power());
	ImGui::Text("장비 점수  %d", Stats[Shared::STAT::SCORE]);
	ImGui::Text("물리 공격  %d", Stats[Shared::STAT::PHYSICAL_ATTACK]);
	ImGui::Text("명성       %d", Stats[Shared::STAT::FAME]);
	ImGui::Text("기본 공격 피해  %d", Work.pPreview->Damage());
	ImGui::SetItemTooltip("현재 장비로 기본 공격을 한 번 사용할 때의 PvE 피해입니다.");
	ImGui::EndGroup();

	Draw_EquipmentSlot(Doc, Work, "weapon", "무기");
	Draw_EquipmentSlot(Doc, Work, "equipped", "장신구");
	Draw_EquipmentSlot(Doc, Work, "hair", "머리");
}

static void Sync_Bag(array<string, 48>& Cells, const Json& Profile)
{
	for (auto& strID : Cells)
	{
		if (Bag_Count(Profile, strID) <= 0)
		{
			strID.clear();
		}
	}

	for (const auto& [strID, Item] : Profile.at("items").items())
	{
		if (Bag_Count(Profile, strID) > 0 && find(Cells.begin(), Cells.end(), strID) == Cells.end())
		{
			auto Empty = find(Cells.begin(), Cells.end(), "");

			if (Empty != Cells.end())
			{
				*Empty = strID;
			}
		}
	}
}

static void Draw_Bag(Studio& Doc, ITEM_WORKBENCH& Work)
{
	const auto& Profile = Work.pPreview->Profile();
	auto& Cells = Work.Cells.at(Work.iJob);

	Sync_Bag(Cells, Profile);

	const auto Pos = ImGui::GetCursorScreenPos();
	const auto fStep = clamp(ImGui::GetContentRegionAvail().x / 8.f, 20.f, 44.f);
	auto* pDraw = ImGui::GetWindowDrawList();

	for (int i = 0; i < 48; ++i)
	{
		const ImVec2 Min{Pos.x + (i % 8) * fStep, Pos.y + (i / 8) * fStep};
		const ImVec2 Max{Min.x + fStep - 2.f, Min.y + fStep - 2.f};
		auto& strID = Cells.at(i);
		const auto* pBox = Box_Name(strID);
		ImGui::PushID(i);
		ImGui::SetCursorScreenPos(Min);

		if (ImGui::InvisibleButton("##Bag", {fStep - 2.f, fStep - 2.f}) && !strID.empty())
		{
			Select_Item(Work, pBox ? Shared::Box_Weapon(strID, Work.iJob) : strID);
		}

		pDraw->AddRectFilled(Min, Max, IM_COL32(21, 29, 40, 255), 3.f);

		if (!strID.empty())
		{
			if (auto* pImage = Doc.Texture(Item_Path(strID)))
			{
				pDraw->AddImage((ImTextureID)(uintptr_t)pImage, Min, Max);
			}

			const int iCount = Bag_Count(Profile, strID);

			if (iCount > 1)
			{
				pDraw->AddText(Min, IM_COL32_WHITE, to_string(iCount).c_str());
			}

			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s   × %d\n가방 %d번 · 드래그로 이동", pBox ? pBox : strID.c_str(), iCount, i + 1);
			}

			if (ImGui::BeginDragDropSource())
			{
				ITEM_DRAG Drag{Work.iJob, i};
				strID.copy(Drag.szID, size(Drag.szID) - 1);
				ImGui::SetDragDropPayload("ITEM_BAG", &Drag, sizeof(Drag));
				Draw_Icon(Doc, strID, 32);
				ImGui::EndDragDropSource();
			}
		}

		if (ImGui::BeginDragDropTarget())
		{
			if (const auto* pPayload = ImGui::AcceptDragDropPayload("ITEM_BAG"))
			{
				const auto& Drag = *static_cast<const ITEM_DRAG*>(pPayload->Data);

				if (Is_BagSource(Drag, Work.iJob, Cells, Profile))
				{
					swap(strID, Cells.at(Drag.iCell));
				}
			}

			ImGui::EndDragDropTarget();
		}

		if (Work.strItem == strID)
		{
			pDraw->AddRect(Min, Max, IM_COL32(243, 191, 104, 255), 3.f);
		}

		ImGui::PopID();
	}
}

static void Draw_Profile(Studio& Doc, ITEM_WORKBENCH& Work)
{
	if (Work.bRefresh)
	{
		Refresh_Preview(Doc, Work);
	}

	if (!Work.strError.empty())
	{
		ImGui::TextWrapped("%s", Work.strError.c_str());
		return;
	}

	auto& Preview = *Work.pPreview;
	ImGui::SeparatorText("연습 캐릭터 · 메모리 DB");

	const auto& Profile = Preview.Profile();
	ImGui::Text("%lld G     %lld 세라", Profile.at("gold").get<int64_t>(), Profile.at("sera").get<int64_t>());
	Draw_Equipment(Doc, Work);

	if (ImGui::Button("연습 재화 추가"))
	{
		Test_Command(Doc, Work, [](auto& Test) { Test.Grant(); });
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(!Preview.Can_Retry());

	if (ImGui::Button("동일 번호 재요청"))
	{
		Test_Command(Doc, Work, [](auto& Test) { Test.Retry(); });
	}

	ImGui::EndDisabled();
	ImGui::SetItemTooltip("마지막 구매·강화 주문 또는 지급 이벤트의 중복 처리를 확인합니다.");
	ImGui::TextWrapped("%s", Preview.Result().empty() ? "품목을 구매하거나 지급한 뒤 장착하세요." : Preview.Result().c_str());
	ImGui::SeparatorText("가방 8 × 6 · 드래그로 이동 또는 장착");
	Draw_Bag(Doc, Work);

	for (const auto* pBox : {Shared::PARADOX_BOX, Shared::VENUS_BOX})
	{
		const int iCount = Bag_Count(Profile, pBox);

		if (iCount > 0 && ImGui::Button(format("{} 개봉 ({}개 보유)", Box_Name(pBox), iCount).c_str()))
		{
			Test_Command(Doc, Work, [&](auto& Test) {
				Test.Order(pBox, false);

				if (Bag_Count(Test.Profile(), pBox) < iCount)
				{
					Select_Item(Work, Shared::Box_Weapon(pBox, Work.iJob));
				}
			});
		}
	}
}

static void Draw_Enhancement(Studio& Doc, ITEM_WORKBENCH& Work)
{
	ImGui::TextWrapped("비용은 성공과 실패 모두 차감합니다. 실패하면 단계가 유지됩니다. 성공률은 10,000분율입니다.");

	if (!ImGui::BeginTable("##Steps", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV))
	{
		return;
	}

	ImGui::TableSetupColumn("단계", ImGuiTableColumnFlags_WidthFixed, 54.f);

	for (const char* pLabel : {"골드", "성공 확률", "성공률", "누적 위력"})
	{
		ImGui::TableSetupColumn(pLabel);
	}

	ImGui::TableHeadersRow();
	auto& Steps = Doc.game.at("enhancement");

	for (size_t i = 0; i < Steps.size(); ++i)
	{
		auto& Step = Steps.at(i);
		ImGui::PushID(static_cast<int>(i));
		ImGui::TableNextColumn();
		ImGui::Text("+%d", static_cast<int>(i + 1));
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-1);
		Edit_Number(Doc, Work, "##cost", Step.at("cost"), 1, 1000000);
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-1);
		Edit_Number(Doc, Work, "##chance", Step.at("chance"), 0, 10000);
		ImGui::TableNextColumn();
		ImGui::Text("%.2f%%", Step.at("chance").get<int>() / 100.);
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-1);

		const int iMin = i ? Steps.at(i - 1).at("power").get<int>() : 0;
		const int iMax = i + 1 < Steps.size() ? Steps.at(i + 1).at("power").get<int>() : 1000000;

		Edit_Number(Doc, Work, "##power", Step.at("power"), iMin, iMax);
		ImGui::PopID();
	}

	ImGui::EndTable();
	ImGui::BeginDisabled(Steps.size() >= 255);

	if (ImGui::Button("마지막 단계 복제"))
	{
		const auto Last = Steps.back();
		Steps.push_back(Last);
		Mark_Edit(Doc, Work);
	}

	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(Steps.size() <= 1);

	if (ImGui::Button("마지막 단계 삭제"))
	{
		Steps.erase(Steps.end() - 1);
		Mark_Edit(Doc, Work);
	}

	ImGui::EndDisabled();
	ImGui::SetItemTooltip("이미 보유한 강화 단계는 유지하고 위력만 새 상한까지 적용합니다.");
	ImGui::SeparatorText("장착 무기");

	if (!Work.strError.empty())
	{
		return;
	}

	const auto strID = Text_Field(Work.pPreview->Profile(), "weapon");

	if (strID.empty())
	{
		ImGui::TextWrapped("아이템 · 상점에서 무기를 구입하거나 지급한 뒤 장착하세요.");
		return;
	}

	Draw_Icon(Doc, strID, 38.f);
	ImGui::SameLine();

	const int iLevel = Work.pPreview->Profile().at("items").at(strID).at("enhancement").get<int>();
	ImGui::Text("+%d  %s   명성 %+d", iLevel, strID.c_str(), Shared::Weapon_Info(strID, iLevel).iFame);
	ImGui::SameLine();

	if (ImGui::Button("강화 시도"))
	{
		Test_Command(Doc, Work, [&](auto& Preview) { Preview.Order(strID, true); });
	}
}

static void Draw_MichaelaRewards(Studio& Doc, ITEM_WORKBENCH& Work)
{
	auto& Pool = Doc.game.at("bossRewards").at("michaela");
	vector<size_t> Rows;
	set<string> Registered;
	int iTotal = 0;

	for (size_t i = 0; i < Pool.size(); ++i)
	{
		const auto& strID = Text_Field(Pool.at(i), "item");
		Registered.insert(strID);

		const auto* pItem = Find_Item(Doc, strID);

		if (pItem && Job_Index(*pItem) == Work.iJob)
		{
			Rows.push_back(i);
			iTotal += Pool.at(i).at("weight").get<int>();
		}
	}

	ImGui::Text("직업별 무기 %d개   가중치 합계 %d", static_cast<int>(Rows.size()), iTotal);
	optional<size_t> Remove;

	for (const size_t i : Rows)
	{
		auto& Row = Pool.at(i);
		const auto& strID = Text_Field(Row, "item");
		ImGui::PushID(strID.c_str());
		Draw_Icon(Doc, strID, 32.f);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(88.f);
		Edit_Number(Doc, Work, "##Weight", Row.at("weight"), 1, 1000000);
		ImGui::SameLine();
		ImGui::Text("%6.2f%%", 100. * Row.at("weight").get<int>() / iTotal);
		ImGui::SameLine();
		ImGui::BeginDisabled(Rows.size() < 2);

		if (ImGui::SmallButton("제외"))
		{
			Remove = i;
		}

		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::TextUnformatted(Text_Field(*Find_Item(Doc, strID), "name").c_str());
		ImGui::PopID();
	}

	if (Remove)
	{
		Pool.erase(Pool.begin() + *Remove);
		Mark_Edit(Doc, Work);
	}

	if (ImGui::BeginCombo("##NewWeapon", "후보 무기 추가"))
	{
		bool bAvailable = false;

		for (const auto& Item : Doc.game.at("items"))
		{
			const auto& strID = Text_Field(Item, "id");

			if (Item.value("kind", "") != "weapon" || Job_Index(Item) != Work.iJob || Registered.contains(strID))
			{
				continue;
			}

			bAvailable = true;

			if (ImGui::Selectable((Text_Field(Item, "name") + "##" + strID).c_str()))
			{
				Pool.push_back(Json{{"item", strID}, {"weight", 1000}});
				Mark_Edit(Doc, Work);
			}
		}

		if (!bAvailable)
		{
			ImGui::TextDisabled("해당 직업의 모든 무기가 등록됨");
		}

		ImGui::EndCombo();
	}

	if (ImGui::Button("클리어 보상 추첨 · 지급"))
	{
		Test_Command(Doc, Work, [&](auto& Preview) { Select_Item(Work, Preview.Draw_Reward("michaela")); });
	}
}

static void Draw_Rewards(Studio& Doc, ITEM_WORKBENCH& Work)
{
	ImGui::RadioButton("미카엘라", &Work.iBoss, 0);
	ImGui::SameLine();
	ImGui::RadioButton("베누스 최종 관문", &Work.iBoss, 1);
	ImGui::SameLine();
	ImGui::RadioButton("역설의 미궁", &Work.iBoss, 2);

	if (!Work.iBoss)
	{
		Draw_MichaelaRewards(Doc, Work);
	}
	else
	{
		const bool bVenus = Work.iBoss == 1;
		const string strBox = bVenus ? Shared::VENUS_BOX : Shared::PARADOX_BOX;
		const string strWeapon = Shared::Box_Weapon(strBox, Work.iJob);
		const auto* pWeapon = Find_Item(Doc, strWeapon);
		ImGui::SeparatorText("클리어 보상");
		Draw_Icon(Doc, strBox, 32.f);
		ImGui::SameLine();
		ImGui::Text("%s 1개", Box_Name(strBox));
		ImGui::Text("HP 회복 포션 %d개%s", bVenus ? Shared::VENUS_POTIONS : Shared::PARADOX_POTIONS,
			bVenus ? " · 조각난 찬사의 비단 1개" : "");

		if (ImGui::Button("클리어 보상 지급"))
		{
			Test_Command(Doc, Work, [&](auto& Preview) { Preview.Draw_Reward(bVenus ? "venus" : "paradox"); });
		}

		ImGui::SeparatorText("가방에서 상자를 열면 받는 무기");
		Draw_Icon(Doc, strWeapon, 32.f);
		ImGui::SameLine();
		ImGui::TextWrapped("%s   명성 %+d", pWeapon ? Text_Field(*pWeapon, "name").c_str() : strWeapon.c_str(),
			Shared::Weapon_Info(strWeapon).iFame);
	}

	ImGui::SeparatorText("몬스터 개인 드롭 · 클리어 보상과 별도");

	const char* Keys[] = {"crab", "wisp", "warden"};
	const char* Names[] = {"고블린", "고블린 궁수", "미카엘라"};
	ImGui::Combo("몬스터", &Work.iMonster, Names, IM_ARRAYSIZE(Names));
	auto& Monster = Doc.game.at("monsters").at(Keys[Work.iMonster]);

	if (ImGui::BeginCombo("품목", Text_Field(Monster, "drop").c_str()))
	{
		for (const auto& Item : Doc.game.at("items"))
		{
			// 이 드롭은 전 직업이 받는다. 다른 직업의 무기나 전용 헤어를 확정 지급하지 않는다.
			if (Job_Index(Item) >= 0)
			{
				continue;
			}

			const auto& strID = Text_Field(Item, "id");

			if (ImGui::Selectable((Text_Field(Item, "name") + "##" + strID).c_str(), Monster.at("drop") == strID))
			{
				Monster.at("drop") = strID;
				Mark_Edit(Doc, Work);
			}
		}

		ImGui::EndCombo();
	}

	Edit_Number(Doc, Work, "골드", Monster.at("reward"), 0, 1000000);
	Draw_Icon(Doc, Text_Field(Monster, "drop"), 32.f);
	ImGui::SameLine();

	if (ImGui::Button("드롭 획득 시험"))
	{
		Test_Command(Doc, Work, [&](auto& Preview) {
			Select_Item(Work, Text_Field(Monster, "drop"));
			Preview.Collect(Work.strItem, Monster.at("reward").get<int>());
		});
	}
}

static void Draw_Stats(Studio& Doc, ITEM_WORKBENCH& Work)
{
	if (!Work.strError.empty())
	{
		return;
	}

	auto& Preview = *Work.pPreview;
	ImGui::TextWrapped("용투장 11부위는 기본 보유 장비입니다. 부위를 눌러 착용 상태와 능력치 변화를 확인하세요.");
	auto* pSheet = Doc.Texture("UI/Inventory/DragonEquipment.png");
	const auto fSize = clamp((ImGui::GetContentRegionAvail().x - 6 * ImGui::GetStyle().ItemSpacing.x) / 6.f, 24.f, 56.f);

	for (size_t i = 0; i < Shared::EPIC_COUNT; ++i)
	{
		if (i % 6)
		{
			ImGui::SameLine();
		}

		const bool bEquipped = (Preview.Stats().epicMask & (1u << i)) != 0;
		ImGui::PushID(static_cast<int>(i));

		const ImVec2 Pos = ImGui::GetCursorScreenPos();

		if (ImGui::InvisibleButton("##Equip", {fSize, fSize}))
		{
			Test_Command(Doc, Work, [&](auto& Test) { Test.Equip("dragon:" + to_string(i)); });
		}

		const ImVec2 End{Pos.x + fSize, Pos.y + fSize};

		if (pSheet)
		{
			const float fWidth = 1.f / Shared::EPIC_COUNT;
			ImGui::GetWindowDrawList()->AddImage((ImTextureID)(uintptr_t)pSheet, Pos, End,
				{i * fWidth, 0.f}, {(i + 1) * fWidth, 1.f}, bEquipped ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 65));
		}

		const auto& Part = Shared::Epic_Items().at(i);
		const auto Name = fs::path(Part.name).u8string();
		ImGui::SetItemTooltip("%s · %s\n명성 %+d  세트 %+d  힘 %+d", reinterpret_cast<const char*>(Name.c_str()),
			bEquipped ? "장착" : "해제", Part.fame + Part.bonusFame, Part.points, Part.strength);
		ImGui::PopID();
	}

	ImGui::SeparatorText("기본 11부위와 비교 · 동일한 무기와 장신구");
	using S = Shared::STAT;
	const auto& Standard = Preview.Standard();
	const auto& Stats = Preview.Stats();
	const pair<const char*, S> Fields[] = {
		{"장비 점수", S::SCORE}, {"세트 포인트", S::SET_POINTS}, {"명성", S::FAME}, {"힘", S::STRENGTH},
		{"지능", S::INTELLIGENCE}, {"최대 HP", S::MAX_HP}, {"물리 공격력", S::PHYSICAL_ATTACK},
		{"마법 공격력", S::MAGIC_ATTACK}, {"물리 방어력", S::PHYSICAL_DEFENSE}, {"마법 방어력", S::MAGIC_DEFENSE},
		{"공격력 증가", S::ATTACK_INCREASE}, {"최종 데미지", S::FINAL_DAMAGE}
	};

	if (ImGui::BeginTable("##Stats", 4, ImGuiTableFlags_RowBg))
	{
		for (const char* pColumn : {"능력치", "전체 착용", "현재", "차이"})
		{
			ImGui::TableSetupColumn(pColumn);
		}

		ImGui::TableHeadersRow();

		for (const auto& [pLabel, Stat] : Fields)
		{
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(pLabel);

			for (int iValue : {Standard[Stat], Stats[Stat], Stats[Stat] - Standard[Stat]})
			{
				ImGui::TableNextColumn();

				if (Stat == S::ATTACK_INCREASE || Stat == S::FINAL_DAMAGE)
				{
					ImGui::Text("%.2f%%", iValue / 100.);
				}
				else
				{
					ImGui::Text("%d", iValue);
				}
			}
		}

		ImGui::EndTable();
	}
}

enum class ITEM_TAB { CATALOG, ENHANCEMENT, REWARDS, STATS };

static void Draw_ItemPage(Studio& Doc, ITEM_WORKBENCH& Work, ITEM_TAB ePage)
{
	for (int i = 0; i < 3; ++i)
	{
		if (i)
		{
			ImGui::SameLine();
		}

		if (ImGui::RadioButton(Text_Field(Doc.game.at("classes").at(i), "name").c_str(), &Work.iJob, i))
		{
			Select_Item(Work, Shared::Starter_Weapon(i));
			Work.bRefresh = true;
		}
	}

	if (ImGui::GetContentRegionAvail().x > 840.f)
	{
		ImGui::SameLine();
	}

	if (ImGui::Button("연습 초기화"))
	{
		Work.pPreview.reset();
		Work.Cells = {};
		Work.bRefresh = true;
	}

	ImGui::SetItemTooltip("세 직업의 연습 잔고와 가방을 비웁니다. 편집 중인 문서는 유지합니다.");
	ImGui::SameLine();

	if (ImGui::Button("저작본 저장"))
	{
		Doc.Save();
	}

	ImGui::SameLine();

	if (ImGui::Button("저장 후 Cook"))
	{
		Doc.Cook();
	}

	ImGui::SetItemTooltip("수정한 모든 문서를 저장하고 게시합니다. 게임과 서버를 다시 시작하세요.");
	ImGui::SameLine();
	ImGui::TextDisabled("%s", Doc.dirtyGame ? "저작본 수정 중" : "가방은 연습 전용");

	if (Work.bRefresh)
	{
		Refresh_Preview(Doc, Work);
	}

	if (!Work.strError.empty())
	{
		ImGui::TextWrapped("%s", Work.strError.c_str());
	}

	const bool bCatalog = ePage == ITEM_TAB::CATALOG;
	const bool bWide = ImGui::GetContentRegionAvail().x >= (bCatalog ? 890.f : 760.f);

	if (bWide)
	{
		if (!ImGui::BeginTable("##ItemPanel", bCatalog ? 3 : 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			return;
		}

		if (bCatalog)
		{
			ImGui::TableSetupColumn("검색", ImGuiTableColumnFlags_WidthStretch, .8f);
		}

		ImGui::TableSetupColumn("편집", ImGuiTableColumnFlags_WidthStretch, bCatalog ? 1.1f : 1.5f);
		ImGui::TableSetupColumn("연습", ImGuiTableColumnFlags_WidthStretch, 1.1f);
	}

	if (bCatalog)
	{
		if (bWide)
		{
			ImGui::TableNextColumn();
		}

		if (ImGui::BeginChild("##Items", {0, bWide ? 0.f : 245.f}, ImGuiChildFlags_Borders))
		{
			Draw_Catalog(Doc, Work);
		}

		ImGui::EndChild();
	}

	if (bWide)
	{
		ImGui::TableNextColumn();
	}

	if (ImGui::BeginChild("##ItemDetails", {0, bWide ? 0.f : 500.f}, ImGuiChildFlags_Borders))
	{
		switch (ePage)
		{
		case ITEM_TAB::CATALOG: Draw_Item(Doc, Work); break;
		case ITEM_TAB::ENHANCEMENT: Draw_Enhancement(Doc, Work); break;
		case ITEM_TAB::REWARDS: Draw_Rewards(Doc, Work); break;
		case ITEM_TAB::STATS: Draw_Stats(Doc, Work); break;
		}
	}

	ImGui::EndChild();

	if (bWide)
	{
		ImGui::TableNextColumn();
	}

	if (ImGui::BeginChild("##Profile", {0, bWide ? 0.f : 640.f}, ImGuiChildFlags_Borders))
	{
		Draw_Profile(Doc, Work);
	}

	ImGui::EndChild();

	if (bWide)
	{
		ImGui::EndTable();
	}
}

void Draw_ItemWorkbench(Studio& Doc)
{
	auto& Work = Get_Workbench(Doc);
	const char* Labels[] = {"아이템 · 상점", "무기 강화", "클리어 보상", "장비 · 스탯"};

	for (int i = 0; i < IM_ARRAYSIZE(Labels); ++i)
	{
		if (ImGui::BeginTabItem(Labels[i], nullptr, Work.bFocus && !i ? ImGuiTabItemFlags_SetSelected : 0))
		{
			Draw_ItemPage(Doc, Work, static_cast<ITEM_TAB>(i));
			ImGui::EndTabItem();
		}
	}

	Work.bFocus = false;
}

// 저장본을 건드리지 않고, 연습 DB에서 가격·추첨·장착·강화 실패와 동일 영수증 재요청을 검증한다.
void Check_ItemWorkbench(const Json& Game)
{
	auto Draft = Game;
	auto& Steps = Draft.at("enhancement");
	Steps = Json::array({{{"cost", 15}, {"chance", 10000}, {"power", 2}},
		{{"cost", 20}, {"chance", 0}, {"power", 9}}});

	for (auto& Item : Draft.at("items"))
	{
		if (Item.at("id") == "odyssey")
		{
			Item.at("price") = 31;
			Item.at("power") = 13;
		}
	}

	CItemPreview Preview(Draft, 0);

	if (Preview.Profile().at("weapon") != Shared::Starter_Weapon(0) || Bag_Count(Preview.Profile(), "anchor") != 0)
	{
		throw runtime_error("아이템 연습 · 최초 무기 장착 오류");
	}

	Preview.Order("odyssey", false);
	Preview.Retry();
	array<string, 48> Cells;

	Sync_Bag(Cells, Preview.Profile());

	const ITEM_DRAG First{0, 0, "odyssey"};

	if (!Is_BagSource(First, 0, Cells, Preview.Profile()) || Is_BagSource(First, 1, Cells, Preview.Profile()))
	{
		throw runtime_error("아이템 연습 · 가방 소유자 확인 오류");
	}

	swap(Cells.front(), Cells.back());

	const ITEM_DRAG Moved{0, 47, "odyssey"};

	if (Is_BagSource(First, 0, Cells, Preview.Profile()) || !Is_BagSource(Moved, 0, Cells, Preview.Profile()))
	{
		throw runtime_error("아이템 연습 · 이동한 가방 칸 확인 오류");
	}

	Preview.Equip("odyssey");

	if (Preview.Power() != 13 || Preview.Profile().at("gold") != 469 || Is_BagSource(Moved, 0, Cells, Preview.Profile()))
	{
		throw runtime_error("아이템 연습 · 구매 가격 또는 장착 위력 오류");
	}

	const auto Unenhanced = Preview.Stats();
	const auto iDamage = Preview.Damage();
	Preview.Order("odyssey", true);
	Preview.Order("odyssey", true);
	Preview.Retry();

	if (Preview.Power() != 15 || Preview.Profile().at("gold") != 434 ||
		Preview.Profile().at("items").at("odyssey").at("enhancement") != 1 ||
		Preview.Stats()[Shared::STAT::SCORE] != Unenhanced[Shared::STAT::SCORE] + 2 ||
		Preview.Stats()[Shared::STAT::FAME] != Unenhanced[Shared::STAT::FAME] + 20 ||
		Preview.Damage() != iDamage + 2)
	{
		throw runtime_error("아이템 연습 · 강화 단계 유지 또는 실패 비용 오류");
	}

	const auto Before = Preview.Stats();
	Preview.Equip("dragon:6");

	if (Before.epicMask == Preview.Stats().epicMask || Before[Shared::STAT::FAME] <= Preview.Stats()[Shared::STAT::FAME])
	{
		throw runtime_error("아이템 연습 · 용투장 착용 비교 실패");
	}

	Preview.Equip("dragon:6");

	for (int iJob = 0; iJob < 3; ++iJob)
	{
		Preview.Apply(Draft, iJob);

		if (iJob && Preview.Profile().at("weapon") != Shared::Starter_Weapon(iJob))
		{
			throw runtime_error("아이템 연습 · 초기 직업 무기 오류");
		}

		for (const auto* pBox : {Shared::PARADOX_BOX, Shared::VENUS_BOX})
		{
			const bool bVenus = string_view(pBox) == Shared::VENUS_BOX;
			const auto strWeapon = Shared::Box_Weapon(pBox, iJob);
			const auto& Profile = Preview.Profile();
			const auto iPotions = Bag_Count(Profile, "potion");
			const auto iSilk = Bag_Count(Profile, SILK_ITEM_ID);
			Preview.Draw_Reward(bVenus ? "venus" : "paradox");
			Preview.Retry();

			if (Bag_Count(Profile, pBox) != 1 || Bag_Count(Profile, strWeapon) != 0 ||
				Bag_Count(Profile, "potion") != iPotions + (bVenus ? Shared::VENUS_POTIONS : Shared::PARADOX_POTIONS) ||
				Bag_Count(Profile, SILK_ITEM_ID) != iSilk + int(bVenus))
			{
				throw runtime_error("아이템 연습 · 상자와 소모품 지급 오류");
			}

			Preview.Order(pBox, false);
			Preview.Retry();

			if (Bag_Count(Profile, pBox) != 0 || Bag_Count(Profile, strWeapon) != 1)
			{
				throw runtime_error("아이템 연습 · 상자 개봉과 직업 무기 지급 오류");
			}

			Preview.Equip(strWeapon);

			const auto Base = Shared::Calculate_Stats(Shared::Base_Stats(static_cast<uint8_t>(iJob)), Preview.Power(), 1, 1);

			if (Profile.at("weapon") != strWeapon || Preview.Stats() != Preview.Standard() ||
				Preview.Stats()[Shared::STAT::FAME] != Base[Shared::STAT::FAME] + Shared::Weapon_Info(strWeapon).iFame)
			{
				throw runtime_error("아이템 연습 · 상자 무기의 명성 반영 오류");
			}
		}
	}
}

NS_END
