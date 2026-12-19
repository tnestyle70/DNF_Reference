#include "InboundQueue.h"

NS_BEGIN(Server)

bool CInboundQueue::Push(INBOUND_MESSAGE message)
{
	constexpr size_t maxPending = 4096;
	bool bWakeRoom{};

	{
		lock_guard lock(m_Lock);

		// 새 연결을 받으려면 OPENED와 미래의 CLOSED가 모두 들어갈 수 있어야 한다.
		// 방이 앞선 명령을 가져가도 예약 수는 유지한다. 그래야 밀린 입력 때문에 퇴장이 유실되지 않는다.
		if (message.kind == INBOUND_KIND::CLOSED)
		{
			if (!m_CloseReservations)
			{
				return false;
			}
		}
		else
		{
			const size_t needed = message.kind == INBOUND_KIND::OPENED ? 2 : 1;

			if (m_Pending.size() + m_CloseReservations + needed > maxPending)
			{
				return false;
			}
		}

		// 방 스레드는 하나이고 큐가 비어 있을 때만 기다린다. 같은 묶음의 두 번째 명령부터는 깨울 필요가 없다.
		bWakeRoom = m_Pending.empty();

		const auto kind = message.kind;

		m_Pending.push_back(move(message));

		if (kind == INBOUND_KIND::OPENED)
		{
			++m_CloseReservations;
		}
		else if (kind == INBOUND_KIND::CLOSED)
		{
			--m_CloseReservations;
		}
	}

	if (bWakeRoom)
	{
		m_Ready.notify_one();
	}

	return true;
}

void CInboundQueue::Wait_Swap(vector<INBOUND_MESSAGE>& messages)
{
	// 이전 묶음의 문자열과 벡터를 잠금 밖에서 정리한다. 잠금 안에서는 버퍼를 교환하고 즉시 돌려준다.
	// 입력이 없어도 CServerApp이 다음 1/60초 프레임과 종료 요청을 확인할 수 있도록 대기를 제한한다.
	messages.clear();

	unique_lock lock(m_Lock);

	if (m_Pending.empty())
	{
		m_Ready.wait_for(lock, chrono::milliseconds(5));
	}

	messages.swap(m_Pending);
}

NS_END
