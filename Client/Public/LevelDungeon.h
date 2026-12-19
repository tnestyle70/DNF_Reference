#pragma once

#include "LevelCombat.h"

NS_BEGIN(Client)

// 산호 여울을 돌파한 뒤에만 다음 방 진입을 제안한다. 방 이동은 서버가 확정한 다음 표본부터 보인다.
class CLevelDungeon final : public CLevelCombat
{
private:
	CLevelDungeon(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLevelDungeon() override = default;

private:
	void On_StateRoute(const Shared::S2C_STATE& State) override;
	bool_t Accepts_GameInput() const override;
	void Draw_CombatHUD(const Shared::S2C_STATE& State, f64_t fNowMs) override;
	// 키 입력과 버튼 클릭 모두 다음 방으로 넘어갈 수 있는지 확인한다.
	void Handle_CombatKeys(const Shared::S2C_STATE& State) override;
	void Activate(const Shared::S2C_STATE& State, const COMBAT_CLICK& Hit) override;

private:
	void Draw_Continue();
	void Select_Card(const Shared::S2C_STATE& State, int iCard);
	void Check_Pickup(const Shared::S2C_STATE& State);
	void Leave_Result(const Shared::S2C_STATE& State, bool_t bRetry);
	void Route_Return(const Shared::S2C_STATE& State);
	void Route_Destination(const Shared::S2C_STATE& State);

private:
	// 미궁의 바닥 전리품만 획득 응답을 기다린다. 지급된 상자와 별개로 변동 수량을 확인한다.
	struct RESULT : CARD_RESULT
	{
		Shared::STATE_DROP Pending{};
		uint64_t iBeforeCount{}, iBeforeGold{};
		uint64_t iNotice{};
		uint8_t iRetryGate{};
	};
	RESULT m_Result;
	int m_iBridgeChannel{};

public:
	static unique_ptr<CLevelDungeon> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext,
										   int iBridgeChannel = 0);
};

NS_END
