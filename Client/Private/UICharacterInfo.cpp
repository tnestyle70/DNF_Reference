#include "UICharacterInfo.h"
#include "GameInstance.h"

NS_BEGIN(Client)

using S = Shared::STAT;
using Align = Engine::TEXT_ALIGN;
static constexpr uint32_t Gold = 0xCAAB71, Green = 0x78BD6C, Gray = 0x99928B, Border = 0x584637;
static constexpr f32_t Width = 339, Height = 572, RowHeight = 18;
static constexpr int VisibleRows = 22;

enum class UNIT { NUMBER, RATE, SIGNED_RATE };
struct STAT_DESC
{
	S id;
	const wchar_t* name;
	const wchar_t* help;
	UNIT unit{UNIT::NUMBER};
};

// 표시 이름과 단위만 클라이언트에서 정한다. 전송 순서가 바뀌면 엉뚱한 설명이 붙기 전에 빌드를 멈춘다.
static constexpr auto Rate = UNIT::RATE, Plus = UNIT::SIGNED_RATE;
static constexpr STAT_DESC Stats[]{
	{S::SCORE, L"장비 점수", L"현재 장착한 장비의 점수입니다."},
	{S::HP, L"HP", L"현재 생명력과 최대 생명력입니다."},
	{S::MAX_HP, L"최대 HP", L"회복할 수 있는 생명력의 상한입니다."},
	{S::MP, L"MP", L"현재 마나와 최대 마나입니다."},
	{S::MAX_MP, L"최대 MP", L"회복할 수 있는 마나의 상한입니다."},
	{S::PHYSICAL_DEFENSE_RATE, L"물리방어율", L"물리 방어력으로 줄이는 피해의 비율입니다.", Rate},
	{S::MAGIC_DEFENSE_RATE, L"마법방어율", L"마법 방어력으로 줄이는 피해의 비율입니다.", Rate},
	{S::STRENGTH, L"힘", L"물리 공격에 영향을 주는 기본 능력치입니다."},
	{S::INTELLIGENCE, L"지능", L"마법 공격에 영향을 주는 기본 능력치입니다."},
	{S::VITALITY, L"체력", L"최대 HP와 물리 방어에 관련된 능력치입니다."},
	{S::SPIRIT, L"정신력", L"최대 MP와 마법 방어에 관련된 능력치입니다."},
	{S::PHYSICAL_ATTACK, L"물리공격", L"물리 공격에 사용하는 공격력입니다."},
	{S::MAGIC_ATTACK, L"마법공격", L"마법 공격에 사용하는 공격력입니다."},
	{S::INDEPENDENT_ATTACK, L"독립공격", L"고정 피해 기술에 사용하는 공격력입니다."},
	{S::PHYSICAL_CRITICAL, L"물리크리티컬", L"물리 공격이 크리티컬로 적중할 확률입니다.", Plus},
	{S::MAGIC_CRITICAL, L"마법크리티컬", L"마법 공격이 크리티컬로 적중할 확률입니다.", Plus},
	{S::ATTACK_SPEED, L"공격 속도", L"공격 동작의 속도 증가율입니다.", Plus},
	{S::CAST_SPEED, L"캐스팅 속도", L"기술을 시전하는 속도 증가율입니다.", Plus},
	{S::MOVE_SPEED, L"이동 속도", L"기본 이동 속도에 더해지는 비율입니다.", Plus},
	{S::FIRE, L"화", L"화속성 공격의 피해를 높이는 속성 강화 수치입니다."},
	{S::WATER, L"수", L"수속성 공격의 피해를 높이는 속성 강화 수치입니다."},
	{S::LIGHT, L"명", L"명속성 공격의 피해를 높이는 속성 강화 수치입니다."},
	{S::DARK, L"암", L"암속성 공격의 피해를 높이는 속성 강화 수치입니다."},
	{S::ATTACK_INCREASE, L"공격력 증가", L"공격력 증가 옵션을 합산한 비율입니다.", Rate},
	{S::ATTACK_AMPLIFY, L"공격력 증폭", L"공격력 증가 효과를 증폭하는 비율입니다.", Rate},
	{S::FINAL_DAMAGE, L"최종 데미지", L"최종 피해에 적용하는 증가율입니다.", Rate},
	{S::FIRE_DAMAGE, L"화속성 피해", L"화속성으로 주는 피해가 증가합니다.", Rate},
	{S::WATER_DAMAGE, L"수속성 피해", L"수속성으로 주는 피해가 증가합니다.", Rate},
	{S::LIGHT_DAMAGE, L"명속성 피해", L"명속성으로 주는 피해가 증가합니다.", Rate},
	{S::DARK_DAMAGE, L"암속성 피해", L"암속성으로 주는 피해가 증가합니다.", Rate},
	{S::BLEED_DAMAGE, L"출혈 피해", L"출혈로 주는 피해가 증가합니다.", Rate},
	{S::POISON_DAMAGE, L"중독 피해", L"중독으로 주는 피해가 증가합니다.", Rate},
	{S::BURN_DAMAGE, L"화상 피해", L"화상으로 주는 피해가 증가합니다.", Rate},
	{S::SHOCK_DAMAGE, L"감전 피해", L"감전으로 주는 피해가 증가합니다.", Rate},
	{S::BLEED_CONVERT, L"출혈 피해 전환", L"공격 피해 중 출혈 피해로 바뀌는 비율입니다.", Rate},
	{S::POISON_CONVERT, L"중독 피해 전환", L"공격 피해 중 중독 피해로 바뀌는 비율입니다.", Rate},
	{S::BURN_CONVERT, L"화상 피해 전환", L"공격 피해 중 화상 피해로 바뀌는 비율입니다.", Rate},
	{S::SHOCK_CONVERT, L"감전 피해 전환", L"공격 피해 중 감전 피해로 바뀌는 비율입니다.", Rate},
	{S::OBJECT_DAMAGE, L"특수 오브젝트 데미지", L"장비 등으로 생긴 특수 오브젝트의 피해 증가율입니다.", Rate},
	{S::FINAL_COOLDOWN, L"최종 쿨타임 감소율", L"감소와 회복 속도를 함께 반영한 재사용 시간 감소율입니다.", Rate},
	{S::COOLDOWN_REDUCTION, L"－ 쿨타임 감소", L"기술의 재사용 대기 시간을 줄이는 비율입니다.", Rate},
	{S::COOLDOWN_RECOVERY, L"－ 쿨타임 회복속도", L"남은 재사용 대기 시간이 흐르는 속도가 증가합니다.", Rate},
	{S::HIT_RATE, L"적중률", L"적을 공격할 때 빗나갈 확률을 줄입니다.", Plus},
	{S::PHYSICAL_DEFENSE, L"물리 방어력", L"받는 물리 피해를 줄이는 방어력입니다."},
	{S::MAGIC_DEFENSE, L"마법 방어력", L"받는 마법 피해를 줄이는 방어력입니다."},
	{S::PHYSICAL_REDUCTION, L"물리 피해 감소", L"받는 물리 피해를 추가로 줄이는 비율입니다.", Rate},
	{S::MAGIC_REDUCTION, L"마법 피해 감소", L"받는 마법 피해를 추가로 줄이는 비율입니다.", Rate},
	{S::FIRE_RESIST, L"화속성 저항", L"받는 화속성 피해를 줄입니다."},
	{S::WATER_RESIST, L"수속성 저항", L"받는 수속성 피해를 줄입니다."},
	{S::LIGHT_RESIST, L"명속성 저항", L"받는 명속성 피해를 줄입니다."},
	{S::DARK_RESIST, L"암속성 저항", L"받는 암속성 피해를 줄입니다."},
	{S::EVASION, L"회피율", L"적의 공격을 피할 확률이 증가합니다.", Plus},
	{S::HP_REGEN, L"HP 회복량", L"일정 시간마다 회복하는 생명력입니다."},
	{S::MP_REGEN, L"MP 회복량", L"일정 시간마다 회복하는 마나입니다."},
	{S::BLEED_RESIST, L"출혈 내성", L"출혈에 대한 저항력입니다.", Rate},
	{S::POISON_RESIST, L"중독 내성", L"중독에 대한 저항력입니다.", Rate},
	{S::BURN_RESIST, L"화상 내성", L"화상에 대한 저항력입니다.", Rate},
	{S::SHOCK_RESIST, L"감전 내성", L"감전에 대한 저항력입니다.", Rate},
	{S::FREEZE_RESIST, L"빙결 내성", L"빙결에 걸릴 확률이 감소합니다.", Rate},
	{S::STUN_RESIST, L"기절 내성", L"기절에 걸릴 확률이 감소합니다.", Rate},
	{S::SLOW_RESIST, L"둔화 내성", L"둔화에 걸릴 확률이 감소합니다.", Rate},
	{S::CURSE_RESIST, L"저주 내성", L"저주에 걸릴 확률이 감소합니다.", Rate},
	{S::BLIND_RESIST, L"암흑 내성", L"암흑에 걸릴 확률이 감소합니다.", Rate},
	{S::PETRIFY_RESIST, L"석화 내성", L"석화에 걸릴 확률이 감소합니다.", Rate},
	{S::SLEEP_RESIST, L"수면 내성", L"수면에 걸릴 확률이 감소합니다.", Rate},
	{S::CONFUSION_RESIST, L"혼란 내성", L"혼란에 걸릴 확률이 감소합니다.", Rate},
	{S::BIND_RESIST, L"구속 내성", L"구속에 걸릴 확률이 감소합니다.", Rate},
	{S::BREAK_RESIST, L"파열 내성", L"파열에 걸릴 확률이 감소합니다.", Rate},
	{S::STIFFNESS, L"경직도", L"공격에 맞은 대상이 경직되는 정도입니다."},
	{S::HIT_RECOVERY, L"히트리커버리", L"공격을 받은 뒤 경직에서 벗어나는 속도입니다."},
	{S::DAMAGE_BONUS, L"데미지 증가", L"공격 시 주는 피해의 증가율입니다.", Rate},
	{S::CRITICAL_BONUS, L"크리티컬 데미지 증가", L"크리티컬 적중 시 피해의 증가율입니다.", Rate},
	{S::EXTRA_DAMAGE, L"추가 데미지", L"기본 피해에 더해 주는 추가 피해의 비율입니다.", Rate},
	{S::ALL_ATTACK_BONUS, L"모든 공격력 증가", L"모든 종류의 공격력이 증가합니다.", Rate},
	{S::PHYSICAL_BONUS, L"물리 공격력 증가", L"물리 공격력의 증가율입니다.", Rate},
	{S::MAGIC_BONUS, L"마법 공격력 증가", L"마법 공격력의 증가율입니다.", Rate},
	{S::INDEPENDENT_BONUS, L"독립 공격력 증가", L"독립 공격력의 증가율입니다.", Rate},
	{S::STRENGTH_BONUS, L"힘 증가", L"기본 능력치 중 힘의 증가율입니다.", Rate},
	{S::INTELLIGENCE_BONUS, L"지능 증가", L"기본 능력치 중 지능의 증가율입니다.", Rate},
	{S::DOT_BONUS, L"지속피해", L"일정 시간에 걸쳐 나누어 주는 피해의 비율입니다.", Rate},
	{S::SET_POINTS, L"세트 포인트", L"장착한 세트 장비의 포인트 합계입니다."},
	{S::FAME, L"모험가 명성", L"현재 장비를 반영한 캐릭터의 명성입니다."},
};
static_assert(size(Stats) == Shared::STAT_COUNT);
static_assert([] {
	for (size_t i = 0; i < size(Stats); ++i)
	{
		if (static_cast<size_t>(Stats[i].id) != i)
		{
			return false;
		}
	}

	return true;
}());

