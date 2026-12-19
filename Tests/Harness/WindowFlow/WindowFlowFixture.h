#pragma once
#include "CharacterSelectScreen.h"
#include "GameInstance.h"
#include "UIWindow.h"
#include "NetworkManager.h"
#include "../../Test_Defines.h"

NS_BEGIN(Client)
class CLevelCombat;
NS_END

// 테스트 프로세스에서 WARP 장치와 입력 표본을 제공한다. 게임 DLL과 외부 파일의 공개 계약은 제품 빌드를 따른다.
class CWindowFlowFixture final
{
public:
	static int Run(int argc, char** argv);

private:
	static bool Check_Lobby(Engine::ComPtr<ID3D11Device> device, Engine::ComPtr<ID3D11DeviceContext> context);
	static bool Check_TextClip();
	using Capture = std::function<bool(const Client::CLevelWorld&, const wchar_t*, const wchar_t*, RECT)>;
	static bool With_Capture(Engine::ComPtr<ID3D11Device> device, Engine::ComPtr<ID3D11DeviceContext> context,
							 const std::function<bool(const Capture&)>& run);
	static bool Check_Character(Client::CLevelWorld& field, uint16_t port, uint16_t udp, const Capture& render);
	static bool Check_Venus(Client::CLevelWorld& town, uint16_t port, uint16_t udp, const Capture& capture);
	static bool Check_Harbor(Client::CLevelWorld& town, uint16_t port, uint16_t udp, const Capture& capture);
	static bool Check_Effects(Client::CLevelCombat& raid, Shared::S2C_STATE state, const Capture& capture);
	static bool Check_Sprites(
		Client::CLevelWorld& field, Engine::ComPtr<ID3D11Device> device, Engine::ComPtr<ID3D11DeviceContext> context);
	static void Choose(Client::CCharacterSelectScreen& stage, Client::CUIInputRouter& ui, float x, float y);
	static void Frame(Client::CLevelWorld& field, float x = 2, float y = 2, bool down = false, int key = 0, bool right = false);
	static bool Click(Client::CLevelWorld& field, Client::WINDOW_ACTION action, int index = -9999);
	static bool Verify_Image(
		Client::CLevelWorld& field,
		Engine::ComPtr<ID3D11Device> device,
		Engine::ComPtr<ID3D11DeviceContext> context,
		const std::string& preferred);
	static bool Drain_Purchase(Client::CLevelWorld& field, const std::string& item);
	static bool Enter_Training(
		Client::CNetworkManager& Peer,
		Engine::ComPtr<ID3D11Device> Device,
		Engine::ComPtr<ID3D11DeviceContext> Context,
		uint16_t port,
		uint16_t udp);
	static bool Check_Training(
		Client::CNetworkManager& Peer,
		Engine::ComPtr<ID3D11Device> Device,
		Engine::ComPtr<ID3D11DeviceContext> Context);
	static bool Check_Duel(
		Client::CLevelWorld& Town,
		Client::CNetworkManager& Peer,
		Engine::ComPtr<ID3D11Device> Device,
		Engine::ComPtr<ID3D11DeviceContext> Context);
	static bool Save_Frame(
		const wchar_t* name, const D3D11_MAPPED_SUBRESOURCE& pixels, UINT width = 1280, UINT height = 720);
	static bool Check_ChatLayout();
	static bool Check_Chat(Client::CLevelWorld& Field, Client::CNetworkManager& Peer);
	static bool Check_Market(
		Client::CLevelWorld& field,
		Engine::ComPtr<ID3D11Device> device,
		Engine::ComPtr<ID3D11DeviceContext> context,
		uint16_t port,
		uint16_t udp,
		const Capture& capture);
	static bool Check_Windows(
		Engine::CGameInstance& game,
		Engine::ComPtr<ID3D11Device> device,
		Engine::ComPtr<ID3D11DeviceContext> context,
		uint16_t port,
		uint16_t udp);
};
