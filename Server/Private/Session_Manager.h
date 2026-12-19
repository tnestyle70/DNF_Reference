#pragma once

#include "ClientSession.h"

NS_BEGIN(Server)

// 연결 번호는 프로세스 수명 동안 재사용하지 않는다. 방 스레드가 늦게 보낸 응답은 다른 접속에 전달되지 않는다.
class CSession_Manager final
{
public:
	// 작업자만 접속을 등록하고 해제한다. Collect가 복사한 참조는 이번 순회 동안 연결을 살려 둔다.
	shared_ptr<CClientSession> Add(CSocket socket);
	void Remove(Shared::SESSION_ID id);
	void Close_All();
	void Collect(vector<shared_ptr<CClientSession>>& sessions) const;

	// 월드에서 받은 번호를 찾은 뒤 잠금을 풀고 연결별 송신 큐에 넣는다.
	bool Send(Shared::SESSION_ID id, vector<uint8_t> bytes);
	void Request_Close(Shared::SESSION_ID id, bool drain);
	bool Take_OutputNotice();

private:
	shared_ptr<CClientSession> Find(Shared::SESSION_ID id) const;

private:
	// ID로 찾는 동안만 목록을 잠근다. Remove 이후에도 사용 중인 shared_ptr는 유효하다.
	mutable mutex m_Lock;
	map<Shared::SESSION_ID, shared_ptr<CClientSession>> m_Sessions;
	Shared::SESSION_ID m_NextId{1};
	// 월드 스레드가 만든 여러 응답을 같은 순회에서 한 번만 알린다. 작업자는 큐만 읽는다.
	bool m_bOutputQueued{};
};

NS_END
