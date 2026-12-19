#include "UIDuel.h"
#include "DuelFrames.h"
#include "PlayerController.h"

NS_BEGIN(Client)

static constexpr uint32_t DuelPaper = 0xF4EEE4;
static constexpr uint32_t DuelGold = 0xF7CB81;
static constexpr uint32_t DuelSoft = 0xA3B5CB;
static constexpr uint32_t DuelMint = 0x77E0D4;
static constexpr uint32_t DuelPanel = 0x121C2A;
static constexpr auto Center = Engine::TEXT_ALIGN::CENTER;

void CUIDuel::Draw_Content()
{
	// 하나의 창을 열어도 위상은 프레임마다 바뀔 수 있다. 표시할 명령은 마지막 서버 상태로 한정한다.
	if (State().phase == "duel_queue")
	{
		Draw_Queue();
	}
	else if (State().map == "arena")
	{
		Draw_Forfeit();
	}
	else
	{
		Draw_Entrance();
	}
}

void CUIDuel::Command(WINDOW_ACTION Action, int iIndex)
{
	auto& Network = IGameSession::Get();

	// 판단 1. 입장 요청에 성공해도 클라이언트가 대전 상대를 만들지 않는다. 대기창은 서버가 큐를 확정하면 열린다.
	if (Action == WINDOW_ACTION::DUEL_ENTER && Can_Enter())
	{
		if (Network.Send(Shared::C2S_ENTER{Shared::ROOM_MODE::DUEL}))
		{
			Switch({});
		}
		else
		{
			Show_Notice(L"매칭을 요청하지 못했습니다.");
		}

		return;
	}

	// 판단 2. 매칭 취소와 기권은 같은 패킷을 쓴다. 대기창의 늦은 클릭을 기권으로 바꾸지 않는다.
	const bool_t bCancel = Action == WINDOW_ACTION::DUEL_CANCEL && State().phase == "duel_queue";
	const bool_t bForfeit = Action == WINDOW_ACTION::DUEL_FORFEIT && State().map == "arena" &&
						  (State().phase == "loading" || State().phase == "battle");

	if (bCancel || bForfeit)
	{
		if (!Network.Send(Shared::C2S_RETURN_TOWN{}))
		{
			Show_Notice(L"마을 복귀를 요청하지 못했습니다.");
		}

		return;
	}

	CUIWindow::Command(Action, iIndex);
}

bool_t CUIDuel::Key(int iKey)
{
	if (iKey == VK_ESCAPE)
	{
		Command(State().phase == "duel_queue" ? WINDOW_ACTION::DUEL_CANCEL : WINDOW_ACTION::CLOSE_PANEL, 0);
	}
	else if (iKey == VK_RETURN && State().phase == "town")
	{
		Command(WINDOW_ACTION::DUEL_ENTER, 0);
	}

	return true;
}

void CUIDuel::Draw_Entrance()
{
	const auto& StateNow = State();
	const auto& Job = m_Data.at("classes").at(StateNow.job);

	Draw_Card({151, 51, 978, 618});
	Sprite("menu.i107", {183, 76, 32, 32});
	Text(L"결투장", {229, 68, 148, 45}, 28, DuelPaper);
	Text(L"1 대 1    /    개인전", {344, 77, 290, 34}, 16, DuelGold);
	Draw_Button({968, 71, 130, 40}, L"닫기   Esc", WINDOW_ACTION::CLOSE_PANEL);
	Fill({182, 125, 916, 1}, 0x624D34);

	// 마을에서 확정된 직업 그림과 실제 기술 슬롯을 쓴다. 장비·포션은 대전 판정에 관여하지 않는다.
	Fill({182, 141, 301, 368}, DuelPanel);
	Fill({182, 141, 301, 3}, 0x4DA9B9);
	Sprite("job" + to_string(StateNow.job), {195, 151, 276, 276});
	Text(To_Wide(Job.at("name").get<string>()), {188, 427, 289, 37}, 23, DuelPaper, Center);
	Text(L"공통 HP 1,000    ·    제한 시간 90초", {185, 466, 295, 28}, 15, DuelMint, Center);
	Text(L"준비 3초 후 전투가 시작됩니다.", {183, 518, 309, 29}, 15, DuelPaper);
	Text(L"포션과 장비 변경은 사용할 수 없습니다.", {183, 545, 315, 29}, 15, DuelSoft);
	Draw_SkillTable();

	Fill({182, 586, 916, 1}, 0x624D34);

	const bool_t bReady = Can_Enter();

	Text(bReady ? L"상대를 찾는 동안에는 Esc로 매칭을 취소할 수 있습니다."
				: L"마을에서 주문과 개인 교환을 마친 뒤 신청하세요.",
		 {183, 602, 620, 43}, 16, DuelSoft);
	Draw_Button({841, 601, 257, 46}, L"매칭 시작     Enter", WINDOW_ACTION::DUEL_ENTER, 0, true, bReady,
				"shop/buy-skin");
}

