#include "LevelDuel.h"
#include "DuelPresentation.h"
#include "GameInstance.h"
#include "PlayerController.h"

NS_BEGIN(Client)

static constexpr float4_t DuelInk{.035f, .054f, .09f, .95f};
static constexpr float4_t DuelPanel{.08f, .125f, .18f, .97f};
static constexpr float4_t DuelGold{1.f, .81f, .49f, 1.f};
static constexpr float4_t DuelSoft{.69f, .76f, .83f, 1.f};
static constexpr float4_t DuelBlue{.29f, .83f, .91f, 1.f};
static constexpr float4_t DuelRed{1.f, .47f, .36f, 1.f};

static wstring Duel_Reaction(const Shared::DUEL_FIGHTER& Fighter)
{
	// 경직 → 공중 → 다운 → 기상은 각각 독립된 구간이다. 전체 경기 시각으로 남은 프레임을 계산하지 않는다.
	const int iLeft = max(0, Fighter.reactionTotal - Fighter.reactionFrame);

	switch (Fighter.reaction)
	{
	case Shared::DUEL_REACTION::HIT:
		return format(L"경직   {} F", iLeft);
	case Shared::DUEL_REACTION::AIR:
		return format(L"에어본   {} F   ·   높이 {} px", iLeft, Fighter.height);
	case Shared::DUEL_REACTION::DOWN:
		return format(L"다운   {} F", iLeft);
	case Shared::DUEL_REACTION::RISE:
		return format(L"기상   {} F", iLeft);
	default:
		return {};
	}
}

static wstring Duel_Cast(const Shared::STATE_CAST& Cast)
{
	// 대전 시전만 60Hz 단위다. 서버와 같은 반열린 판정 구간을 써서 마지막 유효 프레임 직후 회수로 넘어간다.
	if (Cast.job >= 3 || Cast.skill >= CKeyBindings::g_iCombatSlots || Cast.total <= 0)
	{
		return {};
	}

	const auto& Skill = Shared::Get_DuelSkill(Cast.job, Cast.skill);
	const int iFrame = clamp(Cast.total - Cast.left, 0, Cast.total);

	if (iFrame < Skill.startup)
	{
		return format(L"준비   {} / {} F", iFrame, Skill.startup);
	}

	if (Skill.Is_Active(iFrame))
	{
		return format(L"판정   {} / {} F", iFrame - Skill.startup, Skill.active);
	}

	return format(L"회수   {} / {} F", iFrame - Skill.startup - Skill.active, Skill.recovery);
}

void CLevelDuel::Draw_CombatHUD(const Shared::S2C_STATE& State, f64_t)
{
	for (const auto& Actor : State.players)
	{
		Draw_DuelFighter(State, Actor, Actor.id == State.me);
	}

	// FPS와 화면을 연 시각은 카운트다운의 근거가 아니다. 서버에 한 프레임이라도 남았으면 1초로 올려 표시한다.
	const bool_t bReady = State.phase == "loading";
	const auto iRemaining = State.duel ? State.duel->remaining : 0u;
	const auto iSeconds = (iRemaining + Shared::DUEL_FPS - 1) / Shared::DUEL_FPS;

	Fill({574, 8, 132, 70}, DuelInk, 81);
	Fill({574, 8, 132, 2}, DuelGold, 82);
	Label(bReady ? L"준비" : L"1 대 1", {574, 12, 132, 20}, 14, 83, DuelGold);

	const auto Timer = State.duel ? format(L"{:02}:{:02}", iSeconds / 60, iSeconds % 60) : L"--:--";

	Label(Timer, {574, 30, 132, 40}, 28, 83, !bReady && iSeconds <= 10 ? DuelRed : DuelGold);

	if (State.phase == "win" || State.phase == "lose" || State.phase == "draw")
	{
		Draw_DuelResult(State);
		return;
	}

	if (bReady && iSeconds)
	{
		Fill({496, 218, 288, 108}, DuelInk, 88);
		Label(L"대전 시작까지", {496, 226, 288, 30}, 16, 89, DuelSoft);
		Label(to_wstring(iSeconds), {496, 253, 288, 58}, 41, 89, DuelGold);
	}

	Draw_DuelSkills(State);
}

