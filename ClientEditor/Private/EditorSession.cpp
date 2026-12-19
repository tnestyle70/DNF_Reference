#include "EditorSession.h"
#include "SpriteAsset.h"
#include "GameRoom.h"
#include "Navigation.h"
#include "DuelFrames.h"
#include "ServerPackets.h"

NS_BEGIN(DnfStudio)

using Client::LEVEL;

CEditorSession::CEditorSession(const EDITOR_COMMANDS& Command, Server::GAME_CATALOG Catalog)
	: m_Catalog(move(Catalog)), m_Store(":memory:", m_Catalog), m_World(m_Catalog, m_Store),
	m_bPracticeTown(Command.destination == LEVEL::VILLAGE)
{
	// 직업은 첫 슬롯에 저장한다. 나머지 슬롯은 실제 캐릭터 선택과 같은 체험·생성 경로에 남겨 둔다.
	const int iJob = Command.iPracticeJob;

	if (iJob < 0 || size_t(iJob) >= PRACTICE_JOB_NAMES.size() || size_t(iJob) >= m_Catalog.Jobs.size())
	{
		throw runtime_error("실습할 직업을 확인하세요.");
	}

	if (!m_Store.Create("p1/0", PRACTICE_JOB_NAMES[iJob], "base", iJob))
	{
		throw runtime_error("편집기 전용 캐릭터를 만들지 못했습니다.");
	}

	Handle(Shared::C2S_HELLO{Shared::PROTOCOL_VERSION});
	Handle(Shared::C2S_SLOT_LIST{"p1", "cain"});

	if (Command.destination != LEVEL::CHARACTER_SELECT)
	{
		Handle(Shared::C2S_LOGIN{"p1", "cain", 0});
		Ready_Stage(Command);
	}

	Read_Replies();
}

void CEditorSession::Update(float fDeltaSeconds)
{
	// 한 번의 창 이동으로 대전 전체가 지나가지 않도록 최대 250ms만 따라잡는다.
	// 60Hz 결투와 30Hz 서버, 20Hz 게시본이 같은 시계를 쓰므로 여기서 Tick을 따로 부르면 거래와 레이드도 빨라진다.
	m_dPendingFrames += static_cast<double>(clamp(fDeltaSeconds, 0.f, .25f)) * Shared::DUEL_FPS;

	while (m_dPendingFrames >= 1.)
	{
		m_dPendingFrames -= 1.;

		const auto iBefore = m_World.tick;

		m_World.Advance_Frame();

		if (m_World.tick != iBefore)
		{
			Update_Raid();
			Update_DuelPartner();
		}
	}

	if (Has_Partner())
	{
		Update_Partner();
	}

	Read_Replies();
}

bool CEditorSession::Send(const Shared::TCP_MESSAGE& Message)
{
	if (m_Player.closing)
	{
		return false;
	}

	try
	{
		Handle(Message);
		return true;
	}
	catch (const exception& Error)
	{
		m_Player.Notice(Error.what());
		return false;
	}
}

bool CEditorSession::Send_Move(int iX, int iY)
{
	if (!m_Replication.Get_Token() || iX < -1 || iX > 1 || iY < -1 || iY > 1 || m_iSequence == UINT32_MAX)
	{
		return false;
	}

	return m_World.Move({*m_Replication.Get_Token(), ++m_iSequence, static_cast<int8_t>(iX), static_cast<int8_t>(iY)});
}

const Client::CReplication& CEditorSession::Get_Replication() const
{
	return m_Replication;
}

CEditorSession::STATUS CEditorSession::Get_Status() const
{
	return m_Player.closing ? STATUS::FAILED : STATUS::ONLINE;
}

bool CEditorSession::Is_WaitingForLogin() const
{
	return false;
}

const wstring& CEditorSession::Get_Error() const
{
	static const wstring Empty;
	static const wstring Closed = L"연습 세션이 닫혔습니다.";

	return m_Player.closing ? Closed : Empty;
}