void CUIDuel::Draw_SkillTable()
{
	// 서버와 같은 직업·슬롯으로 프레임을 조회한다. 사용자가 키를 바꿔도 기술과 수치는 같은 행에 남는다.
	const auto& Current = State();
	const auto& Keys = CPlayerController::Get().Get_Bindings();

	const auto iCount = min<size_t>(Current.skills.size(), CKeyBindings::g_iCombatSlots);

	Text(L"내 기술", {507, 134, 144, 32}, 19, DuelGold);
	Text(L"60프레임 = 1초    ·    기본 피해 기준", {682, 134, 410, 32}, 14, DuelSoft, Engine::TEXT_ALIGN::RIGHT);
	Fill({507, 170, 591, 26}, 0x283449);
	Text(L"키", {510, 170, 52, 26}, 14, DuelSoft, Center);
	Text(L"기술", {572, 170, 186, 26}, 14, DuelSoft);

	const wchar_t* Names[] = {L"준비", L"판정", L"회수", L"피해", L"띄우기"};

	for (int i = 0; i < 5; ++i)
	{
		Text(Names[i], {785.f + 62 * i, 170, 62, 26}, 14, DuelSoft, Center);
	}

	for (size_t i = 0; i < iCount; ++i)
	{
		const auto& Skill = Current.skills[i];
		const auto& Frames = Shared::Get_DuelSkill(Current.job, i);
		const f32_t y = 198.f + 25.f * static_cast<f32_t>(i);
		const WINDOW_RECT Row{507, y, 591, 24};

		Fill(Row, Row.Contains(m_Mouse) ? 0x264057 : i % 2 == 0 ? DuelPanel : 0x172333);
		Text(Keys.Get_KeyName(CKeyBindings::g_iMovementKeys + static_cast<int>(i)), {510, y, 52, 24}, 14, DuelGold,
			 Center);

		if (Skill.iconId)
		{
			Sprite("skill/" + *Skill.iconId, {566, y + 2, 20, 20});
		}

		Text(To_Wide(Skill.name), {593, y, 191, 24}, 14, DuelPaper);
		Text(to_wstring(Frames.startup), {785, y, 62, 24}, 14, DuelSoft, Center);
		Text(to_wstring(Frames.active), {847, y, 62, 24}, 14, DuelGold, Center);
		Text(to_wstring(Frames.recovery), {909, y, 62, 24}, 14, DuelSoft, Center);
		Text(to_wstring(Frames.damage), {971, y, 62, 24}, 14, DuelPaper, Center);
		Text(Frames.airFrames ? format(L"{} F", Frames.airFrames) : L"―", {1033, y, 62, 24}, 14,
			 Frames.airFrames ? DuelMint : DuelSoft, Center);
	}
}

void CUIDuel::Draw_Queue()
{
	Draw_Card({392, 217, 496, 286});
	Fill({393, 218, 494, 4}, 0x42B9BE);
	Text(L"1 대 1 결투장", {410, 245, 460, 33}, 17, DuelMint, Center);
	Text(L"상대를 찾고 있습니다", {406, 280, 468, 57}, 26, DuelPaper, Center);
	Text(L"매칭되면 결투장으로 자동 이동합니다.", {404, 347, 472, 31}, 16, DuelSoft, Center);
	Draw_Button({505, 415, 270, 48}, L"매칭 취소    Esc", WINDOW_ACTION::DUEL_CANCEL);
}

void CUIDuel::Draw_Forfeit()
{
	Draw_Card({392, 217, 496, 286});
	Fill({393, 218, 494, 4}, 0xBF6145);
	Text(L"결투를 기권하시겠습니까?", {406, 251, 468, 51}, 23, DuelPaper, Center);
	Text(L"기권하면 패배하고 마을로 돌아갑니다.", {406, 318, 468, 30}, 16, DuelGold, Center);
	Text(L"확인 중에도 대전은 계속됩니다.", {406, 351, 468, 28}, 15, DuelSoft, Center);
	Draw_Button({425, 416, 205, 48}, L"계속하기    Esc", WINDOW_ACTION::CLOSE_PANEL, 0, true);
	Draw_Button({650, 416, 205, 48}, L"기권하기", WINDOW_ACTION::DUEL_FORFEIT);
}

bool_t CUIDuel::Can_Enter() const
{
	const auto& Trade = IGameSession::Get().Get_Replication().Get_Trade();

	return State().phase == "town" && !State().trial && !Pending_Buy() &&
		   (!Trade || Trade->state == Shared::TRADE_STATE::CLOSED);
}

NS_END
