#include "LevelCombat.h"
#include "UIInputRouter.h"
#include "PlayerController.h"
#include "PotionQuick.h"
#include "GameInstance.h"
#include "VenusReward.h"

NS_BEGIN(Client)

void CLevelWorld::Image(string key, Engine::SPRITE_RECT rect, int layer, f32_t alpha)
{
	Queue_CanvasSprite(layer, rect, move(key), {0, 0, 1, 1}, {1, 1, 1, alpha});
}
void CLevelWorld::Fill(Engine::SPRITE_RECT rect, Engine::float4_t color, int layer)
{
	Queue_CanvasSprite(layer, rect, {}, {0, 0, 1, 1}, color, VTXTEX_PASS::COLOR);
}
void CLevelWorld::Label(wstring text, Engine::SPRITE_RECT rect, int size, int layer, Engine::float4_t color)
{
	Queue_CanvasLabel(layer, {rect.x + rect.w * .5f, rect.y + max(0.f, (rect.h - size) * .5f)}, move(text), size,
					  color);
}
void CLevelWorld::Gauge(string key, Engine::SPRITE_RECT rect, f32_t fraction, int layer)
{
	const f32_t visible = clamp(fraction, 0.f, 1.f);

	if (visible <= 0)
	{
		return;
	}

	rect.w *= visible;
	Queue_CanvasSprite(layer, rect, move(key), {0, 0, visible, 1});
}
void CLevelWorld::Bind(Engine::SPRITE_RECT r, COMBAT_CLICK command, int layer)
{
	auto found = find(m_Clicks.begin(), m_Clicks.end(), command);

	if (found == m_Clicks.end())
	{
		m_Clicks.push_back(move(command));
		found = m_Clicks.end() - 1;
	}

	CUIInputRouter::Get().Register({UI_ACTION::COMBAT_HUD, int(found - m_Clicks.begin())}, {r.x, r.y, r.w, r.h}, layer);
}
void CLevelWorld::Button(Engine::SPRITE_RECT r, const wstring& label, COMBAT_CLICK cmd, int layer)
{
	Bind(r, cmd, layer);

	const auto pos = Engine::CGameInstance::Get().Get_MouseCanvasPos();

	const bool_t hover = pos.x >= r.x && pos.x < r.x + r.w && pos.y >= r.y && pos.y < r.y + r.h;

	// 56×23 원본의 양 끝은 그대로 두고 가운데만 늘린다. 밝은 글자는 짙은 남색 바탕 위에 둔다.
	const char* pSkin = hover ? "button-hover" : "button";
	const f32_t fEdge = min(7.f, r.w * .25f);
	constexpr f32_t fCut = 4.f / 56.f;

	Queue_CanvasSprite(layer, {r.x, r.y, fEdge, r.h}, pSkin, {0, 0, fCut, 1});
	Queue_CanvasSprite(layer, {r.x + fEdge, r.y, r.w - fEdge * 2, r.h}, pSkin, {fCut, 0, 1 - fCut * 2, 1});
	Queue_CanvasSprite(layer, {r.x + r.w - fEdge, r.y, fEdge, r.h}, pSkin, {1 - fCut, 0, fCut, 1});

	const int32_t iSize = r.h >= 45 ? 16 : r.h >= 35 ? 14 : 13;

	Label(label, {r.x, r.y - 2, r.w, r.h}, iSize, layer + 1, hover ? float4_t{1, 1, 1, 1} :
																	  float4_t{1, .9f, .66f, 1});
}

