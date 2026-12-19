#pragma once

#include "Level.h"
#include "Client_Defines.h"
#include "CharacterSelectScreen.h"

NS_BEGIN(Client)

class CLevelCharacterSelect final : public Engine::CLevel
{
private:
	CLevelCharacterSelect(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLevelCharacterSelect() override = default;

public:
	// 위젯이 갱신된 좌표를 읽기 전에 카드를 놓고, 이후 서버가 확정한 장면으로 이동한다.
	void Update_Priority(f32_t elapsed) override;
	void Update(f32_t elapsed) override;

private:
	void Route_State();

private:
	CCharacterSelectScreen m_Screen;

public:
	// 화면의 슬롯과 직업별 위젯을 준비한다.
	HRESULT Initialize() override;

	static unique_ptr<CLevelCharacterSelect> Create(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context);
};

NS_END
