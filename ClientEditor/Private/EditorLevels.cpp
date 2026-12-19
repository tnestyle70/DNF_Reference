#include "EditorLevels.h"
#include "Effect_Venus.h"
#include "RaidDisplay.h"
#include "Studio.h"
#include "GameInstance.h"
#include "LevelCharacterSelect.h"
#include "LevelCombat.h"
#include "LevelCreationMovie.h"
#include "LevelLoading.h"
#include "LevelVillage.h"
#include "NetworkManager.h"
#include "UIInputRouter.h"

NS_BEGIN(DnfStudio)

using Client::LEVEL;
using Client::CNetworkManager;
using Client::IGameSession;
using Engine::CGameInstance;

CEditorLevels::~CEditorLevels()
{
	// 레벨 초기화 중 종료될 때도 빌려 준 포인터를 소유 객체보다 먼저 반납한다.
	if (Get_Session())
	{
		IGameSession::Set_Local(nullptr);
	}
}

void CEditorLevels::Update_ChangeLevel(Studio& Doc, ID3D11Device* pDevice, ID3D11DeviceContext* pContext,
	float fDeltaSeconds)
{
	auto& Command = Doc.commands;

	Update_Session(Doc, fDeltaSeconds);

	if (Command.request != RAID_PLAY::NONE)
	{
		Command.destination = LEVEL::RAID;
	}

	if (Command.destination == LEVEL::END)
	{
		return;
	}

	try
	{
		// 이전 프레임의 일반 레벨 전환이 먼저 예약됐으면 그 요청을 한 번 처리하고 다음 프레임에 다시 시도한다.
		if (!Change_Level(Doc, pDevice, pContext))
		{
			if (!m_bDeferred)
			{
				m_bDeferred = true;
				return;
			}

			Doc.status = "레벨 전환을 예약할 수 없습니다.";
		}
	}
	catch (const exception& Error)
	{
		// 게시 데이터·패턴 정의 검증은 기존 연결이나 화면을 교체하기 전에 끝낸다.
		Doc.status = string("레벨 준비 실패 · ") + Error.what();
	}

	m_bDeferred = false;
	Clear_Request(Command);
}

void CEditorLevels::Finish_ChangeLevel(Studio& Doc)
{
	auto& Game = CGameInstance::Get();
	Doc.commands.current = static_cast<LEVEL>(Game.Get_CurrentLevelIndex());

	if (!m_bChanging)
	{
		return;
	}

	const HRESULT hrChange = Game.Get_LastLevelChangeResult();

	if (FAILED(hrChange))
	{
		Finish_Session(false);
		Client::CCharacterSelection::Get() = move(m_PreviousSelection);
		Doc.status = format("레벨 초기화 실패 · {} (0x{:08X}) · 이전 화면과 연결 유지",
			Doc.commands.mapId, static_cast<uint32_t>(hrChange));
		return;
	}

	// 후보가 없으면 로비로 복귀한 경우다. 로딩이 끝난 뒤 CLevelLobby가 정상 접속을 시작한다.
	Doc.commands.mode = m_pCandidate ? m_pCandidate->Get_Mode() : RAID_PLAY::DEFAULT;
	Doc.commands.Town = {};
	Finish_Session(true);
	Client::CUIInputRouter::Get().Reset();
}

