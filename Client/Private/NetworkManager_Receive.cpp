#include "NetworkManager_Transport.h"

NS_BEGIN(Client)

void CNetworkManager::Receive_Packets()
{
	// 한 프레임에 최대 16회만 읽는다. 나머지는 다음 프레임이 이어 받고, 조립 중인 패킷은 연결별 파서에 남긴다.
	array<uint8_t, 8192> Buffer{};
	auto& Transport = *m_Transport;

	for (uint32_t iBatch = 0; iBatch < 16; ++iBatch)
	{
		const int32_t iCount =
			recv(Transport.socket, reinterpret_cast<char*>(Buffer.data()), static_cast<int32_t>(Buffer.size()), 0);

		if (iCount == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK)
		{
			return;
		}

		if (iCount <= 0)
		{
			Fail(L"서버 연결이 종료되었습니다.");
			return;
		}

		Transport.parser.Append({Buffer.data(), static_cast<size_t>(iCount)});

		for (;;)
		{
			Shared::PACKET_VIEW View{};
			const auto Result = Transport.parser.Try_Pop(View);

			if (Result == Shared::PARSE_RESULT::NEED_MORE)
			{
				break;
			}

			if (Result != Shared::PARSE_RESULT::PACKET_READY)
			{
				Fail(L"서버 패킷을 읽을 수 없습니다.");
				return;
			}

			if (!Apply_Packet(View))
			{
				return;
			}
		}
	}
}

bool_t CNetworkManager::Apply_Packet(const Shared::PACKET_VIEW& View)
{
	// View는 파서 내부의 바이트를 잠깐 빌린다. 다음 Append 전까지 메시지로 복원하고 상태를 보관한다.
	Shared::TCP_MESSAGE Message;

	if (!Shared::Read_Packet(View, Shared::PACKET_DIRECTION::SERVER_TO_CLIENT, Message))
	{
		Fail(L"서버 패킷을 읽을 수 없습니다.");
		return false;
	}

	auto& Transport = *m_Transport;

	// 채팅은 다른 플레이어도 보낼 수 있다. 로그인 응답 대기를 풀지 않고 아래 Apply에서 대화 목록만 갱신한다.
	if (View.eType == Transport.pendingReply || View.eType == Shared::PACKET_TYPE::S2C_REJECT ||
		View.eType == Shared::PACKET_TYPE::S2C_NOTICE)
	{
		Transport.pendingReply = Shared::PACKET_TYPE::NONE;
	}

	if (const auto* pHello = get_if<Shared::S2C_HELLO>(&Message))
	{
		if (pHello->protocolVersion != Shared::PROTOCOL_VERSION)
		{
			Fail(L"서버 프로토콜이 다릅니다.");
			return false;
		}

		m_Status = STATUS::ONLINE;
		Transport.nextLobbyPing = GetTickCount64() + 10000;
		return true;
	}

	if (m_Status != STATUS::ONLINE || !m_Replication.Apply(Message))
	{
		Fail(L"서버 응답 순서가 잘못되었습니다.");
		return false;
	}

	return true;
}

NS_END
