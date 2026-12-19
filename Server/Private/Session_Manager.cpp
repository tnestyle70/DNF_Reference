#include "Session_Manager.h"

NS_BEGIN(Server)

shared_ptr<CClientSession> CSession_Manager::Add(CSocket socket)
{
	lock_guard lock(m_Lock);

	if (m_Sessions.size() >= 24 || !m_NextId)
	{
		return {};
	}

	auto session = make_shared<CClientSession>(m_NextId++, move(socket));

	m_Sessions.emplace(session->Get_Id(), session);

	return session;
}

void CSession_Manager::Remove(Shared::SESSION_ID id)
{
	lock_guard lock(m_Lock);

	m_Sessions.erase(id);
}

void CSession_Manager::Close_All()
{
	lock_guard lock(m_Lock);

	for (const auto& entry : m_Sessions)
	{
		entry.second->Close_Socket();
	}

	m_Sessions.clear();
}

void CSession_Manager::Collect(vector<shared_ptr<CClientSession>>& sessions) const
{
	sessions.clear();

	lock_guard lock(m_Lock);

	for (const auto& entry : m_Sessions)
	{
		sessions.push_back(entry.second);
	}
}

bool CSession_Manager::Send(Shared::SESSION_ID id, vector<uint8_t> bytes)
{
	const auto session = Find(id);

	if (!session || !session->Queue_Send(move(bytes)))
	{
		return false;
	}

	m_bOutputQueued = true;

	return true;
}

void CSession_Manager::Request_Close(Shared::SESSION_ID id, bool drain)
{
	if (const auto session = Find(id))
	{
		session->Request_Close(drain);
		m_bOutputQueued = true;
	}
}

bool CSession_Manager::Take_OutputNotice()
{
	const bool bReady = m_bOutputQueued;

	m_bOutputQueued = false;

	return bReady;
}

shared_ptr<CClientSession> CSession_Manager::Find(Shared::SESSION_ID id) const
{
	lock_guard lock(m_Lock);
	const auto entry = m_Sessions.find(id);

	return entry != m_Sessions.end() ? entry->second : nullptr;
}

NS_END
