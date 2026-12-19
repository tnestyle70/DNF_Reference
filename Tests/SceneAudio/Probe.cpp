#include "SoundManager.h"
#include "SceneAudio.h"
#include "GameInstance.h"
#include "GameSession.h"
#include "UIWindow.h"
#include <imm.h>
#include <objbase.h>
#include "../Test_Defines.h"

#define REQUIRE(condition)                                                                                             \
	do                                                                                                                 \
	{                                                                                                                  \
		if (!(condition))                                                                                              \
			throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #condition);                            \
	} while (false)

NS_BEGIN(Engine)

// 오디오 장치가 받는 샘플은 실제 엔진이 만든다. 이 인스턴스의 마스터만 재생 전부터 0이다.
class CProbeGame final
{
public:
	static CProbeGame& Get()
	{
		static CProbeGame Game;

		return Game;
	}

	Client::LEVEL eLevel{Client::LEVEL::VILLAGE};
	uint64_t iClock{1000};
	float2_t vMouse{};
	bool_t bDown{}, bUp{};
	map<wstring, int> Calls;
	wstring strFail;
	CSoundManager Audio;

	uint32_t Get_CurrentLevelIndex() const
	{
		return To_Index(eLevel);
	}

	float2_t Get_MouseCanvasPos() const
	{
		return vMouse;
	}

	bool Is_MouseInCanvas() const
	{
		return true;
	}

	bool Is_MouseDown(MOUSE_BUTTON) const
	{
		return bDown;
	}

	bool Is_MouseUp(MOUSE_BUTTON) const
	{
		return bUp;
	}

	HRESULT Play_Sound(
		wstring_view strID,
		const wstring& strPath,
		double fOffset,
		double fDuration,
		f32_t fVolume,
		bool_t bLoop = false)
	{
		++Calls[wstring(strID)];

		if (strID == strFail)
		{
			return E_FAIL;
		}

		REQUIRE(Audio.Play_Sound(strID, strPath, fOffset, fDuration, fVolume, bLoop) == S_OK);

		return S_OK;
	}

	void Stop_Sound(wstring_view strID)
	{
		Audio.Stop_Sound(strID);
	}

	bool_t Live(wstring_view strID) const
	{
		return Audio.m_Voices.contains(strID);
	}

	size_t Voices() const
	{
		return Audio.m_Voices.size();
	}

	size_t Samples() const
	{
		return Audio.m_Sounds.size();
	}

	void Pause()
	{
		Audio.m_Engine->StopEngine();
	}

	void Resume()
	{
		REQUIRE(SUCCEEDED(Audio.m_Engine->StartEngine()));
	}

	void Drain()
	{
		const auto iLimit = GetTickCount64() + 9000;

		while (Voices() && GetTickCount64() < iLimit)
		{
			Audio.Collect_Finished();
			Sleep(5);
		}

		REQUIRE(!Voices());
	}

	void Check_Waves(const filesystem::path& Temp)
	{
		size_t iCount{}, iBytes{};

		for (const auto& File : filesystem::directory_iterator("Resource/SceneAudio"))
		{
			if (File.path().extension() != ".wav")
			{
				continue;
			}

			CSoundManager::SOUND Data;
			REQUIRE(CSoundManager::Load_Wave(File.path(), Data) == S_OK);
			REQUIRE(any_of(
				Data.samples.begin(),
				Data.samples.end(),
				[](BYTE b)
				{
					return b != 0;
				}));
			iBytes += Data.samples.size();
			++iCount;
		}

		REQUIRE(iCount);

		CSoundManager::SOUND Data;
		REQUIRE(CSoundManager::Load_Wave(Temp / "valid.wav", Data) == S_OK);

		int iRejected{};

		for (const auto* pBad :
			 {"cut",
			  "float",
			  "channels",
			  "rate",
			  "average",
			  "align",
			  "bits",
			  "empty",
			  "odd",
			  "missing",
			  "short-riff",
			  "overrun"})
		{
			const auto File = Temp / (string(pBad) + ".wav");
			const auto* pBefore = Data.samples.data();

			if (SUCCEEDED(CSoundManager::Load_Wave(File, Data)))
			{
				throw runtime_error(string("accepted malformed WAV: ") + pBad);
			}

			++iRejected;
			REQUIRE(pBefore == Data.samples.data() && Data.samples.size() == 9600);
		}

		cout << "PASS mmio WAV: " << iCount << " nonempty, " << iBytes << " PCM bytes, " << iRejected
			 << " invalid inputs rejected without replacing samples" << endl;
	}

