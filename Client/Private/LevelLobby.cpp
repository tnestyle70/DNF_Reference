#include "LevelLobby.h"
#include "BackGround.h"
#include "GameInstance.h"
#include "UIText.h"
#include "LevelCharacterSelect.h"
#include "GameSession.h"
using namespace Engine;

NS_BEGIN(Client)

CLevelLobby::CLevelLobby(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext) : CLevel(pDevice, pContext)
{
}

void CLevelLobby::Update_Priority(f32_t elapsed)
{
	// 위젯의 Update_Late가 위치와 색을 읽기 전에 이번 입력을 반영한다.
	m_Screen.Update(elapsed);
}

// 선택한 서버의 슬롯을 한 번만 소비한다. 새 목록을 받기 전에는 다음 레벨을 다시 요청하지 않는다.
void CLevelLobby::Update(f32_t)
{
	auto& game = CGameInstance::Get();

	auto& replication = IGameSession::Get().Get_Replication();

	const auto* slots = replication.Get_Slots();

	if (slots && slots->server == m_Screen.Get_SelectedServer() && !slots->slots.empty() &&
		m_LastSlotRevision != replication.Get_SlotRevision())
	{
		m_LastSlotRevision = replication.Get_SlotRevision();
		auto& selection = CCharacterSelection::Get();
		selection.account = "p" + to_string(m_Screen.Get_Profile());
		selection.server = slots->server;
		selection.slot = 0;
		selection.job = 0;
		selection.createAfterTrial = false;
		game.Request_ChangeLevel(To_Index(LEVEL::CHARACTER_SELECT),
								 CLevelCharacterSelect::Create(m_pDevice, m_pContext));
	}
}

HRESULT CLevelLobby::Initialize()
{
	auto& game = CGameInstance::Get();

	const uint32_t level = To_Index(LEVEL::LOBBY);
	const wstring textureTag = L"Prototype_Texture_Lobby";

	if (FAILED(game.Add_Prototype(level, textureTag, move(m_Texture))))
	{
		return E_FAIL;
	}

	return m_Screen.Initialize(m_pDevice, m_pContext, level);
}

unique_ptr<CLevelLobby> CLevelLobby::Create(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
											unique_ptr<CTexture> texture)
{
	if (!texture)
	{
		return nullptr;
	}

	auto lobby = unique_ptr<CLevelLobby>(new CLevelLobby(device, context));
	lobby->m_Texture = move(texture);

	return lobby;
}

NS_END
