#include "UIWindow.h"
#include "CharacterStats.h"

NS_BEGIN(Client)

static constexpr uint32_t g_iEpicGold = 0xFFBD23;
static constexpr uint32_t g_iSetGreen = 0xB4E930;
static constexpr uint32_t g_iOption = 0xFFE9AB;
static constexpr uint32_t g_iEnchant = 0x69FFD1;

// 원작 공개 착용 사례의 표시 전용 정보. 실제 집계에 쓰는 옵션은 Shared::Epic_Items에 있다.
struct EPIC_DESCRIPTION
{
	const wchar_t* grade;
	int durability;
	int buff;
	int levelReduction;
};
static constexpr EPIC_DESCRIPTION g_EpicDescriptions[] = {
	{L"최상급", 60, 10720, 0}, {L"상급", 48, 10720, 0}, {L"최상급", 50, 10720, 0},
	{L"상급", 40, 10720, 0}, {L"상급", 40, 10720, 0}, {L"최상급", 0, 10720, 0},
	{L"하급", 0, 0, 15}, {L"최상급", 0, 11220, 0}, {L"최상급", 0, 10720, 0},
	{L"최상급", 0, 11220, 0}, {L"최상급", 0, 11220, 0}};
static_assert(size(g_EpicDescriptions) == Shared::EPIC_COUNT);

// 장비 창은 실제로 장착한 부위만 그린다. 상점의 세트 도감은 미착용 부위도 흐리게 보여 준다.
// 내 정보에서도 같은 그림을 쓰므로 클릭 영역은 실제로 선택을 받는 창에서 등록한다.
void CUIWindow::Draw_EpicSlot(WINDOW_RECT rect, int index, bool_t selected, bool_t bCatalog)
{
	if (index < 0 || index >= static_cast<int>(Shared::EPIC_COUNT))
	{
		return;
	}

	const bool_t equipped = (State().stats.epicMask & (1u << index)) != 0;
	const bool_t hover = rect.Contains(m_Mouse);

	Fill(rect, 0x100C09);
	if (equipped || bCatalog)
	{
		Draw_EpicIcon(index, {rect.x + 1, rect.y + 1, rect.w - 2, rect.h - 2});
	}

	if (!equipped && bCatalog)
	{
		Fill(rect, 0x070A13, .54f);
	}

	Frame(rect, equipped ? 0xE7AD33 : 0x6B6471);

	if (selected || hover)
	{
		Frame({rect.x - 1, rect.y - 1, rect.w + 2, rect.h + 2}, hover ? 0x73DFFF : 0xFFF2A3, 2);
	}
}

static wstring Epic_Gold(int32_t price)
{
	wstring value = to_wstring(price);

	for (size_t i = value.size(); i > 3; i -= 3)
	{
		value.insert(i - 3, 1, L',');
	}

	return value + L" 골드";
}

// 장비 옵션은 0.01% 단위다. 4570은 45.7%, 4575는 45.75%로 표시한다.
static wstring Epic_Percent(int32_t value)
{
	return format(L"{:.{}f}%", value / 100., value % 10 == 0 ? 1 : 2);
}