// --check는 창이나 계정 서버 없이 실제 방을 구성한다. 검증 대상은 필드의 화면 전환 근거인 복제 상태다.
void CEditorLevels::Check(const Studio& Doc)
{
	// 실습 → 다른 실습 실패 → 로비 순으로 실제 바인딩과 소유권이 함께 바뀌는지 검사한다.
	CEditorLevels Levels;
	EDITOR_COMMANDS Command;
	Command.destination = LEVEL::VILLAGE;
	Levels.Stage_Session(Create_Session(Command, Doc.game));
	Levels.Finish_Session(true);
	auto* pTown = Levels.Get_Session();
	Command.destination = LEVEL::TRAINING;
	Levels.Stage_Session(Create_Session(Command, Doc.game));

	if (!pTown || Levels.Get_Session() == pTown || &IGameSession::Get() != Levels.Get_Session())
	{
		throw runtime_error("연습 세션 후보 연결 실패");
	}

	Levels.Finish_Session(false);

	if (Levels.Get_Session() != pTown || &IGameSession::Get() != pTown)
	{
		throw runtime_error("이전 연습 세션 복원 실패");
	}

	// 게임 메뉴에서 캐릭터 선택으로 돌아갈 때는 같은 메모리 DB의 슬롯을 다시 받는다.
	auto& Session = IGameSession::Get();

	if (!Session.Connect_Default() || !Session.Send(Shared::C2S_SLOT_LIST{"p1", "cain"}))
	{
		throw runtime_error("연습 월드 재접속 실패");
	}

	pTown->Update(0.f);

	if (Levels.Get_Session() != pTown || !Session.Get_Replication().Get_Slots() || Session.Get_Replication().Get_State())
	{
		throw runtime_error("연습 슬롯 복구 실패");
	}

	Levels.Stage_Session(nullptr);
	Levels.Finish_Session(true);

	if (IGameSession::Is_Local() || &IGameSession::Get() != &CNetworkManager::Get())
	{
		throw runtime_error("기본 소켓 경로 복원 실패");
	}

	Check_Transitions(Doc.game);
	Check_Pattern(Doc.game);

	for (int iBoss = 0; iBoss < 4; ++iBoss)
	{
		Check_ClearReward(Doc.game, iBoss);
	}
}

// 현재 세션의 마지막 틱을 먼저 반영한다. 이후 Change_Level이 만든 후보는 다음 프레임부터 갱신한다.
void CEditorLevels::Update_Session(Studio& Doc, float fDeltaSeconds)
{
	auto& Command = Doc.commands;

	// 이전 화면의 버튼과 잔액을 다음 계정에 전달하지 않는다. 세션이 없는 실서버 접속에서는 이 시점에 끝난다.
	const auto eTownAction = Command.Town.eRequest;
	Command.Town = {};
	auto* pSession = Get_Session();

	if (!pSession && Command.request == RAID_PLAY::NONE)
	{
		// 실제 접속 화면에서는 직전에 연습한 관문의 이름과 시퀀서가 남지 않는다.
		Command.mode = RAID_PLAY::DEFAULT;
		Command.patternId.clear();
	}

	if (pSession)
	{
		try
		{
			if (eTownAction != TOWN_ACTION::NONE && Command.destination == LEVEL::END &&
				Command.request == RAID_PLAY::NONE && (pSession->Can_PracticeTown() || eTownAction == TOWN_ACTION::START_DUEL))
			{
				Apply_TownAction(Doc, *pSession, eTownAction);
			}

			pSession->Update(fDeltaSeconds);

			const auto* pState = pSession->Get_Replication().Get_State();
			Command.Town.bDuelAvailable = pState && pSession->Can_StartDuel();

			if (pState && pSession->Can_PracticeTown())
			{
				Command.Town.bAvailable = true;
				Command.Town.bPartner = pSession->Has_Partner();
				Command.Town.bMarketPrepared = pSession->Market_Prepared();
				Command.Town.iGold = pState->profile.gold;
				Command.Town.iSera = pState->profile.sera;
			}
		}
		catch (const exception& Error)
		{
			// 잘못된 수신 상태로 프레임 전체를 중단하지 않는다. F1을 통해 다른 방으로 이동할 수 있어야 한다.
			Doc.status = string("편집기 세션 갱신 실패 · ") + Error.what();
		}

		// 같은 프레임에 다음 패턴을 눌렀다면 새 요청의 ID를 지우지 않는다.
		if (Command.request == RAID_PLAY::NONE && Command.mode == RAID_PLAY::PATTERN &&
			pSession->Get_Mode() == RAID_PLAY::DEFAULT)
		{
			Command.patternId.clear();
		}

		Command.mode = pSession->Get_Mode();
	}
}

