#include "UISkillTree.h"
#include "GameInstance.h"
#include "PlayerController.h"

NS_BEGIN(Client)

static constexpr uint32_t g_iPaper = 0xF3F3E8;
static constexpr uint32_t g_iSoft = 0xAECCCF;
static constexpr uint32_t g_iTeal = 0x72E9D0;
static constexpr uint32_t g_iGold = 0xFFD183;
static wstring Num(const json& Value)
{
	return to_wstring(Value.get<int64_t>());
}

static wstring Seconds(const json& Ticks)
{
	const int iTenths = (Ticks.get<int>() + 1) / 2;

	return to_wstring(iTenths / 10) + L"." + to_wstring(iTenths % 10) + L"초";
}

void CUISkillTree::Draw_Content()
{
	const auto& Current = State();

	if (Current.job != 0)
	{
		Draw_JobSkills();
		return;
	}

	const string Nodes[] = {"base", "focus", "surge"};
	const wstring Description[] = {L"중거리에서 꾸준히 사용", L"높은 위력과 긴 사거리", L"근거리 광역 공격으로 교체"};
	const auto& Tree = m_Data.at("tree");

	if (Current.skills.size() < 2)
	{
		return;
	}

	const auto& Active = Current.skills.at(1);
	const auto& Preview = Tree.at(Nodes[node]).at("skill");
	const bool_t bApplied = Current.profile.tree == Nodes[node];
	wstring strPreviewName;

	Draw_Card({178, 70, 924, 580});
	Text(To_Wide(m_Data.at("classes").at(0).at("name")) + L"    /    스킬 트리", {219, 98, 595, 55}, 28, g_iPaper);
	Text(L"Lv." + to_wstring(Current.level) + L"     " + To_Wide(m_Data.at("classes").at(0).at("advancement")) +
			 L"    ·    직업 스킬 선택",
		 {220, 154, 770, 34}, 17, g_iSoft);
	Draw_Button({924, 106, 135, 44}, L"닫기    K", WINDOW_ACTION::CLOSE_PANEL);

	for (int i = 0; i < 3; ++i)
	{
		const f32_t x = 220.f + 284 * i;
		const auto& Node = Tree.at(Nodes[i]);
		const auto& Skill = Node.at("skill");
		const bool_t bActive = Current.profile.tree == Nodes[i];
		string strName = Skill.at("name").get<string>();
		string strIcon = Skill.value("iconId", i == 0 ? string("q") : Nodes[i]);

		// 장착한 분기는 단축키 줄과 같은 서버 표본을 쓴다. 다른 분기에서 기본으로 돌아갈 때만
		// 서버와 같은 표로 미리 본다. 결투와 직접 교체한 이펙트는 게시한 이름과 아이콘을 유지한다.
		if (bActive)
		{
			strName = Active.name;
			strIcon = Active.iconId.value_or(strIcon);
		}
		else if (i == 0 && Current.map != "arena" && Current.phase != "duel_queue")
		{
			if (const auto* pSkill = Shared::Find_BreakerPractice(Current.job, 1, Skill.value("effectId", string{})))
			{
				strName = pSkill->pName;
				strIcon = pSkill->pIcon;
			}
		}

		const wstring strTitle = To_Wide(strName);

		if (i == node)
		{
			strPreviewName = strTitle;
		}

		Fill({x, 212, 270, 153}, 0x14313F);
		Sprite("skill/" + strIcon, {x + 12, 223, 62, 62});
		Text(strTitle, {x + 82, 224, 185, 32}, 19, g_iPaper);
		Text(Description[i], {x + 82, 255, 185, 32}, 14, g_iSoft);
		Draw_Button({x + 14, 299, 242, 50},
					To_Wide(Node.at("name")) + (bActive ? L"   ·   적용 중" : L""),
					WINDOW_ACTION::SELECT_NODE, i, i == node);
	}

	Text(L"항목", {221, 386, 200, 34}, 16, g_iSoft);
	Text(L"현재    /    " + To_Wide(Active.name), {461, 386, 260, 34}, 16, g_iSoft);
	Text(L"선택    /    " + strPreviewName, {746, 386, 300, 34}, 16, g_iTeal);

	const string Fields[] = {"damage", "range", "cooldown"};
	const bool_t bDuel = Current.map == "arena" || Current.phase == "duel_queue";
	const wstring Labels[] = {bDuel ? L"기본 위력" : L"예상 피해", L"사거리  ·  칸", L"재사용 대기"};

	for (int i = 0; i < 3; ++i)
	{
		const f32_t y = 425.f + i * 38;
		const json Before = i == 0   ? json(Active.damage)
						  : i == 1 ? json(Active.range)
								   : json(Active.cooldown);
		const auto& After = bApplied ? Before : Preview.at(Fields[i]);

		Text(Labels[i], {221, y, 202, 34}, 17, g_iPaper);
		const auto Display = [&](const json& Value)
		{
			if (i == 0 && !bDuel)
			{
				return to_wstring(Shared::Pve_CombatValue(Shared::Pve_Damage(
					Current.stats, Current.job, Current.profile.weapon, Value.get<int>())));
			}

			return i == 2 ? Seconds(Value) : Num(Value);
		};
		Text(Display(Before), {461, y, 225, 34}, 18, g_iPaper);
		Text(Display(After), {746, y, 264, 34}, 18, After == Before ? g_iSoft : g_iGold);
	}

	Draw_Button({219, 565, 205, 50}, L"기본으로 초기화", WINDOW_ACTION::APPLY_NODE, 0);
	Text(L"전투 키    " + CPlayerController::Get().Get_Bindings().Get_KeyName(CKeyBindings::g_iMovementKeys + 1),
		 {454, 564, 262, 50}, 18, g_iSoft,
		 Engine::TEXT_ALIGN::CENTER);
	Draw_Button({769, 565, 290, 50}, L"선택 적용", WINDOW_ACTION::APPLY_NODE, node, true, !bApplied);
}

