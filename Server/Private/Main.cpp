#include "ServerApp.h"
#include "Catalog.h"
#include "GameRoom.h"
#include "PlayerStore.h"
#include "World.h"
#include <windows.h>

NS_BEGIN(Server)

static unsigned short Parse_Port(const wstring& strPort)
{
	if (strPort.empty() || strPort.find_first_not_of(L"0123456789") != wstring::npos)
	{
		throw invalid_argument("포트에는 0~65535를 지정하세요.");
	}

	const auto iPort = stoul(strPort);

	if (iPort > 65535)
	{
		throw out_of_range("포트 범위 초과");
	}

	return static_cast<unsigned short>(iPort);
}

// F5, 런처, 다른 디렉터리에서의 직접 실행 모두 같은 설치본을 읽는다.
static filesystem::path Find_InstallRoot()
{
	wstring strExecutable(32768, L'\0');
	const auto iCopied = GetModuleFileNameW(
		nullptr,
		strExecutable.data(),
		static_cast<DWORD>(strExecutable.size()));

	if (iCopied == 0 || iCopied == strExecutable.size())
	{
		throw runtime_error("실행 파일의 설치 경로를 확인할 수 없습니다.");
	}

	strExecutable.resize(iCopied);

	auto Root = filesystem::path(strExecutable).parent_path();

	if (Root.filename() == L"Debug")
	{
		Root = Root.parent_path();
	}

	return Root.parent_path();
}

static void Read_Environment(ServerOptions& Options)
{
	const auto Root = Find_InstallRoot();

	Options.catalog = Root / "Data" / "runtime.json";
	Options.database = Root / "Server" / "Save" / "Players.sqlite";

	char szHost[64]{};
	const auto iLength = GetEnvironmentVariableA("VOYAGE_HOST", szHost, sizeof(szHost));

	if (iLength >= sizeof(szHost))
	{
		throw invalid_argument("VOYAGE_HOST 주소를 확인하세요.");
	}

	if (iLength)
	{
		Options.host = szHost;
	}

	char szLauncher[4]{};

	Options.launcher = GetEnvironmentVariableA("VOYAGE_LAUNCHER", szLauncher, sizeof(szLauncher)) == 1 &&
		szLauncher[0] == '1';
}

static void Read_Arguments(int argc, wchar_t** argv, ServerOptions& Options, bool& bCheckCatalog, bool& bCheckPlayerHits)
{
	for (int i = 1; i < argc; ++i)
	{
		const wstring strFlag = argv[i];

		if (strFlag == L"--check-catalog")
		{
			bCheckCatalog = true;
			continue;
		}

		if (strFlag == L"--check-player-hits")
		{
			bCheckPlayerHits = true;
			continue;
		}

		if (strFlag == L"--manual")
		{
			Options.manual = true;
			continue;
		}

		if (++i == argc)
		{
			throw invalid_argument("서버 옵션 값이 필요합니다.");
		}

		const wstring strValue = argv[i];

		if (strFlag == L"--host")
		{
			if (strValue.empty() || strValue.find_first_not_of(L"0123456789.") != wstring::npos)
			{
				throw invalid_argument("서버 주소에 IPv4 주소를 지정해 주세요.");
			}

			Options.host = filesystem::path(strValue).string();
		}
		else if (strFlag == L"--tcp-port")
		{
			Options.tcpPort = Parse_Port(strValue);
		}
		else if (strFlag == L"--udp-port")
		{
			Options.udpPort = Parse_Port(strValue);
		}
		else if (strFlag == L"--db")
		{
			Options.database = strValue;
		}
		else if (strFlag == L"--data")
		{
			Options.catalog = strValue;
		}
		else
		{
			throw invalid_argument("알 수 없는 서버 옵션");
		}
	}
}