void CLevelDuel::Draw_DuelFighter(const Shared::S2C_STATE& State, const Shared::STATE_ACTOR& Actor, bool_t bLocal)
{
	// 내 체력은 왼쪽, 상대는 오른쪽에 고정한다. 서로 뛰어넘어도 체력과 콤보의 주인이 바뀌지 않는다.
	const f32_t x = bLocal ? 26.f : 714.f;
	const float4_t Accent = bLocal ? DuelBlue : DuelRed;
	const f32_t fAnchor = bLocal ? x + 9 : x + 531;
	const auto Align = bLocal ? Engine::TEXT_ALIGN::LEFT : Engine::TEXT_ALIGN::RIGHT;
	const auto Opposite = bLocal ? Engine::TEXT_ALIGN::RIGHT : Engine::TEXT_ALIGN::LEFT;
	const auto Name = CSpriteAsset::To_Wide(Actor.name.value_or(Actor.id));
	const auto& Jobs = m_Assets->Catalog().at("classes");
	wstring Job;

	if (Actor.slot && *Actor.slot < Jobs.size())
	{
		Job = CSpriteAsset::To_Wide(Jobs.at(*Actor.slot).at("name").get_ref<const string&>());
	}

	Fill({x, 8, 540, 70}, DuelInk, 81);
	Fill({x, 8, 540, 2}, Accent, 82);

	const auto Title = format(L"{}    {}   ·   {}", bLocal ? L"나" : L"상대", Name, Job);

	Queue_CanvasLabel(83, {fAnchor, 11}, Title, 16, Accent, Align);

	const int iMax = max(0, Actor.maxHp);
	const int iHP = clamp(Actor.hp, 0, iMax);
	const f32_t fWidth = iMax ? 524.f * iHP / iMax : 0.f;

	Fill({x + 8, 36, 524, 15}, {.21f, .24f, .29f, 1}, 82);

	if (fWidth > 0.f)
	{
		const f32_t fLeft = bLocal ? x + 532 - fWidth : x + 8;

		Fill({fLeft, 36, fWidth, 15}, Accent, 83);
		Fill({fLeft, 36, fWidth, 3}, {1, 1, 1, .32f}, 84);
	}

	for (int i = 1; i < 10; ++i)
	{
		Fill({x + 8 + i * 52.4f, 36, 1, 15}, {.02f, .04f, .07f, .53f}, 85);
	}

	const f32_t fInside = bLocal ? x + 531 : x + 9;

	Queue_CanvasLabel(83, {fInside, 11}, format(L"{} / {}", iHP, iMax), 16, DuelSoft, Opposite);

	// 상대가 나간 표본에서는 한 명만 남는다. 배열 번호 대신 같은 표본 안의 계정 ID로 반응과 시전을 연결한다.
	wstring Status;

	if (const auto* pFighter = Find_DuelFighter(State, Actor.id))
	{
		Status = Duel_Reaction(*pFighter);

		if (pFighter->combo)
		{
			const auto Combo = format(L"{} COMBO    {} 피해", pFighter->combo, pFighter->comboDamage);

			Queue_CanvasLabel(83, {fInside, 53}, Combo, 15, DuelGold, Opposite);
		}
	}

	if (Status.empty())
	{
		for (const auto& Cast : State.casts)
		{
			if (Cast.id == Actor.id)
			{
				Status = Duel_Cast(Cast);
				break;
			}
		}
	}

	if (!Status.empty())
	{
		Queue_CanvasLabel(83, {fAnchor, 53}, Status, 15, DuelGold, Align);
	}
	else if (State.phase == "battle" && iHP > 0)
	{
		// stepTicks는 한 칸 이동에 필요한 시간으로 정지 중에도 양수다. 시전·피격이 끝났다는 정보만 표시한다.
		Queue_CanvasLabel(83, {fAnchor, 53}, L"행동 가능", 15, DuelSoft, Align);
	}
}

