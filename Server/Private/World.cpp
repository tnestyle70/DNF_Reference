#include "World.h"
#include "DuelFrames.h"
#include "ServerPackets.h"
#include "GameRoom.h"
#include "PlayerStore.h"

NS_BEGIN(Server)

static bool Valid_Item(const string& id)
{
	return !id.empty() && id.size() <= 32 && id[0] >= 'a' && id[0] <= 'z' &&
		id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == string::npos;
}

static string Room_Name(Shared::ROOM_MODE mode)
{
	switch (mode)
	{
	case Shared::ROOM_MODE::PRACTICE:
		return "practice";
	case Shared::ROOM_MODE::DUNGEON:
		return "dungeon";
	case Shared::ROOM_MODE::RAID:
		return "raid";
	case Shared::ROOM_MODE::MATCH:
		return "match";
	case Shared::ROOM_MODE::DUEL:
		return "duel";
	case Shared::ROOM_MODE::HARBOR:
		return "harbor";
	}

	throw invalid_argument("지원하지 않는 입장 모드입니다.");
}

CWorld::CWorld(const GAME_CATALOG& GameCatalog, CPlayerStore& playerStore)
	: Catalog(GameCatalog), store(playerStore), m_Rooms(*this), m_Lobby(GameCatalog, playerStore, m_Rooms),
	m_Chat(GameCatalog.Chat, m_Lobby), m_Market(*this, m_Lobby)
{
}

CWorld::~CWorld() = default;

uint64_t CWorld::Frame() const
{
	return m_iFrame;
}

void CWorld::Advance_Frame()
{
	// 6프레임마다 서버 틱 3회, 콘텐츠 시간 2회가 경과한다. 시계가 겹쳐도 한 번만 전송한다.
	++m_iFrame;

	const bool bServerTick = m_iFrame % Shared::SERVER_FRAMES_PER_TICK == 0;
	const bool bContentTick = m_iFrame % Shared::DUEL_FRAMES_PER_TICK == 0;

	if (bContentTick)
	{
		++tick;
		m_Market.Tick();
		Retry_Rewards();
	}

	m_Rooms.Advance_Frame(tick, bServerTick, bContentTick);
}

void CWorld::Tick()
{
	// 수동 시계의 tick 1과 편집기의 기존 호출은 여전히 50ms다. 중간 프레임의 적중을 건너뛰지 않는다.
	for (uint32_t i = 0; i < Shared::DUEL_FRAMES_PER_TICK; ++i)
	{
		Advance_Frame();
	}
}

// 슬롯 생성 전에는 체험 방에서 쓰는 이동·연습·공격 입력만 받는다.
static bool Is_TrialCommand(Shared::PACKET_TYPE eType)
{
	return eType == Shared::PACKET_TYPE::C2S_WALK ||
		eType == Shared::PACKET_TYPE::C2S_PRACTICE_RESET ||
		eType == Shared::PACKET_TYPE::C2S_PRACTICE_TARGETS ||
		eType == Shared::PACKET_TYPE::C2S_SKILL_TREE ||
		eType == Shared::PACKET_TYPE::C2S_ATTACK;
}