// 빈 줄과 구분선도 한 행을 차지한다. 스크롤 위치는 항상 첫 번째로 보이는 행이다.
static constexpr S Details[]{
	S::SCORE, S::ATTACK_INCREASE, S::ATTACK_AMPLIFY, S::FINAL_DAMAGE, S::FIRE_DAMAGE, S::WATER_DAMAGE,
	S::LIGHT_DAMAGE, S::DARK_DAMAGE, S::BLEED_DAMAGE, S::POISON_DAMAGE, S::BURN_DAMAGE, S::SHOCK_DAMAGE,
	S::BLEED_CONVERT, S::POISON_CONVERT, S::BURN_CONVERT, S::SHOCK_CONVERT, S::OBJECT_DAMAGE,
	S::END, S::FINAL_COOLDOWN, S::COOLDOWN_REDUCTION, S::COOLDOWN_RECOVERY, S::HIT_RATE,
	S::END, S::PHYSICAL_DEFENSE, S::MAGIC_DEFENSE, S::PHYSICAL_REDUCTION, S::MAGIC_REDUCTION, S::FIRE_RESIST,
	S::WATER_RESIST, S::LIGHT_RESIST, S::DARK_RESIST, S::EVASION, S::HP_REGEN, S::MP_REGEN,
	S::END, S::BLEED_RESIST, S::POISON_RESIST, S::BURN_RESIST, S::SHOCK_RESIST, S::FREEZE_RESIST, S::SLOW_RESIST,
	S::STUN_RESIST, S::CURSE_RESIST, S::BLIND_RESIST, S::PETRIFY_RESIST, S::SLEEP_RESIST,
	S::CONFUSION_RESIST, S::BIND_RESIST, S::BREAK_RESIST,
	S::END, S::STIFFNESS, S::HIT_RECOVERY, S::DAMAGE_BONUS, S::CRITICAL_BONUS, S::EXTRA_DAMAGE,
	S::ALL_ATTACK_BONUS, S::PHYSICAL_BONUS, S::MAGIC_BONUS, S::INDEPENDENT_BONUS, S::STRENGTH_BONUS,
	S::INTELLIGENCE_BONUS, S::DOT_BONUS};
