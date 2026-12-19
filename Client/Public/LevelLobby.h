#pragma once

#include "Client_Defines.h"
#include "Level.h"
#include "Texture.h"
#include "LobbyScreen.h"

NS_BEGIN(Client)

class CLevelLobby final : public Engine::CLevel
{
private:
	CLevelLobby(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLevelLobby() override = default;

public:
	void Update_Priority(f32_t elapsed) override;
	void Update(f32_t elapsed) override;

private:
	unique_ptr<Engine::CTexture> m_Texture;
	CLobbyScreen m_Screen;
	// 선택한 서버의 새 슬롯 목록을 받은 프레임에서만 캐릭터 선택으로 이동한다.
	uint64_t m_LastSlotRevision{};

public:
	// 로더에게 받은 배경을 로비 원형으로 등록하고 서버 목록을 만든다.
	HRESULT Initialize() override;

	static unique_ptr<CLevelLobby> Create(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
										  unique_ptr<Engine::CTexture> texture);
};

NS_END