void CLevelWorld::Draw_HUD(const Shared::S2C_STATE& s)
{
	// 매칭 대기창과 대전 전용 HUD가 입력을 소유한다. 뒤쪽 포션·상점 버튼을 라우터에 등록하지 않는다.
	if (s.phase == "duel_queue" || s.map == "arena")
	{
		return;
	}

	const bool_t training = s.practice;
	const auto& bindings = CPlayerController::Get().Get_Bindings();

	const auto hp = training ? Engine::SPRITE_RECT{479, 607, 322, 31} : Engine::SPRITE_RECT{510, 620, 259, 28};

	for (const auto& actor : s.players)
	{
		if (actor.id != s.me)
		{
			continue;
		}

		const f32_t frac = actor.maxHp > 0 ? clamp(f32_t(actor.hp) / actor.maxHp, 0.f, 1.f) : 0.f;

		Image("hud/player-frame", hp);

		const f32_t dx = hp.w / 240, dy = hp.h / 27;
		const SPRITE_RECT Red{hp.x + 6 * dx, hp.y + 4 * dy, 228 * dx, 12 * dy};

		Gauge("hud/player-hp", Red, frac, 71);
		Image("hud/player-trim", {hp.x + 14 * dx, hp.y + 18 * dy, 212 * dx, 3 * dy}, 72);

		// 체력 원본의 빨간 내부 띠만 기준으로 삼는다. 프레임 아래의 장식과 단축키 줄은 제외한다.
		const auto strHP = frac == 1.f || frac == 0.f ? format(L"{}%", int(frac * 100)) : format(L"{:.1f}%", frac * 100);
		const float2_t vText{Red.x + Red.w * .5f, roundf(Red.y + Red.h * .5f - 7.f)};

		Queue_CanvasLabel(73, {vText.x + 1, vText.y + 1}, strHP, 12, {0, 0, 0, 1});
		Queue_CanvasLabel(74, vText, strHP, 12, {1, 1, 1, 1});
		break;
	}

	const f32_t cell = training ? 37.f : 32.f, pitch = training ? 40.f : 34.f, left = training ? 500.f : 518.f,
				top = training ? 640.f : 649.f;
	const int order[]{1, 3, 4, 5, 12, 13, 2, 6, 7, 8, 9, 10, 14, 11};
	const string icons[]{"q", "w", "e", "r", "t", "y", "ctrl", "a", "s", "d", "f", "g", "h", "neo"};
	const auto mouse = Engine::CGameInstance::Get().Get_MouseCanvasPos();

	int hover = -1;

	for (unsigned i = 0; i < 14; ++i)
	{
		const auto index = static_cast<unsigned>(order[i]);
		const Engine::SPRITE_RECT rect{left + (i % 7) * pitch, top + (i / 7) * pitch, cell, cell};

		Image("hud/quick-empty", rect);
		Bind(rect, {COMBAT_ACTION::SURFACE}, 72);

		if (index >= s.skills.size() || index >= s.cooldowns.size())
		{
			continue;
		}

		const auto& skill = s.skills[index];

		Image("hud/quick-frame", rect, 71);

		const string icon =
			skill.iconId.value_or(index == 1 && s.job == 0 && s.profile.tree != "base" ? s.profile.tree : icons[i]);

		Image("skill/" + icon, {rect.x + 1, rect.y + 1, rect.w - 2, rect.h - 2}, 72);

		const auto remaining = s.cooldowns[index];

		if (remaining)
		{
			const f32_t frac = clamp(f32_t(remaining) / max(1u, skill.cooldown), 0.f, 1.f);

			Fill({rect.x, rect.y, rect.w, rect.h * frac}, {.02f, .03f, .07f, .7f}, 73);
			Label(to_wstring((remaining + Shared::TICKS_PER_SECOND - 1) / Shared::TICKS_PER_SECOND), rect, 13, 74);
		}

		const auto key = bindings.Get_KeyName(index + CKeyBindings::g_iMovementKeys);
		const f32_t width = key.size() > 1 ? 21.f : 12.f;
		const Engine::SPRITE_RECT keyBox{rect.x + rect.w - width, rect.y + rect.h - 12, width, 12};

		Fill(keyBox, {.21f, .05f, .01f, .84f}, 75);
		Label(key, keyBox, 10, 76, {1, .76f, .42f, 1});

		if (s.phase == "battle")
		{
			Bind(rect, {COMBAT_ACTION::ATTACK, int(index)}, 77);
		}

		if (mouse.x >= rect.x && mouse.x < rect.x + rect.w && mouse.y >= rect.y && mouse.y < rect.y + rect.h)
		{
			hover = index;
		}
	}

	if (hover >= 0 && Accepts_GameInput() && !UIWindow_Open())
	{
		const auto& skill = s.skills[hover];
		const Engine::SPRITE_RECT tip{left, top - 63, 7 * pitch - 2, 56};

		Fill(tip, {.06f, .05f, .06f, .96f}, 83);
		Label(CSpriteAsset::To_Wide(skill.name), {tip.x, tip.y + 3, tip.w, 24}, 16, 84);

		const wstring strDelay = training && skill.cooldown == 0 ? L"기본 공격" :
			L"재사용 " + to_wstring((skill.cooldown + Shared::TICKS_PER_SECOND - 1) / Shared::TICKS_PER_SECOND) + L"초";

		const bool_t bDuel = s.map == "arena" || s.phase == "duel_queue";
		const auto iDamage = bDuel ? skill.damage : Shared::Pve_CombatValue(
			Shared::Pve_Damage(s.stats, s.job, s.profile.weapon, skill.damage));
		Label((bDuel ? L"위력 " : L"피해 ") + to_wstring(iDamage) + L"   거리 " + to_wstring(lround(skill.range)) + L"   " + strDelay,
			  {tip.x, tip.y + 26, tip.w, 23}, 13, 84);
	}

	if (training)
	{
		return;
	}

	unsigned long long potions = 0;

	for (const auto& item : s.profile.items)
	{
		if (item.item == "potion")
		{
			potions = item.quantity;
		}
	}

	for (int slot = 0; slot < 6; ++slot)
	{
		const Engine::SPRITE_RECT r{263.f + slot * 34, 687, 32, 29};

		Image("hud/potion-empty", r);

		if (CPotionQuick::Get().Get_Slot() == slot)
		{
			Image("hud/quick-frame", r, 71);
			Image("item/potion", {r.x + 1, r.y + 1, r.w - 2, r.h - 2}, 72, potions ? 1.f : .35f);
			Label(to_wstring(potions), {r.x, r.y, r.w, 13}, 11, 73);
		}

		Label(to_wstring(slot + 1), {r.x + 20, r.y + 15, 11, 13}, 10, 74);
		Bind(r, {COMBAT_ACTION::POTION, slot}, 75);
	}

	const Engine::SPRITE_RECT character{811, 671, 15, 21};

	Image("hud/character", character);

	if (!UIWindow_Open() && (s.phase == "town" || s.phase == "battle"))
	{
		Bind(character, {COMBAT_ACTION::WINDOW, 0, "character"}, 77);

		if (mouse.x >= character.x && mouse.x < character.x + character.w && mouse.y >= character.y &&
			mouse.y < character.y + character.h && Accepts_GameInput())
		{
			const Engine::SPRITE_RECT tip{779, 642, 81, 23};

			Fill(tip, {.03f, .04f, .06f, .96f}, 83);
			Label(L"내정보 (M)", tip, 12, 84, {1, .84f, .49f, 1});
		}
	}

	for (const string name : {"inventory", "armory", "shop"})
	{
		const HUD_WIDGET& Widget = m_HudWidgets.at(name);
		const Engine::SPRITE_RECT& r = Widget.Rect;

		Image(Widget.strImage, r);
		Bind(r, {COMBAT_ACTION::WINDOW, 0, name}, 77);

		if (name == "shop")
		{
			Label(L"세라샵", {r.x + 16, r.y, r.w - 19, r.h}, 11);
		}
	}

	Image("hud/skills", {858, 671, 19, 22});
	Image("hud/book", {880, 672, 17, 18});

	if (!s.skills.empty())
	{
		Bind({858, 671, 19, 22}, {COMBAT_ACTION::WINDOW, 0, "tree"}, 77);
	}

	Image("hud/bookmark", {920, 671, 15, 19});
	Image("hud/round", {939, 670, 25, 25});
	Image("hud/menu", {946, 677, 11, 11}, 71);
	Bind({939, 670, 25, 25}, {COMBAT_ACTION::WINDOW, 0, "menu"}, 77);
	Image("hud/level-base", {811, 697, 249, 20});
	Label(L"Lv." + to_wstring(s.level), {818, 696, 69, 18}, 11);
	Image("hud/status-base", {892, 691, 166, 22});
	Image("hud/fatigue-bottle", {893, 695, 35, 15}, 71);
	Label(L"—/—", {930, 693, 120, 18}, 10);
}