static constexpr int LastRow = static_cast<int>(size(Details)) - VisibleRows;

static wstring Value(const Shared::CHARACTER_STATS& stats, S id)
{
	const auto unit = Stats[static_cast<size_t>(id)].unit;
	const int64_t n = stats[id];

	if (id == S::HP || id == S::MP)
	{
		return to_wstring(n) + L"/" + to_wstring(stats[id == S::HP ? S::MAX_HP : S::MAX_MP]);
	}

	if (unit == UNIT::NUMBER)
	{
		return to_wstring(n);
	}

	// 0.01% 단위의 정수라서 실수로 바꾸지 않고 소수 둘째 자리까지 유지한다.
	wstring result = n < 0 ? L"-" : unit == Plus && n > 0 ? L"+" : L"";
	const int64_t amount = abs(n);
	result += to_wstring(amount / 100) + L"." + to_wstring(amount / 10 % 10);

	if (amount % 10)
	{
		result += to_wstring(amount % 10);
	}

	return result + L"%";
} // namespace

// 그림은 제목·탭·아이콘·창틀만 가져온다. 이름, 장비, 능력치는 접속한 캐릭터의 최신 상태다.
void CUICharacterInfo::Draw_Skin(WINDOW_RECT Source, f32_t fAlpha)
{
	const float4_t vUV{Source.x / Width, Source.y / Height, Source.w / Width, Source.h / Height};

	Sprite("UI/Inventory/InfoPanel.png", Place(Source.x, Source.y, Source.w, Source.h),
		   fAlpha, VTXTEX_PASS::POINT_SPRITE, vUV);
}