// Handle_Inbound와 편집기의 로컬 세션 모두 같은 헤더에서 읽은 종류와 본문을 함께 전달한다.
// 이 함수는 세션이 해당 명령을 지금 실행할 수 있는지 검사한다.
void CWorld::Handle(Session& Player, const Shared::TCP_MESSAGE& Command)
{
	// 판단 1. 버전 확인 전에는 계정이나 방을 만들 수 없다. 잘못된 연결은 거절 응답 후 닫는다.
	if (const auto* pHello = get_if<Shared::C2S_HELLO>(&Command))
	{
		if (pHello->protocolVersion != Shared::PROTOCOL_VERSION)
		{
			return Player.Reject("지원하지 않는 프로토콜 버전입니다.");
		}

		Player.accepted = true;

		return Player.Send_Message(Shared::S2C_HELLO{Shared::PROTOCOL_VERSION});
	}

	if (!Player.accepted)
	{
		return Player.Reject("먼저 프로토콜 버전을 확인해 주세요.");
	}

	// 판단 2. 채팅과 거래는 각 담당자가 로그인·방·체험 조건을 검사한다. 계정이 없으면 로비로 보낸다.
	if (const auto* pChat = get_if<Shared::C2S_CHAT>(&Command))
	{
		return m_Chat.Send(Player, *pChat, tick);
	}

	if (m_Market.Handle(Player, Command))
	{
		return;
	}

	if (Player.account.empty())
	{
		return m_Lobby.Handle(Player, Command);
	}

	// 판단 3. 체험을 확정하는 생성 명령을 먼저 받는다. 매칭 중에는 귀환으로 대기를 취소할 수 있다.
	const auto eType = Player.requestType;

	if (eType == Shared::PACKET_TYPE::C2S_CREATE_CHARACTER)
	{
		return m_Lobby.Create(Player, get<Shared::C2S_CREATE_CHARACTER>(Command).name);
	}

	if (Player.trial && !Is_TrialCommand(eType))
	{
		return Player.Notice("캐릭터를 생성한 후 이용해 주세요.");
	}

	if (Queued(Player) && eType != Shared::PACKET_TYPE::C2S_RETURN_TOWN)
	{
		return Player.Notice("매칭 취소 후 이용해 주세요.");
	}

	// 판단 4. 현재 방에서 허용하는 요청을 한 건만 소비한다. 방을 이동한 뒤에는 이전 Room을 다시 참조하지 않는다.
	auto& Room = *Player.room;

	if (eType == Shared::PACKET_TYPE::C2S_WALK && (Room.phase == "town" || Room.phase == "battle"))
	{
		return Handle_Walk(Player, get<Shared::C2S_WALK>(Command));
	}

	if (eType == Shared::PACKET_TYPE::C2S_PICKUP)
	{
		return Handle_Pickup(Player, get<Shared::C2S_PICKUP>(Command));
	}

	const auto* pTree = get_if<Shared::C2S_SKILL_TREE>(&Command);

	if (pTree && (Room.phase == "town" || (Room.practice && Room.phase == "battle")) &&
		Player.actor.at("slot") == 0 && (pTree->node == "base" || pTree->node == "focus" || pTree->node == "surge"))
	{
		return Handle_SkillTree(Player, *pTree);
	}

	if (const auto* pPurchase = get_if<Shared::C2S_BUY>(&Command))
	{
		return Handle_Buy(Player, *pPurchase);
	}

	if (const auto* pRequest = get_if<Shared::C2S_ENHANCE>(&Command))
	{
		return Handle_Enhance(Player, *pRequest);
	}

	if (eType == Shared::PACKET_TYPE::C2S_USE_POTION && Room.phase == "battle" && !Room.practice && !Room.Is_Duel())
	{
		return Handle_UsePotion(Player, get<Shared::C2S_USE_POTION>(Command));
	}

	if (eType == Shared::PACKET_TYPE::C2S_REVIVE)
	{
		if (!Room.Revive(Player))
		{
			return Player.Notice("현재 상태에서는 부활할 수 없습니다.");
		}

		for (auto* pMember : Room.clients)
		{
			pMember->Send_Message(Room.Snapshot(*pMember));
		}
		return;
	}

	const auto* pEquip = get_if<Shared::C2S_EQUIP>(&Command);

	if (pEquip && Room.phase == "town" && (Valid_Item(pEquip->item) ||
		pEquip->item.starts_with("dragon:") || pEquip->item.starts_with("unequip:")))
	{
		return Handle_Equip(Player, *pEquip);
	}

	// 판단 5. 방 전환과 연습장 초기화는 이후 입력이 바라볼 방이나 표적을 바꿀 수 있다.
	if (const auto* pVenus = get_if<Shared::C2S_VENUS>(&Command))
	{
		return Handle_Venus(Player, *pVenus);
	}

	if (const auto* pChannel = get_if<Shared::C2S_CHANGE_CHANNEL>(&Command))
	{
		if (Room.phase != "town" || !Room.Contains(Player))
		{
			return Player.Notice("마을에서만 채널을 바꿀 수 있습니다.");
		}

		if (!pChannel->channel || pChannel->channel > Shared::CHANNEL_COUNT)
		{
			return Player.Notice("채널 번호를 확인하세요.");
		}

		if (pChannel->channel == Player.iChannel)
		{
			return Player.Send_Message(Room.Snapshot(Player));
		}

		if (!Player.strVenusLeader.empty())
		{
			return Player.Notice("파티에서 나간 뒤 채널을 바꾸세요.");
		}

		// 수락 전 초대는 양쪽에 취소를 알린다. 진행 중인 교환은 앞에서 CMarket이 거절한다.
		m_Market.Leave(Player);
		Player.iChannel = pChannel->channel;

		return m_Rooms.Enter({&Player}, "dock", Room.Town_Mode());
	}

	if (eType == Shared::PACKET_TYPE::C2S_RETURN_TOWN && (Room.phase != "town" || Queued(Player)))
	{
		return m_Rooms.Enter({&Player}, "dock", Room.Town_Mode());
	}

	if (eType == Shared::PACKET_TYPE::C2S_ENTER && Room.phase == "town")
	{
		if (Room.Is_VenusLobby() || Room.Is_HarborLobby())
		{
			return Player.Notice("레이드 대기 마을에서 나간 뒤 입장하세요.");
		}

		const auto& Enter = get<Shared::C2S_ENTER>(Command);

		const auto eMode = Enter.mode;
		const bool bExtended = eMode == Shared::ROOM_MODE::PARADOX_ROUTE;
		const uint8_t iGate = bExtended ? Enter.gate : Shared::Paradox_Gate(eMode);

		if (bExtended || iGate || eMode == Shared::ROOM_MODE::PARADOX_MAP)
		{
			Player.bParadoxRoute = bExtended;

			if (!iGate)
			{
				Player.ParadoxProgress = store.Load_Paradox(Player);
				return Player.Send_Message(Room.Snapshot(Player));
			}

			// 구형 요청은 개별 완료를 표시할 수 없다. 전체 관문 선택은 확장 경로에서만 받는다.
			if (!bExtended && !Shared::Can_EnterParadox(iGate, store.Load_Paradox(Player)))
			{
				return Player.Notice("앞선 메인 관문을 먼저 돌파하세요.");
			}

			if (m_Rooms.Enter_Paradox(Player, iGate))
			{
				m_Market.Leave(Player);
				Player.Send_Message(Player.room->Snapshot(Player));
			}
			return;
		}

		m_Market.Leave(Player);

		return m_Rooms.Handle_TownEntry(Player, Room_Name(eMode));
	}

	if (eType == Shared::PACKET_TYPE::C2S_PRACTICE_RESET && Room.Reset_Practice(Player))
	{
		return Player.Send_Message(Room.Snapshot(Player));
	}

	if (eType == Shared::PACKET_TYPE::C2S_PRACTICE_TARGETS &&
		Room.Set_PracticeTargets(Player, get<Shared::C2S_PRACTICE_TARGETS>(Command).enabled))
	{
		return Player.Send_Message(Room.Snapshot(Player));
	}

	// 판단 6. 스킬 칸이 유효할 때만 공격을 예약한다. 다음 방으로의 이동은 현재 방의 승리 단계에서만 받는다.
	const auto* pAttack = get_if<Shared::C2S_ATTACK>(&Command);

	if (pAttack && pAttack->skill < Player.actor.at("cooldowns").size())
	{
		return Handle_Attack(Player, *pAttack);
	}

	if (eType == Shared::PACKET_TYPE::C2S_NEXT_STAGE && Room.phase == "roomClear")
	{
		if (Room.Is_VenusBattle())
		{
			return Room.Next_VenusGate(Player);
		}

		if (Room.map == "harbor")
		{
			return Room.Next_HarborGate(Player);
		}

		Room.Start("ruins");

		return Player.Send_Message(Room.Snapshot(Player));
	}

	Player.Notice("현재 상태에서 실행할 수 없는 요청입니다.");
}

