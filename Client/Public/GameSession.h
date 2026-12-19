#pragma once

#include "Replication.h"

NS_BEGIN(Client)

// 화면의 질문은 두 가지다. 어떤 상태를 그릴지 읽고, 사용자의 명령을 어디에 보낼지 결정한다.
// 평소에는 CNetworkManager가 응답한다. 한 프레임 동안 모든 창이 같은 상대를 사용한다.
class IGameSession
{
public:
	enum class STATUS
	{
		OFFLINE,
		CONNECTING,
		HELLO,
		ONLINE,
		FAILED
	};

	virtual ~IGameSession() = default;

	// 수신한 객체는 다음 갱신 전까지만 빌린다. 이동과 일반 요청은 전송 규칙이 다르다.
	virtual const CReplication& Get_Replication() const = 0;
	virtual bool_t Send(const Shared::TCP_MESSAGE& Message) = 0;
	virtual bool_t Send_Move(int iX, int iY) = 0;

	// 로비는 연결 진행 상태, 중복 로그인 여부, 실패 이유를 그린다.
	virtual STATUS Get_Status() const = 0;
	virtual bool_t Is_WaitingForLogin() const = 0;
	virtual const wstring& Get_Error() const = 0;
	virtual bool_t Connect_Default() = 0;

	// 로컬 월드의 수명은 호출자가 관리한다. nullptr로 반납하면 즉시 소켓 경로를 쓴다.
	static IGameSession& Get();
	static bool_t Is_Local();
	static void Set_Local(IGameSession* pSession);
	static void Disconnect();

private:
	static IGameSession* s_pLocal;
};

NS_END