bool_t CUICharacterInfo::Dim_Field() const
{
	return false;
}

void CUICharacterInfo::Draw_Content()
{
	m_iHoveredSlot = -1;
	m_TipTitle.clear();
	m_TipText.clear();
	Fill(Place(3, 4, Width, Height), 0x020305, .38f);
	Fill(Place(0, 0, Width, Height), 0x1B110E, .85f);
	Draw_Skin({0, 0, Width, 65});
	Draw_Skin({0, 65, 10, 414});
	Draw_Skin({329, 65, 10, 414});

	// 제목과 탭 안쪽만 빈 세로 띠로 채워서 창틀과 탭의 선택 무늬는 원본 그대로 남긴다.
	const auto Caption = [&](WINDOW_RECT Rect, f32_t fSampleX, const wchar_t* pLabel, int iSize, uint32_t iColor)
	{
		const auto Area = Place(Rect.x, Rect.y, Rect.w, Rect.h);
		Sprite("UI/Inventory/InfoPanel.png", Area, 1.f, VTXTEX_PASS::POINT_SPRITE,
			   {fSampleX / Width, Rect.y / Height, 2.f / Width, Rect.h / Height});
		Text(pLabel, Area, iSize, iColor, Align::CENTER);
	};
	Caption({128, 3, 82, 21}, 130, L"내 정보(M)", 14, 0xEBD5A3);
	Caption({16, 42, 45, 17}, 18, L"캐릭터", 12, 0xFFE4AB);
	Caption({70, 43, 81, 17}, 70, L"아바타,크리처", 12, 0xA99C87);
	Caption({158, 43, 49, 17}, 70, L"탈리스만", 11, 0xA99C87);
	Caption({214, 43, 46, 17}, 70, L"휘장", 12, 0xA99C87);
	Caption({268, 43, 58, 17}, 70, L"제작숙련", 12, 0xA99C87);

	const auto close = Place(311, 1, 25, 25);

	if (close.Contains(m_Mouse))
	{
		Frame(close, Gold);
	}

	m_Buttons.push_back({close, WINDOW_ACTION::CLOSE_PANEL});
	Draw_Character();
	Draw_Stats();
	Draw_Footer();

	if (m_bDetails)
	{
		Draw_Details();
	}

	if (m_Drag == DRAG::NONE)
	{
		Draw_Tooltip();
	}
}

void CUICharacterInfo::Command(WINDOW_ACTION action, int index)
{
	switch (action)
	{
	case WINDOW_ACTION::INFO_DETAILS:
		if (index == 1)
		{
			// 데미지분석에서는 상세 능력치 중 공격 증가·증폭과 상태이상 피해부터 읽는다.
			m_iFirstRow = 1;
			m_bDetails = true;
		}
		else
		{
			m_bDetails = !m_bDetails;
		}
		break;
	case WINDOW_ACTION::INFO_SCROLL:
		Scroll(index);
		break;
	case WINDOW_ACTION::INFO_SCORE:
		if (index == 3)
		{
			m_Score = m_Score == S::SCORE ? S::FAME : S::SCORE;
		}
		else
		{
			m_Score = index == 1 ? S::SET_POINTS : index == 2 ? S::FAME : S::SCORE;
		}
		break;
	case WINDOW_ACTION::BAG_DOMAIN:
		if (!State().trial)
		{
			Switch("avatar");
		}
		break;
	default:
		CUIWindow::Command(action, index);
		break;
	}
}

bool_t CUICharacterInfo::Key(int key)
{
	if (key == 'M')
	{
		Switch({});
		return true;
	}

	if (!State().trial && (key == 'I' || key == 'U'))
	{
		Switch(key == 'I' ? "inventory" : "avatar");
		return true;
	}

	if (m_bDetails)
	{
		switch (key)
		{
		case VK_UP: Scroll(-1); return true;
		case VK_DOWN: Scroll(1); return true;
		case VK_PRIOR: Scroll(-VisibleRows); return true;
		case VK_NEXT: Scroll(VisibleRows); return true;
		case VK_HOME: Scroll(-LastRow); return true;
		case VK_END: Scroll(LastRow); return true;
		}
	}

	return CUIWindow::Key(key);
}

