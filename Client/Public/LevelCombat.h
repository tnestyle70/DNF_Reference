#pragma once

#include "LevelWorld.h"
#include "Effect.h"

NS_BEGIN(Client)

unique_ptr<Engine::CLevel> Create_CombatLevel(LEVEL eLevel, ComPtr<ID3D11Device> pDevice,
											  ComPtr<ID3D11DeviceContext> pContext);

// 적중 지점과 그 순간의 공중 높이를 피해 숫자가 사라질 때까지 유지한다.
struct COMBAT_HIT final
{
	string id;
	f32_t x{}, y{};
	int amount{};
	f64_t time{};
	bool_t enemy{};
	f32_t height{};
	bool_t critical{};
	uint8_t row{};
};

// 같은 필드의 카메라, 타격 이력, 스킬 연출을 공유한다. 레벨별 화면과 입력은 생성된 전투 레벨이 결정한다.
class CLevelCombat : public CLevelWorld
{
protected:
	CLevelCombat(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext, LEVEL eLevel);

public:
	~CLevelCombat() override;

protected:
	// 상태가 도착하면 변화량을 모은다. 그 사이 화면은 마지막 상태와 경과 시간으로 구성한다.
	void On_Snapshot(const Shared::S2C_STATE& State, f64_t fNowMs) override;
	void Compose_World(const Shared::S2C_STATE& State, f64_t fNowMs) override final;
	void Handle_WorldInput(const Shared::S2C_STATE& State) override;
	void On_StateRoute(const Shared::S2C_STATE& State) override;
	bool_t Accepts_GameInput() const override;

	virtual void Draw_CombatHUD(const Shared::S2C_STATE& State, f64_t fNowMs) = 0;
	virtual void Handle_CombatKeys(const Shared::S2C_STATE& State);
	virtual void Activate(const Shared::S2C_STATE& State, const COMBAT_CLICK& Hit);
	// 사망 시에만 부활을, 보상 확정 뒤의 미궁에서만 재도전을 허용한다.
	enum class RETURN_MENU { CLEAR, DEAD, REVIVABLE, RETRY, LEAVING };
	void Draw_DeathMenu(const Shared::S2C_STATE& State);
	void Draw_ReturnMenu(f32_t y, RETURN_MENU eMenu = RETURN_MENU::CLEAR);
	void Draw_Result(const Shared::S2C_STATE& State, bool_t bNextRoom = false);
	// 카드 번호는 공개할 열만 결정한다. 가방 수량과 무관한 이번 회차 지급분만 보여 준다.
	enum class RESULT_STEP
	{
		SELECT, PICKUP, FAILED, REVEAL, CONTINUE_MENU, RETURNING, ENTERING, RETURN_ERROR
	};
	struct CARD_RESULT
	{
		RESULT_STEP eStep{RESULT_STEP::SELECT};
		int iCard{};
		uint64_t iDeadlineMs{};
		map<string, uint64_t> Items;
		uint64_t iGold{};
		bool_t bConfirmLeave{};
		wstring strMessage;
	};
	static int Read_CardKey();
	static void Reveal_Card(CARD_RESULT& Result, int iCard);
	void Draw_Cards(const Shared::S2C_STATE& State, const CARD_RESULT& Result);
	void Draw_BoxContents(const Shared::S2C_STATE& State, SPRITE_RECT Box, bool_t bPinned = false);
	const wstring& Get_ItemName(const string& strID) const;
	void Request_Level(LEVEL eLevel, unique_ptr<Engine::CLevel> pLevel);

private:
	void Draw_ResultImage(const string& strName, Engine::SPRITE_RECT Rect, int iLayer,
						  f32_t fAlpha = 1.f, bool_t bAdditive = false);
	void Collect_Hits(const vector<Shared::STATE_ACTOR>& Before, const vector<Shared::STATE_ACTOR>& After,
					  const Shared::S2C_STATE& State, bool_t bEnemy, f64_t fNowMs);
	void Collect_PveHits(const Shared::S2C_STATE& State, f64_t fNowMs);
	void Draw_Hits(f64_t fNowMs, const Engine::SPRITE_RECT& WorldBounds);
	void Draw_Combo(f64_t fNowMs);
	void Draw_Warnings(const Shared::S2C_STATE& State, f32_t fExtraTicks, const Engine::SPRITE_RECT& WorldBounds);
	void Draw_Drops(const Shared::S2C_STATE& State);

private:
	CEffect m_Effects;
	vector<FIELD_VISUAL> m_Visuals;
	// PvE는 방의 적중 번호로 재전송을 거른다. 연속 타격과 치명타 목록은 내 캐릭터만 표시한다.
	vector<Shared::STATE_ACTOR> m_LastPlayers, m_LastEnemies;
	vector<COMBAT_HIT> m_Hits;
	uint64_t m_iLastHitID{}, m_iHitSnapshotTick{}, m_iComboTick{};
	uint16_t m_iCombo{};
	f64_t m_fComboMs{};
	vector<f64_t> m_CriticalTimes;
	map<string, wstring> m_Items, m_Maps;
	string m_Map, m_strHitOwner;
	uint8_t m_iVenusGate{};
	uint8_t m_iParadoxGate{};
	uint8_t m_iHarborGate{};
	Engine::float4_t m_HitColor{1, 1, 1, 1};
	f32_t m_HitDuration{500}, m_HitScale{1};

protected:
	// 전환 예약에 성공한 뒤에는 이전 레벨의 클릭과 키를 다시 제출하지 않는다.
	bool_t m_Changing{};

private:
	HRESULT Ready_World() override final;

protected:
	virtual HRESULT Ready_Combat(const Shared::S2C_STATE& State);
};

NS_END
