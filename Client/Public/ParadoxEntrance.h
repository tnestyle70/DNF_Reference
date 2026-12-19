#pragma once

#include "UIChannel.h"

NS_BEGIN(Client)

// 월드맵이 소유하는 특수 채널 목록과 입장 전 이동 상태다.
// 왼쪽은 미궁 진행도를 조회하고 항구의 오른쪽 포탈에서는 레이드 입장을 확인한다.
class CParadoxEntrance : public CUIChannel
{
public:
	using CUIChannel::CUIChannel;
	bool_t Allows_Chat() const override;
	void Return_ToBridge(int iChannel);

protected:
	bool_t Draw_Entrance();
	bool_t Command_Entrance(WINDOW_ACTION eAction, int iIndex);
	bool_t Key_Entrance(int iKey);
	void Open_Boarding();
	int Get_BridgeChannel() const;
	bool_t Pointer() override;
	uint8_t Progress_Page() const;

private:
	virtual void Open_Paradox() = 0;
	void Select_ParadoxChannel();
	void Enter_Bridge();
	void Draw_Bridge(uint64_t iElapsed);
	void Draw_Boarding();
	void Draw_Adventurer(f32_t x, f32_t y, uint64_t iElapsed);

private:
	enum class PAGE
	{
		WORLD,
		CHANNEL,
		BRIDGE,
		TOWN_CHANNEL,
		BOARDING
	};

	PAGE m_ePage{PAGE::WORLD};
	int m_iChannel{73};
	uint64_t m_iLastClick{};
	uint64_t m_iArrival{};
	uint64_t m_iLastStep{};
	// 발과 이동 목표는 원본 맵 좌표, 카메라는 확대 후 캔버스 픽셀이다.
	float2_t m_vFeet{};
	float2_t m_vCamera{};
	optional<float2_t> m_vTarget;
	bool_t m_bBridgeInput{};
	bool_t m_bWaitRelease{};
	bool_t m_bMoving{};
	bool_t m_bLeft{true};
};

NS_END
