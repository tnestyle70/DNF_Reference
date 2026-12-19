#include "GameSession.h"
#include "NetworkManager.h"

NS_BEGIN(Client)

IGameSession* IGameSession::s_pLocal = nullptr;

IGameSession& IGameSession::Get()
{
	if (s_pLocal)
	{
		return *s_pLocal;
	}

	return CNetworkManager::Get();
}

bool_t IGameSession::Is_Local()
{
	return s_pLocal != nullptr;
}

void IGameSession::Set_Local(IGameSession* pSession)
{
	// 레벨 초기화 실패 시 기존 소켓을 다시 읽을 수 있도록 여기서는 연결을 닫지 않는다.
	s_pLocal = pSession;
}

void IGameSession::Disconnect()
{
	s_pLocal = nullptr;
	CNetworkManager::Get().Close();
}

NS_END
