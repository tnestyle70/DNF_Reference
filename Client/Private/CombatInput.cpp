#include "LevelCombat.h"
#include "CharacterSelection.h"
#include "DropItem.h"
#include "GameInstance.h"
#include "PlayerController.h"
#include "PotionQuick.h"
#include "SceneAudio.h"
#include "UIInputRouter.h"
#include <dinput.h>
#include <objbase.h>

NS_BEGIN(Client)

void CLevelCombat::Handle_WorldInput(const Shared::S2C_STATE& State)
{
	if (m_Changing || Get_WorldLevel(State) != m_Level)
	{
		return;
	}

	auto& ui = CUIInputRouter::Get();
	CPotionQuick::Get().Select(State, CCharacterSelection::Get().server);
	CLevelWorld::Handle_WorldInput(State);

	if (const auto click = ui.Pop_Click())
	{
		if (click->action == UI_ACTION::COMBAT_HUD && click->index >= 0 && size_t(click->index) < m_Clicks.size())
		{
			Activate(State, m_Clicks[click->index]);
		}

		return;
	}

	// 비전투 화면에서 X와 Enter가 겹치면 지금 방에 남아 획득을 먼저 요청한다.
	// 가이드와 이름 입력창이 열렸을 때는 키를 해당 창으로만 전달한다.
	if (Accepts_GameInput() && Engine::CGameInstance::Get().Is_KeyDown(DIK_X))
	{
		Activate(State, {COMBAT_ACTION::PICKUP});

		if (State.phase != "battle")
		{
			return;
		}
	}

	Handle_CombatKeys(State);
}

bool_t CLevelCombat::Accepts_GameInput() const
{
	return !m_Changing;
}

void CLevelCombat::Handle_CombatKeys(const Shared::S2C_STATE& State)
{
	auto& game = Engine::CGameInstance::Get();

	if (State.phase == "defeat" || (State.phase == "battle" && Shared::Can_Revive(State)))
	{
		if (game.Is_KeyDown(DIK_F12) || (State.phase == "defeat" && game.Is_KeyDown(DIK_RETURN)))
		{
			Activate(State, {COMBAT_ACTION::TOWN});
		}
		return;
	}

	if (State.phase != "battle")
	{
		if (State.phase != "loading" && (game.Is_KeyDown(DIK_RETURN) || game.Is_KeyDown(DIK_F12)))
		{
			Activate(State, {COMBAT_ACTION::TOWN});
		}

		return;
	}

	for (int i = 0; i < 6; ++i)
	{
		if (game.Is_KeyDown(uint8_t(DIK_1 + i)))
		{
			Activate(State, {COMBAT_ACTION::POTION, i});
		}
	}

	CPlayerController::Get().Submit_Attacks();
}

int CLevelCombat::Read_CardKey()
{
	constexpr uint8_t Keys[]{DIK_1, DIK_2, DIK_3, DIK_4, DIK_NUMPAD1, DIK_NUMPAD2, DIK_NUMPAD3, DIK_NUMPAD4};
	auto& Game = Engine::CGameInstance::Get();

	for (int i = 0; i < 8; ++i)
	{
		if (Game.Is_KeyDown(Keys[i]))
		{
			return i % 4 + 1;
		}
	}
	return 0;
}

void CLevelCombat::Reveal_Card(CARD_RESULT& Result, int iCard)
{
	// 새 표본이나 개별 전리품마다 효과음을 반복하지 않고 공개가 확정될 때 한 번만 울린다.
	Result.iCard = iCard;
	Result.eStep = RESULT_STEP::REVEAL;
	Result.iDeadlineMs = GetTickCount64() + 2000;
	CSceneAudio::Get().Play(L"CardOpen");
}

void CLevelCombat::Activate(const Shared::S2C_STATE& State, const COMBAT_CLICK& Hit)
{
	auto& net = IGameSession::Get();

	switch (Hit.action)
	{
	case COMBAT_ACTION::SURFACE:
		break;
	case COMBAT_ACTION::ATTACK:
		if (State.phase == "battle" && Hit.index >= 0 && size_t(Hit.index) < State.skills.size())
		{
			net.Send(Shared::C2S_ATTACK{uint8_t(Hit.index)});
		}
		break;
	case COMBAT_ACTION::PICKUP:
		if (!Hit.id.empty())
		{
			net.Send(Shared::C2S_PICKUP{Hit.id});
		}
		else if (const auto* drop = CDropItem::Nearest(State))
		{
			net.Send(Shared::C2S_PICKUP{drop->id});
		}
		break;
	case COMBAT_ACTION::TOWN:
		net.Send(Shared::C2S_RETURN_TOWN{});
		break;
	case COMBAT_ACTION::REVIVE:
		// 버튼을 그린 뒤 파티가 승리했거나 이미 되살아났을 수 있다.
		if (Shared::Can_Revive(State))
		{
			net.Send(Shared::C2S_REVIVE{});
		}
		break;
	case COMBAT_ACTION::POTION:
		if (!State.trial && State.phase == "battle" && CPotionQuick::Get().Get_Slot() == Hit.index)
		{
			GUID id{};

			if (SUCCEEDED(CoCreateGuid(&id)))
			{
				Shared::REQUEST_ID request{};
				static_assert(sizeof(id) == sizeof(request.Bytes));
				memcpy(request.Bytes.data(), &id, sizeof(id));
				net.Send(Shared::C2S_USE_POTION{request});
			}
		}
		break;
	case COMBAT_ACTION::WINDOW:
		Open_UIWindow(Hit.id);
		break;
	default:
		break;
	}
}

NS_END