bool_t CUICharacterInfo::Pointer()
{
	auto& game = Engine::CGameInstance::Get();

	if (m_Drag == DRAG::NONE && game.Is_MouseDown(Engine::MOUSE_BUTTON::RB))
	{
		if (Weapon_Slot().Contains(m_Mouse))
		{
			Unequip_Weapon();
			return true;
		}
		if (Place(283, 75, 34, 34).Contains(m_Mouse) && !State().profile.equipped.empty())
		{
			Request_Equipment(Shared::UNEQUIP_ACCESSORY + State().profile.equipped);
			return true;
		}
		if (m_iHoveredSlot >= 0)
		{
			Toggle_Epic(m_iHoveredSlot);
			return true;
		}
	}

	const auto thumb = Scroll_Thumb();
	const auto track = Scroll_Track();

	if (game.Is_MouseDown(Engine::MOUSE_BUTTON::LB))
	{
		if (Place(0, 0, 311, 27).Contains(m_Mouse))
		{
			m_Drag = DRAG::TITLE;
			m_Grab = {m_Mouse.x - m_Origin.x, m_Mouse.y - m_Origin.y};
		}
		else if (m_bDetails && thumb.Contains(m_Mouse))
		{
			m_Drag = DRAG::SCROLL;
			m_Grab.y = m_Mouse.y - static_cast<LONG>(thumb.y);
		}
		else if (m_bDetails && track.Contains(m_Mouse))
		{
			Scroll(m_Mouse.y < thumb.y ? -VisibleRows : VisibleRows);
			return true;
		}
	}

	if (m_Drag == DRAG::NONE)
	{
		return false;
	}

	if (!game.Is_MousePressing(Engine::MOUSE_BUTTON::LB) && !game.Is_MouseDown(Engine::MOUSE_BUTTON::LB))
	{
		m_Drag = DRAG::NONE;
		return true;
	}

	if (!game.Is_MouseInCanvas())
	{
		return true;
	}

	if (m_Drag == DRAG::TITLE)
	{
		// 수련장 HP 막대의 시작점이 y=607이다. 창을 옮겨도 하단 조작부를 가리지 않는다.
		m_Origin.x = clamp(m_Mouse.x - m_Grab.x, 0L, static_cast<LONG>(g_iCanvasSizeX - Width));
		m_Origin.y = clamp(m_Mouse.y - m_Grab.y, 0L, static_cast<LONG>(603 - Height));
	}
	else
	{
		const f32_t progress = (m_Mouse.y - m_Grab.y - track.y) / (track.h - thumb.h);

		m_iFirstRow = clamp(static_cast<int>(lround(progress * LastRow)), 0, LastRow);
	}

	return true;
}

void CUICharacterInfo::Wheel(int delta)
{
	if (m_bDetails && m_Drag == DRAG::NONE && (Detail_Panel().Contains(m_Mouse) || Place(0, 0, Width, Height).Contains(m_Mouse)))
	{
		Scroll((delta < 0 ? 3 : -3) * max(1, abs(delta) / WHEEL_DELTA));
	}
}

void CUICharacterInfo::Draw_Character()
{
	const auto& state = State();
	const auto& job = m_Data.at("classes").at(state.job);
	const auto& profile = state.profile;
	const auto id = job.at("id").get<string>();
	const auto name = To_Wide(profile.name.empty() ? state.me : profile.name);

	const auto Character = Place(13, 39, 51, 23);
	const auto Avatar = Place(65, 39, 89, 23);
	const auto Info = Place(99, 77, 19, 19);

	m_Buttons.push_back({Character, WINDOW_ACTION::INFO_SCORE, 0});

	if (!state.trial)
	{
		m_Buttons.push_back({Avatar, WINDOW_ACTION::BAG_DOMAIN, 1});

		if (Avatar.Contains(m_Mouse))
		{
			Frame(Avatar, Gold);
		}
	}

	const auto Portrait = Place(10, 65, 319, 189);

	Sprite("UI/Inventory/forest.png", Portrait);
	Sprite("avatar-light", Place(77, 65, 184, 118), .82f);
	Push_Clip(Portrait);

	const auto Actor = id == "pilot" ? Place(69, 64, 175, 175) : Place(95, 54, 149, 149);

	Draw_Appearance(id, Actor, profile.weapon, profile.hair);
	Pop_Clip();
	Draw_Equipment();

	Draw_Skin({99, 77, 19, 19});
	m_Buttons.push_back({Info, WINDOW_ACTION::INFO_SCORE, 1});

	if (Info.Contains(m_Mouse))
	{
		Frame(Info, Gold);
		Hover_Stat(S::SET_POINTS);
	}

	Fill(Place(10, 198, 319, 56), 0x070403, .46f);

	const auto Name = L"Lv." + to_wstring(state.level) + L" " + name;
	auto Job = L"[ " + To_Wide(job.at("name").get<string>()) + L" ]";

	if (profile.weapon.empty())
	{
		Job += L"  ·  무기 미장착";
	}
	else
	{
		const auto iEnhancement = Enhancement(profile, profile.weapon);
		const auto Weapon = Shared::Weapon_Info(profile.weapon, iEnhancement);

		Job += format(L"  ·  장비 Lv.{}  +{}", Weapon.iLevel, iEnhancement);
	}

	Text(Name, Place(11, 215, 319, 18), 12, 0x000000, Align::CENTER);
	Text(Name, Place(10, 214, 319, 18), 12, 0xFAF5EB, Align::CENTER);
	Text(Job, Place(11, 234, 319, 18), 12, 0x000000, Align::CENTER);
	Text(Job, Place(10, 233, 319, 18), 12, 0xFAF5EB, Align::CENTER);
	Draw_Score();
}