// UDP 이동 표본은 순번이 증가할 때만 받는다. 처리 중인 동작 때문에 버린 입력도 다음 프레임에 재사용하지 않는다.
// true가 돌아가면 Handle_Inbound가 순번을 확인해 준다. 실제 좌표는 다음 S2C_STATE에 담긴다.
bool CWorld::Move(const Shared::DATAGRAM_MOVE& move)
{
	auto* session = m_Lobby.Find_Token(Encode_Id(move.Token));

	const auto seq = move.iSequence;
	const int dx = move.iDirX, dy = move.iDirY;

	if (session == nullptr || session->closing || !session->room || seq <= session->seq || dx < -1 || dx > 1 || dy < -1 || dy > 1)
	{
		return false;
	}

	auto& s = *session;
	s.seq = seq;

	if (Queued(s) || s.room->Is_Bound(s) || (s.room->Is_Duel() && !s.room->Can_DuelAct(s)))
	{
		return false;
	}

	if (dx || dy)
	{
		s.destination = nullptr;
	}

	if (s.room->phase == "battle" || s.room->phase == "town")
	{
		Json& Direction = s.actor.at("move");
		// 첫 서버 이동 전에 놓은 탭만 한 번 보존한다. 게시본 tick이 같아도 이미 처리한 입력일 수 있다.
		// 이미 걷던 중의 반복 송신은 멈춘 뒤 추가 이동을 만들지 않는다.
		const bool bFirst = !Direction.is_null() && Direction.value("first", false);

		if (!dx && !dy)
		{
			if (bFirst)
			{
				Direction["once"] = true;
			}
			else
			{
				Direction = nullptr;
			}

			return true;
		}

		const bool bIdle = Direction.is_null() || m_iFrame - Direction.at("frame").get<uint64_t>() > Session::g_iMoveLifetimeFrames;
		const bool bStart = !s.room->Is_Duel() && (bIdle || bFirst);

		Direction = {{"dx", dx}, {"dy", dy}, {"frame", m_iFrame}, {"first", bStart}};
	}

	return true;
}

