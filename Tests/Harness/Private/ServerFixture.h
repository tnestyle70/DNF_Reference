#pragma once

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include "PacketMessages.h"
#include "DatagramMessages.h"
#include "../../Test_Defines.h"

NS_BEGIN(Harness)

using namespace Shared;

// 실패한 검사를 파일과 줄 단위로 찾는다. 예외가 나도 서버와 소켓 소유자가 자원을 닫는다.
void Verify(bool result, const char* expression, const char* file, int line);
#define CHECK(expression) Harness::Verify(static_cast<bool>(expression), #expression, __FILE__, __LINE__)

struct CHandle final
{
	CHandle() = default;
	CHandle(const CHandle&) = delete;
	CHandle& operator=(const CHandle&) = delete;
	~CHandle();

	void Close();

	HANDLE value = nullptr;
};

class CTempDirectory final
{
public:
	CTempDirectory();
	~CTempDirectory();
	CTempDirectory(const CTempDirectory&) = delete;
	CTempDirectory& operator=(const CTempDirectory&) = delete;

	std::filesystem::path path;
};

class CServer final
{
public:
	// READY가 검증되기 전까지 연결에 포트를 공개하지 않는다.
	CServer(
		const std::filesystem::path& exe,
		const std::filesystem::path& data,
		const std::filesystem::path& db = L":memory:",
		bool manual = true,
		const std::string& errorField = {});
	~CServer();

	void Step(unsigned count);
	void Stop();

	unsigned short tcp = 0;
	unsigned short udp = 0;

private:
	void Write(const std::string& text);
	std::string Line();

	CHandle m_Process;
	CHandle m_Input;
	CHandle m_Output;
	CTempDirectory m_Diagnostics;
	std::string m_Pending;
	std::uint64_t m_Tick = 0;
};

class CPeer final
{
public:
	explicit CPeer(CServer& server, bool hello = true);
	~CPeer();
	CPeer(const CPeer&) = delete;
	CPeer& operator=(const CPeer&) = delete;

	void Write(std::span<const std::uint8_t> bytes);
	void Send(const TCP_MESSAGE& message);
	TCP_MESSAGE Read();

	template <class T> T Expect()
	{
		TCP_MESSAGE received = Read();

		if (const T* value = std::get_if<T>(&received))
		{
			return *value;
		}

		throw std::runtime_error(
			"unexpected packet " + std::to_string(received.index()) + " (expected wire type " +
			std::to_string(static_cast<unsigned>(T::Type)) + ")");
	}

	template <class T = S2C_STATE> T Request(const TCP_MESSAGE& message)
	{
		Send(message);

		return Expect<T>();
	}
	void Denied(const TCP_MESSAGE& message);
	void Sync();
	S2C_STATE Advance(unsigned count);
	S2C_STATE Trial(
		std::string account = "p1", std::uint8_t slot = 0, std::uint8_t job = 0, std::string realm = "cain");
	S2C_STATE Login(std::string account = "p1", std::uint8_t slot = 0, std::string realm = "cain");
	S2C_STATE Create(
		std::string account = "p1",
		std::uint8_t slot = 0,
		std::uint8_t job = 0,
		std::string name = {},
		std::string realm = "cain");
	S2C_STATE Enter(ROOM_MODE mode);
	void Attack(std::uint8_t skill);
	bool Ended();
	S2C_STATE latest;
	std::vector<std::string> notices;
	TOKEN token{};

private:
	CServer& m_Server;
	// 수동 시계가 한꺼번에 여러 방을 진행해도 일반 송신은 제품의 초당 120건 제한 안에서 보낸다.
	std::array<ULONGLONG, 100> m_SentAt{};
	size_t m_iNextSend{};
	SOCKET m_Socket = INVALID_SOCKET;
	CPacketStreamParser m_Parser{MAX_S2C_PACKET_SIZE};
};

std::vector<std::uint8_t> Frame(const TCP_MESSAGE& message);
void Tap_Move(const CServer& Server, const CPeer& Peer, std::uint32_t& sequence, std::int8_t dx, std::int8_t dy);
const STATE_ACTOR& Actor(const std::vector<STATE_ACTOR>& actors, std::string_view id);
const STATE_ACTOR& Hero(const S2C_STATE& state);
std::uint64_t Count(const PLAYER_PROFILE& profile, std::string_view item);
REQUEST_ID RequestId(std::uint32_t n);

class CDatabase final
{
public:
	explicit CDatabase(const std::filesystem::path& path);
	~CDatabase();
	CDatabase(const CDatabase&) = delete;
	CDatabase& operator=(const CDatabase&) = delete;

	void Exec(const char* sql);
	std::int64_t Number(const char* sql);

private:
	struct Impl;
	Impl* m_Db;
};

int Run_Server(const std::filesystem::path& exe, const std::filesystem::path& data);
int Run_Movement(const std::filesystem::path& exe, const std::filesystem::path& data);
int Run_Party(const std::filesystem::path& exe, const std::filesystem::path& data);
int Run_Chat(const std::filesystem::path& Exe, const std::filesystem::path& File);
int Run_Character(const std::filesystem::path& Exe, const std::filesystem::path& File);
int Run_Venus(const std::filesystem::path& Exe, const std::filesystem::path& File);
int Run_Harbor(const std::filesystem::path& Exe, const std::filesystem::path& File);
int Run_Market(const std::filesystem::path& Exe, const std::filesystem::path& File);
int Run_Duel(const std::filesystem::path& Exe, const std::filesystem::path& File);

struct STUDIO_EXPECTED final
{
	std::string skillEffect, pattern, telegraphEffect, impactEffect;
	double radius{};
	unsigned windup{}, at{};
};

int Run_StudioCook(
	const std::filesystem::path& exe, const std::filesystem::path& data, const STUDIO_EXPECTED& expected);
void Combat_Cases(const std::filesystem::path& exe, const std::filesystem::path& data);
void Chat_Cases(const std::filesystem::path& Exe, const std::filesystem::path& File);
void Economy_Cases(const std::filesystem::path& exe, const std::filesystem::path& data);

NS_END