void CUICharacterInfo::Draw_Equipment()
{
	const auto& profile = State().profile;

	// 왼쪽은 방어구 5부위, 오른쪽은 무기·기존 장신구 아래에 세트 장신구와 특수장비 6부위다.
	for (int i = 0; i < static_cast<int>(Shared::EPIC_COUNT); ++i)
	{
		const int n = i < 5 ? i : i - 5;
		const auto rect = Place((i < 5 ? 22.f : 245.f) + (n % 2) * 38, (i < 5 ? 75.f : 113.f) + (n / 2) * 38, 34, 34);

		Draw_EpicSlot(rect, i);

		if (rect.Contains(m_Mouse) && (State().stats.epicMask & (1u << i)))
		{
			m_iHoveredSlot = i;
		}
	}

	for (int i = 0; i < 2; ++i)
	{
		const auto& item = i == 0 ? profile.weapon : profile.equipped;
		const auto rect = i == 0 ? Weapon_Slot() : Place(283, 75, 34, 34);

		Fill(rect, 0x080C12);
		Sprite(item.empty() ? "invcell" : "invgear", rect);

		if (!item.empty())
		{
			Sprite(item, rect);

			const auto enhancement = Enhancement(profile, item);

			if (enhancement)
			{
				Text(L"+" + to_wstring(enhancement), {rect.x, rect.y, 30, 14}, 11, Gold);
			}
		}

		if (rect.Contains(m_Mouse))
		{
			Frame(rect, 0x73DFFF);
			m_TipTitle = i == 0 ? L"무기" : L"장신구";
			m_TipText = item.empty() ? L"장착한 아이템이 없습니다." : Get_ItemName(item);

			if (!item.empty())
			{
				if (i == 0)
				{
					const auto iLevel = Enhancement(profile, item);
					const auto Weapon = Shared::Weapon_Info(item, iLevel);

					m_TipTitle += format(L" +{} · Lv.{} · 명성 +{} · 스킬 위력 +{:.1f}%",
										 iLevel, Weapon.iLevel, Weapon.iFame, Weapon.Skill_Bonus() / 10.);
					m_TipText += format(L"  ·  보유 {}개  ·  마을에서 우클릭 해제", Owned(profile, item));
				}
				else
				{
					m_TipTitle += format(L"  ·  장착 1개 / 총 보유 {}개", Owned(profile, item));
					m_TipText += L"  ·  마을에서 우클릭 해제";
				}
			}
		}
	}
}

void CUICharacterInfo::Draw_Score()
{
	const auto score = Place(93, 196, 153, 18);
	auto number = Value(State().stats, m_Score);

	for (size_t i = number.size(); i > 3; i -= 3)
	{
		number.insert(i - 3, 1, L',');
	}

	const auto Label = wstring(Stats[static_cast<size_t>(m_Score)].name) + L"  " + number;

	Text(Label, Place(94, 197, 153, 18), 12, 0x000000, Align::CENTER);
	Text(Label, score, 12, score.Contains(m_Mouse) ? Gold : 0xA2DCA0, Align::CENTER);
	m_Buttons.push_back({score, WINDOW_ACTION::INFO_SCORE, 3});

	if (score.Contains(m_Mouse))
	{
		Hover_Stat(m_Score);
	}
}

void CUICharacterInfo::Draw_Stats()
{
	constexpr S cells[] = {S::HP, S::MP, S::PHYSICAL_DEFENSE_RATE, S::MAGIC_DEFENSE_RATE, S::STRENGTH, S::INTELLIGENCE,
						   S::VITALITY, S::SPIRIT, S::PHYSICAL_ATTACK, S::MAGIC_ATTACK, S::PHYSICAL_CRITICAL,
						   S::MAGIC_CRITICAL, S::INDEPENDENT_ATTACK, S::END, S::ATTACK_SPEED, S::CAST_SPEED,
						   S::MOVE_SPEED, S::FAME};

	for (int row : {2, 7, 9})
	{
		Fill(Place(12, 255.f + 22 * row, 315, 1), Border, .84f);
	}

	for (int i = 0; i < static_cast<int>(size(cells)); ++i)
	{
		const f32_t x = i % 2 == 0 ? 15.f : 179.f;
		const f32_t y = 258.f + 22 * (i / 2);
		const auto Rect = Place(x + 20, y - 1, 126, 20);

		if (cells[i] != S::END)
		{
			Draw_Skin({x, y, 18, 18});
			Draw_Stat(cells[i], Rect, false);
		}
		else
		{
			Draw_BasicDamage(Rect);
		}
	}

	Draw_Skin({15, 456, 18, 18});
	Text(L"공격 속성", Place(35, 455, 70, 20), 12, Gold);

	const auto& v = State().stats;
	const auto best = max({v[S::FIRE], v[S::WATER], v[S::LIGHT], v[S::DARK]});
	int col = 0;

	for (const auto id : {S::FIRE, S::WATER, S::LIGHT, S::DARK})
	{
		const auto r = Place(110.f + col++ * 54, 455, 54, 20);
		const auto name = Stats[static_cast<size_t>(id)].name;

		Text(wstring(name) + L"(" + Value(v, id) + L")", r, 11, v[id] == best ? Green : Gray, Align::CENTER);

		if (r.Contains(m_Mouse))
		{
			Hover_Stat(id);
		}
	}
}

