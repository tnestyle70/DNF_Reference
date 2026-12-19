#pragma once

#include "LevelWorld.h"
#include "UIInputRouter.h"
#include "VenusReward.h"

NS_BEGIN(Client)

// 마을 배치의 NPC와 고정 HUD가 명령을 선택한다. 입장과 구매 여부는 Shared 명령을 받은 서버가 확정한다.
class CLevelVillage final : public CLevelWorld
{
private:
	CLevelVillage(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLevelVillage() override = default;
	void Remember_Bridge(int iChannel);

private:
	void Compose_World(const Shared::S2C_STATE& state, f64_t displayMs) override;
	void Handle_WorldInput(const Shared::S2C_STATE& state) override;
	void On_StateRoute(const Shared::S2C_STATE& state) override;

private:
	void Draw_Hud(const Shared::S2C_STATE& state);
	void Draw_Channel(const Shared::S2C_STATE& state);
	void Draw_Minimap(const Shared::S2C_STATE& state);
	void Draw_Party(const Shared::S2C_STATE& state);
	void Draw_Harbor(const Shared::S2C_STATE& State);
	void Draw_Venus(const Shared::S2C_STATE& state);
	bool_t Is_InsideRaidPortal(const Shared::S2C_STATE& State) const;
	void Open_RaidPortal(const Shared::S2C_STATE& State);
	void Draw_Rewards(const Shared::S2C_STATE& state);
	void Open_Service(const string& action);
	void Register(UI_COMMAND command, Engine::SPRITE_RECT rect, int layer) const;

private:
	bool_t m_Minimap{true};
	// 미궁 관문을 통해 떠날 때만 다음 레벨에 지역 번호를 넘긴다.
	int m_iBridgeChannel{};
	bool_t m_bRewards{true};
	// 포털에서 닫은 창이 매 프레임 다시 열리지 않게 바깥에서 안으로 들어온 순간만 처리한다.
	bool_t m_bAtPortal{};
	// 보상 목록 순서대로 그림 키를 기억한다. 창을 접어도 다음 프레임에 다시 읽을 수 있다.
	VENUS_WEAPON m_BoxWeapon;

	// 마을 생성과 배경, NPC, HUD 초기화
private:
	HRESULT Ready_World() override;
	HRESULT Ready_Venus();

public:
	static unique_ptr<CLevelVillage> Create(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
										   int iBridgeChannel = 0);
};

NS_END
