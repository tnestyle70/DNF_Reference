#pragma once

#include "Server_Defines.h"

NS_BEGIN(Server)

struct ServerOptions
{
	string host = "127.0.0.1";
	uint16_t tcpPort = Shared::DEFAULT_TCP_PORT;
	uint16_t udpPort = Shared::DEFAULT_UDP_PORT;
	filesystem::path catalog, database;
	bool manual = false, launcher = false;
};

class CServerApp final
{
public:
	// 세션과 방을 이 함수에서 소유하고, 입력을 처리한 뒤 월드를 진행한다. 반환 전에 소켓 작업자를 합류시킨다.
	int Run(const ServerOptions& options);
};

NS_END