void CEditorSession::Handle(const Shared::TCP_MESSAGE& Message)
{
	Handle(m_Player, Message);
}

void CEditorSession::Handle(Server::Session& Player, const Shared::TCP_MESSAGE& Message)
{
	// CWorld는 헤더의 요청 종류와 검증을 마친 본문을 함께 받는다. 로컬에서도 같은 Shared 검사를 통과시킨다.
	vector<uint8_t> Bytes;

	if (!Shared::Write_Packet(Message, Bytes))
	{
		throw runtime_error("편집기 입력을 패킷으로 만들지 못했습니다.");
	}

	Shared::CPacketStreamParser Parser(Shared::MAX_C2S_PACKET_SIZE);
	Parser.Append(Bytes);
	Shared::PACKET_VIEW View{};
	Shared::TCP_MESSAGE Request;

	if (Parser.Try_Pop(View) != Shared::PARSE_RESULT::PACKET_READY ||
		!Shared::Read_Packet(View, Shared::PACKET_DIRECTION::CLIENT_TO_SERVER, Request))
	{
		throw runtime_error("편집기 입력이 서버 패킷 규격과 다릅니다.");
	}

	Player.requestType = View.eType;
	m_World.Handle(Player, Request);
}

void CEditorSession::Read_Replies()
{
	for (auto& Reply : m_PlayerReplies)
	{
		if (const auto* Hello = get_if<Shared::S2C_HELLO>(&Reply))
		{
			if (Hello->protocolVersion != Shared::PROTOCOL_VERSION)
			{
				throw runtime_error("편집기 패킷 버전이 다릅니다.");
			}

			continue;
		}

		if (!m_Replication.Apply(Reply))
		{
			throw runtime_error("편집기 로그인 응답 순서가 잘못됐습니다.");
		}
	}

	m_PlayerReplies.clear();
}

void CEditorSession::Update_Raid()
{
	auto* pRoom = m_Player.room;

	if (!pRoom || pRoom->map != "vault")
	{
		m_eMode = RAID_PLAY::DEFAULT;
		m_iBossIndex = 0;
		m_strReward.clear();
		return;
	}

	if (m_eMode == RAID_PLAY::PATTERN ||
		(m_eMode == RAID_PLAY::COMPLETE && m_Replication.Get_State() && m_Replication.Get_State()->venus.gate))
	{
		// 일반 방은 짝수 틱에만 보낸다. 단일 패턴에서는 한 틱짜리 전조와 마지막 판정도 편집기에서 확인한다.
		if (m_World.tick % 2 != 0)
		{
			m_Player.Send_Message(pRoom->Snapshot(m_Player));
		}

		if (!pRoom->Is_PracticePatternPlaying())
		{
			m_eMode = RAID_PLAY::DEFAULT;
		}
	}

	if (m_eMode == RAID_PLAY::COMPLETE && pRoom->phase == "victory" && m_strReward.empty())
	{
		Grant_ClearReward();
	}
}

bool CEditorSession::Has_Partner() const
{
	return m_Partner.room != nullptr;
}

bool CEditorSession::Market_Prepared() const
{
	return m_bMarketPrepared;
}

RAID_PLAY CEditorSession::Get_Mode() const
{
	return m_eMode;
}

bool CEditorSession::Uses_RaidPreset() const
{
	// 항구도 RAID 레벨이다. 관문 실습용 보스를 공유하는 방에서만 그 인덱스를 사용한다.
	const auto* pState = m_Replication.Get_State();
	return pState && pState->map == "vault";
}

int CEditorSession::Get_BossIndex() const
{
	return m_iBossIndex;
}

const string& CEditorSession::Get_Reward() const
{
	return m_strReward;
}

void CEditorSession::Apply_VenusPatterns(Client::CSpriteAsset& Assets) const
{
	if (!m_VenusPatterns.empty())
	{
		Assets.Set_VenusPatterns(m_VenusPatterns);
	}
}