void CLevelCombat::Draw_DeathMenu(const Shared::S2C_STATE& State)
{
	Draw_ReturnMenu(32.f, Shared::Can_Revive(State) ? RETURN_MENU::REVIVABLE : RETURN_MENU::DEAD);
}

void CLevelCombat::Draw_ReturnMenu(f32_t y, RETURN_MENU eMenu)
{
	const bool_t bCanRevive = eMenu == RETURN_MENU::REVIVABLE;
	const bool_t bDead = bCanRevive || eMenu == RETURN_MENU::DEAD;
	const bool_t bLeaving = eMenu == RETURN_MENU::LEAVING;
	const int iTown = bDead ? 2 : eMenu == RETURN_MENU::CLEAR ? 0 : 1;
	const auto vMouse = CGameInstance::Get().Get_MouseCanvasPos();
	constexpr float4_t Gold{1, .82f, .43f, 1}, Yellow{1, .94f, .17f, 1}, Dim{.46f, .46f, .49f, 1};
	constexpr f32_t x = 1000, w = 260, h = 30;
	const f32_t fHeight = 80.f + h * (iTown + int(bCanRevive));

	// 전멸과 파티원 개인 사망이 같은 표를 쓴다. 스킬과 클릭이 겹치지 않게 비활성 행도 가린다.
	Bind({x, y, 280, fHeight}, {COMBAT_ACTION::SURFACE}, 95);
	Fill({x, y, 280, fHeight}, {.018f, .019f, .055f, .86f}, 95);
	for (int i = 0; i < 16; ++i)
	{
		Fill({x - 80.f + i * 5.f, y, 5.f, fHeight}, {.018f, .019f, .055f, .053f * i}, 95);
	}
	Fill({x, y, 280, 1}, {.88f, .61f, .31f, .73f}, 96);
	Fill({x, y + 1, 280, 3}, {.99f, .63f, .23f, .11f}, 96);
	Label(L"Continue?", {x, y + 5, w, 36}, 21, 98, {.73f, .83f, 1, 1});

	const auto Row = [&](int i, const wchar_t* pName, const wchar_t* pKey, COMBAT_ACTION action, float4_t color)
	{
		const SPRITE_RECT Rect{x, y + 43 + i * h, w, h};
		const bool_t bEnabled = action != COMBAT_ACTION::SURFACE;
		const bool_t bHover = bEnabled && vMouse.x >= Rect.x && vMouse.x < Rect.x + Rect.w &&
							  vMouse.y >= Rect.y && vMouse.y < Rect.y + Rect.h;
		Fill({x, Rect.y, 280, 1}, {.22f, .21f, .32f, .34f}, 96);
		Fill({x, Rect.y + 1, 280, 2}, {0, 0, 0, .41f}, 96);
		if (bEnabled)
		{
			Bind(Rect, {action}, 98);
		}
		if (bHover)
		{
			Fill(Rect, {.26f, .29f, .55f, .46f}, 97);
			color = {1, 1, .8f, 1};
		}
		Label(pName, Rect, 16, 98, color);
		if (pKey)
		{
			Queue_CanvasLabel(98, {Rect.x + Rect.w * .5f + 14.f + 8.f * wcslen(pName), Rect.y + 9}, pKey,
							  12, color, TEXT_ALIGN::LEFT);
		}
	};

	// 클리어 보상 처리 전에는 무료 재도전을 허용하지 않는다. 던전 선택 역시 요청을 등록하지 않는다.
	if (bDead)
	{
		Row(0, L"재도전", L"(F10)", COMBAT_ACTION::SURFACE, Dim);
		Row(1, L"다른 던전 선택", L"(F11)", COMBAT_ACTION::SURFACE, Dim);
	}
	else if (iTown)
	{
		Row(0, L"재도전", L"(F10)", bLeaving ? COMBAT_ACTION::SURFACE : COMBAT_ACTION::PARADOX_RETRY,
			bLeaving ? Dim : float4_t{.86f, .86f, .92f, 1});
	}
	Row(iTown, L"마을로 돌아가기", L"(F12)", bLeaving ? COMBAT_ACTION::SURFACE : COMBAT_ACTION::TOWN,
		bLeaving ? Dim : Gold);
	if (bCanRevive)
	{
		Row(3, L"부활", nullptr, COMBAT_ACTION::REVIVE, Yellow);
	}
}

