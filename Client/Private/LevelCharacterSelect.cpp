#include "LevelTraining.h"
#include "LevelCharacterSelect.h"
#include "LevelVillage.h"
#include "GameInstance.h"
#include "GameSession.h"
using namespace Engine;

NS_BEGIN(Client)

CLevelCharacterSelect::CLevelCharacterSelect(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CLevel(pDevice, pContext)
{
}

void CLevelCharacterSelect::Update_Priority(f32_t elapsed)
{
	// 스크롤된 카드의 위치와 UV를 위젯이 같은 프레임에 읽게 한다.
	m_Screen.Update(elapsed);
}

void CLevelCharacterSelect::Update(f32_t)
{
	Route_State();
}

// 체험·로그인 응답은 서버 위상으로 구분한다. G07 마을과 G08 연습이 붙는 진입점이다.
void CLevelCharacterSelect::Route_State()
{
	const auto* state = IGameSession::Get().Get_Replication().Get_State();

	if (!state)
	{
		return;
	}

	if (state->trial || state->practice)
	{
		auto practice = CLevelTraining::Create(m_pDevice, m_pContext);
		Engine::CGameInstance::Get().Request_ChangeLevel(Engine::To_Index(LEVEL::TRAINING), move(practice));
		return;
	}

	if (state->phase == "town")
	{
		auto town = CLevelVillage::Create(m_pDevice, m_pContext);

		if (town)
		{
			CGameInstance::Get().Request_ChangeLevel(To_Index(LEVEL::VILLAGE), move(town));
		}

		return;
	}

	m_Screen.Show_Authenticated(*state);
}

HRESULT CLevelCharacterSelect::Initialize()
{
	return m_Screen.Initialize(m_pDevice, m_pContext);
}

unique_ptr<CLevelCharacterSelect> CLevelCharacterSelect::Create(ComPtr<ID3D11Device> device,
																ComPtr<ID3D11DeviceContext> context)
{
	return unique_ptr<CLevelCharacterSelect>(new CLevelCharacterSelect(device, context));
}

NS_END