void CEditorSession::Grant_ClearReward()
{
	if (m_iBossIndex == 0)
	{
		// 미카엘라는 원래 방에서 생성한 목걸이와 골드를 획득한다. 같은 아이템을 다시 발급하지 않는다.
		const auto& strItem = m_Catalog.Monsters.at("warden").strDropID;
		const auto State = m_Player.room->Snapshot(m_Player);

		for (const auto& Drop : State.drops)
		{
			if (Drop.item == strItem && m_Player.room->Pickup(m_Player, Drop.id))
			{
				m_strReward = m_Catalog.Items.at(strItem).strName;
				m_Player.Send_Message(m_Player.room->Snapshot(m_Player));
				break;
			}
		}

		return;
	}

	if (m_iBossIndex != 3)
	{
		return;
	}

	// 보상은 실제 방에서 원장과 함께 지급한다. 편집기는 커밋된 가방을 표시만 한다.
	const auto State = m_Player.room->Snapshot(m_Player);

	if (State.clearWeapon == Shared::VENUS_BOX)
	{
		m_strReward = "베누스 에픽 무기 상자 · 조각난 찬사의 비단 · HP 회복 포션";
		m_Player.Send_Message(State);
	}
}

bool CEditorSession::Connect_Default()
{
	if (Has_Partner())
	{
		m_World.Disconnect(m_Partner);
		m_PartnerReplies.clear();
		m_Partner = Server::Session{m_PartnerReplies};
	}

	m_bPracticeTown = false;
	m_bMarketPrepared = false;

	// 체험 종료 후 슬롯으로 돌아갈 때 실제 서버에 연결하지 않는다. 방과 토큰만 반납하고 메모리 DB를 유지한다.
	m_World.Disconnect(m_Player);
	m_PlayerReplies.clear();
	m_Player = Server::Session{m_PlayerReplies};
	m_Replication.Reset();
	m_iSequence = 0;
	m_eMode = RAID_PLAY::DEFAULT;
	m_iBossIndex = 0;
	m_strReward.clear();
	Handle(Shared::C2S_HELLO{Shared::PROTOCOL_VERSION});

	return !m_Player.closing;
}

void CEditorSession::Ready_Stage(const EDITOR_COMMANDS& Command)
{
	if (!m_Player.room)
	{
		throw runtime_error("편집기 전용 마을 입장에 실패했습니다.");
	}

	switch (Command.destination)
	{
	case LEVEL::VILLAGE:
		if (Command.mapId == "venus")
		{
			Handle(Shared::C2S_VENUS{Shared::VENUS_ACTION::TRAVEL});

			if (!m_Player.room || !m_Player.room->Is_VenusLobby())
			{
				throw runtime_error("베누스 대기 마을 진입 실패");
			}
		}
		return;
	case LEVEL::CREATION_MOVIE:
		// 생성 영상이 끝나면 마을이 로그인 상태를 그대로 이어받는다.
		return;
	case LEVEL::TRAINING:
	case LEVEL::DUNGEON:
		Ready_Dungeon(Command);
		return;
	case LEVEL::RAID:
		if (Command.mapId == "harbor")
		{
			// 월드맵 승선과 같은 요청으로 두 관문을 연다. 준비 중인 월드의 로딩 시간도 유지한다.
			Handle(Shared::C2S_ENTER{Shared::ROOM_MODE::HARBOR});
			if (!m_Player.room || m_Player.room->map != "harbor" || m_Player.room->phase != "loading")
			{
				throw runtime_error("항구 전투 입장 실패");
			}
			return;
		}
		m_iBossIndex = Command.bossIndex;
		m_eMode = Command.request == RAID_PLAY::NONE ? RAID_PLAY::DEFAULT : Command.request;
		Ready_Raid(Command);
		return;
	default:
		throw runtime_error("F1에서 이동할 수 없는 레벨입니다.");
	}
}