void CUICharacterInfo::Draw_BasicDamage(WINDOW_RECT Rect)
{
	// 기본 공격은 키를 바꿔도 0번 슬롯이다. 결투장은 별도 규칙으로 피해를 계산한다.
	const auto& Current = State();
	const bool_t bAvailable = !Current.skills.empty() && Current.map != "arena" && Current.phase != "duel_queue";
	const auto strDamage = bAvailable
		? to_wstring(Shared::Pve_CombatValue(Shared::Pve_Damage(
			Current.stats, Current.job, Current.profile.weapon, Current.skills.front().damage)))
		: wstring(L"–");
	const bool_t bHover = Rect.Contains(m_Mouse);

	Text(L"기본 피해", Rect, 12, bHover ? 0xFFECB6 : Gold);
	Text(strDamage, Rect, 12, bAvailable ? Green : Gray, Align::RIGHT);

	if (bHover)
	{
		m_TipTitle = L"기본 공격 1회 예상 피해    " + strDamage;
		m_TipText = L"현재 장비와 능력치를 반영한 몬스터 대상 피해입니다.";
	}
}

void CUICharacterInfo::Draw_Footer()
{
	Draw_Skin({0, 479, Width, 93});

	// 아이콘 아래의 이름만 바꾼 뒤 기존 클릭 범위에 비활성·호버 효과를 적용한다.
	constexpr const wchar_t* Names[]{L"전문직업", L"데미지분석", L"결투정보", L"상세정보"};
	for (int i = 0; i < 4; ++i)
	{
		const auto Rect = Place(19.f + 78.f * i, 537, 69, 16);
		Sprite("UI/Inventory/InfoPanel.png", Rect, 1.f, VTXTEX_PASS::POINT_SPRITE,
			   {19.f / Width, 537.f / Height, 8.f / Width, 16.f / Height});
		Text(Names[i], Rect, 12, Gold, Align::CENTER);
	}

	const bool_t bTown = State().phase == "town" && !State().trial;
	const auto Damage = Place(94, 486, 78, 67);
	const auto Duel = Place(174, 486, 77, 67);
	const auto DetailsButton = Place(253, 486, 74, 67);

	m_Buttons.push_back({DetailsButton, WINDOW_ACTION::INFO_DETAILS, 0});
	m_Buttons.push_back({Damage, WINDOW_ACTION::INFO_DETAILS, 1});

	if (bTown)
	{
		m_Buttons.push_back({Duel, WINDOW_ACTION::DUEL});
	}
	else
	{
		Fill(Duel, 0x080609, .56f);
	}

	Fill(Place(11, 486, 82, 67), 0x0D0A09, .35f);

	for (const auto& Rect : {Damage, Duel, DetailsButton})
	{
		if (Rect.Contains(m_Mouse) && (bTown || Rect.x != Duel.x))
		{
			Fill(Rect, 0xDEAA54, .14f);
			Frame(Rect, Gold);
		}
	}
}

void CUICharacterInfo::Draw_Details()
{
	const auto panel = Detail_Panel();

	Fill(panel, 0x050A0E, .93f);
	Frame(panel, Border, 2);

	for (int i = 0; i < VisibleRows; ++i)
	{
		const auto id = Details[m_iFirstRow + i];
		const WINDOW_RECT rect{panel.x + 10, panel.y + 6 + i * RowHeight, panel.w - 35, RowHeight};

		if (id != S::END)
		{
			Draw_Stat(id, rect, true);
			continue;
		}

		const auto next = Details[m_iFirstRow + i + 1];

		Fill({rect.x, rect.y + 1, rect.w, 1}, Border);

		if (next != S::FINAL_COOLDOWN)
		{
			const auto label = next == S::PHYSICAL_DEFENSE ? L"방어 정보" : next == S::BLEED_RESIST ? L"내성 정보" : L"추가 정보";

			Text(label, rect, 12, 0xFFD151, Align::CENTER);
		}
	}

	const auto track = Scroll_Track(), thumb = Scroll_Thumb();

	Fill(track, 0x030506);
	Fill(thumb, m_Drag == DRAG::SCROLL || thumb.Contains(m_Mouse) ? 0x745430 : 0x352F2D);
	Frame(thumb, 0x8F7549);

	for (const int step : {-1, 1})
	{
		const WINDOW_RECT btn{track.x, step < 0 ? track.y - 16 : track.y + track.h + 1, track.w, 15};

		Fill(btn, 0x1A1B20);
		Frame(btn, 0x6C5B44);
		Text(step < 0 ? L"▲" : L"▼", btn, 9, btn.Contains(m_Mouse) ? 0xFFFFFF : Gold, Align::CENTER);
		m_Buttons.push_back({btn, WINDOW_ACTION::INFO_SCROLL, step});
	}
}

