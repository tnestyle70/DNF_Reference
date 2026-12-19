#include "UIParty.h"

NS_BEGIN(Client)

static constexpr auto Center = Engine::TEXT_ALIGN::CENTER;
static constexpr auto Right = Engine::TEXT_ALIGN::RIGHT;
static constexpr uint32_t Gold = 0xf1cc8e, TextColor = 0xe6e2df, Muted = 0xafacbe;

void CUIParty::Draw_Content()
{
	if (!State().venus.lobby && !State().venus.harborLobby)
	{
		Switch({});
		return;
	}

	Fill({344, 126, 592, 461}, 0x0c0c14, .98f);
	Frame({344, 126, 592, 461}, 0xb4925b);
	Fill({347, 129, 586, 35}, 0x24304a);
	Text(L"파티 결성", {344, 129, 592, 35}, 18, TextColor, Center);
	Button({902, 133, 24, 24}, L"×", WINDOW_ACTION::CLOSE_PANEL);
	if (State().venus.harborLobby)
	{
		Sprite("Harbor/rubra/portrait.png", {368, 176, 37, 37});
		Sprite("Harbor/selgeiper/portrait.png", {412, 176, 37, 37});
		Text(L"항구   ·   디레지에 레이드", {468, 178, 275, 34}, 18, Gold);
	}
	else
	{
		Sprite("UI/Venus/Gates.png", {360, 178, 175, 34});
		Text(L"미의 여신 베누스", {554, 178, 213, 34}, 18, Gold);
	}
	Text(L"채널 " + to_wstring(State().channel) + L"    " + to_wstring(State().venus.members.size()) + L" / 4",
		 {756, 178, 158, 34}, 15, 0x9ee9ce, Right);
	Draw_Members();
	Draw_Actions();
}

void CUIParty::Command(WINDOW_ACTION action, int index)
{
	using Action = Shared::VENUS_ACTION;

	switch (action)
	{
	case WINDOW_ACTION::VENUS_CREATE:
		Send(Action::CREATE);
		break;
	case WINDOW_ACTION::VENUS_INVITE:
		Send(Action::INVITE, "p" + to_string(index));
		break;
	case WINDOW_ACTION::VENUS_ACCEPT:
		Send(Action::ACCEPT);
		break;
	case WINDOW_ACTION::VENUS_DECLINE:
		Send(Action::DECLINE);
		break;
	case WINDOW_ACTION::VENUS_LEAVE:
		Send(Action::LEAVE);
		break;
	default:
		CUIWindow::Command(action, index);
	}
}

void CUIParty::Draw_Members()
{
	const auto& state = State();
	const auto& party = state.venus;

	Fill({362, 220, 556, 26}, 0x272431);
	Text(L"대기 지역의 모험가", {378, 221, 260, 24}, 13, Gold);
	Text(L"직업", {637, 221, 154, 24}, 13, Gold);
	Text(L"파티", {804, 221, 98, 24}, 13, Gold, Center);
	f32_t top = 248;

	for (const auto& actor : state.players)
	{
		const bool_t mine = actor.id == state.me;
		const bool_t leader = actor.id == party.leader;
		const bool_t member = find(party.members.begin(), party.members.end(), actor.id) != party.members.end();
		const int job = actor.slot.value_or(0);

		Fill({362, top, 556, 51}, member ? 0x1B2729 : 0x141620);
		Sprite("job" + to_string(job), {371, top + 3, 48, 45});
		Text(Name(actor.id) + (mine ? L"  (나)" : L""), {431, top, 202, 51}, 15, mine ? Gold : TextColor);
		Text(To_Wide(m_Data.at("classes").at(job).at("name").get<string>()), {637, top, 157, 51}, 14, Muted);

		if (member)
		{
			Text(leader ? L"파티장" : L"파티원", {804, top, 98, 51}, 14, leader ? Gold : 0x89e9b0, Center);
		}
		else if (party.leader == state.me && party.members.size() < 4 && actor.id.size() == 2 &&
				 actor.id[0] == 'p' && actor.id[1] >= '1' && actor.id[1] <= '4')
		{
			// p1~p4의 고정 ID를 사용한다. 누른 후 목록이 재정렬되어도 다른 사람을 초대하지 않는다.
			Button({804, top + 10, 98, 31}, L"초대", WINDOW_ACTION::VENUS_INVITE, actor.id[1] - '0');
		}
		else
		{
			Text(L"대기", {804, top, 98, 51}, 14, Muted, Center);
		}

		top += 53;
	}
}

void CUIParty::Draw_Invite()
{
	Text(Name(State().venus.inviteFrom) + L" 님이 파티에 초대했습니다.", {360, 469, 560, 36}, 16, Gold, Center);
	Button({478, 525, 145, 38}, L"수락", WINDOW_ACTION::VENUS_ACCEPT);
	Button({655, 525, 145, 38}, L"거절", WINDOW_ACTION::VENUS_DECLINE);
}

void CUIParty::Draw_Actions()
{
	const auto& state = State();
	const auto& party = state.venus;

	if (!party.inviteFrom.empty())
	{
		Draw_Invite();
		return;
	}

	if (party.leader.empty())
	{
		Text(L"파티를 만든 뒤 함께 입장할 모험가를 초대하세요.", {360, 468, 560, 38}, 14, Muted, Center);
		Button({555, 525, 170, 38}, L"파티 결성", WINDOW_ACTION::VENUS_CREATE);
		return;
	}

	const bool_t leader = party.leader == state.me;

	const auto* pHint = party.harborLobby ? L"파티장이 입장을 확인하면 전원이 함께 출발합니다." :
		L"파티장이 난이도를 고르면 전원이 함께 입장합니다.";
	Text(leader ? pHint : L"파티장의 입장을 기다리고 있습니다.",
		 {360, 468, 560, 38}, 14, Muted, Center);
	Button({leader ? 478.f : 567.f, 525, 145, 38}, leader ? L"파티 해산" : L"파티 탈퇴", WINDOW_ACTION::VENUS_LEAVE);

	if (leader)
	{
		Button({655, 525, 145, 38}, party.harborLobby ? L"레이드 입장" : L"난이도 선택", WINDOW_ACTION::VENUS_PORTAL);
	}
}

void CUIParty::Button(WINDOW_RECT rect, const wstring& label, WINDOW_ACTION action, int index)
{
	const bool_t hover = rect.Contains(m_Mouse);

	Fill(rect, hover ? 0x564265 : 0x292338);
	Frame(rect, hover ? 0xF4CB82 : 0x776182);
	Text(label, rect, 14, hover ? 0xffe2a6 : TextColor, Center);
	m_Buttons.push_back({rect, action, index});
}

void CUIParty::Send(Shared::VENUS_ACTION action, string target)
{
	if (!IGameSession::Get().Send(Shared::C2S_VENUS{action, move(target)}))
	{
		Show_Notice(L"파티 요청을 보내지 못했습니다.");
	}
	else if (action == Shared::VENUS_ACTION::INVITE)
	{
		Show_Notice(L"파티 초대를 요청했습니다.");
	}
}

wstring CUIParty::Name(const string& id) const
{
	for (const auto& actor : State().players)
	{
		if (actor.id == id)
		{
			return To_Wide(actor.name.value_or(id));
		}
	}

	return To_Wide(id);
}

NS_END