// F1은 일반 입장과 같은 방을 만든다. 두 번째 방인 회랑으로 바로 가는 경우만 편집기 전용 요청이 필요하다.
void CEditorSession::Ready_Dungeon(const EDITOR_COMMANDS& Command)
{
	const bool bPractice = Command.destination == LEVEL::TRAINING;
	string strMap = bPractice || Command.mapId.empty() ? "reef" : Command.mapId;

	// 판단 1. 연습과 첫 던전은 서버에서 같은 맵을 쓴다. practice가 샌드백과 훈련장 배경을 구분한다.
	if (strMap == "paradox")
	{
		// 기존 1~8번 저장과 호환되는 관문 순서로 연습 DB만 준비한다. 실제 입장 검사는 서버와 같다.
		const int iPage = Command.iPracticePage, iFloor = Command.iPracticeFloor;

		if (iPage < 1 || iPage > Shared::PARADOX_PAGE_COUNT || iFloor < 1 || iFloor > Shared::PARADOX_FLOOR_COUNT)
		{
			throw runtime_error("미궁 구역과 층의 범위를 확인하세요.");
		}

		for (int i = 0; i < (iPage - 1) * Shared::PARADOX_FLOOR_COUNT + iFloor - 1; ++i)
		{
			const auto iPrevious = Shared::Paradox_Id(static_cast<uint8_t>(1 + i / Shared::PARADOX_FLOOR_COUNT),
				static_cast<uint8_t>(1 + i % Shared::PARADOX_FLOOR_COUNT));

			m_Store.Clear_Paradox(m_Player, iPrevious, {});
		}

		Handle(Shared::Paradox_Enter(Shared::Paradox_Id(static_cast<uint8_t>(iPage), static_cast<uint8_t>(iFloor))));
		strMap = iFloor <= 2 ? "ruins" : "reef";
	}
	else if (strMap == "reef")
	{
		const auto eMode = bPractice ? Shared::ROOM_MODE::PRACTICE : Shared::ROOM_MODE::DUNGEON;

		Handle(Shared::C2S_ENTER{eMode});
	}
	else if (strMap == "ruins")
	{
		m_World.Enter_PracticeStage(m_Player, strMap);
	}
	else
	{
		throw runtime_error("던전 맵 ID를 확인하세요 · " + strMap);
	}

	// 판단 2. 입장이 거절되면 마을에 남을 수 있다. 선택한 방이 맞을 때만 로딩을 건너뛰며,
	// 불일치하면 후보 세션을 버려 이전 레벨이 잘못된 맵이나 몬스터를 읽지 않게 한다.
	auto* pRoom = m_Player.room;

	if (!pRoom || pRoom->map != strMap || pRoom->practice != bPractice || pRoom->phase != "loading")
	{
		throw runtime_error("던전 입장 상태를 확인하지 못했습니다 · " + strMap);
	}

	pRoom->phase = "battle";
	m_Player.Send_Message(pRoom->Snapshot(m_Player));
}

// CGameRoom::Start가 첫 플레이어를 놓을 칸이 기준이다. 입장 전 마을의 좌표는 사용하지 않는다.
static void Place_PracticeBoss(Server::GAME_CATALOG& Catalog)
{
	constexpr Server::MapCell Start{3, 6};
	Server::CNavigation Navigation;
	Navigation.Load(Catalog.RowsByMap.at("vault"));
	auto& Spawns = Catalog.SpawnsByMap.at("vault");
	const auto Boss = ranges::find(Spawns, "warden", &Server::MONSTER_SPAWN::strKind);

	if (Boss == Spawns.end())
	{
		throw runtime_error("실습 방에 배치할 보스를 찾지 못했습니다.");
	}

	for (int iDistance : {6, 5, 4})
	{
		const Server::MapCell Cell{Start.x + iDistance, Start.y};
		const bool bOccupied = ranges::any_of(Spawns, [&](const auto& Spawn)
		{
			return Spawn.strKind != "warden" && Spawn.iX == Cell.x && Spawn.iY == Cell.y;
		});

		if (!bOccupied && Navigation.Visible(Start, Cell))
		{
			Boss->iX = Cell.x;
			Boss->iY = Cell.y;
			return;
		}
	}

	throw runtime_error("플레이어 앞 4~6칸에 보스를 배치할 수 없습니다. 벽과 다른 몬스터의 위치를 확인하세요.");
}

