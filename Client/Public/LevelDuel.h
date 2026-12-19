#pragma once

#include "LevelCombat.h"

NS_BEGIN(Client)

// 매칭이 성립한 두 플레이어의 준비, 대전, 승패 화면을 관리한다. 매칭 대기창은 마을에서 처리한다.
class CLevelDuel final : public CLevelCombat
{
private:
	CLevelDuel(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLevelDuel() override = default;

private:
	void Handle_WorldInput(const Shared::S2C_STATE& State) override;
	void Draw_CombatHUD(const Shared::S2C_STATE& State, f64_t fNowMs) override;
	// 같은 서버 표본에서 두 사람의 체력과 자세를 읽고 로컬 여부로 좌우를 정한다.
	void Draw_DuelFighter(const Shared::S2C_STATE& State, const Shared::STATE_ACTOR& Actor, bool_t bLocal);
	void Draw_DuelSkills(const Shared::S2C_STATE& State);
	void Draw_DuelResult(const Shared::S2C_STATE& State);

public:
	static unique_ptr<CLevelDuel> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
};

NS_END
