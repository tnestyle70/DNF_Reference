#include "Client_Defines.h"
#include "PotionQuick.h"
#include "GameSession.h"

NS_BEGIN(Client)

CPotionQuick& CPotionQuick::Get()
{
	static CPotionQuick quick;

	return quick;
}

bool_t CPotionQuick::Assign(int slot)
{
	if (m_Path.empty() || slot < -1 || slot >= 6)
	{
		return false;
	}

	error_code error;
	filesystem::create_directories(m_Path.parent_path(), error);

	if (error)
	{
		return false;
	}

	const auto temp = m_Path.wstring() + L"." + to_wstring(GetCurrentProcessId()) + L".tmp";
	ofstream file(temp, ios::binary | ios::trunc);
	file << slot;
	file.close();

	if (!file || !MoveFileExW(temp.c_str(), m_Path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		DeleteFileW(temp.c_str());
		return false;
	}

	m_Slot = slot;

	return true;
}

int CPotionQuick::Get_Slot() const
{
	return m_Slot;
}

void CPotionQuick::Select(const Shared::S2C_STATE& state, string_view server)
{
	if (IGameSession::Is_Local())
	{
		server = "editor";
	}

	const string account = state.me;

	if (account.empty() ||
		account.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != string::npos ||
		(server.empty() || server.size() > 32 ||
		 server.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != string_view::npos))
	{
		m_Path.clear();
		m_Slot = -1;
		return;
	}

	const string realm = server == "cain" ? "" : "-" + string(server);
	const auto path =
		filesystem::path("Save") / ("Quick-" + account + realm + "-" + to_string(state.profile.slotIndex) + ".json");

	if (path == m_Path)
	{
		return;
	}

	m_Path = path;
	m_Slot = -1;
	ifstream file(path);
	int slot{};

	if ((file >> slot) && (file >> ws).eof() && slot >= 0 && slot < 6)
	{
		m_Slot = slot;
	}
}

NS_END