void CEditorSession::Ready_Raid(const EDITOR_COMMANDS& Command)
{
	// 베누스 실습은 vault의 방 판정만 빌린다. 제품의 베누스처럼 배경에 없는 기둥은 통행을 막지 않는다.
	if (m_iBossIndex >= 1 && m_iBossIndex <= 3)
	{
		m_Catalog.RowsByMap.at("vault").assign(Shared::g_iMapHeight, string(Shared::g_iMapWidth, '.'));
	}

	// 실전 패턴은 선택한 관문과 페이즈의 한 주기만 실행한다. 연습용 초안의 미카엘라 표는 바꾸지 않는다.
	if (Command.venusPhase && (m_eMode == RAID_PLAY::PATTERN || m_eMode == RAID_PLAY::COMPLETE))
	{
		if (Command.previewGame.contains("venusPatterns"))
		{
			m_VenusPatterns = Command.previewGame.at("venusPatterns");
		}

		Place_PracticeBoss(m_Catalog);
		m_World.Enter_PracticeStage(m_Player, "vault");
		if (!m_Player.room->Set_PracticeVenusPattern(uint8_t(m_iBossIndex), uint8_t(Command.venusPhase), Command.venusPattern))
		{
			throw runtime_error("선택한 관문과 페이즈의 패턴을 찾지 못했습니다.");
		}

		m_Player.Send_Message(m_Player.room->Snapshot(m_Player));
		return;
	}

	// 판단 1. 전체 전투는 실제 입장 요청으로 로딩·적 행동·전조·승패를 모두 진행한다.
	if (m_eMode == RAID_PLAY::COMPLETE)
	{
		Handle(Shared::C2S_ENTER{Shared::ROOM_MODE::RAID});

		// 같은 vault에서 네 보스를 검증한다. 미카엘라는 기존 추첨을 쓰고 베누스는 마지막 관문만 상자를 지급한다.
		// 중간 관문은 빈 ID로 둔다. 무기 선정과 저장은 제품 서버의 승리 전환이 그대로 맡는다.
		if (m_iBossIndex != 0)
		{
			m_Player.room->Set_PracticeRewardBoss(m_iBossIndex == 3 ? "venus" : "");
		}

		return;
	}

	// 판단 2. 단일 실행의 시작 틱과 판정 기간은 시퀀서에 맞춘다. 실행 중인 방이 정의를 빌리기 전에
	// 안정 ID로 한 행만 남긴다. 잘못된 ID로 다른 패턴이 대신 실행되는 것을 막는다.
	int32_t iPlayTicks = 0;

	if (m_eMode == RAID_PLAY::PATTERN)
	{
		auto& Sequence = m_Catalog.Boss;
		const auto Selected = ranges::find(Sequence.Patterns, Command.patternId, &Server::BOSS_PATTERN::strID);

		if (Selected == Sequence.Patterns.end())
		{
			throw runtime_error("선택한 보스 패턴을 찾지 못했습니다.");
		}

		const auto Pattern = *Selected;
		Sequence.Patterns = {Pattern};
		iPlayTicks = Sequence.iPeriodTicks;
	}

	// 기본 배치와 Client Preview는 보스 판정을 시작하지 않는다. 화면 전용 연출은 클라이언트가 담당한다.
	Place_PracticeBoss(m_Catalog);
	m_World.Enter_PracticeStage(m_Player, "vault");
	m_Player.room->Set_PracticePattern(iPlayTicks);
	m_Player.Send_Message(m_Player.room->Snapshot(m_Player));
}

NS_END