void CUIWindow::Draw_EpicTooltip(int index, POINT anchor)
{
	if (index < 0 || index >= static_cast<int>(Shared::EPIC_COUNT))
	{
		return;
	}

	const auto& item = Shared::Epic_Items()[index];
	const auto& description = g_EpicDescriptions[index];
	const bool_t equipped = (State().stats.epicMask & (1u << index)) != 0;

	// 수치가 있는 행만 모은 뒤 같은 행 수로 높이를 정한다. 빈 행은 구분선이다.
	vector<pair<wstring, uint32_t>> rows;
	const auto addStat = [&](const wchar_t* name, int32_t value)
	{
		if (value)
		{
			rows.emplace_back(format(L"{}  {}", name, value), 0xD3BC86);
		}
	};

	if (item.fame)
	{
		auto fame = format(L"모험가 명성  {}", item.fame);

		if (item.bonusFame)
		{
			fame += format(L" + {}", item.bonusFame);
		}

		rows.emplace_back(move(fame), g_iEpicGold);
	}

	if (item.points)
	{
		rows.emplace_back(format(L"세트 포인트  {}", item.points), g_iSetGreen);
	}

	if (item.physicalDefense || item.magicDefense || item.strength || item.intelligence || item.vitality || item.spirit)
	{
		rows.emplace_back(L"", 0);
		addStat(L"물리 방어력", item.physicalDefense);
		addStat(L"마법 방어력", item.magicDefense);
		addStat(L"힘", item.strength);
		addStat(L"지능", item.intelligence);
		addStat(L"체력", item.vitality);
		addStat(L"정신력", item.spirit);
		addStat(L"내구도", description.durability);
		addStat(L"버프력", description.buff);
	}

	if (item.attackIncrease || item.finalDamage || item.element || item.option)
	{
		rows.emplace_back(L"", 0);

		if (item.attackIncrease)
		{
			rows.emplace_back(L"공격력 증가  +" + Epic_Percent(item.attackIncrease), g_iOption);
		}

		if (item.finalDamage)
		{
			rows.emplace_back(L"최종 데미지  " + Epic_Percent(item.finalDamage) + L" 증가", g_iOption);
		}

		if (item.element)
		{
			rows.emplace_back(format(L"모든 속성 강화  +{}", item.element), g_iOption);
		}

		if (item.option && *item.option)
		{
			rows.emplace_back(item.option, g_iOption);
		}
	}

	if (item.enchant)
	{
		rows.emplace_back(L"", 0);
		rows.emplace_back(L"<마법부여>", g_iEpicGold);
		rows.emplace_back(format(L"모든 속성 강화  +{}", item.enchant), g_iEnchant);
	}

	constexpr f32_t width = 328.f, lineHeight = 21.f, separator = 9.f;
	const f32_t header = item.weightGrams || item.price ? 130.f : 109.f;
	f32_t height = header + 12.f;

	for (const auto& row : rows)
	{
		height += row.first.empty() ? separator : lineHeight;
	}

	const f32_t right = f32_t(anchor.x) + 18;
	const f32_t x = clamp(right + width + 6 <= g_iCanvasSizeX ? right : f32_t(anchor.x) - width - 18,
						  6.f, g_iCanvasSizeX - width - 6);
	const f32_t y = clamp(f32_t(anchor.y), 6.f, g_iCanvasSizeY - height - 6);
	const f32_t left = x + 11;
	constexpr f32_t inner = width - 22;
	constexpr auto alignRight = Engine::TEXT_ALIGN::RIGHT;

	Fill({x + 3, y + 3, width, height}, 0x000000, .56f);
	Fill({x, y, width, height}, 0x040406, .97f);
	Frame({x, y, width, height}, 0x514B42);
	Draw_EpicIcon(index, {left, y + 9, 38, 38});
	Text(item.name, {left + 47, y + 5, inner - 47, 24}, 15, g_iEpicGold);
	Text(L"용투장의 난 세트", {left + 47, y + 28, 160, 21}, 14, g_iSetGreen);
	Text(equipped ? L"장착 중" : L"미장착", {left, y + 28, inner, 21}, 13, equipped ? g_iEnchant : 0xB9B1A5,
		 alignRight);
	Fill({left, y + 54, inner, 1}, 0x4A4239);
	Text(item.slot, {left, y + 57, 103, 22}, 14, g_iOption);

	const wstring grade = item.quality >= 0 ? format(L"{} ({}%)", description.grade, item.quality) : description.grade;

	Text(grade, {left + 108, y + 57, 113, 22}, 13, 0xD3BC86);
	Text(L"에픽", {left, y + 57, inner, 22}, 14, g_iEpicGold, alignRight);

	const int reduction = description.levelReduction;
	const wstring level = reduction ? format(L"레벨 제한 {} (115 - {})", 115 - reduction, reduction) : L"레벨 제한 115";

	Text(level, {left, y + 79, 196, 22}, 13, 0x8AD580);
	Text(L"교환불가", {left, y + 79, inner, 22}, 13, 0xFF6550, alignRight);

	if (item.weightGrams)
	{
		const int decimals = item.weightGrams % 100 == 0 ? 1 : item.weightGrams % 10 == 0 ? 2 : 3;

		Text(format(L"{:.{}f}kg", item.weightGrams / 1000., decimals), {left, y + 101, 115, 21}, 13, 0xD3BC86);
	}

	if (item.price)
	{
		Text(Epic_Gold(item.price), {left, y + 101, inner, 21}, 13, 0xD3BC86, alignRight);
	}

	f32_t top = y + header;

	Fill({left, top - 5, inner, 1}, 0x4A4239);

	for (const auto& [label, color] : rows)
	{
		if (label.empty())
		{
			Fill({left, top + 4, inner, 1}, 0x3E3937);
			top += separator;
			continue;
		}

		Text(label, {left, top, inner, lineHeight}, 14, color);
		top += lineHeight;
	}
}

void CUIWindow::Toggle_Epic(int index)
{
	if (index < 0 || index >= static_cast<int>(Shared::EPIC_COUNT))
	{
		return;
	}

	Request_Equipment("dragon:" + to_string(index));
}

NS_END