// 귀검사의 스킬은 서버가 보내 준 전투 슬롯 순서로 읽는다. 키를 바꿔도 HUD와 같은 슬롯을 가리킨다.
void CUISkillTree::Draw_JobSkills()
{
	const auto& Current = State();
	const auto& Job = m_Data.at("classes").at(Current.job);
	const auto& Weapon = Current.profile.weapon;
	const bool_t bDuel = Current.map == "arena" || Current.phase == "duel_queue";
	const auto& Bindings = CPlayerController::Get().Get_Bindings();

	Draw_Card({178, 70, 924, 580});
	Text(format(L"Lv.{}  {}  ·  스킬", Current.level, To_Wide(Job.at("name"))), {215, 89, 680, 44}, 25, g_iPaper);
	Draw_Button({924, 106, 135, 44}, L"닫기    K", WINDOW_ACTION::CLOSE_PANEL);

	if (Weapon.empty())
	{
		Text(L"무기 미장착", {217, 138, 670, 31}, 16, g_iSoft);
	}
	else
	{
		Sprite(Weapon, {217, 136, 34, 34});

		const auto iGrade = Enhancement(Current.profile, Weapon);

		if (Current.trial && Weapon == Shared::Box_Weapon(Shared::VENUS_BOX, Current.job))
		{
			const auto iApplied = min(size_t(iGrade), m_Data.at("enhancement").size());

			Text(format(L"체험 대여   +{}  {}    ·    공격력 +{} 단계 적용", iGrade, Get_ItemName(Weapon), iApplied),
				{260, 138, 790, 31}, 16, g_iGold);
		}
		else
		{
			Text(format(L"장착 무기   +{}  {}", iGrade, Get_ItemName(Weapon)), {260, 138, 605, 31}, 16, g_iGold);
		}
	}

	for (int i = 0; i < CKeyBindings::g_iCombatSlots && static_cast<size_t>(i) < Current.skills.size(); ++i)
	{
		const auto& Skill = Current.skills.at(i);
		const f32_t x = 214.f + 288.f * (i / 5);
		const f32_t y = 188.f + 78.f * (i % 5);
		const WINDOW_RECT Cell{x, y, 276, 70};

		Fill(Cell, 0x122634);
		Frame(Cell, Cell.Contains(m_Mouse) ? g_iTeal : 0x354D5C);

		if (Skill.iconId && !Skill.iconId->empty())
		{
			Sprite("skill/" + *Skill.iconId, {x + 9, y + 13, 44, 44});
		}

		Text(To_Wide(Skill.name), {x + 62, y + 6, 151, 27}, 15, g_iPaper);
		Text(Bindings.Get_KeyName(CKeyBindings::g_iMovementKeys + i), {x + 213, y + 6, 53, 27}, 13, g_iGold,
			 Engine::TEXT_ALIGN::RIGHT);

		const f64_t fSeconds = static_cast<f64_t>(Skill.cooldown) / Shared::TICKS_PER_SECOND;

		const auto iDamage = bDuel ? Skill.damage : Shared::Pve_CombatValue(
			Shared::Pve_Damage(Current.stats, Current.job, Weapon, Skill.damage));
		Text(format(L"{} {}  ·  {}칸  ·  {:.2f}초", bDuel ? L"위력" : L"피해", iDamage, Skill.range, fSeconds),
			 {x + 62, y + 34, 207, 25}, 13, g_iSoft);
	}

	Text(bDuel ? L"결투장 기본 위력  ·  사거리  ·  재사용 대기 시간" :
		L"장비를 반영한 적중 1회 예상 피해  ·  사거리  ·  재사용 대기 시간",
		 {215, 591, 850, 32}, 15, g_iSoft);
}

bool_t CUISkillTree::Key(int key)
{
	if (key == 'K')
	{
		Switch({});
		return true;
	}

	return CUIWindow::Key(key);
}
void CUISkillTree::Command(WINDOW_ACTION action, int index)
{
	if (action == WINDOW_ACTION::SELECT_NODE || action == WINDOW_ACTION::APPLY_NODE)
	{
		// 브레이커의 분기 선택만 서버에 전송한다. 귀검사의 정보창은 조회 전용이다.
		if (State().job != 0)
		{
			return;
		}

		node = clamp(index, 0, 2);

		if (action == WINDOW_ACTION::APPLY_NODE)
		{
			IGameSession::Get().Send(Shared::C2S_SKILL_TREE{node == 0 ? "base" : node == 1 ? "focus" : "surge"});
		}
	}
	else
	{
		CUIWindow::Command(action, index);
	}
}

NS_END