void CLevelCombat::Draw_Result(const Shared::S2C_STATE& State, bool_t bNextRoom)
{
	if (State.phase == "defeat")
	{
		Draw_DeathMenu(State);
		return;
	}

	const bool_t queue = State.phase == "queue", loading = State.phase == "loading";
	const auto* pBoss = m_Assets->Venus_Look(State.venus.gate, 1, 1);
	const auto name = State.paradox && State.paradox->gate ? m_Assets->Paradox_Look(State.paradox->gate).strTitle :
		pBoss ? to_wstring(State.venus.gate) + L"관문  ·  " + pBoss->title : m_Maps.at(State.map);

	Fill({0, 0, 1280, 720}, {.02f, .04f, .08f, .61f}, 90);
	Bind({0, 0, 1280, 720}, {COMBAT_ACTION::SURFACE}, 90);
	Fill({310, 177, 660, 362}, {.58f, .45f, .25f, 1.f}, 91);
	Fill({312, 179, 656, 358}, {.047f, .052f, .078f, .995f}, 92);
	Fill({340, 321, 600, 1}, {.44f, .35f, .24f, 1.f}, 93);

	const auto title = queue                      ? L"레이드 매칭 중"
					   : pBoss && loading          ? L"관문 입장 중"
					   : loading                  ? L"항로를 여는 중"
					   : bNextRoom                ? name + L" 돌파"
					   : pBoss                    ? (State.phase == "victory" ? L"베누스 토벌 성공" : L"베누스 토벌 실패")
					   : State.phase == "victory" ? L"탐험 성공"
												  : L"탐험 실패";

	// 바닥 전리품과 달리 이 칸은 이미 가방에 들어간 무기다. 결과창 재표시로 재추첨하거나 획득을 요청하지 않는다.
	if (State.phase == "victory" && !State.clearWeapon.empty() && State.clearWeapon != Shared::VENUS_BOX)
	{
		const auto Item = m_Items.find(State.clearWeapon);

		if (Item != m_Items.end())
		{
			Image("item/" + Item->first, {415, 481, 44, 44}, 96);
			Label(L"추가 보상  " + Item->second + L"  ·  가방 지급 완료", {467, 481, 471, 44}, 17, 97,
				  {1, .84f, .49f, 1});
		}
	}

	Label(title, {330, 253, 620, 59}, 27, 94, {1, .86f, .55f, 1});
	Label(queue     ? to_wstring(State.party) + L" / 4   서로 다른 프로필 4명이 모이면 출항합니다."
		  : loading ? name + L"    /    파티 " + to_wstring(State.party) + L"인"
					: name + L"    /    보유 골드 " + to_wstring(State.profile.gold) + L" G",
		  {340, 325, 600, 38}, 15, 94, {.94f, .94f, .96f, 1});

	if (loading)
	{
		return;
	}

	if (!State.drops.empty())
	{
		const auto& d = State.drops.front();
		wstring strLoot = m_Items.at(d.item);

		if (State.drops.size() > 1)
		{
			strLoot += L" 외 " + to_wstring(State.drops.size() - 1) + L"개";
		}

		// 한 번의 요청에는 첫 전리품 ID 하나만 보낸다. 실제 남은 수량은 서버 응답으로 갱신한다.
		Image("item/" + d.item, {414, 374, 34, 34}, 94);
		Button({455, 372, 383, 38}, strLoot + L"    ·    획득  [X]", {COMBAT_ACTION::PICKUP, 0, d.id}, 93);
	}

	if (!queue)
	{
		Draw_ReturnMenu(32.f);
	}
	if (bNextRoom)
	{
		if (pBoss && State.venus.leader != State.me)
		{
			Label(L"파티장의 다음 관문 입장을 기다립니다", {477, 417, 326, 57}, 16, 94, {1, .84f, .49f, 1});
		}
		else
		{
			Button({477, 417, 326, 57}, pBoss ? L"다음 관문으로   Enter" : L"다음 방으로   Enter",
				   {COMBAT_ACTION::NEXT}, 93);
		}
	}
	else if (queue)
	{
		Button({462, 417, 356, 57}, L"매칭 취소", {COMBAT_ACTION::TOWN}, 93);
	}
}

