#include "UIRaidInfo.h"
#include "GameInstance.h"
#include "PlayerController.h"
#include "Shared_Defines.h"

NS_BEGIN(Client)

static constexpr uint32_t g_iPanelInk = 0x101825;
static constexpr uint32_t g_iPanelSurface = 0x192B3B;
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

static wstring Tick_Seconds(int iTick)
{
	const int iFraction = (iTick % Dnf::TicksPerSecond) * 100 / Dnf::TicksPerSecond;

	return to_wstring(iTick / Dnf::TicksPerSecond) + L"." + (iFraction < 10 ? L"0" : L"") + to_wstring(iFraction) +
		   L"초";
}

void CUIRaidInfo::Draw_Content()
{
	const auto& Boss = m_Data.at("monsters").at("warden");
	const auto& Patterns = m_Data.at("patterns");
	const string strDrop = Boss.at("drop").get<string>();
	const int iPages = (static_cast<int>(Patterns.size()) + 2) / 3;
	const int iPage = clamp(m_iRaidPage, 0, max(0, iPages - 1));

	Draw_Card({144, 55, 992, 609});
	Text(Read_Name(m_Data.at("maps").at("vault")) + L"   /   패턴 정보", {179, 77, 708, 50}, 27, g_iPanelPaper);
	Draw_Button({973, 80, 122, 39}, L"닫기   Esc", WINDOW_ACTION::CLOSE_PANEL);
	Fill({178, 145, 264, 298}, g_iPanelInk);
	Sprite("warden", {207, 152, 205, 205});
	Text(Read_Name(Boss), {182, 365, 256, 37}, 19, g_iPanelGold, Engine::TEXT_ALIGN::CENTER);
	Text(L"HP    " + Number(Boss, "hp"), {182, 402, 256, 30}, 16, g_iPanelSoft, Engine::TEXT_ALIGN::CENTER);
	Text(L"예상 전리품", {178, 462, 236, 32}, 16, g_iPanelSoft);
	Sprite(strDrop, {179, 506, 50, 50});
	Text(Get_ItemName(strDrop), {243, 500, 199, 32}, 17, g_iPanelGold);
	Text(L"+ " + Number(Boss, "reward") + L" G", {243, 531, 199, 28}, 15, g_iPanelSoft);
	Text(L"주요 패턴", {478, 142, 240, 39}, 21, g_iPanelPaper);
	Text(L"반복 주기   " + Tick_Seconds(m_Data.at("period")), {819, 146, 270, 32}, 16, g_iPanelMint,
		 Engine::TEXT_ALIGN::RIGHT);

	for (int row = 0; row < 3; ++row)
	{
		const size_t iPattern = static_cast<size_t>(iPage * 3 + row);

		if (iPattern >= Patterns.size())
		{
			break;
		}

		const auto& Pattern = Patterns.at(iPattern);
		const int iBegin = Pattern.at("at");
		const int iWindup = Pattern.at("windup");
		const f32_t y = 187.f + row * 96;

		Fill({477, y, 614, 91}, g_iPanelSurface);
		Text(Read_Name(Pattern), {496, y + 6, 357, 33}, 19, g_iPanelPaper);
		Text(Pattern.at("target") == "all" ? L"생존자 전원" : L"첫 생존자", {850, y + 7, 220, 30}, 15, g_iPanelMint,
			 Engine::TEXT_ALIGN::RIGHT);

		const wstring strTiming = L"전조 " + Tick_Seconds(iBegin) + L"     판정 " + Tick_Seconds(iBegin + iWindup);

		Text(strTiming, {496, y + 48, 318, 32}, 15, g_iPanelSoft);

		const string strRadius = Pattern.at("radius").dump();

		Text(L"반경 " + To_Wide(strRadius) + L"칸   /   피해 " + Number(Pattern, "damage"), {815, y + 48, 254, 32}, 15,
			 g_iPanelGold, Engine::TEXT_ALIGN::RIGHT);
	}

	if (iPages > 1)
	{
		Draw_Button({735, 479, 89, 34}, L"이전", WINDOW_ACTION::RAID_PAGE, iPage - 1, false, iPage > 0);
		Text(to_wstring(iPage + 1) + L" / " + to_wstring(iPages), {827, 479, 86, 34}, 15, g_iPanelPaper,
			 Engine::TEXT_ALIGN::CENTER);
		Draw_Button({916, 479, 89, 34}, L"다음", WINDOW_ACTION::RAID_PAGE, iPage + 1, false, iPage + 1 < iPages);
	}

	Draw_WeaponRewards();
}

// 바닥 전리품과 별개로 미카엘라 승리 때 한 개를 지급한다. 순서와 직업은 서버 추첨표를 따른다.
void CUIRaidInfo::Draw_WeaponRewards()
{
	const auto& Items = m_Data.at("items");
	f32_t x = 478.f;
	string strHover;

	for (const auto& Entry : m_Data.at("bossRewards").at("michaela"))
	{
		const auto& strID = Entry.at("item").get_ref<const string&>();
		const auto Found = find_if(Items.begin(), Items.end(), [&](const auto& Item)
		{
			return Item.at("id") == strID && Item.value("job", -1) == static_cast<int>(State().job);
		});

		if (Found == Items.end() || Entry.at("weight") <= 0)
		{
			continue;
		}

		const WINDOW_RECT Rect{x, 522, 41, 41};

		Sprite(strID, Rect);

		if (Rect.Contains(m_Mouse))
		{
			strHover = strID;
			Frame(Rect, g_iPanelGold, 2);
		}

		x += 48.f;
	}

	if (strHover.empty())
	{
		Text(L"레이드 승리 시 직업 무기 1개 지급  ·  아이콘에 마우스를 올려 확인",
			 {x + 5, 522, 1090.f - x, 41}, 14, g_iPanelSoft);
		return;
	}

	Text(Get_ItemName(strHover), {x + 5, 520, 1090.f - x, 22}, 15, g_iPanelGold);

	const auto strOrigin = Get_ItemOrigin(strHover);

	Text(strOrigin.empty() ? L"레이드 승리 시 추첨" : strOrigin, {x + 5, 543, 1090.f - x, 20}, 13, g_iPanelSoft);
}

void CUIRaidInfo::Command(WINDOW_ACTION action, int index)
{
	if (action == WINDOW_ACTION::RAID_PAGE)
	{
		m_iRaidPage = max(0, index);
	}
	else
	{
		CUIWindow::Command(action, index);
	}
}

NS_END
