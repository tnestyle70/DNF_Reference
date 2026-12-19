#include "NetworkManager_Transport.h"
#include "DatagramMessages.h"

NS_BEGIN(Client)

// 승인된 로그인·전투 명령만 보낸다. TCP는 출력 큐를 거치고, 이동은 UDP에 순번을 붙여 바로 보낸다.
bool_t CNetworkManager::Send(const Shared::TCP_MESSAGE& message)
{
	if (m_Status != STATUS::ONLINE)
	{
		return false;
	}

	// 캐릭터 목록과 로그인은 화면을 전환하는 요청이다. 이전 응답을 기다리는 동안 중복 전환을 막는다.
	auto Expected = Shared::PACKET_TYPE::NONE;

	if (holds_alternative<Shared::C2S_SLOT_LIST>(message))
	{
		Expected = Shared::PACKET_TYPE::S2C_SLOT_LIST;
	}

	if (holds_alternative<Shared::C2S_LOGIN>(message) || holds_alternative<Shared::C2S_TRIAL>(message))
	{
		Expected = Shared::PACKET_TYPE::S2C_STATE;
	}

	if (Expected != Shared::PACKET_TYPE::NONE && Is_WaitingForLogin())
	{
		return false;
	}

	if (!Queue(message))
	{
		return false;
	}

	if (Expected != Shared::PACKET_TYPE::NONE)
	{
		m_Transport->pendingReply = Expected;
		m_Transport->replyDeadline = GetTickCount64() + 6000;
		m_Replication.Clear_Notice();
	}

	return true;
}

bool_t CNetworkManager::Send_Move(int dx, int dy)
{
	if (m_Status != STATUS::ONLINE || !m_Transport || dx < -1 || dx > 1 || dy < -1 || dy > 1 ||
		!m_Replication.Get_Token())
	{
		return false;
	}

	// UDP가 뒤늦게 도착해도 Server가 더 큰 순번을 받은 뒤라면 이전 방향을 버린다. 같은 연결에서 순번을 재사용하지 않는다.
	auto& Transport = *m_Transport;

	if (Transport.sequence == UINT32_MAX)
	{
		return false;
	}

	Shared::DATAGRAM_MOVE Move{*m_Replication.Get_Token(), ++Transport.sequence, static_cast<int8_t>(dx),
							   static_cast<int8_t>(dy)};
	vector<uint8_t> Bytes;

	if (!Shared::Write_Datagram(Move, Bytes))
	{
		return false;
	}

	const int32_t iSize = static_cast<int32_t>(Bytes.size());

	return send(Transport.udp, reinterpret_cast<const char*>(Bytes.data()), iSize, 0) == iSize;
}

// 입력을 읽은 프레임 안에서 전송한다. 화면이 빌린 복제 상태는 입력 처리가 끝나기 전에 해제하면 안 된다.
// 비차단 쓰기에서 일부만 나가면 다음 Tick이 기존 written 다음 바이트부터 이어 보낸다.
void CNetworkManager::Flush_Input()
{
	if (m_Status == STATUS::ONLINE && m_Transport)
	{
		Flush_Packets();
	}
}

// 직렬화와 용량 검사까지 성공한 패킷만 큐 뒤에 붙인다. 다음 Tick이 전송을 이어간다.
bool_t CNetworkManager::Queue(const Shared::TCP_MESSAGE& message)
{
	vector<uint8_t> Packet;

	if (!m_Transport || !Shared::Write_Packet(message, Packet) || Packet.size() > Shared::MAX_C2S_PACKET_SIZE)
	{
		return false;
	}

	// 부분 송신 때마다 앞부분을 지우면 남은 바이트 전체를 매번 이동한다. 앞쪽 공간이 필요할 때만 정리한다.
	auto& Transport = *m_Transport;
	constexpr size_t g_iOutputLimit = 1024 * 1024;
	const size_t iPending = Transport.output.size() - Transport.written;

	if (iPending + Packet.size() > g_iOutputLimit)
	{
		return false;
	}

	if (Transport.written && Transport.output.size() + Packet.size() > g_iOutputLimit)
	{
		Transport.output.erase(Transport.output.begin(),
							   Transport.output.begin() + static_cast<ptrdiff_t>(Transport.written));
		Transport.written = 0;
	}

	Transport.output.insert(Transport.output.end(), Packet.begin(), Packet.end());

	return true;
}

void CNetworkManager::Flush_Packets()
{
	auto& Transport = *m_Transport;
	const auto& Output = Transport.output;

	if (Output.empty())
	{
		return;
	}

	const auto* pStart = reinterpret_cast<const char*>(Output.data() + Transport.written);
	const auto iRemaining = static_cast<int32_t>(Output.size() - Transport.written);
	const int32_t iSent = send(Transport.socket, pStart, iRemaining, 0);

	if (iSent <= 0)
	{
		if (iSent != SOCKET_ERROR || WSAGetLastError() != WSAEWOULDBLOCK)
		{
			Fail(L"메시지를 보낼 수 없습니다.");
		}

		return;
	}

	Transport.written += iSent;

	if (Transport.written == Output.size())
	{
		Transport.output.clear();
		Transport.written = 0;
	}
}

NS_END