void CLevelDuel::Draw_DuelSkills(const Shared::S2C_STATE& State)
{
	// 카드 순서는 키보드 배치를 따르지만 표시할 키와 공격 명령에는 저장된 슬롯 번호를 쓴다.
	// 별도 포션 행 없이 기본 공격까지 15개를 모두 배치한다.
	static constexpr int Slots[]{0, 1, 3, 4, 5, 12, 13, 6, 7, 8, 9, 10, 14, 2, 11};
	static_assert(size(Slots) == CKeyBindings::g_iCombatSlots);
	const auto& Keys = CPlayerController::Get().Get_Bindings();

	const auto Cursor = Engine::CGameInstance::Get().Get_MouseCanvasPos();

	const bool_t bCanClick = State.phase == "battle" && !UIWindow_Open();
	int iHover = -1;

	Fill({0, 617, 1280, 103}, DuelInk, 80);
	Fill({0, 617, 1280, 2}, {.35f, .39f, .44f, 1.f}, 81);

	for (size_t i = 0; i < size(Slots); ++i)
	{
		const int iSlot = Slots[i];

		if (static_cast<size_t>(iSlot) >= State.skills.size())
		{
			continue;
		}

		const auto& Skill = State.skills[iSlot];
		const auto& Frames = Shared::Get_DuelSkill(State.job, iSlot);
		const f32_t x = 219.f + static_cast<f32_t>(i) * 56.f;
		const Engine::SPRITE_RECT Cell{x, 633, 51, 76};
		const bool_t bHover = Cursor.x >= x && Cursor.x < x + Cell.w && Cursor.y >= Cell.y && Cursor.y < Cell.y + Cell.h;

		if (bHover)
		{
			iHover = iSlot;
		}

		Fill(Cell, bHover ? DuelGold : DuelPanel, 81);
		Image("hud/quick-empty", {x + 2, 635, 47, 47}, 82);

		if (Skill.iconId)
		{
			Image("skill/" + *Skill.iconId, {x + 3, 636, 45, 45}, 83);
		}

		// 재사용 대기는 월드 20Hz 단위다. 판정 구간의 60Hz로 환산하면 시간이 1/3만 표시된다.
		if (static_cast<size_t>(iSlot) < State.cooldowns.size() && State.cooldowns[iSlot])
		{
			const auto iLeft = State.cooldowns[iSlot];
			const f32_t fRatio = min(1.f, static_cast<f32_t>(iLeft) / max<int>(1, Frames.cooldown));

			Fill({x + 2, 635, 47, 47 * fRatio}, {.02f, .03f, .07f, .81f}, 84);

			const auto Seconds = format(L"{:.1f}", static_cast<f32_t>(iLeft) / Shared::TICKS_PER_SECOND);

			Label(Seconds, {x, 635, 51, 42}, 15, 85);
		}

		Fill({x + 2, 682, 47, 25}, DuelInk, 84);
		Label(Keys.Get_KeyName(iSlot + CKeyBindings::g_iMovementKeys), {x, 680, 51, 25}, 14, 85, DuelGold);

		if (Frames.airFrames)
		{
			Fill({x + 2, 706, 47, 3}, DuelBlue, 86);
		}

		if (bCanClick)
		{
			Bind(Cell, {COMBAT_ACTION::ATTACK, iSlot}, 89);
		}
	}

	Label(L"기술에 마우스를 올리면", {9, 635, 201, 25}, 15, 82, DuelSoft);
	Label(L"판정 프레임을 표시합니다.", {9, 661, 201, 25}, 15, 82, DuelSoft);
	Label(L"청록색 밑줄  ·  띄우기", {9, 688, 201, 21}, 14, 82, DuelBlue);

	if (!UIWindow_Open())
	{
		Button({1083, 648, 176, 49}, L"기권    Esc", {COMBAT_ACTION::WINDOW, 0, "duel-forfeit"}, 85);
	}

	if (iHover < 0 || UIWindow_Open())
	{
		return;
	}

	const auto& Frames = Shared::Get_DuelSkill(State.job, iHover);
	const auto& Skill = State.skills[iHover];
	const auto Key = Keys.Get_KeyName(iHover + CKeyBindings::g_iMovementKeys);
	const auto Title = format(L"[{}] {}    ·    기본 피해 {}", Key, CSpriteAsset::To_Wide(Skill.name), Frames.damage);
	const auto Timing = format(L"준비 {} F    /    판정 {} F    /    회수 {} F    ·    60 F = 1초", Frames.startup,
							   Frames.active, Frames.recovery);
	const auto Reaction =
		Frames.airFrames ? format(L"띄우기 {} F", Frames.airFrames) : format(L"경직 {} F", Frames.hitStun);
	const auto Reach = format(L"전방 {}칸    ·    깊이 {}칸    ·    높이 {} px    ·    {}", Frames.reach, Frames.lane,
							  Frames.hitHeight, Reaction);

	Fill({340, 507, 600, 101}, DuelInk, 91);
	Fill({340, 507, 600, 2}, DuelGold, 92);
	Label(Title, {350, 513, 580, 28}, 17, 92, DuelGold);
	Label(Timing, {350, 544, 580, 25}, 15, 92);
	Label(Reach, {350, 573, 580, 24}, 15, 92, DuelSoft);
}

void CLevelDuel::Draw_DuelResult(const Shared::S2C_STATE& State)
{
	// 제한 시간·동시 패배·기권의 승패를 체력으로 재계산하지 않는다. 서버가 수신자별로 결정한 결과를 그대로 표시한다.
	const bool_t bWin = State.phase == "win";
	const bool_t bDraw = State.phase == "draw";
	const auto* pResult = bDraw ? L"무승부" : bWin ? L"승리" : L"패배";
	const auto Color = bDraw ? DuelGold : bWin ? DuelBlue : DuelRed;
	const auto* pReason = State.duel && State.duel->forfeit ? (bWin ? L"상대 기권" : L"기권") : L"대전 종료";

	Fill({0, 78, 1280, 642}, {.03f, .04f, .06f, .54f}, 91);
	Fill({393, 214, 494, 270}, DuelInk, 92);
	Fill({393, 214, 494, 4}, Color, 93);
	Label(pReason, {395, 243, 490, 35}, 17, 94, DuelSoft);
	Label(pResult, {395, 283, 490, 74}, 42, 94, Color);
	Button({494, 393, 292, 55}, L"마을 귀환     Enter", {COMBAT_ACTION::TOWN}, 95);
}

NS_END
