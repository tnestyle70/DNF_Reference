#pragma once

#include "Server_Defines.h"
#include "DuelFrames.h"
#include "CharacterStats.h"
#include "PacketMessages.h"

NS_BEGIN(Server)

class CGameRoom;
class CSession_Manager;

// 방 스레드의 세션 기록이다. 상대 소켓이 닫힌 뒤에도 CLOSED를 소비해 방·토큰을 정리할 때까지 살아 있다.
struct Session
{
	// 연결을 수락할 때 응답을 어디로 보낼지 한 번 결정한다. 세션이 끝날 때까지 바꾸지 않는다.
	Session(Shared::SESSION_ID id, CSession_Manager& network);
	explicit Session(vector<Shared::TCP_MESSAGE>& replies);

	// 방에서 넘긴 결과를 수신자 한 명에게 전달한다. 거절하면 이미 만든 응답까지만 전송한다.
	void Send(const Json& packet);
	void Send_Message(const Shared::TCP_MESSAGE& Message);
	void Notice(const string& message);
	void Reject(const string& message);

	// 로그인에서 채운 계정과 슬롯, 이동 토큰은 방을 옮겨도 같은 세션에 남는다.
	string account, owner, token;
	// 로그인에서 검증한 서버 ID와 발신 가능 시각을 보관한다. 방 이동으로 발신 간격을 초기화하지 않는다.
	string strServerID;
	// 지도를 연 세션에서만 직전 DB 조회 결과를 보낸다. 입장 시 서버가 다시 조회한다.
	optional<Shared::PARADOX_PROGRESS> ParadoxProgress;
	// 15~23 요청에는 기존 5바이트 꼬리만 보낸다. 실제 해금은 항상 전체 진행도로 검사한다.
	bool bParadoxRoute{};
	// 던전에서 돌아갈 마을 번호다. 새 접속은 기본 채널에서 시작한다.
	uint8_t iChannel{Shared::DEFAULT_CHANNEL};
	// 대기 마을에서만 사용하는 배우 ID다. 초대받은 사람과 수락한 파티원을 구분한다.
	string strVenusLeader;
	string strVenusInvite;
	int64_t iNextChatTick{};
	// 방은 이 배우의 주소를 빌린다. 방에서 퇴장한 뒤에만 세션을 지울 수 있다.
	Json actor, profile, destination = nullptr;
	// 로그인한 슬롯의 기본값과 장착 여부만 보관한다. 현재 HP와 장비 효과는 방에서 합산한다.
	Shared::CHARACTER_STATS BaseStats{};
	bool trial = false;
	int64_t seq = -1;
	// UDP 표본의 유효 기간과 A* 경로의 다음 한 칸 대기는 서로 독립이다.
	// 30Hz에서 250ms는 7.5틱이다. 기준 시계 15프레임으로 비교해 반올림하지 않는다.
	static constexpr uint64_t g_iMoveLifetimeFrames = Shared::DUEL_FPS / 4;
	int64_t iNextStepTick{};
	CGameRoom* room = nullptr;
	bool accepted = false;
	bool closing = false;
	Shared::PACKET_TYPE requestType = Shared::PACKET_TYPE::NONE;

private:
	// 응답 전달 대상은 세션보다 오래 산다. 소켓을 쓰는 연결에만 종료 요청이 필요하다.
	function<bool(const Shared::TCP_MESSAGE&)> m_Send;
	function<void(bool)> m_RequestClose;
};

NS_END
