#include "ServerFixture.h"
#include <winsqlite/winsqlite3.h>
#include <objbase.h>
#include "../../Test_Defines.h"

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winsqlite3.lib")
#pragma comment(lib, "ole32.lib")

NS_BEGIN(Harness)

void Verify(bool result, const char* expression, const char* file, int line)
{
	if (!result)
	{
		throw std::runtime_error(std::string(file) + "(" + std::to_string(line) + "): " + expression);
	}
}

CHandle::~CHandle()
{
	Close();
}

void CHandle::Close()
{
	if (value)
	{
		CloseHandle(value);
		value = nullptr;
	}
}

CTempDirectory::CTempDirectory()
{
	GUID id{};
	CHECK(CoCreateGuid(&id) == S_OK);

	wchar_t text[40]{};
	CHECK(StringFromGUID2(id, text, 40) > 0);
	path = fs::temp_directory_path() / (std::wstring(L"dnf-harness-") + text);
	CHECK(fs::create_directory(path));
}

CTempDirectory::~CTempDirectory()
{
	std::error_code ignored;
	fs::remove_all(path, ignored);
}

static std::wstring Quoted(const fs::path& path)
{
	return L"\"" + path.wstring() + L"\"";
}

CServer::CServer(
	const fs::path& exe, const fs::path& data, const fs::path& db, bool manual, const std::string& errorField)
{
	CHECK(fs::is_regular_file(exe) && fs::is_regular_file(data));

	SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
	CHandle childInput;
	CHandle childOutput;
	CHandle childError;
	const auto log = m_Diagnostics.path / "stderr.log";
	childError.value =
		CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	CHECK(childError.value != INVALID_HANDLE_VALUE);
	CHECK(CreatePipe(&childInput.value, &m_Input.value, &inherit, 0));
	CHECK(CreatePipe(&m_Output.value, &childOutput.value, &inherit, 0));
	CHECK(SetHandleInformation(m_Input.value, HANDLE_FLAG_INHERIT, 0));
	CHECK(SetHandleInformation(m_Output.value, HANDLE_FLAG_INHERIT, 0));

	STARTUPINFOEXW startup{};
	startup.StartupInfo.cb = sizeof(startup);
	startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	startup.StartupInfo.hStdInput = childInput.value;
	startup.StartupInfo.hStdOutput = childOutput.value;
	startup.StartupInfo.hStdError = childError.value;

	HANDLE inherited[] = {childInput.value, childOutput.value, childError.value};
	SIZE_T size = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &size);

	std::vector<std::byte> attributes(size);
	startup.lpAttributeList = reinterpret_cast<PPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
	CHECK(InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size));

	const bool prepared = UpdateProcThreadAttribute(
							  startup.lpAttributeList,
							  0,
							  PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
							  inherited,
							  sizeof(inherited),
							  nullptr,
							  nullptr) != FALSE;
	PROCESS_INFORMATION info{};
	std::wstring command = Quoted(exe) + L" --host 127.0.0.1 --tcp-port 0 --udp-port 0 --db " + Quoted(db) +
						   L" --data " + Quoted(data) + (manual ? L" --manual" : L"");
	const bool started = prepared && CreateProcessW(
										 exe.c_str(),
										 command.data(),
										 nullptr,
										 nullptr,
										 TRUE,
										 EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW,
										 nullptr,
										 nullptr,
										 &startup.StartupInfo,
										 &info);

	DeleteProcThreadAttributeList(startup.lpAttributeList);
	CHECK(started);
	m_Process.value = info.hProcess;
	CloseHandle(info.hThread);
	childInput.Close();
	childOutput.Close();
	childError.Close();

	try
	{
		if (!errorField.empty())
		{
			CHECK(WaitForSingleObject(m_Process.value, 5000) == WAIT_OBJECT_0);

			DWORD code = 0;
			CHECK(GetExitCodeProcess(m_Process.value, &code) && code != 0);

			DWORD available = 0;
			const BOOL open = PeekNamedPipe(m_Output.value, nullptr, 0, nullptr, &available, nullptr);
			CHECK((open || GetLastError() == ERROR_BROKEN_PIPE) && available == 0 && fs::file_size(log) > 0);

			std::ifstream Diagnostics(log);
			std::string Message;
			std::getline(Diagnostics, Message);
			CHECK(Message.find(errorField) != std::string::npos);
			m_Process.Close();

			return;
		}

		const std::string first = Line();
		std::istringstream ready(first);
		std::string label, host, extra;
		CHECK((ready >> label >> host >> tcp >> udp) && !(ready >> extra));
		CHECK(label == "READY" && host == "127.0.0.1" && tcp && udp);
	}
	catch (...)
	{
		TerminateProcess(m_Process.value, 1);
		WaitForSingleObject(m_Process.value, 5000);

		throw;
	}
}