void CUICharacterInfo::Draw_Stat(S id, WINDOW_RECT rect, bool_t detail)
{
	const auto& values = State().stats;
	const auto& desc = Stats[static_cast<size_t>(id)];
	const bool_t hover = rect.Contains(m_Mouse);

	if (hover)
	{
		Fill(rect, 0x8C7136, .29f);
		Hover_Stat(id);
	}

	// 가장 높은 공격 속성만 강조한다. 동률인 경우에는 같은 색을 쓴다.
	const bool_t element = id >= S::FIRE_DAMAGE && id <= S::DARK_DAMAGE;
	const bool_t secondary = element && values[id] < max({values[S::FIRE_DAMAGE], values[S::WATER_DAMAGE],
													   values[S::LIGHT_DAMAGE], values[S::DARK_DAMAGE]});
	const auto label = hover ? 0xFFECB6 : secondary ? Gray : Gold;
	const auto color = secondary ? Gray : values[id] > 0 ? Green : values[id] < 0 ? 0xFA8970 : Gold;

	Text(desc.name, rect, !detail && id == S::FAME ? 11 : 12, label);

	const auto value = Value(values, id);

	Text(value, rect, (!detail && value.size() >= 11) ? 11 : 12, color, Align::RIGHT);
}

void CUICharacterInfo::Draw_Tooltip()
{
	if (m_iHoveredSlot >= 0)
	{
		Draw_EpicTooltip(m_iHoveredSlot, m_Mouse);
		return;
	}

	if (m_TipText.empty())
	{
		return;
	}

	const f32_t width = Weapon_Slot().Contains(m_Mouse) && !State().profile.weapon.empty() ? 398.f : 366.f;
	const f32_t right = m_Mouse.x + 16.f;
	const f32_t x = right + width <= g_iCanvasSizeX ? right : m_Mouse.x - width - 16;
	const f32_t y = clamp(m_Mouse.y - 23.f, 4.f, g_iCanvasSizeY - 57.f);

	Fill({x, y, width, 53}, 0x020304, .97f);
	Frame({x, y, width, 53}, 0x746249);
	Text(m_TipTitle, {x + 10, y + 3, width - 20, 22}, 13, 0xFFD978);
	Text(m_TipText, {x + 10, y + 24, width - 20, 23}, 12, 0xEEEEEE);
}

void CUICharacterInfo::Hover_Stat(S id)
{
	const auto& desc = Stats[static_cast<size_t>(id)];

	m_TipTitle = wstring(desc.name) + L"    " + Value(State().stats, id);
	m_TipText = desc.help;

	if (id == S::SET_POINTS || id == S::FAME)
	{
		const auto& StatsNow = State().stats;
		const auto iCount = popcount(static_cast<uint16_t>(StatsNow.epicMask & Shared::ALL_EPICS));

		m_TipText = format(L"용투장의 난 {}/{}부위  ·  세트 {}점  ·  총 명성 {}", iCount, Shared::EPIC_COUNT,
						   StatsNow[S::SET_POINTS], StatsNow[S::FAME]);
	}
}

WINDOW_RECT CUICharacterInfo::Place(f32_t x, f32_t y, f32_t w, f32_t h) const
{
	return {m_Origin.x + x, m_Origin.y + y, w, h};
}

WINDOW_RECT CUICharacterInfo::Weapon_Slot() const
{
	return Place(245, 75, 34, 34);
}

WINDOW_RECT CUICharacterInfo::Detail_Panel() const
{
	constexpr f32_t width = 232, height = VisibleRows * RowHeight + 12;

	// 창을 화면 오른쪽으로 옮겨도 스크롤바가 화면 안쪽에 남아야 한다.
	const f32_t x = m_Origin.x + Width + 5 + width <= g_iCanvasSizeX ? Width + 4 : -width - 4;

	return Place(x, Height - height, width, height);
}

WINDOW_RECT CUICharacterInfo::Scroll_Track() const
{
	const auto panel = Detail_Panel();

	return {panel.x + panel.w - 17, panel.y + 20, 13, panel.h - 40};
}

WINDOW_RECT CUICharacterInfo::Scroll_Thumb() const
{
	const auto track = Scroll_Track();
	const f32_t height = round(track.h * VisibleRows / static_cast<f32_t>(size(Details)));
	const f32_t y = track.y + round((track.h - height) * m_iFirstRow / LastRow);

	return {track.x, y, track.w, height};
}

void CUICharacterInfo::Scroll(int rows)
{
	m_iFirstRow = clamp(m_iFirstRow + rows, 0, LastRow);
}

NS_END