void CWorld::Handle_Walk(Session& Player, const Shared::C2S_WALK& Request)
{
	auto& Room = *Player.room;

	// 판단 1. 결투 동작에 묶여 있으면 도착지를 건드리지 않는다.
	if (Room.Is_Bound(Player) || (Room.Is_Duel() && !Room.Can_DuelAct(Player)))
	{
		return Player.Notice("피격 또는 공격 동작이 끝난 뒤 이동하세요.");
	}

	// 판단 2. 이동 가능한 시점의 새 클릭은 이전 목적지를 지운다. 도달 가능한 칸일 때만 새 목표를 남긴다.
	const auto& [x, y] = Request;

	Player.destination = nullptr;

	if (x < 0 || y < 0 || Player.actor.at("hp") <= 0 ||
		!Room.CanWalk(Player, static_cast<int>(x), static_cast<int>(y)))
	{
		return Player.Notice("이동할 수 없는 위치입니다.");
	}

	Player.actor["move"] = nullptr;

	if (Player.actor.at("x") != x || Player.actor.at("y") != y)
	{
		Player.destination = {{"x",x},{"y",y}};
	}

	return Player.Send_Message(Room.Snapshot(Player));
}

// 방이 소유자와 거리를 검사한 뒤 수량을 저장한다. 저장 예외는 재시도 안내로 구분한다.
void CWorld::Handle_Pickup(Session& Player, const Shared::C2S_PICKUP& Request)
{
	auto& Room = *Player.room;

	try
	{
		if (!Room.Pickup(Player, Request.dropId))
		{
			return Player.Notice("주울 수 있는 거리에 있는 내 전리품을 선택하세요.");
		}
	}
	catch (const exception& e)
	{
		cerr << "획득 저장 지연 " << e.what() << '\n';

		return Player.Notice("전리품 저장을 다시 시도해 주세요.");
	}

	return Player.Send_Message(Room.Snapshot(Player));
}

// 체험 중에는 세션에만 남긴다. 이미 만든 캐릭터는 저장이 끝난 프로필을 다시 읽어 스킬 표를 고른다.
void CWorld::Handle_SkillTree(Session& Player, const Shared::C2S_SKILL_TREE& Request)
{
	auto& Room = *Player.room;
	const auto& node = Request.node;

	if (Player.trial)
	{
		Player.profile["tree"] = node;
	}
	else
	{
		store.Set_Tree(Player.owner, node);
		Player.profile = store.Load(Player.owner);
	}

	return Player.Send_Message(Room.Snapshot(Player));
}

