#pragma once

#include "ServerTypes.h"

NS_BEGIN(Server)

struct GAME_CATALOG;
class CPlayerStore;
class CRoom_Manager;

// 계정 중복 확인과 UDP 토큰 조회에는 방 스레드가 소유한 게임 세션을 사용한다.
class CLobby final
{
public:
	CLobby(const GAME_CATALOG& Catalog, CPlayerStore& store, CRoom_Manager& rooms);

public:
	// 로그인과 생성 요청을 처리하고 계정이 끝나면 두 색인에서 세션을 뺀다.
	void Handle(Session& session, const Shared::TCP_MESSAGE& command);
	void Create(Session& session, const string& name);
	void Disconnect(Session& session);

	// UDP는 토큰으로, 거래와 보상은 계정 또는 캐릭터 소유자로 조회한다.
	Session* Find_Token(const string& token) const;
	Session* Find_Character(const string& strAccount, const string& strOwner) const;
	Session* Find_Owner(const string& strOwner) const;
	void Visit_Server(const string& strServerID, const function<void(Session&)>& Visit) const;

private:
	void Login(Session& session, const string& account, const string& server,
		uint8_t slot, bool trial, optional<uint8_t> trialJob);

private:
	const GAME_CATALOG& m_Catalog;
	CPlayerStore& m_Store;
	CRoom_Manager& m_Rooms;
	// CServerApp이 세션을 소유한다. 접속 중에만 두 키로 같은 주소를 찾아 쓴다.
	unordered_map<string, Session*> m_Accounts;
	unordered_map<string, Session*> m_Tokens;
};

NS_END
