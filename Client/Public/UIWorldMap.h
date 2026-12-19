#pragma once

#include "ParadoxEntrance.h"

NS_BEGIN(Client)

// 채널과 다리는 진입 화면이, 현재 구역의 표시와 선택은 이 창이 소유한다. 완료 정보는 서버에서만 받는다.
class CUIWorldMap final : public CParadoxEntrance
{
public:
	explicit CUIWorldMap(CLevelWorld& Field, const string& strWindow = "worldmap");

private:
	void Draw_Content() override;
	void Draw_WorldMap();
	void Draw_TravelPrompt();
	void Draw_Paradox();
	void Draw_Routes(const PARADOX_PAGE& Page, uint8_t iPage);
	void Draw_Gate(uint8_t iGate);
	void Draw_GateDetail();
	void Draw_EntryConditions(const PARADOX_LOOK& Look);
	void Draw_DungeonInfo(const PARADOX_LOOK& Look);
	void Draw_ClearRewards(WINDOW_RECT First, int iFrame);
	void Draw_Mist();
	void Command(WINDOW_ACTION action, int index) override;
	bool_t Key(int key) override;
	bool_t Pointer() override;
	void Wheel(int iDelta) override;

	void Ask_Travel(WINDOW_ACTION eAction);
	void Confirm_Travel();
	void Open_Paradox() override;
	bool_t Has_Progress() const;
	bool_t Is_RecommendedGate(uint8_t iGate) const;
	bool_t Is_Cleared(uint8_t iGate) const;
	uint8_t Find_NextGate(uint8_t iPage) const;
	void Change_Area(int iDelta);
	void Enter_Gate(bool_t bConfirmed = false);

private:
	// 알림을 연 뒤 마을이 바뀌더라도 확인 버튼이 반대 방향 이동으로 바뀌지 않게 한다.
	optional<WINDOW_ACTION> m_Travel;
	uint8_t m_iGate{};
	// 안개가 중앙을 덮는 시점에만 목적지 관문으로 바꾼다. 전환 중 키와 클릭을 모두 막는다.
	uint8_t m_iPendingGate{};
	uint64_t m_iMistStartMs{};
	bool_t m_bAwaitingProgress{};
	bool_t m_bDetail{};
	bool_t m_bConfirmEntry{};
};

NS_END