static bool_t Is_Over(Engine::SPRITE_RECT Rect)
{
	const auto vMouse = Engine::CGameInstance::Get().Get_MouseCanvasPos();

	return vMouse.x >= Rect.x && vMouse.x < Rect.x + Rect.w && vMouse.y >= Rect.y && vMouse.y < Rect.y + Rect.h;
}

void CLevelCombat::Draw_ResultImage(const string& strName, Engine::SPRITE_RECT Rect, int iLayer,
									 f32_t fAlpha, bool_t bAdditive)
{
	const string strKey = "Paradox/Result/" + strName + ".png";

	if (SUCCEEDED(m_Assets->Load_Texture(strKey, CSpriteAsset::To_Wide(strKey))))
	{
		Queue_CanvasSprite(iLayer, Rect, strKey, {0, 0, 1, 1}, {1, 1, 1, fAlpha},
						   bAdditive ? Engine::VTXTEX_PASS::ADDITIVE : Engine::VTXTEX_PASS::POINT_SPRITE);
	}
}

void CLevelCombat::Draw_Cards(const Shared::S2C_STATE& State, const CARD_RESULT& Result)
{
	const bool_t bSelecting = Result.eStep == RESULT_STEP::SELECT;
	const bool_t bRevealed = Result.eStep == RESULT_STEP::REVEAL;
	const bool_t bFailed = Result.eStep == RESULT_STEP::FAILED;

	Bind({0, 0, 1280, 720}, {COMBAT_ACTION::SURFACE}, 90);
	Draw_ResultImage("background", {0, 0, 1280, 720}, 90);
	Draw_ResultImage("seal", {282, 36, 716, 634}, 91, 1.f, true);
	Queue_CanvasLabel(92, {640, 9}, L"보상을 선택해주세요. (단축키 1~4)", 17, {1, .8f, .46f, 1});

	if (bRevealed)
	{
		const auto iNow = GetTickCount64();
		const bool_t bTwo = Result.iDeadlineMs > iNow + 1000;

		Queue_CanvasLabel(93, {1125, 0}, bTwo ? L"2" : L"1", 36, {1, .82f, .39f, 1});
	}

	// 1280×720 기준의 열 중심이다. 눌러 둔 카드와 서버가 확인한 아이템 목록은 같은 열을 쓴다.
	for (int iCard = 1; iCard <= 4; ++iCard)
	{
		const f32_t x = 242.f + (iCard - 1) * 264.f;
		const Engine::SPRITE_RECT Rect{x - 120, 253, 240, 136};

		if (iCard != Result.iCard)
		{
			const bool_t bHover = bSelecting && Is_Over(Rect);
			const f32_t fAlpha = bSelecting ? 1.f : .4f;
			Queue_CanvasLabel(93, {x, 181}, to_wstring(iCard), 27, {1, 1, 1, fAlpha});
			Draw_ResultImage("card", Rect, 93, fAlpha);

			if (bHover)
			{
				Draw_ResultImage("card-glow", Rect, 94, 1.f, true);
			}

			if (bSelecting)
			{
				Bind(Rect, {COMBAT_ACTION::RESULT_CARD, iCard}, 94);
			}

			continue;
		}

		const Engine::SPRITE_RECT Column{x - 124, 49, 248, 547};

		Draw_ResultImage("column", Column, 92);
		Draw_ResultImage("player", {x - 109, 80, 218, 48}, 93);

		const string strPortrait = "UI/Classes/job" + to_string(State.job) + ".png";

		if (SUCCEEDED(m_Assets->Load_Texture(strPortrait, CSpriteAsset::To_Wide(strPortrait))))
		{
			Image(strPortrait, {x - 104, 86, 33, 29}, 94);
		}

		Draw_ResultImage("player-glow", {x - 112, 77, 224, 53}, 95, 1.f, true);
		Queue_CanvasLabel(95, {x - 61, 94}, CSpriteAsset::To_Wide(State.profile.name), 13, {1, 1, 1, 1},
						  Engine::TEXT_ALIGN::LEFT);
		f32_t y = 138.f;
		const auto Draw_Item = [&](const string& strItem, uint64_t iCount, const float4_t& vColor)
		{
			Image("item/" + strItem, {x - 105, y, 36, 36}, 94);
			Queue_CanvasLabel(95, {x - 63, y + 9}, Get_ItemName(strItem) + L" ×" + to_wstring(iCount), 13, vColor,
							  Engine::TEXT_ALIGN::LEFT);
			y += 46.f;
		};

		// 자동 지급된 베누스 보상과 별도 획득 요청이 필요한 미궁 전리품을 구분한다.
		const bool_t bVenus = State.clearWeapon == Shared::VENUS_BOX;
		if (State.clearWeapon == Shared::PARADOX_BOX || bVenus)
		{
			Queue_CanvasLabel(95, {x - 105, y}, L"클리어 보상", 12, {1, .86f, .54f, 1}, TEXT_ALIGN::LEFT);
			y += 20.f;
			Draw_BoxContents(State, {x - 105, y, 36, 36});
			if (bVenus)
			{
				for (const auto& Reward : g_VenusRewards)
				{
					Draw_Item(Reward.pItem, Reward.iCount, Reward.vColor);
				}
			}
			else
			{
				Draw_Item(Shared::PARADOX_BOX, 1, {1, .63f, .28f, 1});
				Draw_Item("potion", Shared::PARADOX_POTIONS, {.94f, .92f, .88f, 1});
			}

			if (!Result.Items.empty())
			{
				Queue_CanvasLabel(95, {x - 105, y}, L"전리품", 12, {1, .86f, .54f, 1}, TEXT_ALIGN::LEFT);
				y += 20.f;
			}
		}

		for (const auto& [strItem, iCount] : Result.Items)
		{
			Draw_Item(strItem, iCount, {.87f, .7f, 1, 1});
		}

		Draw_ResultImage("gold", {x - 120, 466, 240, 28}, 93);
		if (bVenus)
		{
			Label(L"가방 지급 완료", {x - 120, 466, 240, 28}, 13, 95, {1, .82f, .47f, 1});
		}
		else
		{
			Queue_CanvasLabel(95, {x + 99, 477}, to_wstring(Result.iGold) + L" Gold", 13, {1, .82f, .47f, 1},
							  Engine::TEXT_ALIGN::RIGHT);
		}

		if (bFailed)
		{
			Bind(Column, {COMBAT_ACTION::RESULT_CARD, iCard}, 95);
		}
	}

	if (bFailed)
	{
		Label(Result.strMessage, {100, 558, 1080, 26}, 17, 96, {1, .65f, .45f, 1});

		const auto Hint = Result.bConfirmLeave ? L"미수령 전리품을 포기합니다.  F12  마을로  /  ESC  취소" :
			L"가방 확인 (I)     " + to_wstring(Result.iCard) + L"번 카드로 다시 수령     마을로 (F12)";

		Label(Hint, {200, 586, 880, 28}, 15, 96);
		Button({545, 628, 190, 32}, Result.bConfirmLeave ? L"포기하고 마을로" : L"마을로 돌아가기", {COMBAT_ACTION::TOWN}, 97);
	}
	else if (bRevealed)
	{
		Bind({0, 0, 1280, 720}, {COMBAT_ACTION::RESULT_CONTINUE}, 97);
	}
}

