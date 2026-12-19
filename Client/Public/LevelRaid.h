#pragma once

#include "LevelCombat.h"

NS_BEGIN(Client)

// 레이드 매칭부터 전투와 결과까지 같은 레벨을 유지한다. 베누스는 서버 관문 번호에 맞춰 외형과 HUD를 바꾼다.
class CLevelRaid : public CLevelCombat
{
protected:
	CLevelRaid(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLevelRaid() override = default;

	// 매 프레임 HUD와 관문 전환 입력
protected:
	void Draw_CombatHUD(const Shared::S2C_STATE& State, f64_t fNowMs) override;
	bool_t Draw_MonsterTransition(const Shared::S2C_STATE& State, const Shared::STATE_ACTOR& Actor,
								 f64_t fNowMs) override;
	virtual bool_t Shows_RaidEntrance() const
	{
		return true;
	}

private:
	// 무력화, 하단 막대와 피해 배율은 체력과 독립적이다. 미전송 값은 비활성 상태로 남긴다.
	struct BOSS_METERS
	{
		optional<f32_t> fStagger;
		optional<f32_t> fStrip;
		int iDamagePercent{100};
	};
	bool_t Draw_VenusTransition(const Shared::S2C_STATE& State, f32_t fExtraTicks);
	void Draw_LudisCutIn(f32_t fProgress);
	void Draw_VenusEntrance(uint8_t iGate, f32_t fProgress);
	void Draw_Glass(f32_t fProgress, bool_t bGold);
	void Draw_BossHUD(const Shared::S2C_STATE& State, f64_t fNowMs);
	void Draw_BossLines(int iLines);
	void Draw_VenusCast(const Shared::S2C_STATE& State);
	void Draw_BossMeters(const BOSS_METERS& Meters);
	f64_t Update_HealthTrail(uint8_t iGate, f64_t fRatio, f64_t fNowMs);
	bool_t Accepts_GameInput() const override;
	bool_t Showing_VenusCards(const Shared::S2C_STATE& State) const;
	void Draw_VenusRewards(const Shared::S2C_STATE& State);
	void Update_VenusRecords(const Shared::S2C_STATE& State);
	void Draw_VenusRecords();
	void Draw_Harbor(const Shared::S2C_STATE& State, f64_t fNowMs);
	void Draw_HarborRoute(const Shared::S2C_STATE& State);
	void Draw_HarborLoot(const Shared::S2C_STATE& State);
	void Draw_NextGate();
	void Handle_CombatKeys(const Shared::S2C_STATE& State) override;
	void Activate(const Shared::S2C_STATE& State, const COMBAT_CLICK& Hit) override;

	// 관문 진입 때 확정한 표시 이름을 HUD에서 매 프레임 재사용한다.
private:
	wstring m_strBossName;
	BOSS_METERS m_BossMeters{};
	bool_t m_bTargetZile{};
	uint8_t m_iTrailGate{};
	f64_t m_fTrailStartMs{};
	f64_t m_fTrailFrom{};
	f64_t m_fTrailTarget{};
	CARD_RESULT m_VenusCards;
	bool_t m_bRewardBookOpen{};
	// 서버가 관문 종료를 알릴 때만 이번 도전 시간을 고정한다. 최고 기록은 최종 승리 시 한 번 비교한다.
	array<uint64_t, 3> m_VenusTicks{};
	array<uint64_t, 3> m_VenusBest{};
	array<bool_t, 3> m_VenusNew{};
	bool_t m_bVenusRecorded{};
	// 지도에서 목적지 선택과 서버의 관문 이동 요청을 분리한다.
	enum class HARBOR_MAP { CLOSED, OPEN, DESERT };
	HARBOR_MAP m_eHarborMap{HARBOR_MAP::CLOSED};
	// 같은 관문의 30Hz 위치 표본으로 재생을 다시 시작하지 않는다.
	uint8_t m_iSceneGate{};
	uint64_t m_iEntranceTick{};
	optional<uint64_t> m_iLudisStart;
	optional<uint64_t> m_iPlazaTick;
	bool_t m_bEntering{};
	bool_t m_bInChapel{};

	// 객체의 초기화 및 생성
protected:
	virtual HRESULT Ready_Boss(string& strPortrait, wstring& strName);

private:
	HRESULT Ready_Combat(const Shared::S2C_STATE& State) override;

public:
	static unique_ptr<CLevelRaid> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
};

NS_END