// 게시본의 사본과 메모리 DB로 실제 수련장 공격·상태 전송 경로를 검증한다. 소켓과 저장 파일은 열지 않는다.
static void Check_PlayerHits(const filesystem::path& File)
{
	ifstream Input(File, ios::binary);
	Json Data = Json::parse(Input);
	auto& Skill = Data.at("classes").at(0).at("skills").at(0);
	Skill.update(Json{{"effectId", "pulse"}, {"damage", 17}, {"range", 5}, {"cooldown", 3}});
	Data["skillEffects"]["w"]["asset"] = "e";
	auto Box = [](const char* pID, const char* pAnchor, int iStart, int iEnd, double x, double y, int iPercent)
	{
		return Json{{"job", 0}, {"effectId", pID}, {"anchor", pAnchor}, {"start", iStart}, {"end", iEnd},
			{"dx", x}, {"dy", y}, {"width", 1}, {"height", 1}, {"percent", iPercent}};
	};
	auto Area = Box("pulse", "cast", 0, 3, 2.5, 0, 50);
	Area["height"] = 4;
	Data["playerHits"] = Json::array({Area, Box("pulse", "target", 1, 3, 0, 0, 100),
		Box("pulse", "actor", 1, 3, 1, -2, 200), Box("pulse", "cast", 3, 4, 3, 2, 100),
		Box("w", "target", 0, 1, 0, 0, 100)});
	auto Catalog = Read_Catalog(Data);
	const auto& W = Catalog.Get_Skills(0, "base").at(3);
	if (W.effectId != "e" || JOB_DATA::Hit_Key(0, 3, W) != "w")
	{
		throw runtime_error("브레이커 W 효과 교체 뒤 판정 키 오류");
	}

	CPlayerStore Store(":memory:", Catalog);
	CWorld World(Catalog, Store);
	vector<Shared::TCP_MESSAGE> Replies;
	Session Player(Replies);
	Player.account = "p1";
	Player.owner = "check/p1/0";
	Player.profile = Store.Load(Player.owner);
	Player.BaseStats = Shared::Base_Stats(0);
	Player.actor = Create_Player(Player.account, 0, Catalog);
	CGameRoom Room(World, {&Player}, "ruins", "practice");
	Room.phase = "battle";

	// 방의 표적은 (5,6), (6,4), (6,8)이다. 한 번의 시전 중에는 x만 바꿔 고정형과 추종형을 나눠 본다.
	const auto Step = [&](int x, bool bStart, int hp1, int hp2, int hp3)
	{
		++World.tick;
		Player.actor["x"] = x;
		if (bStart)
		{
			Player.actor["input"] = 0;
		}

		bool bMoved{};
		const bool bCast = Room.Tick(true, true, bMoved);
		const auto State = Room.Snapshot(Player);
		if (bCast != bStart || State.enemies.size() != 3 || State.enemies[0].hp != hp1 ||
			State.enemies[1].hp != hp2 || State.enemies[2].hp != hp3)
		{
			throw runtime_error("플레이어 판정 검사 실패 · " + to_string(World.tick) + "틱");
		}
		return State;
	};

	const auto First = Step(3, true, 991, 991, 991);
	if (First.hits.size() != 3 || First.hits.front().damage != 9 || First.hits.back().combo != 3)
	{
		throw runtime_error("피해·콤보 전송 오류");
	}
	Step(3, false, 974, 991, 991);
	Step(5, false, 974, 957, 991);
	Step(3, true, 965, 948, 965);

	Room.Reset_Practice(Player);
	Room.Set_PracticeTargets(Player, true);
	Step(7, true, 991, 1000, 1000);
	Room.Reset_Practice(Player);
	Room.Set_PracticeTargets(Player, true);
	Player.actor["facing"] = -1;
	Step(14, true, 1000, 1000, 1000);
	Step(14, false, 1000, 1000, 1000);
	Step(7, false, 1000, 966, 1000);
	Step(7, false, 1000, 966, 1000);

	// 같은 스킬에서 편집한 박스를 제거하면 기존 최근접 한 명 판정으로 돌아간다.
	Room.Reset_Practice(Player);
	Room.Set_PracticeTargets(Player, true);
	Catalog.Jobs.front().HitsByEffect.clear();
	Step(3, true, 983, 1000, 1000);
}

NS_END

int wmain(int argc, wchar_t** argv)
{
	try
	{
		SetConsoleOutputCP(CP_UTF8);

		Server::ServerOptions Options;
		bool bCheckCatalog{};
		bool bCheckPlayerHits{};

		Server::Read_Environment(Options);
		Server::Read_Arguments(argc, argv, Options, bCheckCatalog, bCheckPlayerHits);

		if (bCheckPlayerHits)
		{
			Server::Check_PlayerHits(Options.catalog);
			std::cout << "PLAYER HITS OK cast actor target multi-hit recast empty-cast legacy\n";
			return 0;
		}

		// 배포 검사도 실제 서버와 같은 로더를 통과한다. 소켓과 저장 DB는 게임을 시작할 때만 연다.
		if (bCheckCatalog)
		{
			const auto Catalog = Server::Load_Catalog(Options.catalog);

			std::cout << "CATALOG OK jobs=" << Catalog.Jobs.size() << " maps=" << Catalog.RowsByMap.size() << '\n';

			return 0;
		}

		return Server::CServerApp().Run(Options);
	}
	catch (const std::exception& e)
	{
		std::cerr << "서버 시작 또는 실행 실패 " << e.what() << std::endl;

		return 1;
	}
}
