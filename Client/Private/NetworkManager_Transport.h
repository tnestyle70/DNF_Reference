#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "NetworkManager.h"

NS_BEGIN(Client)

// 접속 한 번 동안 TCP 수신 조각, 미전송 바이트, UDP 순번과 응답 기한을 함께 보관한다.
// 연결을 닫으면 CNetworkManager가 이 객체를 해제하므로 다음 접속은 빈 버퍼와 새 순번으로 시작한다.
struct CNetworkManager::TRANSPORT final
{
	TRANSPORT() = default;
	TRANSPORT(const TRANSPORT&) = delete;
	TRANSPORT& operator=(const TRANSPORT&) = delete;
	~TRANSPORT();

	// 두 소켓 중 하나만 열리고 실패해도 소멸자가 열린 자원만 정리한다.
	bool_t winsock{};
	SOCKET socket{INVALID_SOCKET};
	SOCKET udp{INVALID_SOCKET};
	sockaddr_in udpAddress{};

	// 늦게 도착한 UDP 이동을 판별한다. TCP 수신 파서는 잘린 헤더와 본문을 다음 프레임까지 보관한다.
	uint32_t sequence{};
	Shared::CPacketStreamParser parser{Shared::MAX_S2C_PACKET_SIZE};

	// [written, output.size())만 미전송 구간이다. 부분 송신마다 벡터 앞을 지우지 않는다.
	vector<uint8_t> output;
	size_t written{};

	// 접속과 로그인 응답은 제한 시간이 다르다. 대기 중인 응답 종류로 중복 요청도 거른다.
	ULONGLONG deadline{};
	Shared::PACKET_TYPE pendingReply{Shared::PACKET_TYPE::NONE};
	ULONGLONG replyDeadline{};
	ULONGLONG nextLobbyPing{};
};

NS_END