	void Check_Voices(const filesystem::path& Temp)
	{
		const auto File = Temp / "valid.wav";
		const auto hr = Audio.Initialize();

		if (FAILED(hr))
		{
			cerr << "XAudio2 initialization failed " << hex << hr << endl;
		}

		REQUIRE(SUCCEEDED(hr));
		REQUIRE(Audio.Set_Volume(0.f) == S_OK);

		float fMaster{1.f};
		Audio.m_Master->GetVolume(&fMaster);
		REQUIRE(fMaster == 0.f);
		Pause();
		REQUIRE(Audio.Play_Sound(L"", File, 0, 10) == E_INVALIDARG);
		REQUIRE(Audio.Play_Sound(L"id", File, -1, 10) == E_INVALIDARG);
		REQUIRE(Audio.Play_Sound(L"id", File, 0, numeric_limits<double>::infinity()) == E_INVALIDARG);
		REQUIRE(Audio.Play_Sound(L"id", File, 0, 10, numeric_limits<float>::quiet_NaN()) == E_INVALIDARG);
		REQUIRE(Audio.Play_Sound(L"id", File, 0, 10, 1.1f) == E_INVALIDARG);
		REQUIRE(FAILED(Audio.Play_Sound(L"id", Temp / "bits.wav", 0, 5)));
		REQUIRE(Audio.m_Sounds.empty() && !Voices());
		REQUIRE(Audio.Play_Sound(L"id", File, 100, 10) == S_FALSE);
		REQUIRE(Audio.Play_Sound(L"id", File, 0, .0001) == S_FALSE);
		REQUIRE(!Voices());
		REQUIRE(Audio.Play_Sound(L"id", File, 90, 300) == S_OK);
		REQUIRE(Audio.Play_Sound(L"id", File, 0, 80) == S_FALSE);
		REQUIRE(Audio.Play_Sound(L"loop", File, 20, 30, .25f, true) == S_OK);
		REQUIRE(Voices() == 2 && Audio.m_Sounds.size() == 1);
		Resume();

		const auto iLimit = GetTickCount64() + 2000;

		while (Live(L"id") && GetTickCount64() < iLimit)
		{
			Audio.Collect_Finished();
			Sleep(5);
		}

		Sleep(120);
		Audio.Collect_Finished();
		REQUIRE(!Live(L"id") && Live(L"loop"));
		Stop_Sound(L"loop");
		Stop_Sound(L"loop");
		REQUIRE(Audio.Play_Sound(L"id", File, 0, 10) == S_OK);
		Drain();

		for (const auto* pDirectory : {"Resource/SceneAudio", "Resource/Music"})
		{
			for (const auto& FileEntry : filesystem::directory_iterator(pDirectory))
			{
				if (FileEntry.path().extension() == ".wav")
				{
					REQUIRE(Audio.Play_Sound(L"clip", FileEntry.path(), 0, 10) == S_OK);
					Stop_Sound(L"clip");
				}
			}
		}

		cout << "PASS native XAudio2: muted local master, range, cache, duplicate, loop, collect, all WAV submitted"
			 << endl;
	}
};

NS_END

NS_BEGIN(Client)

class CProbeSession final : public IGameSession
{
public:
	CReplication Replication;

	const CReplication& Get_Replication() const override
	{
		return Replication;
	}

	bool Send(const Shared::TCP_MESSAGE&) override
	{
		return false;
	}

	bool Send_Move(int, int) override
	{
		return false;
	}

	STATUS Get_Status() const override
	{
		return STATUS::ONLINE;
	}

