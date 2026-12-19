#include "PlayerController.h"
#include "UIInputRouter.h"
#include "GameInstance.h"
#include "GameSession.h"
#include <dinput.h>

NS_BEGIN(Client)

CPlayerController& CPlayerController::Get()
{
	static CPlayerController player;

	return player;
}

Engine::float2_t CPlayerController::Read_Movement() const
{
	if (CUIInputRouter::Get().Accepts_Text())
	{
		return {};
	}

	const auto& keys = m_Bindings.Get_Keys();
	auto& input = Engine::CGameInstance::Get();

	return {static_cast<f32_t>(input.Is_KeyPressing(Scan(keys[1]))) -
				static_cast<f32_t>(input.Is_KeyPressing(Scan(keys[0]))),
			static_cast<f32_t>(input.Is_KeyPressing(Scan(keys[3]))) -
				static_cast<f32_t>(input.Is_KeyPressing(Scan(keys[2])))};
}

// 배열 앞의 네 이동 키를 건너뛴다. 패킷에는 각자 지정한 가상 키 대신 양쪽이 공유하는 기술 슬롯을 쓴다.
void CPlayerController::Submit_Attacks()
{
	if (CUIInputRouter::Get().Accepts_Text())
	{
		return;
	}

	const auto& keys = m_Bindings.Get_Keys();
	auto& Input = Engine::CGameInstance::Get();

	auto& Session = IGameSession::Get();

	const auto* pState = Session.Get_Replication().Get_State();
	constexpr uint8_t g_iSwordSlot = 7;
	const bool_t bRepeat = pState && pState->practice && pState->phase == "battle" &&
		pState->skills.size() > g_iSwordSlot && pState->skills[g_iSwordSlot].cooldown == 0 &&
		pState->cooldowns.size() > g_iSwordSlot;
	bool_t bPressed = false;

	for (uint8_t index = 0; index < CKeyBindings::g_iCombatSlots; ++index)
	{
		if (bRepeat && index == g_iSwordSlot)
		{
			continue;
		}

		if (Input.Is_KeyDown(Scan(keys[CKeyBindings::g_iMovementKeys + index])))
		{
			Session.Send(Shared::C2S_ATTACK{index});
			bPressed = true;
		}
	}

	if (!bRepeat)
	{
		m_iLastAttackTick.reset();
		return;
	}

	// 서버의 한 칸짜리 입력 대기열은 이번에 누른 다른 기술에 먼저 내준다.
	if (bPressed)
	{
		m_iLastAttackTick = pState->tick;
		return;
	}

	const uint8_t iScan = Scan(keys[CKeyBindings::g_iMovementKeys + g_iSwordSlot]);

	if (m_iLastAttackTick != pState->tick && pState->recoveryTicks == 0 &&
		pState->cooldowns[g_iSwordSlot] == 0 && Input.Is_KeyPressing(iScan))
	{
		m_iLastAttackTick = pState->tick;
		Session.Send(Shared::C2S_ATTACK{g_iSwordSlot});
	}
}

void CPlayerController::Select_Profile(int profile)
{
	m_Profile = profile >= 1 && profile <= 4 ? profile : 1;
	m_Bindings.Load_Profile(m_Profile);
	m_iLastAttackTick.reset();
}

int CPlayerController::Get_Profile() const
{
	return m_Profile;
}

const CKeyBindings& CPlayerController::Get_Bindings() const
{
	return m_Bindings;
}

bool_t CPlayerController::Reset_Bindings()
{
	auto next = m_Bindings;
	next.Reset();

	if (!next.Save_Profile(m_Profile))
	{
		return false;
	}

	m_Bindings = move(next);

	return true;
}

bool_t CPlayerController::Bind(int slot, int key)
{
	auto next = m_Bindings;

	if (!next.Try_Bind(slot, key) || !next.Save_Profile(m_Profile))
	{
		return false;
	}

	m_Bindings = move(next);

	return true;
}

uint8_t CPlayerController::Scan(int key)
{
	// 한글 입력기에서 방향키의 E0 접두사가 생략되면 숫자패드 4가 왼쪽 키로 처리된다.
	switch (key)
	{
	case VK_LEFT: return DIK_LEFT;
	case VK_RIGHT: return DIK_RIGHT;
	case VK_UP: return DIK_UP;
	case VK_DOWN: return DIK_DOWN;
	}

	const UINT code = MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_VSC_EX);

	return static_cast<uint8_t>((code & 0xff) | ((code >> 8) == 0xe0 ? 0x80 : 0));
}

NS_END
