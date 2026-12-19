#pragma once

#include "Server_Defines.h"

NS_BEGIN(Shared)

struct C2S_CHAT;

NS_END

NS_BEGIN(Server)

struct CHAT_RULES;
struct Session;
class CLobby;

// 월드 스레드가 선택한 범위의 수신자에게 한 줄을 보낸다. 방이나 세션 포인터를 다음 요청까지 보관하지 않는다.
class CRoomChat final
{
public:
	CRoomChat(const CHAT_RULES& Rules, const CLobby& Lobby);
	CRoomChat(const CRoomChat&) = delete;
	CRoomChat& operator=(const CRoomChat&) = delete;

public:
	// 연결과 본문, 발신 간격을 검증하고 방·채널·같은 서버 중 요청한 범위로 전송한다.
	void Send(Session& Player, const Shared::C2S_CHAT& Request, int64_t iTick) const;

private:
	static bool Is_Connected(const Session& Player);
	static bool Is_Control(wchar_t ch);
	static bool Is_Space(wchar_t ch);
	bool Is_ValidText(string_view strText) const;

private:
	// CWorld보다 먼저 만든 게시본을 빌린다. 발신 시각은 사용자마다 다르므로 Session에 둔다.
	const CHAT_RULES& m_Rules;
	const CLobby& m_Lobby;
};

NS_END