void CEditorLevels::Apply_TownAction(Studio& Doc, CEditorSession& Session, TOWN_ACTION eRequest)
{
	switch (eRequest)
	{
	case TOWN_ACTION::GRANT_GOLD:
		Doc.status = Session.Grant_Currency(PRACTICE_GOLD, 0) ? "연습 골드 10,000 지급" : "연습 골드 지급 실패";
		break;
	case TOWN_ACTION::GRANT_SERA:
		Doc.status = Session.Grant_Currency(0, PRACTICE_SERA) ? "연습 세라 12,400 지급" : "연습 세라 지급 실패";
		break;
	case TOWN_ACTION::JOIN_PARTNER:
		Doc.status = Session.Join_Partner() ? "거래도우미의 포션 매물을 등록했습니다." : "거래 연습 준비 실패";
		break;
	case TOWN_ACTION::START_DUEL:
		Doc.status = Session.Start_Duel() ? "거래도우미와 결투를 시작합니다." : "마을과 교환 상태를 확인하세요.";
		break;
	case TOWN_ACTION::NONE:
		break;
	}
}

bool CEditorLevels::Change_Level(Studio& Doc, ID3D11Device* pDevice, ID3D11DeviceContext* pContext)
{
	const auto eTarget = Doc.commands.destination;
	auto pLevel = Create_Level(Doc.commands, pDevice, pContext);
	auto pSession = Create_Session(Doc.commands, Doc.game);
	const auto eSlot = eTarget == LEVEL::LOBBY ? LEVEL::LOADING : eTarget;
	Client::CCharacterSelection Selection;

	if (FAILED(CGameInstance::Get().Request_ChangeLevel(Engine::To_Index(eSlot), move(pLevel))))
	{
		return false;
	}

	// Initialize는 슬롯과 맵을 즉시 조회한다. 이 구간에는 수신을 수행하지 않고 후보만 빌려준다.
	auto& Current = Client::CCharacterSelection::Get();

	m_PreviousSelection = move(Current);
	Current = move(Selection);
	Stage_Session(move(pSession));

	return true;
}

CEditorSession* CEditorLevels::Get_Session() const
{
	auto* pActive = m_bChanging ? m_pCandidate.get() : m_pSession.get();

	return pActive && IGameSession::Is_Local() && &IGameSession::Get() == pActive ? pActive : nullptr;
}

void CEditorLevels::Stage_Session(unique_ptr<CEditorSession> pCandidate)
{
	m_pCandidate = move(pCandidate);
	m_bChanging = true;
	IGameSession::Set_Local(m_pCandidate.get());
}

void CEditorLevels::Finish_Session(bool bSuccess)
{
	m_bChanging = false;

	if (bSuccess)
	{
		// 이 지점 전에는 소켓도 이전 월드도 유효해야 한다.
		CNetworkManager::Get().Close();
		m_pSession = move(m_pCandidate);
	}

	IGameSession::Set_Local(m_pSession.get());
	m_pCandidate.reset();
}

void CEditorLevels::Clear_Request(EDITOR_COMMANDS& Command)
{
	Command.destination = LEVEL::END;
	Command.request = RAID_PLAY::NONE;
	Command.previewGame = nullptr;
}

// 저작 사본의 좌표 대신 게임 화면이 실제로 받는 첫 스냅샷에서 두 배우의 간격을 확인한다.
static void Check_PracticeBoss(const CEditorSession& Session)
{
	const auto* pState = Session.Get_Replication().Get_State();

	if (!pState || pState->players.size() != 1 || pState->players.front().id != pState->me)
	{
		throw runtime_error("레이드 실습 플레이어를 찾지 못했습니다.");
	}

	const auto& Player = pState->players.front();
	const auto Boss = ranges::find_if(pState->enemies, [](const auto& Enemy) { return Enemy.kind == "warden"; });

	if (Boss == pState->enemies.end() || Boss->y != Player.y || Boss->x - Player.x < 4 || Boss->x - Player.x > 6)
	{
		throw runtime_error("레이드 실습 보스가 플레이어 전방 4~6칸에 생성되지 않았습니다.");
	}
}

