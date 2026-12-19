#include "LevelDuel.h"
#include "GameInstance.h"
#include "PlayerController.h"
#include "UIInputRouter.h"
#include <dinput.h>

NS_BEGIN(Client)

CLevelDuel::CLevelDuel(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CLevelCombat(pDevice, pContext, LEVEL::DUEL)
{
}

// 대전에서는 결투 HUD가 등록한 기술, 기권 확인, 결과 귀환만 받는다.
// 이전 프레임의 클릭을 읽으므로 loading → battle → 결과 경계에서도 현재 서버 상태를 다시 검사한다.
void CLevelDuel::Handle_WorldInput(const Shared::S2C_STATE& State)
{
	if (m_Changing || Get_WorldLevel(State) != m_Level)
	{
		return;
	}

	const bool_t bBattle = State.phase == "battle";
	const bool_t bResult = State.phase == "win" || State.phase == "lose" || State.phase == "draw";

	if (bBattle)
	{
		CLevelWorld::Handle_WorldInput(State);
	}

	const auto Click = CUIInputRouter::Get().Pop_Click();

	if (Click)
	{
		if (Click->action != UI_ACTION::COMBAT_HUD || Click->index < 0 ||
			static_cast<size_t>(Click->index) >= m_Clicks.size())
		{
			return;
		}

		const auto& Hit = m_Clicks[Click->index];
		const bool_t bAttack = Hit.action == COMBAT_ACTION::ATTACK && bBattle;
		const bool_t bForfeit =
			Hit.action == COMBAT_ACTION::WINDOW && Hit.id == "duel-forfeit" && (bBattle || State.phase == "loading");
		const bool_t bReturn = Hit.action == COMBAT_ACTION::TOWN && bResult;

		if (bAttack || bForfeit || bReturn)
		{
			Activate(State, Hit);
		}

		return;
	}

	if (bBattle)
	{
		CPlayerController::Get().Submit_Attacks();
	}
	else if (bResult && Engine::CGameInstance::Get().Is_KeyDown(DIK_RETURN))
	{
		Activate(State, {COMBAT_ACTION::TOWN});
	}
}

unique_ptr<CLevelDuel> CLevelDuel::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	return unique_ptr<CLevelDuel>(new CLevelDuel(pDevice, pContext));
}

NS_END
