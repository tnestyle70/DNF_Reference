#include "Lobby.h"
#include "Catalog.h"
#include "ServerPackets.h"
#include "GameRoom.h"
#include "PlayerStore.h"
#include "Room_Manager.h"

#include <windows.h>
#include <bcrypt.h>

NS_BEGIN(Server)

static constexpr array<const char*, 8> ServerIds =
{
	"cain", "diregie", "siroco", "prey", "casillas", "hilder", "anton", "bakal"
};

static bool Valid_Account(const string& account)
{
	return account.size() == 2 && account[0] == 'p' && account[1] >= '1' && account[1] <= '4';
}

static bool Valid_Name(const string& name)
{
	wchar_t chars[10];
	const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
		name.data(), static_cast<int>(name.size()), chars, 10);

	if (length < 2)
	{
		return false;
	}

	for (int i = 0; i < length; ++i)
	{
		const auto c = chars[i];

		if (!((c >= L'가' && c <= L'힣') || (c >= L'a' && c <= L'z') ||
			(c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9')))
		{
			return false;
		}
	}

	return true;
}

static string Roster_Key(const string& account, const string& server)
{
	return server == "cain" ? account : account + ":" + server;
}

static string New_Token()
{
	Shared::TOKEN bytes{};

	if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
	{
		throw runtime_error("세션 토큰을 생성할 수 없습니다.");
	}

	return Encode_Id(bytes);
}

CLobby::CLobby(const GAME_CATALOG& Catalog, CPlayerStore& store, CRoom_Manager& rooms)
	: m_Catalog(Catalog), m_Store(store), m_Rooms(rooms)
{
}

void CLobby::Handle(Session& session, const Shared::TCP_MESSAGE& command)
{
	if (const auto* request = get_if<Shared::C2S_SERVER_LIST>(&command); request && Valid_Account(request->account))
	{
		auto servers = Json::array();

		for (const auto id : ServerIds)
		{
			servers.push_back({{"id",id},{"count",m_Store.Count_Characters(Roster_Key(request->account, id))}});
		}

		return session.Send({{"op","servers"},{"servers",move(servers)}});
	}

	if (const auto* request = get_if<Shared::C2S_SLOT_LIST>(&command); request && Valid_Account(request->account))
	{
		const auto& server = request->server;

		if (find(ServerIds.begin(), ServerIds.end(), server) == ServerIds.end())
		{
			return session.Reject("서버 이름을 확인해 주세요.");
		}

		const auto roster = Roster_Key(request->account, server);
		auto slots = Json::array();

		for (int i = 0; i < 25; ++i)
		{
			slots.push_back(m_Store.Load(roster + "/" + to_string(i)));
		}

		return session.Send({{"op","slots"},{"server",server},{"slots",move(slots)}});
	}

	if (const auto* request = get_if<Shared::C2S_LOGIN>(&command))
	{
		return Login(session, request->account, request->server, request->slot, false, {});
	}

	if (const auto* request = get_if<Shared::C2S_TRIAL>(&command))
	{
		return Login(session, request->account, request->server, request->slot, true, request->job);
	}

	session.Reject("먼저 로그인해 주세요.");
}

void CLobby::Create(Session& session, const string& name)
{
	if (!session.trial || !session.room->practice || session.room->phase != "battle")
	{
		return session.Notice("캐릭터 체험 중에 생성하세요.");
	}

	if (!Valid_Name(name))
	{
		return session.Notice("이름은 한글·영문·숫자 2~10자로 정해 주세요.");
	}

	if (!m_Store.Create(session.owner, name, session.profile.at("tree"), session.actor.at("slot")))
	{
		return session.Notice("사용 중인 이름이나 슬롯입니다.");
	}

	session.profile = m_Store.Load(session.owner, &session.BaseStats);
	// 체험 중의 대여 외형도 함께 종료한다. 캐릭터 생성은 이름·직업·분기만 저장한다.
	session.actor["weapon"] = session.profile.at("weapon");
	session.trial = false;
	session.actor["name"] = name;
	m_Rooms.Enter({&session}, "dock");
}

void CLobby::Disconnect(Session& session)
{
	m_Accounts.erase(session.account);
	m_Tokens.erase(session.token);
}

Session* CLobby::Find_Token(const string& token) const
{
	const auto found = m_Tokens.find(token);

	return found == m_Tokens.end() ? nullptr : found->second;
}

// 지급 재시도 전에 접속이 바뀔 수 있다. 같은 계정으로 다른 슬롯에 로그인했다면 현재 가방을 건드리지 않는다.
Session* CLobby::Find_Character(const string& strAccount, const string& strOwner) const
{
	const auto Found = m_Accounts.find(strAccount);

	if (Found == m_Accounts.end() || Found->second->owner != strOwner)
	{
		return nullptr;
	}

	return Found->second;
}

// 경매 판매자는 다른 방에 있거나 로그아웃했을 수 있다. 같은 계정의 다른 슬롯에는 거래 결과를 보내지 않는다.
Session* CLobby::Find_Owner(const string& strOwner) const
{
	for (const auto& Account : m_Accounts)
	{
		if (Account.second->owner == strOwner && !Account.second->closing)
		{
			return Account.second;
		}
	}

	return nullptr;
}

// 월드 스레드의 한 요청 안에서만 참조한다. 전달 중에는 계정 등록과 해제를 하지 않는다.
void CLobby::Visit_Server(const string& strServerID, const function<void(Session&)>& Visit) const
{
	for (const auto& Account : m_Accounts)
	{
		if (Account.second && Account.second->strServerID == strServerID)
		{
			Visit(*Account.second);
		}
	}
}

void CLobby::Login(Session& session, const string& account, const string& server,
	uint8_t slot, bool trial, optional<uint8_t> trialJob)
{
	if (!Valid_Account(account) || find(ServerIds.begin(), ServerIds.end(), server) == ServerIds.end() ||
		slot >= 25)
	{
		return session.Reject("계정 또는 슬롯을 확인해 주세요.");
	}

	if (m_Accounts.contains(account))
	{
		return session.Reject("이미 접속 중인 계정입니다.");
	}

	const auto owner = Roster_Key(account, server) + "/" + to_string(slot);
	auto profile = m_Store.Load(owner, trial ? nullptr : &session.BaseStats);

	if (trial && profile.at("created") == true)
	{
		return session.Notice("생성된 캐릭터는 입장을 선택해 주세요.");
	}

	if (!trial && profile.at("created") == false)
	{
		return session.Notice("빈 슬롯은 체험 후 생성해 주세요.");
	}

	const auto job = trial ? (trialJob ? static_cast<int>(*trialJob) : Default_Job(slot)) :
		profile.at("job").get<int>();

	if (job < 0 || static_cast<size_t>(job) >= m_Catalog.Jobs.size())
	{
		return session.Notice("지원하는 전직을 선택해 주세요.");
	}

	if (trial)
	{
		// 체험 중에는 선택한 전직의 기본 장비를 사용하고 빈 슬롯에 행을 만들지 않는다.
		session.BaseStats = Shared::Base_Stats(static_cast<uint8_t>(job));

		// 체험용 에픽 무기는 수련장 세션에만 대여한다. 상점·창고·지급 원장에는 쓰지 않는다.
		// +12는 원본 표시 단계다. 공격력은 Get_EquipmentPower가 현재 게시된 강화표까지만 적용한다.
		const string strLoan = job == 0 ? "" : Shared::Box_Weapon(Shared::VENUS_BOX, job);
		const auto Weapon = m_Catalog.Items.find(strLoan);

		if (!strLoan.empty() && Weapon != m_Catalog.Items.end() &&
			Weapon->second.strKind == "weapon" && Weapon->second.iJob == job)
		{
			profile["job"] = job;
			profile["weapon"] = strLoan;
			profile["items"][strLoan] = {{"quantity", 1}, {"enhancement", 12}};
		}
	}

	session.token = New_Token();
	session.actor = Create_Player(account, job, m_Catalog);
	session.profile = move(profile);
	session.owner = owner;
	session.account = account;
	session.strServerID = server;
	session.trial = trial;
	m_Accounts.emplace(account, &session);
	m_Tokens.emplace(session.token, &session);
	session.Send({{"op","welcome"},{"token",session.token}});
	session.actor["weapon"] = session.profile.at("weapon");
	session.actor["hair"] = session.profile.at("hair");
	session.actor["name"] = trial ? Json("체험" + account) : session.profile.at("name");
	m_Rooms.Enter({&session}, trial ? "reef" : "dock", trial ? "practice" : "normal");
}

NS_END
