#pragma once

#include "LevelCombat.h"

NS_BEGIN(Client)

// 수련장과 전직 체험에서만 훈련 표적, 가이드, 이름 입력을 관리한다.
class CLevelTraining final : public CLevelCombat
{
private:
	CLevelTraining(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLevelTraining() override;

private:
	void On_StateRoute(const Shared::S2C_STATE& State) override;
	bool_t Accepts_GameInput() const override;
	void Draw_CombatHUD(const Shared::S2C_STATE& State, f64_t fNowMs) override;
	void Handle_CombatKeys(const Shared::S2C_STATE& State) override;
	void Activate(const Shared::S2C_STATE& State, const COMBAT_CLICK& Hit) override;

private:
	void Draw_Practice(const Shared::S2C_STATE& State, f64_t fNowMs);
	void Draw_Sandbag(const Shared::STATE_ACTOR& Target);
	void Draw_PracticePanel(const Shared::S2C_STATE& State);
	void Draw_TrialPortrait(uint8_t iJob, f64_t fElapsedMs);
	// 입장 제목은 자동으로 재생하고, 사용자가 연 가이드만 입력을 가린다.
	void Draw_PracticeGuide(f64_t fElapsedMs);
	void Draw_Name();

private:
	// 체험 시작 시각과 입력 상태는 이 레벨에서만 유효하다. 이름을 받는 동안 이동 키를 소비하지 않는다.
	f64_t m_fEnteredMs{-1.};
	bool_t m_bPortraitReady{};
	uint64_t m_iNameNoticeRevision{};
	bool_t m_bNameInvalid{};
	optional<uint64_t> m_CreateNoticeRevision;
	bool_t m_Guide{}, m_Entering{};
	bool_t m_BreakerTrial{};

private:
	HRESULT Ready_Combat(const Shared::S2C_STATE& State) override;

public:
	static unique_ptr<CLevelTraining> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
};

NS_END