void CEditorLevels::Check_Transitions(const Json& Game)
{
	EDITOR_COMMANDS Command;

	for (int iJob = 0; iJob < int(PRACTICE_JOB_NAMES.size()); ++iJob)
	{
		Command.iPracticeJob = iJob;
		Command.destination = LEVEL::CHARACTER_SELECT;

		const auto pSelect = Create_Session(Command, Game);
		const auto* pSlots = pSelect->Get_Replication().Get_Slots();

		if (!pSlots || pSelect->Get_Replication().Get_State() || pSlots->slots.size() != 25 ||
			!pSlots->slots.front().created || pSlots->slots.front().job != iJob ||
			pSlots->slots.front().name != PRACTICE_JOB_NAMES[iJob] ||
			any_of(pSlots->slots.begin() + 1, pSlots->slots.end(), [](const auto& Slot) { return Slot.created || Slot.job; }))
		{
			throw runtime_error("F1 캐릭터 선택의 직업 또는 빈 슬롯 검증 실패");
		}

		for (LEVEL eLevel : {LEVEL::VILLAGE, LEVEL::TRAINING})
		{
			Command.destination = eLevel;

			const auto pSession = Create_Session(Command, Game);
			const auto* pState = pSession->Get_Replication().Get_State();

			if (!pState || Client::Get_WorldLevel(*pState) != eLevel || pState->profile.slotIndex != 0 ||
				pState->profile.job != iJob || pState->job != iJob || pState->players.size() != 1 ||
				pState->players.front().slot != iJob)
			{
				throw runtime_error("F1 필드 이동 중 선택한 직업과 배우가 달라졌습니다.");
			}

			if (eLevel == LEVEL::TRAINING && (iJob == 1 || iJob == 2))
			{
				constexpr uint8_t iSwordSlot = 7;

				// 공통 후딜 뒤에도 리 귀검술과 귀연참은 다음 검격으로 이어진다.
				int iElapsedTicks = 0;

				for (const float fElapsed : {.051f, .15f})
				{
					if (!pSession->Send(Shared::C2S_ATTACK{iSwordSlot}))
					{
						throw runtime_error("F1 수련장 검술 요청 실패");
					}

					pSession->Update(fElapsed);

					const auto* pNext = pSession->Get_Replication().Get_State();

					if (!pNext || pNext->skills.at(iSwordSlot).cooldown || pNext->cooldowns.at(iSwordSlot) ||
						pNext->recoveryTicks != 3 || pNext->casts.size() != 1 || pNext->casts.front().skill != iSwordSlot ||
						pNext->casts.front().total - pNext->casts.front().left != iElapsedTicks)
					{
						throw runtime_error("F1 수련장 검술의 재사용 시간 또는 공통 후딜 검증 실패");
					}

					iElapsedTicks = 3;
				}
			}
		}
	}

	// 두 버튼이 똑같이 DUNGEON을 요청한다. 숫자만 확인하면 회랑을 눌러도 첫 방에 가는 오류가 통과한다.
	Command.destination = LEVEL::DUNGEON;

	for (const char* pMap : {"ruins", "reef"})
	{
		Command.mapId = pMap;

		const auto pSession = Create_Session(Command, Game);
		const auto* pState = pSession->Get_Replication().Get_State();

		if (!pState || Client::Get_WorldLevel(*pState) != LEVEL::DUNGEON ||
			pState->map != Command.mapId || pState->phase != "battle" || pState->players.empty())
		{
			throw runtime_error("F1 던전 시작 상태 검증 실패 · " + Command.mapId);
		}
	}

	for (const auto [iPage, iFloor] : {pair{1, 5}, pair{2, 1}, pair{50, 5}})
	{
		Command.mapId = "paradox";
		Command.iPracticePage = iPage;
		Command.iPracticeFloor = iFloor;

		const auto pSession = Create_Session(Command, Game);
		const auto* pState = pSession->Get_Replication().Get_State();

		if (!pState || !pState->paradox || pState->paradox->gate != Shared::Paradox_Id(uint8_t(iPage), uint8_t(iFloor)) ||
			Client::Get_WorldLevel(*pState) != LEVEL::DUNGEON || pState->phase != "battle")
		{
			throw runtime_error("F1 미궁 구역·층 이동 실패");
		}
	}

	Command.destination = LEVEL::VILLAGE;
	Command.mapId = "venus";

	const auto pLobby = Create_Session(Command, Game);
	const auto* pVenus = pLobby->Get_Replication().Get_State();

	if (!pVenus || !pVenus->venus.lobby || Client::Get_WorldLevel(*pVenus) != LEVEL::VILLAGE)
	{
		throw runtime_error("F1 베누스 대기 마을 이동 실패");
	}

	Command.destination = LEVEL::RAID;
	Command.mapId = "harbor";
	{
		auto pSession = Create_Session(Command, Game);
		const auto* pState = pSession->Get_Replication().Get_State();
		if (!pState || pState->map != "harbor" || pState->phase != "loading" || pSession->Uses_RaidPreset() ||
			Client::Get_WorldLevel(*pState) != LEVEL::RAID || pState->enemies.size() != 1 ||
			pState->enemies.front().id != "rubra")
		{
			throw runtime_error("F1 항구 이동 시 루브라 배치 실패");
		}

		for (int i = 0; i < 4; ++i)
		{
			pSession->Update(.25f);
		}

		const auto* pBattle = pSession->Get_Replication().Get_State();
		if (!pBattle || pBattle->phase != "battle" || !pSession->Send(Shared::C2S_RETURN_TOWN{}))
		{
			throw runtime_error("F1 항구 전투 시작 또는 귀환 요청 실패");
		}
		pSession->Update(0.f);
		const auto* pTown = pSession->Get_Replication().Get_State();
		if (!pTown || Client::Get_WorldLevel(*pTown) != LEVEL::VILLAGE)
		{
			throw runtime_error("F1 항구 전투에서 마을 귀환 실패");
		}
	}
	Command.mapId = "vault";

	for (auto eMode : {RAID_PLAY::DEFAULT, RAID_PLAY::PREVIEW})
	{
		Command.request = eMode;

		const auto pSession = Create_Session(Command, Game);

		Check_PracticeBoss(*pSession);

		for (int i = 0; i < 40; ++i)
		{
			pSession->Update(.25f);

			const auto* pIdle = pSession->Get_Replication().Get_State();

			if (!pIdle || Client::Get_WorldLevel(*pIdle) != LEVEL::RAID ||
				pIdle->bossAction != "idle" || !pIdle->bossCues.empty() || pIdle->enemies.empty() ||
				pIdle->players.size() != 1 || pIdle->players.front().hp != pIdle->players.front().maxHp)
			{
				throw runtime_error("F1 기본 배치와 Client Preview에서 서버 판정이 실행됐습니다.");
			}
		}
	}

	// 원래 vault의 기둥이 시작점 앞을 막는 사본에서도 세 관문은 통행 가능한 실습방을 만든다.
	auto Catalog = Server::Read_Catalog(Game);
	Catalog.RowsByMap.at("vault").at(6).at(4) = '#';

	for (int iGate = 1; iGate <= 3; ++iGate)
	{
		Command.bossIndex = iGate;
		Command.iPracticeJob = iGate - 1;

		const CEditorSession Session(Command, Catalog);

		Check_PracticeBoss(Session);

		if (Session.Get_BossIndex() != iGate || Session.Get_Replication().Get_State()->job != Command.iPracticeJob)
		{
			throw runtime_error("실습 관문 또는 캐릭터가 입장 요청과 다릅니다.");
		}
	}
}