void CLevelCombat::Draw_BoxContents(const Shared::S2C_STATE& State, SPRITE_RECT Box, bool_t bPinned)
{
	const auto vMouse = CGameInstance::Get().Get_MouseCanvasPos();

	const bool_t bHover = vMouse.x >= Box.x && vMouse.x < Box.x + Box.w &&
		vMouse.y >= Box.y && vMouse.y < Box.y + Box.h;

	if (UIWindow_Open() || (!bPinned && !bHover))
	{
		return;
	}

	// 결과창에서는 개봉할 때 받을 한 자루만 미리 본다. 실제 가방 수량은 마을에서 개봉한 뒤 바뀐다.
	const auto Weapon = m_Items.find(Shared::Box_Weapon(State.clearWeapon, State.job));

	if (Weapon == m_Items.end())
	{
		return;
	}

	const f32_t x = Box.x >= 316.f ? Box.x - 310.f : Box.x + Box.w + 8.f;
	const f32_t y = Box.y - 14.f;

	Fill({x, y, 302, 65}, {.56f, .43f, .22f, 1}, 98);
	Fill({x + 1, y + 1, 300, 63}, {.032f, .03f, .043f, .98f}, 99);
	Image("item/" + Weapon->first, {x + 10, y + 11, 42, 42}, 100);
	Queue_CanvasLabel(100, {x + 62, y + 10}, L"마을에서 상자 우클릭 시 획득", 12, {.83f, .81f, .76f, 1}, TEXT_ALIGN::LEFT);
	Queue_CanvasLabel(100, {x + 62, y + 32}, Weapon->second + L" ×1", 14, {1, .8f, .35f, 1}, TEXT_ALIGN::LEFT);
}