CServer::~CServer()
{
	if (m_Process.value)
	{
		try
		{
			Stop();
		}
		catch (...)
		{
			TerminateProcess(m_Process.value, 1);
			WaitForSingleObject(m_Process.value, 5000);
		}
	}
}

void CServer::Write(const std::string& text)
{
	DWORD sent = 0;
	CHECK(
		WriteFile(m_Input.value, text.data(), static_cast<DWORD>(text.size()), &sent, nullptr) && sent == text.size());
}

std::string CServer::Line()
{
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(8);

	while (std::chrono::steady_clock::now() < until)
	{
		const auto end = m_Pending.find('\n');

		if (end != std::string::npos)
		{
			std::string line = m_Pending.substr(0, end);
			m_Pending.erase(0, end + 1);

			if (line.ends_with('\r'))
			{
				line.pop_back();
			}

			return line;
		}

		DWORD available = 0;
		CHECK(PeekNamedPipe(m_Output.value, nullptr, 0, nullptr, &available, nullptr));

		if (available)
		{
			char buffer[4096]{};
			DWORD read = 0;
			CHECK(
				ReadFile(m_Output.value, buffer, (std::min)(available, DWORD(sizeof(buffer))), &read, nullptr) && read);
			m_Pending.append(buffer, read);
		}
		else
		{
			Sleep(1);
		}
	}

	throw std::runtime_error("server stdout timeout: " + m_Pending);
}

void CServer::Step(unsigned count)
{
	Write("tick " + std::to_string(count) + "\n");
	m_Tick += count;

	const auto output = Line();

	if (output != "TICK " + std::to_string(m_Tick))
	{
		throw std::runtime_error("expected TICK " + std::to_string(m_Tick) + ", received: " + output);
	}
}

void CServer::Stop()
{
	if (!m_Process.value)
	{
		return;
	}

	Write("stop\n");
	m_Input.Close();
	CHECK(WaitForSingleObject(m_Process.value, 5000) == WAIT_OBJECT_0);

	DWORD code = 1;
	CHECK(GetExitCodeProcess(m_Process.value, &code) && code == 0);
	m_Process.Close();
}

CPeer::CPeer(CServer& server, bool hello) : m_Server(server)
{
	m_Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	CHECK(m_Socket != INVALID_SOCKET);

	try
	{
		const DWORD timeout = 5000;
		const BOOL noDelay = TRUE;
		CHECK(
			setsockopt(m_Socket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout)) ==
			0);
		CHECK(
			setsockopt(m_Socket, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout)) ==
			0);
		CHECK(
			setsockopt(m_Socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay)) ==
			0);

		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		addr.sin_port = htons(server.tcp);
		CHECK(connect(m_Socket, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0);

		if (hello)
		{
			CHECK(Request<S2C_HELLO>(C2S_HELLO{PROTOCOL_VERSION}).protocolVersion == PROTOCOL_VERSION);
		}
	}
	catch (...)
	{
		closesocket(m_Socket);

		throw;
	}
}

CPeer::~CPeer()
{
	closesocket(m_Socket);
}

std::vector<std::uint8_t> Frame(const TCP_MESSAGE& message)
{
	std::vector<std::uint8_t> bytes;
	CHECK(Write_Packet(message, bytes));

	return bytes;
}

void CPeer::Write(std::span<const std::uint8_t> bytes)
{
	while (!bytes.empty())
	{
		const int n = send(m_Socket, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()), 0);
		CHECK(n > 0);
		bytes = bytes.subspan(n);
	}
}

void CPeer::Send(const TCP_MESSAGE& message)
{
	// 일괄 재생 중 최근 100건이 한 초에 몰렸을 때만 기다린다. 패킷 경계 검사용 Write는 그대로 둔다.
	auto& Last = m_SentAt[m_iNextSend];
	const auto Now = GetTickCount64();

	if (Last && Now < Last + 1050)
	{
		Sleep(static_cast<DWORD>(Last + 1050 - Now));
	}

	Last = GetTickCount64();
	m_iNextSend = (m_iNextSend + 1) % m_SentAt.size();
	Write(Frame(message));
}

TCP_MESSAGE CPeer::Read()
{
	PACKET_VIEW view;

	for (;;)
	{
		const PARSE_RESULT result = m_Parser.Try_Pop(view);

		if (result == PARSE_RESULT::PACKET_READY)
		{
			TCP_MESSAGE message;
			CHECK(Read_Packet(view, PACKET_DIRECTION::SERVER_TO_CLIENT, message));

			if (const auto* state = std::get_if<S2C_STATE>(&message))
			{
				latest = *state;
			}

			return message;
		}

		CHECK(result == PARSE_RESULT::NEED_MORE);

		std::uint8_t buffer[8192];
		const int n = recv(m_Socket, reinterpret_cast<char*>(buffer), sizeof(buffer), 0);
		CHECK(n > 0);
		m_Parser.Append({buffer, static_cast<std::size_t>(n)});
	}
}