void CEditorLevels::Check_Pattern(const Json& Game)
{
	// 5틱부터 세 틱 동안 제자리에 머물러도 한 번만 피격되어야 한다. 실행이 끝난 뒤 한 주기를 더 기다려
	// 단일 패턴이 반복되지 않는지 확인한다. 변경값은 이 함수의 실행 사본에서만 사용한다.
	EDITOR_COMMANDS Command;
	Command.destination = LEVEL::RAID;
	Command.request = RAID_PLAY::PATTERN;
	Command.previewGame = Game;
	auto& Pattern = Command.previewGame.at("patterns").at(0);
	Command.patternId = Pattern.at("id").get<string>();
	Pattern.update(Json{{"at", 2}, {"windup", 3}, {"logicDuration", 3}, {"damage", 7}});
	Command.previewGame.at("period") = max(20, Game.at("period").get<int>());

	auto pSession = Create_Session(Command, Game);

	Check_PracticeBoss(*pSession);

	const int iPeriod = Command.previewGame.at("period").get<int>();
	bool bObserved = false;

	for (int i = 0; i < 2 * iPeriod; ++i)
	{
		pSession->Update(1.f / Shared::TICKS_PER_SECOND);

		const auto& State = *pSession->Get_Replication().Get_State();
		const auto& Player = State.players.front();

		if (Player.hp != max(0, Player.maxHp - (i >= 5 ? 7 : 0)))
		{
			throw runtime_error("Server Play 피해 시작 틱·단일 판정 검증 실패");
		}

		for (const auto& Cue : State.bossCues)
		{
			if (Cue.patternId != Command.patternId || i >= iPeriod)
			{
				throw runtime_error("선택하지 않은 레이드 패턴이 재생됐습니다.");
			}

			bObserved = true;
		}
	}

	if (!bObserved || pSession->Get_Mode() != RAID_PLAY::DEFAULT)
	{
		throw runtime_error("선택 패턴 1회 재생 검증 실패");
	}

	// 실제 게임 문서의 여섯 외형을 모두 실행한다. 같은 tide와 sink를 쓰므로 sequenceId까지 대조한다.
	for (const auto& row : Game.at("venusPatterns"))
	{
		EDITOR_COMMANDS run;
		run.destination = LEVEL::RAID;
		run.bossIndex = row.at("gate");
		run.venusPhase = row.at("phase");
		run.venusPattern = row.at("id").get<string>();
		run.request = RAID_PLAY::PATTERN;
		run.patternId = format("venus.{}.{}.{}", run.bossIndex, run.venusPhase, run.venusPattern);
		const auto limit = row.at("period").get<int>() + 10;

		auto session = Create_Session(run, Game);
		bool seen = false;
		for (int i = 0; i < limit && session->Get_Mode() != RAID_PLAY::DEFAULT; ++i)
		{
			session->Update(1.f / Shared::TICKS_PER_SECOND);
			const auto& state = *session->Get_Replication().Get_State();
			if (state.venus.gate != run.bossIndex || state.players.front().hp < 1)
			{
				throw runtime_error("실습 관문 또는 캐릭터 생존 오류 · " + run.patternId);
			}

			for (const auto& cue : state.bossCues)
			{
				if (cue.patternId != run.venusPattern || cue.sequenceId != run.patternId)
				{
					throw runtime_error("선택하지 않은 관문 패턴 재생 · " + run.patternId);
				}

				seen = true;
			}
		}

		if (!seen || session->Get_Mode() != RAID_PLAY::DEFAULT || !session->Get_Reward().empty())
		{
			throw runtime_error("관문 실습 1회 재생 또는 보상 차단 오류 · " + run.patternId);
		}
	}

	EDITOR_COMMANDS phase;
	phase.destination = LEVEL::RAID;
	phase.request = RAID_PLAY::COMPLETE;
	phase.bossIndex = 3;
	phase.venusPhase = 1;
	phase.previewGame = Game;
	auto& rows = phase.previewGame.at("venusPatterns");
	for (auto& row : rows)
	{
		if (row.at("gate") == 3 && row.at("phase") == 1)
		{
			row["ready"]["x"] = 127;
			row["impact"]["alpha"] = .62;
		}
	}

	auto cycle = Create_Session(phase, Game);
	// 실제 전환과 같이 요청을 먼저 비운 뒤 이 레벨에만 시트 기준점과 밝기를 적용한다.
	Clear_Request(phase);
	Client::CSpriteAsset local({}, {});
	cycle->Apply_VenusPatterns(local);

	set<string> played;
	for (int i = 0; i < 1210 && cycle->Get_Mode() != RAID_PLAY::DEFAULT; ++i)
	{
		cycle->Update(1.f / Shared::TICKS_PER_SECOND);
		for (const auto& cue : cycle->Get_Replication().Get_State()->bossCues)
		{
			const auto* branch = Client::CEffect_Venus::Find_Branch(local, cue, 3);
			if (!branch || branch->at("ready").at("x") != 127 || branch->at("impact").at("alpha") != .62)
			{
				throw runtime_error("실습 시작 시점의 전조·충격 표가 유지되지 않았습니다.");
			}

			played.insert(cue.sequenceId);
		}
	}

	if (played != set<string>{"venus.3.1.tide", "venus.3.1.sink"} ||
		cycle->Get_Mode() != RAID_PLAY::DEFAULT || !cycle->Get_Reward().empty())
	{
		throw runtime_error("베누스 1페이즈 전체 재생 오류");
	}
}