HRESULT CLevelWorld::Load_HUD()
{
	ifstream Input("Data/runtime.json", ios::binary);
	const auto Document = json::parse(Input);
	const auto& Layout = Document.at("ui");

	// HUD에는 배치와 이미지 키만 남긴다. 소지품과 구매 상태는 매 프레임 서버 상태에서 읽는다.
	for (const string strName : {"inventory", "armory", "shop"})
	{
		const auto& Button = Layout.at(strName);
		HUD_WIDGET Widget{};
		Widget.Rect.x = Button.at("x").get<f32_t>();
		Widget.Rect.y = Button.at("y").get<f32_t>();
		Widget.Rect.w = Button.at("w").get<f32_t>();
		Widget.Rect.h = Button.at("h").get<f32_t>();
		Widget.strImage = Button.value("image", string());

		// 판단 1. 이미지가 비어 있으면 기존 버튼 그림을 사용한다. hud. 이름은 아래에서 등록하는 키로 바꾼다.
		if (Widget.strImage.empty())
		{
			if (strName == "inventory")
			{
				Widget.strImage = "hud/bag";
			}
			else if (strName == "armory")
			{
				Widget.strImage = "hud/armory";
			}
			else
			{
				Widget.strImage = "hud/sera";
			}
		}
		else if (Widget.strImage.starts_with("hud."))
		{
			Widget.strImage = "hud/" + Widget.strImage.substr(4);
		}
		else if (Widget.strImage.starts_with("UI/") && FAILED(m_Assets->Load_Texture(Widget.strImage, Widget.strImage)))
		{
			return E_FAIL;
		}

		m_HudWidgets[strName] = move(Widget);
	}

	if (FAILED(m_Assets->Load_Texture("item/potion", "Item/potion.png")))
	{
		return E_FAIL;
	}

	for (const string id :
		 {"level-base",   "status-base",  "fatigue-bottle", "fatigue-fill", "quick-empty", "quick-frame",
		  "potion-empty", "player-frame", "player-hp",      "player-trim",  "character",   "bag",
		  "skills",       "book",         "armory",         "round",        "round-hover", "sera",
		  "sera-hover",   "menu",         "bookmark"})
	{
		if (FAILED(m_Assets->Load_Texture("hud/" + id, "UI/HUD/" + id + ".png")))
		{
			return E_FAIL;
		}
	}

	if (FAILED(m_Assets->Load_Texture("button", "UI/Market/trade-button.png")) ||
		FAILED(m_Assets->Load_Texture("button-hover", "UI/Market/trade-button-hover.png")))
	{
		return E_FAIL;
	}

	for (const auto& icon : filesystem::directory_iterator(L"Resource/Skill"))
	{
		if (icon.is_regular_file() && icon.path().extension() == L".png")
		{
			const auto key = icon.path().stem().string();

			if (FAILED(m_Assets->Load_Texture("skill/" + key, filesystem::path(L"Skill") / icon.path().filename())))
			{
				return E_FAIL;
			}
		}
	}

	return S_OK;
}

NS_END