// 같은 주문을 재전송해도 DB가 돌려준 영수증과 커밋된 가방을 차례로 보낸다.
void CWorld::Handle_Buy(Session& Player, const Shared::C2S_BUY& Request)
{
	auto& Room = *Player.room;

	const auto id = Encode_Id(Request.requestId.Bytes);
	const auto& item = Request.item;

	if (Room.phase != "town" || !Valid_Item(item))
	{
		return Player.Send({{"op","receipt"},{"id",id},{"ok",false},{"message","마을에서 유효한 주문을 보내 주세요."}});
	}

	try
	{
		auto receipt = store.Buy(Player, id, item);

		Player.profile = store.Load(Player.owner);
		Player.Send(receipt);
		Player.Send_Message(Room.Snapshot(Player));
	}
	catch (const exception& Error)
	{
		cerr << "주문 처리 실패 " << Error.what() << '\n';
		Player.Send_Message(Shared::S2C_RECEIPT{Request.requestId, false, "주문을 확인할 수 없습니다. 가방을 확인해 주세요."});
	}
}

void CWorld::Handle_Enhance(Session& Player, const Shared::C2S_ENHANCE& Request)
{
	const auto strID = Encode_Id(Request.requestId.Bytes);

	if (Player.room->phase != "town" || !Valid_Item(Request.item))
	{
		return Player.Send_Message(Shared::S2C_RECEIPT{Request.requestId, false, "마을에서 강화할 무기를 선택하세요."});
	}

	try
	{
		const auto Answer = store.Enhance(Player, strID, Request.item);

		// 강화 실패에도 비용이 들 수 있다. 성공 여부와 관계없이 커밋된 잔액과 등급을 함께 보낸다.
		Player.profile = store.Load(Player.owner);
		Player.Send(Answer);
		Player.Send_Message(Player.room->Snapshot(Player));
	}
	catch (const exception& Error)
	{
		cerr << "강화 저장 지연 " << Error.what() << '\n';
		Player.Send_Message(Shared::S2C_RECEIPT{Request.requestId, false, "강화 처리 지연 · 같은 요청으로 다시 확인하세요."});
	}
}

// 전투 중 포션을 처음 차감한 주문만 최대 체력의 30%를 올림해 회복한다. 최대 체력까지 찼으면 차감하지 않는다.
void CWorld::Handle_UsePotion(Session& Player, const Shared::C2S_USE_POTION& Request)
{
	auto& Room = *Player.room;

	const int hp = Player.actor.at("hp"), maxHp = Player.actor.at("maxHp");

	if (hp <= 0 || hp >= maxHp)
	{
		return Player.Notice("체력이 감소한 전투 중에 사용할 수 있습니다.");
	}

	if (store.Use_Potion(Player.owner, Encode_Id(Request.requestId.Bytes)))
	{
		Player.actor["hp"] = min(maxHp, hp + (maxHp * 3 + 9) / 10);
	}

	Player.profile = store.Load(Player.owner);

	return Player.Send_Message(Room.Snapshot(Player));
}

// 장비 변경이 저장된 다음에만 다른 참가자의 다음 스냅샷에 들어갈 외형도 바꾼다.
void CWorld::Handle_Equip(Session& Player, const Shared::C2S_EQUIP& Request)
{
	auto& Room = *Player.room;
	const auto& item = Request.item;

	if (!store.Equip(Player.owner, item))
	{
		return Player.Notice(item.starts_with("unequip:") ?
			"현재 장착한 장비를 확인해 주세요." : "가방에 해당 장비가 없습니다.");
	}

	Player.profile = store.Load(Player.owner, &Player.BaseStats);
	Player.actor["weapon"] = Player.profile.at("weapon");
	Player.actor["hair"] = Player.profile.at("hair");

	return Player.Send_Message(Room.Snapshot(Player));
}