void CEditorLevels::Check_ClearReward(const Json& Game, int iBossIndex)
{
	// 실제 C2S_ATTACK 한 번으로 처치할 수 있게 검사 사본만 바꾼다. 4인 입장·승패·가방 갱신은 모두 원래 경로다.
	EDITOR_COMMANDS Command;
	Command.destination = LEVEL::RAID;
	Command.request = RAID_PLAY::COMPLETE;
	Command.bossIndex = iBossIndex;

	auto Catalog = Server::Read_Catalog(Game);
	auto& Boss = Catalog.Monsters.at("warden");
	Boss.iMaxHP = 1;

	const auto strDropID = Boss.strDropID;
	const bool bVenus = iBossIndex == 3;

	// 미카엘라만 추첨한다. 베누스 후보 표를 비워도 상자 지급에는 영향을 주지 않는다.
	string strWeapon;

	if (bVenus)
	{
		Catalog.BossRewards.erase("venus");
	}
	else
	{
		auto& TestPool = Catalog.BossRewards.at("michaela").at(0);
		TestPool.Weapons.resize(1);
		TestPool.iTotalWeight = TestPool.Weapons.front().iWeight;
		strWeapon = TestPool.Weapons.front().strItem;
	}

	Catalog.SpawnsByMap.at("vault") = {{"warden", 5, 6}};
	auto& Rows = Catalog.RowsByMap.at("vault");
	Rows.at(6).at(4) = '.';
	Rows.at(6).at(5) = '.';
	CEditorSession Session(Command, move(Catalog));

	for (int i = 0; i < 4; ++i)
	{
		Session.Update(.25f);

		if (Session.Get_BossIndex() != iBossIndex)
		{
			throw runtime_error("Complete Play 도중 선택한 보스가 바뀌었습니다.");
		}
	}

	const auto* pBattle = Session.Get_Replication().Get_State();

	if (!pBattle || pBattle->phase != "battle" || pBattle->players.size() != 1 || pBattle->players.front().id != pBattle->me)
	{
		throw runtime_error("Complete Play 단독 전투 진입 검증 실패");
	}

	const auto Before = pBattle->profile.items;
	if (!Session.Send(Shared::C2S_ATTACK{0}))
	{
		throw runtime_error("Complete Play 기본 공격 요청 실패");
	}

	for (int i = 0; i < 20; ++i)
	{
		Session.Update(.25f);
	}

	const auto& Result = *Session.Get_Replication().Get_State();
	const auto& Items = Result.profile.items;

	if (Result.phase != "victory")
	{
		throw runtime_error("Complete Play 처치 검증 실패");
	}

	if (iBossIndex == 1 || iBossIndex == 2)
	{
		if (!Session.Get_Reward().empty() || Items != Before || !Result.clearWeapon.empty())
		{
			throw runtime_error("중간 관문에서 최종 보상을 지급했습니다.");
		}

		return;
	}

	map<string, uint64_t> Expected;
	for (const auto& Item : Before)
	{
		Expected[Item.item] = Item.quantity;
	}

	if (bVenus)
	{
		++Expected[SILK_ITEM_ID];
		++Expected[Shared::VENUS_BOX];
		Expected["potion"] += Shared::VENUS_POTIONS;
	}
	else
	{
		++Expected[strDropID];
		++Expected[strWeapon];
	}

	if (Session.Get_Reward().empty() || Result.clearWeapon != (bVenus ? Shared::VENUS_BOX : strWeapon) ||
		Items.size() != Expected.size() || Result.drops.size() != (bVenus ? 1 : 0) ||
		!ranges::all_of(Items, [&](const auto& Item)
		{
			return Expected.contains(Item.item) && Expected.at(Item.item) == Item.quantity;
		}))
	{
		throw runtime_error("Complete Play 클리어 보상·중복 지급 검증 실패");
	}
}