bool CPeer::Ended()
{
	char unused;
	const int result = recv(m_Socket, &unused, 1, 0);

	return result == 0 || (result == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET);
}

void CPeer::Denied(const TCP_MESSAGE& message)
{
	Send(message);

	const TCP_MESSAGE reply = Read();
	CHECK(std::holds_alternative<S2C_REJECT>(reply) || std::holds_alternative<S2C_NOTICE>(reply));
}

void CPeer::Sync()
{
	Send(C2S_HELLO{PROTOCOL_VERSION});

	for (;;)
	{
		const TCP_MESSAGE reply = Read();

		if (std::holds_alternative<S2C_HELLO>(reply))
		{
			return;
		}

		if (const auto* pNotice = std::get_if<S2C_NOTICE>(&reply))
		{
			notices.push_back(pNotice->message);
			continue;
		}

		CHECK(std::holds_alternative<S2C_STATE>(reply));
	}
}

S2C_STATE CPeer::Advance(unsigned count)
{
	m_Server.Step(count);
	Sync();

	return latest;
}

S2C_STATE CPeer::Trial(std::string account, std::uint8_t slot, std::uint8_t job, std::string realm)
{
	token = Request<S2C_WELCOME>(C2S_TRIAL{account, realm, slot, job}).token;

	return Expect<S2C_STATE>();
}

S2C_STATE CPeer::Login(std::string account, std::uint8_t slot, std::string realm)
{
	token = Request<S2C_WELCOME>(C2S_LOGIN{account, realm, slot}).token;

	return Expect<S2C_STATE>();
}

S2C_STATE CPeer::Create(std::string account, std::uint8_t slot, std::uint8_t job, std::string name, std::string realm)
{
	Trial(account, slot, job, realm);
	Advance(16);

	if (name.empty())
	{
		name = "검사" + account + std::to_string(slot);
	}

	return Request(C2S_CREATE_CHARACTER{name});
}

S2C_STATE CPeer::Enter(ROOM_MODE mode)
{
	CHECK(Request(C2S_ENTER{mode}).phase == "loading");

	const auto state = Advance(16);
	CHECK(state.phase == "battle");

	return state;
}

void CPeer::Attack(std::uint8_t skill)
{
	Send(C2S_ATTACK{skill});
	Sync();
}

const STATE_ACTOR& Actor(const std::vector<STATE_ACTOR>& actors, std::string_view id)
{
	for (const auto& actor : actors)
	{
		if (actor.id == id)
		{
			return actor;
		}
	}

	throw std::runtime_error("missing actor " + std::string(id));
}

const STATE_ACTOR& Hero(const S2C_STATE& state)
{
	return Actor(state.players, state.me);
}

std::uint64_t Count(const PLAYER_PROFILE& profile, std::string_view item)
{
	for (const auto& entry : profile.items)
	{
		if (entry.item == item)
		{
			return entry.quantity;
		}
	}

	return 0;
}

REQUEST_ID RequestId(std::uint32_t n)
{
	REQUEST_ID id{};

	for (unsigned i = 0; i < 4; ++i)
	{
		id.Bytes[i] = static_cast<std::uint8_t>(n >> (8 * i));
	}

	return id;
}

struct CDatabase::Impl
{
	sqlite3* connection{};
};

CDatabase::CDatabase(const fs::path& path) : m_Db(new Impl)
{
	const int result = sqlite3_open16(path.c_str(), &m_Db->connection);

	if (result != SQLITE_OK)
	{
		sqlite3_close(m_Db->connection);
		delete m_Db;

		throw std::runtime_error("SQLite open failed");
	}

	sqlite3_busy_timeout(m_Db->connection, 3000);
}

CDatabase::~CDatabase()
{
	sqlite3_close(m_Db->connection);
	delete m_Db;
}

void CDatabase::Exec(const char* sql)
{
	CHECK(sqlite3_exec(m_Db->connection, sql, nullptr, nullptr, nullptr) == SQLITE_OK);
}

std::int64_t CDatabase::Number(const char* sql)
{
	sqlite3_stmt* statement{};
	CHECK(sqlite3_prepare_v2(m_Db->connection, sql, -1, &statement, nullptr) == SQLITE_OK);

	const int result = sqlite3_step(statement);
	const auto value = sqlite3_column_int64(statement, 0);
	sqlite3_finalize(statement);
	CHECK(result == SQLITE_ROW);

	return value;
}

NS_END