	bool Is_WaitingForLogin() const override
	{
		return false;
	}

	const wstring& Get_Error() const override
	{
		static const wstring Empty;

		return Empty;
	}

	bool Connect_Default() override
	{
		return false;
	}
};

static CProbeSession Session;

IGameSession& IGameSession::Get()
{
	return Session;
}

NS_END

// 실제 게임 창과 벽시계만 교체한다. 라우터, 수신 처리, 효과음 선정은 제품 파일을 직접 컴파일한다.
#include "../../Client/Private/Replication.cpp"

#define CGameInstance CProbeGame
#define GetTickCount64() Engine::CProbeGame::Get().iClock
#include "../../Client/Private/SceneAudio.cpp"
#include "../../Client/Private/UIInputRouter.cpp"
#undef GetTickCount64
#undef CGameInstance

static void Check_Scenes();

int wmain(int argc, wchar_t** argv)
{
	try
	{
		REQUIRE(argc == 2);

		// Client.cpp의 메인 스레드와 같이 XAudio2보다 먼저 시작하고 장치의 해제 뒤 종료한다.
		struct CApartment
		{
			CApartment()
			{
				REQUIRE(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
			}

			~CApartment()
			{
				CoUninitialize();
			}
		};
		static CApartment Apartment;
		auto& Game = Engine::CProbeGame::Get();
		Game.Check_Waves(argv[1]);
		Game.Check_Voices(argv[1]);
		Check_Scenes();

		return 0;
	}
	catch (const std::exception& Error)
	{
		std::cerr << "FAIL " << Error.what() << std::endl;

		return 1;
	}
}

static void Check_Scenes()
{
	using namespace Client;
	auto& Game = CProbeGame::Get();
	auto& Scene = CSceneAudio::Get();
	auto& Input = CUIInputRouter::Get();
	auto& Calls = Game.Calls;
	const auto iCache = Game.Samples();
	Game.Pause();

	// 이전 프레임에 등록한 서버 행을 누른 뒤 놓는다. 두 번째 Pop은 클릭을 다시 재생하면 안 된다.
	auto Pointer = [&](f32_t x, bool_t bDown, bool_t bUp)
	{
		Game.vMouse = {x, 2};
		Game.bDown = bDown;
		Game.bUp = bUp;
		Input.Begin_Frame();
		Input.Register({UI_ACTION::SERVER_ROW}, {0, 0, 100, 20}, 1);
		Input.End_Frame();
	};

	Pointer(200, false, false);
	Pointer(20, true, false);
	Pointer(20, false, true);
	REQUIRE(Input.Pop_Click() && !Input.Pop_Click());
	REQUIRE(Calls[L"scene/Server"] == 1 && Calls[L"scene/Hover"] == 1);
	Game.iClock += 109;
	Scene.On_Hover();
	REQUIRE(Calls[L"scene/Hover"] == 1);
	++Game.iClock;
	Scene.On_Hover();
	REQUIRE(Calls[L"scene/Hover"] == 2);
	Scene.On_Click(UI_ACTION::WINDOW_BUTTON);
	Scene.On_Command(Client::WINDOW_ACTION::CLOSE_PANEL);
	REQUIRE(!Calls.contains(L"scene/Click"));
	Scene.On_Command(Client::WINDOW_ACTION::MARKET_ITEM);
	Scene.On_Command(Client::WINDOW_ACTION::PARADOX_SELECT);
	Scene.On_Command(Client::WINDOW_ACTION::VENUS_START);
	Scene.On_Click(UI_ACTION::VENUS_PORTAL);
	REQUIRE(Calls[L"scene/Take"] == 1 && !Calls.contains(L"scene/Gate") && !Calls.contains(L"scene/GateDetail"));
	REQUIRE(!Calls.contains(L"scene/Venus") && !Calls.contains(L"scene/VenusPopup"));
	Scene.Play(L"GateDetail");
	REQUIRE(Calls[L"scene/GateDetail"] == 1);

	for (int i = 0; i < 500; ++i)
	{
		Scene.Play(L"Click");
	}

	REQUIRE(Game.Voices() == 5 && Game.Samples() == iCache);
	cout << "PASS router: one click, 110ms hover threshold, 500 retriggers keep one voice per cue" << endl;

	// 서버 응답이 도착하지 않은 로비와 슬롯도 독립적으로 반복한다.
	Game.eLevel = LEVEL::LOBBY;
	Scene.Begin_Frame();
	Scene.End_Frame();
	Scene.End_Frame();
	REQUIRE(Calls[L"music/Lobby"] == 1 && Game.Live(L"music/Lobby"));
	Game.eLevel = LEVEL::CHARACTER_SELECT;
	Scene.Begin_Frame();
	Scene.End_Frame();
	REQUIRE(!Game.Live(L"music/Lobby") && Game.Live(L"music/Selection"));
	Scene.Begin_Frame();
	Scene.On_CharacterCreation();
	Scene.End_Frame();
	REQUIRE(!Game.Live(L"music/Selection") && Game.Live(L"music/Creation"));
	Game.eLevel = LEVEL::LOADING;
	Scene.Begin_Frame();
	Scene.End_Frame();
	REQUIRE(Game.Live(L"music/Creation"));
	Game.eLevel = LEVEL::CREATION_MOVIE;
	Scene.Begin_Frame();
	Scene.End_Frame();
	REQUIRE(!Game.Live(L"music/Creation"));
	Game.eLevel = LEVEL::VILLAGE;

	auto Receive = [](Shared::TCP_MESSAGE Message)
	{
		REQUIRE(Session.Replication.Apply(Message));
	};
	Shared::S2C_STATE State;
	State.me = "p1";
	State.map = "dock";
	State.phase = "town";
	State.profile.gold = 500;
	State.channel = 1;
	Receive(Shared::S2C_WELCOME{});

	auto Frame = [&](bool_t bBridge = false)
	{
		Scene.Begin_Frame();
		Receive(State);

		if (bBridge)
		{
			Scene.On_Bridge();
		}

		Scene.End_Frame();
	};

	Frame();

	for (int i = 0; i < 240; ++i)
	{
		Frame();
	}

	REQUIRE(Calls[L"ambience/Town"] == 1 && !Calls.contains(L"scene/Travel"));
	REQUIRE(Calls[L"music/Town"] == 1 && Game.Live(L"music/Town"));
	Scene.On_Window("auction");
	Scene.On_Window("auction");

	Shared::S2C_RECEIPT Receipt;
	Receipt.ok = true;
	Receive(Receipt);
	Frame();
	Receive(Receipt);
	Frame();
	REQUIRE(Calls[L"scene/Auction"] == 1 && Calls[L"scene/Bid"] == 1);
	Receipt.ok = false;
	Receive(Receipt);
	Frame();
	Frame();
	REQUIRE(Calls[L"scene/Decline"] == 1);
	Scene.On_Window({});
	Scene.On_Window({});
	REQUIRE(Calls[L"scene/AuctionBack"] == 1);
	Receive(Shared::S2C_CHAT{"peer", "안녕하세요", "dock"});
	Frame();
	Frame();
	REQUIRE(Calls[L"scene/Chat"] == 1);

	Shared::S2C_TRADE Trade;
	Trade.state = Shared::TRADE_STATE::INCOMING;
	Receive(Trade);
	Frame();
	++Trade.revision;
	Receive(Trade);
	Frame();
	Trade.state = Shared::TRADE_STATE::OPEN;
	Receive(Trade);
	Frame();
	Frame();
	REQUIRE(Calls[L"scene/Notice"] == 1 && Calls[L"scene/Trade"] == 1);
	Trade.state = Shared::TRADE_STATE::CLOSED;
	Receive(Trade);
	Frame();
	Scene.On_Window("shop-arms");
	Frame();
	REQUIRE(!Calls.contains(L"scene/Purchase"));
	--State.profile.gold;
	Frame();
	Frame();
	REQUIRE(Calls[L"scene/Purchase"] == 1);
	Scene.On_Window({});
	cout << "PASS session: 240 identical snapshots, receipt replay, chat, trade revision and purchase" << endl;

	// 버튼을 누른 사실만으로는 이동에 성공하지 않았다. 서버 표본이 바뀐 프레임에만 전환음이 난다.
	Scene.On_Command(Client::WINDOW_ACTION::CHOOSE_CHANNEL);
	Frame();
	REQUIRE(!Calls.contains(L"scene/Channel"));
	++State.channel;
	Frame();
	Frame();
	REQUIRE(Calls[L"scene/Chat"] == 1);
	REQUIRE(Calls[L"scene/Channel"] == 1);
	cout << "PASS channel command + confirmed snapshot: one channel cue" << endl;
	Game.strFail = L"ambience/Bridge";
	Frame(true);
	REQUIRE(Game.Live(L"ambience/Town") && !Game.Live(L"ambience/Bridge"));
	REQUIRE(Game.Live(L"music/Bridge") && !Game.Live(L"music/Town"));
	Game.strFail.clear();
	Game.iClock += 999;
	Frame(true);
	REQUIRE(Calls[L"ambience/Bridge"] == 1 && Game.Live(L"ambience/Town"));
	++Game.iClock;
	Frame(true);
	Frame(true);
	REQUIRE(!Game.Live(L"ambience/Town") && Game.Live(L"ambience/Bridge"));
	REQUIRE(Calls[L"ambience/Bridge"] == 2);
	Scene.On_Board(Shared::PARADOX_PROGRESS{});
	Scene.On_Board(Shared::PARADOX_PROGRESS{});
	REQUIRE(!Calls.contains(L"scene/GateClear"));
	Scene.On_AreaTransition(Game.iClock + 517);
	Game.iClock += 516;
	Frame(true);
	REQUIRE(Calls[L"scene/Mist"] == 1 && !Calls.contains(L"scene/MistEnd"));
	++Game.iClock;
	Frame(true);
	Frame(true);
	REQUIRE(Calls[L"scene/MistEnd"] == 1);

	// 전환 도중 다리를 떠나면 뒤늦게 이전 지도의 소리가 나오지 않는다.
	Scene.On_AreaTransition(Game.iClock + 517);
	State.venus.lobby = true;
	Frame();
	Game.iClock += 518;
	Frame();
	REQUIRE(Calls[L"scene/MistEnd"] == 1 && Calls[L"scene/VenusIn"] == 1);
	REQUIRE(!Game.Live(L"ambience/Bridge") && Game.Live(L"ambience/Sanctuary"));
	REQUIRE(Calls[L"music/Bridge"] == 1 && Game.Live(L"music/Sanctuary"));
	Scene.On_Window("venus");
	Scene.On_Window("venus");
	Scene.On_Command(Client::WINDOW_ACTION::CLOSE_PANEL);
	Scene.On_Window({});
	REQUIRE(Calls[L"scene/VenusPopup"] == 1 && Calls[L"scene/VenusClose"] == 1);
	Game.eLevel = LEVEL::RAID;
	State.venus.lobby = false;
	State.map = "vault";

	for (uint8_t iGate = 1; iGate <= 3; ++iGate)
	{
		State.venus.gate = iGate;
		State.phase = "loading";
		Frame();
		Frame();
		State.phase = "battle";
		Frame();
		Frame();

		if (iGate < 3)
		{
			State.phase = "roomClear";
			Frame();
			Frame();
		}
	}

	REQUIRE(Calls[L"scene/SereinaIn"] == 1 && Calls[L"scene/SereinaDeath"] == 1);
	REQUIRE(Calls[L"scene/LudisDeath"] == 1 && Calls[L"scene/VenusBossIn"] == 1);
	REQUIRE(Calls[L"ambience/Church"] == 1);
	REQUIRE(Calls[L"music/Venus"] == 1 && Game.Live(L"music/Venus"));
	REQUIRE(!Game.Live(L"ambience/Sanctuary") && Game.Live(L"ambience/Church"));
	State.phase = "victory";
	State.venus.rewarded = true;
	Frame();
	Frame();
	REQUIRE(Calls[L"scene/VenusClear"] == 1 && Calls[L"scene/Epic"] == 1);
	State.venus = {};
	State.phase = "town";
	State.map = "dock";
	Frame();
	Frame();
	REQUIRE(Calls[L"scene/VenusOut"] == 1 && Game.Live(L"ambience/Town"));
	State.paradox.emplace().gate = 1;
	State.phase = "battle";
	State.map = "ruins";
	Game.eLevel = LEVEL::DUNGEON;
	Frame();
	REQUIRE(!Game.Live(L"ambience/Church") && Game.Live(L"ambience/Ruins"));
	REQUIRE(Game.Live(L"music/Paradox"));
	State.phase = "victory";
	State.paradox->cleared = 1;
	State.drops.push_back({"card", "shell", 1, 24, 4, 6});
	Frame();
	Frame();
	REQUIRE(Calls[L"scene/ResultList"] == 1 && !Calls.contains(L"scene/Drop"));
	REQUIRE(!Calls.contains(L"scene/GateClear") && !Calls.contains(L"scene/CardOpen"));
	State.drops.clear();
	State.phase = "town";
	State.map = "dock";
	State.paradox->gate = 0;
	Frame(true);
	Scene.On_Board(State.paradox->cleared);
	Scene.On_Board(State.paradox->cleared);
	REQUIRE(Calls[L"scene/GateClear"] == 1);

	// 마지막 관문까지 늘어난 진행도도 한 번만 재생한다.
	Scene.On_Board({255, true, 249, false});
	Scene.On_Board({255, true, 250, false});
	Scene.On_Board({255, true, 250, false});
	REQUIRE(Calls[L"scene/GateClear"] == 3);
	REQUIRE(!Game.Live(L"ambience/Ruins") && Game.Live(L"ambience/Bridge"));
	Game.eLevel = LEVEL::DUEL;
	State.map = "arena";
	State.paradox.reset();
	State.phase = "battle";
	Frame();
	REQUIRE(!Game.Live(L"ambience/Ruins") && Game.Live(L"ambience/Arena"));
	REQUIRE(!Game.Live(L"music/Bridge"));
	Game.eLevel = LEVEL::TRAINING;
	State.map = "ruins";
	State.trial = true;
	Frame();
	State.trial = false;
	State.practice = true;
	Frame();
	REQUIRE(Calls[L"music/Training"] == 1 && Game.Live(L"music/Training"));
	State.practice = false;
	State.map = "vault";
	Game.eLevel = LEVEL::RAID;

	// 서버 관문이 없는 화면도 명시된 관문을 사용한다. 다음 프레임까지 새지 않아야 한다.
	Game.strFail = L"music/Venus";

	auto Preview = [&]()
	{
		Scene.Begin_Frame();
		Receive(State);
		Scene.On_VenusGate(2);
		Scene.End_Frame();
	};

	Preview();
	Game.strFail.clear();
	Game.iClock += 999;
	Preview();
	REQUIRE(Calls[L"music/Venus"] == 2 && Game.Live(L"music/Training") && Game.Live(L"ambience/Church"));
	++Game.iClock;
	Preview();
	REQUIRE(Calls[L"music/Venus"] == 3 && Game.Live(L"music/Venus") && !Game.Live(L"music/Training"));
	Frame();
	REQUIRE(!Game.Live(L"music/Venus") && !Game.Live(L"ambience/Church"));
	Game.eLevel = LEVEL::LOBBY;
	Session.Replication.Reset();
	Scene.End_Frame();
	REQUIRE(!Game.Live(L"ambience/Arena") && Game.Live(L"music/Lobby"));
	Scene.Reset();
	REQUIRE(!Game.Live(L"music/Lobby"));
	Game.Resume();
	Game.Drain();
	REQUIRE(Game.Samples() == iCache);
	cout << "PASS nine music and six ambience loops, failed switch retains old loop, Venus/Paradox clear, "
		 << Game.Voices() << " live voices after drain, no sample-cache growth" << endl;
}