unique_ptr<Engine::CLevel> CEditorLevels::Create_Level(const EDITOR_COMMANDS& Command,
	ID3D11Device* pDevice, ID3D11DeviceContext* pContext)
{
	switch (Command.destination)
	{
	case LEVEL::LOBBY:
		// 로비 배경은 기존 Loader에서 텍스처를 넘겨받는다.
		return Client::CLevelLoading::Create(pDevice, pContext, LEVEL::LOBBY);
	case LEVEL::CHARACTER_SELECT:
		return Client::CLevelCharacterSelect::Create(pDevice, pContext);
	case LEVEL::CREATION_MOVIE:
		return Client::CLevelCreationMovie::Create(pDevice, pContext);
	case LEVEL::VILLAGE:
		return Client::CLevelVillage::Create(pDevice, pContext);
	case LEVEL::TRAINING:
	case LEVEL::DUNGEON:
		return Client::Create_CombatLevel(Command.destination, pDevice, pContext);
	case LEVEL::RAID:
		if (Command.mapId == "harbor")
		{
			return Client::Create_CombatLevel(Command.destination, pDevice, pContext);
		}
		return CPreviewRaid::Create(pDevice, pContext);
	default:
		throw runtime_error("F1에서 선택한 레벨을 찾지 못했습니다.");
	}
}

unique_ptr<CEditorSession> CEditorLevels::Create_Session(const EDITOR_COMMANDS& Command, const Json& Game)
{
	if (Command.destination == LEVEL::LOBBY)
	{
		return {};
	}

	// 단순 이동은 제품 맵과 동일한 게시본을 읽는다. 서버 재생만 버튼을 누른 시점의 저작 사본을 검증한다.
	if (Command.request == RAID_PLAY::PATTERN || Command.request == RAID_PLAY::COMPLETE)
	{
		const auto& Draft = Command.previewGame.empty() ? Game : Command.previewGame;

		return make_unique<CEditorSession>(Command, Server::Read_Catalog(Draft));
	}

	return make_unique<CEditorSession>(Command, Server::Load_Catalog("Data/runtime.json"));
}

NS_END