// 이 단계에서는 명령을 예약한다. 실제 대상과 피해는 방의 전투 시계가 진행할 때 결정한다.
void CWorld::Handle_Attack(Session& Player, const Shared::C2S_ATTACK& Request)
{
	auto& Room = *Player.room;

	// 판단 1. 마지막 전투 표본을 보고 보낸 유효한 공격이 서버의 승패 확정보다 늦게 도착할 수 있다.
	// 결과 단계에서는 폐기한다. 새 방으로 전달하거나 보상 안내 뒤에 잘못된 명령 알림을 붙이지 않는다.
	if (Room.phase == "duel_end" || Room.phase == "victory" || Room.phase == "defeat" || Room.phase == "roomClear" ||
		Room.Is_Bound(Player))
	{
		return;
	}

	if (Room.phase != "battle")
	{
		return Player.Notice("현재 상태에서 실행할 수 없는 요청입니다.");
	}

	// 판단 2. 결투는 다음 60Hz 프레임, 일반 전투는 다음 월드 틱에서 입력을 소비한다.
	if (Room.Is_Duel())
	{
		return Room.Queue_DuelAttack(Player, Request.skill);
	}

	const auto skill = Request.skill;

	if (Player.actor.at("input").is_null() && Player.actor.at("cooldowns").at(static_cast<size_t>(skill)) <= 1)
	{
		Player.actor["input"] = skill;
	}
}

void CWorld::Disconnect(Session& session)
{
	m_Market.Leave(session);
	m_Lobby.Disconnect(session);
	m_Rooms.Disconnect(session);
	session.account.clear();
}

bool CWorld::Queued(const Session& session) const
{
	return m_Rooms.Queued(session);
}

bool CWorld::Duel_Queued(const Session& Player) const
{
	return m_Rooms.Duel_Queued(Player);
}

size_t CWorld::QueueSize(const Session& Player) const
{
	return m_Rooms.QueueSize(Player);
}

void CWorld::Enter_PracticeStage(Session& Player, const string& strMap)
{
	if (store.Is_InMemory())
	{
		m_Rooms.Enter({&Player}, strMap);
	}
}

void CWorld::Grant_BossReward(const Session& Player, const string& strRoomID, const string& strBoss)
{
	// 승리한 방의 UUID와 캐릭터가 원장의 고유 키다. 다음 회차에는 새 방 ID로 다시 받을 수 있다.
	PENDING_REWARD Reward;
	Reward.strAccount = Player.account;
	Reward.strOwner = Player.owner;
	Reward.strRoomID = strRoomID;

	if (strBoss == "venus")
	{
		Reward.strItem = Shared::VENUS_BOX;
		Reward.strMaterial = "venus_silk";
	}
	else
	{
		Reward.strItem = store.Draw_Weapon(strBoss, Player.profile.at("job").get<int32_t>());
	}

	if (!Try_SaveReward(Reward))
	{
		Reward.iRetryTick = tick + Shared::TICKS_PER_SECOND;
		m_PendingRewards.push_back(move(Reward));
	}
}

bool CWorld::Try_SaveReward(const PENDING_REWARD& Reward)
{
	try
	{
		// DB 커밋 직후 가방을 다시 읽지 못해도 다음 시도에서 같은 원장 키로 수량 중복을 막는다.
		const string strEvent = "clear." + Reward.strRoomID;

		store.Collect(Reward.strOwner, strEvent, Reward.strItem, 0, Reward.strMaterial);

		if (auto* pPlayer = m_Lobby.Find_Character(Reward.strAccount, Reward.strOwner))
		{
			pPlayer->profile = store.Load(Reward.strOwner);

			if (pPlayer->room)
			{
				pPlayer->room->Record_ClearWeapon(*pPlayer, Reward.strRoomID, Reward.strItem);
			}

			if (Reward.strItem == Shared::VENUS_BOX)
			{
				pPlayer->Notice("베누스 에픽 무기 상자 1개 · 조각난 찬사의 비단 1개 · HP 회복 포션 " +
					to_string(Shared::VENUS_POTIONS) + "개");
			}
			else
			{
				pPlayer->Notice("레이드 클리어 무기 획득 · " + Catalog.Items.at(Reward.strItem).strName);
			}
		}

		return true;
	}
	catch (const exception& Error)
	{
		cerr << "클리어 보상 저장 지연 " << Error.what() << '\n';
		return false;
	}
}

void CWorld::Retry_Rewards()
{
	for (auto it = m_PendingRewards.begin(); it != m_PendingRewards.end();)
	{
		if (tick < it->iRetryTick)
		{
			++it;
			continue;
		}

		if (Try_SaveReward(*it))
		{
			it = m_PendingRewards.erase(it);
			continue;
		}

		it->iRetryTick = tick + Shared::TICKS_PER_SECOND;
		++it;
	}
}

NS_END
