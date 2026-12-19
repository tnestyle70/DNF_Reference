#include "GameRoom.h"
#include "DuelFrames.h"
#include "ParadoxBalance.h"
#include "World.h"
#include "PlayerStore.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <objbase.h>

#pragma comment(lib, "ole32.lib")

NS_BEGIN(Server)

static string Make_RoomUuid()
{
	GUID guid{};
	wchar_t text[39]{};

	if (FAILED(CoCreateGuid(&guid)) || StringFromGUID2(guid, text, 39) != 39)
	{
		throw runtime_error("UUID 생성 실패");
	}

	string id;

	for (size_t i = 1; i <= 36; ++i)
	{
		const char c = static_cast<char>(text[i]);

		id.push_back(c >= 'A' && c <= 'F' ? char(c - 'A' + 'a') : c);
	}

	return id;
}

// 대기시간은 캐릭터마다 독립적이다. 슬롯 개수만 서버 시작 때 만든 직업별 정의에서 가져온다.
Json Create_Player(const string& strID, int32_t iJob, const GAME_CATALOG& Catalog)
{
	const int32_t iHP = Catalog.Jobs.at(iJob).iMaxHP;
	const size_t iSkillCount = Catalog.Get_Skills(iJob, "base").size();

	return {{"id", strID}, {"name", strID}, {"slot", iJob}, {"hp", iHP}, {"maxHp", iHP},
		{"cooldowns", vector<int32_t>(iSkillCount, 0)}, {"recovery", 0},
		{"facing", 1}, {"x", 3}, {"y", 6}, {"move", nullptr}, {"input", nullptr}};
}

static void Reset_Actor(Json& actor, MapCell cell)
{
	actor["x"] = cell.x;
	actor["y"] = cell.y;
	actor["stepTicks"] = Step_Ticks(actor);
	actor["hp"] = actor.at("maxHp");
	fill(actor.at("cooldowns").begin(), actor.at("cooldowns").end(), 0);
	actor["recovery"] = 0;
	actor["facing"] = 1;
	actor["move"] = nullptr;
	actor["input"] = nullptr;
}

CGameRoom::CGameRoom(CWorld& world, const vector<Session*>& sessions, const string& nextMap,
	const string& mode, uint8_t iDifficulty) : practice(mode == "practice"), clients(sessions), m_World(world)
{
	if (!clients.empty())
	{
		strServerID = clients.front()->strServerID;
	}

	if (nextMap == "dock")
	{
		m_strTownMode = mode;
	}
	else if (mode == "venus")
	{
		m_strTownMode = "venus";
		m_iVenusGate = 1;
		m_iVenusDifficulty = iDifficulty;
	}
	else if (mode == "paradox")
	{
		m_iParadoxGate = iDifficulty;
		m_iParadoxTicks = Shared::PARADOX_TICKS;
	}
	else if (mode == "harbor" || mode == "harborParty")
	{
		// 갑판에서 출발한 레이드는 같은 갑판으로, 편집기 직행 실습은 기존 마을로 돌아간다.
		m_strTownMode = mode == "harborParty" ? "harbor" : "normal";
		m_iHarborGate = 1;
	}

	for (Session* session : clients)
	{
		m_Players.push_back(&session->actor);
	}

	Start(nextMap);

	for (Session* session : clients)
	{
		session->room = this;
	}
}

void CGameRoom::Leave(Session& session)
{
	if (Is_VenusLobby() || Is_HarborLobby())
	{
		Leave_VenusParty(session);
	}

	if (Is_Duel())
	{
		// 결투 이탈을 지원병으로 대체하면 승패가 뒤집히고 이전 배우가 남는다.
		return Leave_Duel(session);
	}

	erase_if(m_PlayerAttacks, [&](const PLAYER_ATTACK& Attack) { return Attack.Cast.pActor == &session.actor; });
	for (auto it = m_Casts.begin(); it != m_Casts.end();)
	{
		if (it->pActor == &session.actor)
		{
			it = m_Casts.erase(it);
		}
		else
		{
			++it;
		}
	}

	if (m_Boss)
	{
		m_Boss->Leave(session.account);
	}

	m_HarborHit.erase(session.account);
	m_HarborBoundUntil.erase(session.account);
	erase(clients, &session);
	// 세션이 소유한 배우는 나갈 때 즉시 분리한다. 남은 참여자의 순서와 전투 진행도는 유지한다.
	erase(m_Players, &session.actor);

	for (auto it = m_Drops.begin(); it != m_Drops.end();)
	{
		if (it->at("owner") == session.owner)
		{
			it = m_Drops.erase(it);
		}
		else
		{
			++it;
		}
	}

	session.room = nullptr;
}

void CGameRoom::Join_Town(Session& session)
{
	if (map != "dock" || session.iChannel != iChannel || session.strServerID != strServerID)
	{
		throw logic_error("마을의 서버와 채널이 일치해야 합니다.");
	}

	clients.push_back(&session);
	m_Players.push_back(&session.actor);
	session.room = this;

	if (Is_HarborLobby())
	{
		// 중간 이탈 뒤에도 먼저 들어온 사람과 같은 위치에 겹치지 않게 빈 자리부터 쓴다.
		MapCell Spawn{9, 8};
		for (const int x : {9, 7, 11, 5, 13, 3, 15, 1, 17})
		{
			if (none_of(clients.begin(), clients.end(), [&](const Session* pOther)
				{
					return pOther != &session && Cell_Of(pOther->actor) == MapCell{x, 8};
				}))
			{
				Spawn.x = x;
				break;
			}
		}
		Reset_Actor(session.actor, Spawn);
		return;
	}

	const int columns[] = {13, 11, 15, 12};
	const int index = session.account.size() == 2 ? session.account.back() - '1' : -1;
	const MapCell cell{index >= 0 && index < 4 ? columns[index] : 13, 8};

	Reset_Actor(session.actor, m_Navigation.Next({3, 6}, cell) ? cell : MapCell{3, 6});
}

void CGameRoom::Abort()
{
	if (Is_Duel())
	{
		return Finish_Duel({}, false);
	}

	m_bAborted = true;
	phase = "defeat";

	// 승리 저장이 실패하면 확정되지 않은 보상을 회수할 수 없게 한다. 기존 가방과 진도는 그대로 남는다.
	if (m_iParadoxGate)
	{
		m_Drops.clear();
	}

	if (m_Boss)
	{
		m_Boss->Clear();
	}
}

bool CGameRoom::Revive(Session& Player)
{
	if (!Contains(Player) || m_bAborted || Is_Duel() || Is_VenusLobby() || Is_HarborLobby() || practice || Player.trial ||
		(phase != "battle" && phase != "defeat") || (m_iParadoxGate && !m_iParadoxTicks) ||
		Player.actor.at("hp") > 0 || Player.actor.at("maxHp") <= 0 ||
		none_of(m_Enemies.begin(), m_Enemies.end(), [](const Json& Enemy) { return Enemy.at("hp") > 0; }))
	{
		return false;
	}

	// 다음 전투 틱 전에 부활해도 사망 직전 각성의 지연 타격이 이어지지 않게 한다.
	// 감금 표적을 해제하기 전에 그 주소를 가진 시전부터 정리한다.
	erase_if(m_Casts, [&](const ACTIVE_CAST& Cast) { return Cast.pActor == &Player.actor; });
	erase_if(m_PlayerAttacks, [&](const PLAYER_ATTACK& Attack) { return Attack.Cast.pActor == &Player.actor; });
	if (m_Boss)
	{
		m_Boss->Leave(Player.account);
	}

	m_HarborBoundUntil.erase(Player.account);
	if (phase == "defeat")
	{
		// 전멸 동안 월드 시간은 흐른다. 지난 전조를 되살리거나 관문의 경과 시간과 체력을 초기화하지 않는다.
		m_ParadoxCues.clear();
		m_ParadoxHit.clear();
		m_strParadoxAction = "idle";
		m_HarborCues.clear();
		m_strHarborAction = "idle";
		m_HarborBoundUntil.clear();
		m_HarborHit.clear();
		phase = "battle";
	}

	Player.destination = nullptr;
	Player.actor["move"] = nullptr;
	Player.actor["input"] = nullptr;
	Player.actor["recovery"] = 0;
	Player.actor["hp"] = Player.actor.at("maxHp");
	return true;
}

string CGameRoom::Town_Mode() const
{
	return m_strTownMode;
}

bool CGameRoom::Is_HarborLobby() const
{
	return map == "dock" && m_strTownMode == "harbor";
}

bool CGameRoom::Is_VenusLobby() const
{
	return map == "dock" && m_strTownMode == "venus";
}

bool CGameRoom::Is_VenusBattle() const
{
	return m_iVenusGate != 0;
}

bool CGameRoom::Is_Duel() const
{
	return m_Duel.has_value();
}

bool CGameRoom::Is_PracticePatternPlaying() const
{
	return m_iPracticePatternTicks > 0;
}

bool CGameRoom::Contains(const Session& session) const
{
	return find(clients.begin(), clients.end(), &session) != clients.end();
}

bool CGameRoom::CanWalk(const Session& session, int x, int y)
{
	return m_Navigation.Next(Cell_Of(session.actor), {x, y}).has_value();
}

bool CGameRoom::Pickup(Session& session, const string& id)
{
	if (!Contains(session) || (m_iParadoxGate && phase != "victory"))
	{
		return false;
	}

	for (auto it = m_Drops.begin(); it != m_Drops.end(); ++it)
	{
		if (it->at("id") != id || it->at("owner") != session.owner)
		{
			continue;
		}

		const bool ended = phase == "roomClear" || phase == "victory" || phase == "defeat";

		if (!ended && (phase != "battle" || session.actor.at("hp") <= 0 || Distance(Cell_Of(session.actor), Cell_Of(*it)) > 3))
		{
			return false;
		}

		// DB 예외 시 바닥에 드롭을 남겨 같은 ID로 요청할 수 있게 한다.
		m_World.store.Collect(session.owner, id, it->at("item"), it->at("gold"));
		session.profile = m_World.store.Load(session.owner);
		m_Drops.erase(it);

		return true;
	}

	return false;
}

bool CGameRoom::Reset_Practice(Session& session)
{
	if (!practice || phase != "battle" || !Contains(session))
	{
		return false;
	}

	Json& actor = session.actor;

	fill(actor.at("cooldowns").begin(), actor.at("cooldowns").end(), 0);
	actor["recovery"] = 0;
	actor["input"] = nullptr;
	m_Casts.clear();
	m_PlayerAttacks.clear();

	return true;
}

bool CGameRoom::Set_PracticeTargets(Session& session, bool enabled)
{
	if (!practice || phase != "battle" || !Contains(session))
	{
		return false;
	}

	session.actor["input"] = nullptr;
	m_Casts.clear();
	m_PlayerAttacks.clear();
	m_Hits.clear();
	m_HitChains.clear();
	m_Enemies.clear();

	if (enabled)
	{
		m_Enemies = m_PracticeTargets;
	}

	return true;
}

const vector<Shared::STATE_SKILL>& CGameRoom::Get_Skills(const Session& Player) const
{
	const size_t iJob = Player.actor.at("slot").get<size_t>();
	const auto& strTree = Player.profile.at("tree").get_ref<const string&>();

	return m_World.Catalog.Get_Skills(iJob, strTree);
}

uint32_t CGameRoom::Get_Cooldown(uint8_t iJob, size_t iSlot, const Shared::STATE_SKILL& Skill) const
{
	// 전직 체험과 수련장에서는 웨펀마스터·검귀의 S만 공통 후딜로 이어 친다.
	// 직업과 기술 슬롯으로 구분하므로 단축키나 아이콘을 바꿔도 판정은 같다.
	constexpr size_t g_iSwordSlot = 7;

	if (practice && (iJob == 1 || iJob == 2) && iSlot == g_iSwordSlot)
	{
		return 0;
	}

	return Skill.cooldown;
}

int32_t CGameRoom::Scale_Paradox(int32_t iBase, int32_t iRate, int32_t iFloorPercent) const
{
	const auto iPage = Shared::Paradox_Page(m_iParadoxGate);

	if (!iPage)
	{
		return iBase;
	}

	// 1구역의 원래 값에 매 구역 같은 증가분을 더한다. 층 보정까지 적용한 뒤 한 번만 올림한다.
	const int64_t iPagePercent = 100 + int64_t(iPage - 1) * iRate;
	const int64_t iProduct = int64_t(iBase) * iFloorPercent * iPagePercent;

	return static_cast<int32_t>(clamp<int64_t>((iProduct + 9999) / 10000, 0, INT32_MAX));
}

void CGameRoom::Spawn_Drops(const Json& enemy)
{
	// 베누스는 최종 관문에서 별도 지급한다. 항구는 마지막 보스만 일반 전리품을 남긴다.
	if (Is_VenusBattle() || m_iHarborGate == 1)
	{
		return;
	}

	if (!m_Defeated.insert(enemy.at("id").get<string>()).second)
	{
		return;
	}

	const auto& monster = m_World.Catalog.Monsters.at(enemy.at("kind").get<string>());

	const auto iGold = Scale_Paradox(monster.iGold, PARADOX_GOLD_PER_PAGE);

	for (const Session* session : clients)
	{
		m_Drops.push_back({{"id", Make_RoomUuid()}, {"owner", session->owner}, {"item", monster.strDropID},
			{"qty", 1}, {"gold", iGold}, {"x", enemy.at("x")}, {"y", enemy.at("y")}});
	}
}

void CGameRoom::Start(const string& nextMap)
{
	m_Id = Make_RoomUuid();
	m_bAborted = false;
	map = nextMap;
	m_strRewardBoss = map == "vault" ? "michaela" : "";
	m_ClearWeapons.clear();
	phase = map == "dock" ? "town" : "loading";
	m_Age = 0;
	m_iPracticePatternTicks = -1;
	m_iPracticeVenusPhase = 0;
	m_strPracticeVenusID.clear();
	m_Drops.clear();
	m_Defeated.clear();
	m_Casts.clear();
	m_PlayerAttacks.clear();
	m_Hits.clear();
	m_HitChains.clear();
	m_Enemies.clear();
	m_PracticeTargets.clear();
	m_Boss.reset();
	m_Duel.reset();

	if (map == "arena")
	{
		// 결투에는 몬스터 배치와 전리품이 없다. PvE 맵의 스폰 표를 조회하기 전에 구분한다.
		return Start_Duel();
	}

	const auto iFloor = Shared::Paradox_Floor(m_iParadoxGate);

	m_bVanitas = iFloor == 1 && !m_World.Catalog.Vanitas.empty();
	m_ParadoxCues.clear();
	m_ParadoxHit.clear();
	m_strParadoxAction = "idle";
	m_iNantiaStart = 0;
	m_HarborCues.clear();
	m_strHarborAction = "idle";
	m_HarborBoundUntil.clear();
	m_HarborHit.clear();

	// 수련장·베누스·미궁·항구는 배경에 없는 원본 맵의 벽이 이동과 시야를 막지 않도록 한다.
	if (Is_HarborLobby())
	{
		// 갑판의 위쪽 여섯 줄은 배경이다. 화면과 같은 아래 여섯 줄에서만 이동을 확정한다.
		vector<string> Rows(Shared::g_iMapHeight, string(Shared::g_iMapWidth, '.'));
		fill_n(Rows.begin(), 6, string(Shared::g_iMapWidth, '#'));
		m_Navigation.Load(Rows);
	}
	else if (practice || iFloor || Is_VenusBattle() || m_iHarborGate)
	{
		m_Navigation.Load(vector<string>(Shared::g_iMapHeight, string(Shared::g_iMapWidth, '.')));
	}
	else
	{
		m_Navigation.Load(m_World.Catalog.RowsByMap.at(nextMap));
	}

	const auto PracticeSpawns = practice ? Practice_Spawns() : vector<MONSTER_SPAWN>{};
	const vector<MONSTER_SPAWN> SingleBoss{{"warden", m_iHarborGate ? 16 : 15, 6}};
	const auto& spawns = iFloor || m_iHarborGate ? SingleBoss : practice ? PracticeSpawns : m_World.Catalog.SpawnsByMap.at(nextMap);

	for (const auto& spawn : spawns)
	{
		const auto& kind = spawn.strKind;

		int hp = practice ? 1000 : m_World.Catalog.Monsters.at(kind).iMaxHP;

		if (iFloor)
		{
			static_assert(size(PARADOX_FLOOR_HP) == Shared::PARADOX_FLOOR_COUNT);
			hp = Scale_Paradox(hp, PARADOX_HP_PER_PAGE, PARADOX_FLOOR_HP[iFloor - 1]);
		}
		else if (m_iHarborGate)
		{
			hp = static_cast<int>(min<int64_t>(INT32_MAX, int64_t(hp) * (2 + m_iHarborGate) / 2));
		}

		m_Enemies.push_back({{"kind", kind}, {"x", spawn.iX}, {"y", spawn.iY}, {"hp", hp},
			{"maxHp", hp}, {"id", "e" + to_string(m_Enemies.size() + 1)}, {"nextHit", 0}});

		if (iFloor)
		{
			static_assert(size(PARADOX_FLOOR_BOSS) == Shared::PARADOX_FLOOR_COUNT);
			m_Enemies.back()["name"] = PARADOX_FLOOR_BOSS[iFloor - 1];
			m_Enemies.back()["facing"] = -1;
		}
		else if (m_iHarborGate)
		{
			auto& Boss = m_Enemies.back();
			Boss["id"] = m_iHarborGate == 1 ? "rubra" : "selgeiper";
			Boss["name"] = m_iHarborGate == 1 ? "왜곡된 욕신, 루브라" : "비정의 셀게이퍼";
			Boss["facing"] = -1;
		}
		else if (kind == "warden")
		{
			m_Boss.emplace();
		}
	}

	if (practice)
	{
		m_PracticeTargets = m_Enemies;
	}

	if (Is_VenusBattle())
	{
		Ready_VenusGate();
	}

	const int rows[] = {6, 4, 8, 5};

	for (size_t i = 0; i < m_Players.size(); ++i)
	{
		const MapCell cell{3, rows[i % 4]};

		Reset_Actor(*m_Players[i], m_Navigation.Next({3, 6}, cell) ? cell : MapCell{3, 6});
	}
}

vector<MONSTER_SPAWN> CGameRoom::Practice_Spawns() const
{
	const MapCell origin{3, 6};
	vector<MapCell> cells;

	for (int y = 0; y < m_Navigation.Height(); ++y)
	{
		for (int x = 0; x < m_Navigation.Width(); ++x)
		{
			MapCell cell{x, y};

			if (cell != origin && m_Navigation.Walkable(cell))
			{
				cells.push_back(cell);
			}
		}
	}

	vector<MONSTER_SPAWN> spawns;
	const MapCell preferred[] = {{5, 6}, {6, 4}, {6, 8}};

	for (MapCell desired : preferred)
	{
		// 같은 거리에서는 이전 후보 순서를 유지해야 바뀐 맵에서도 연습 표적을 같은 칸에 둔다.
		for (size_t i = 1; i < cells.size(); ++i)
		{
			const MapCell cell = cells[i];
			size_t position = i;

			while (position > 0 && Distance(cell, desired) < Distance(cells[position - 1], desired))
			{
				cells[position] = cells[position - 1];
				--position;
			}

			cells[position] = cell;
		}

		auto best = cells.begin();

		while (best != cells.end() && !m_Navigation.Visible(origin, *best))
		{
			++best;
		}

		if (best == cells.end())
		{
			best = cells.begin();

			while (best != cells.end() && !m_Navigation.Next(origin, *best))
			{
				++best;
			}
		}

		if (best == cells.end())
		{
			break;
		}

		spawns.push_back({spawns.size() == 1 ? "wisp" : "crab", best->x, best->y});
		cells.erase(best);
	}

	return spawns;
}

void CGameRoom::Start_Duel()
{
	auto& Round = m_Duel.emplace();

	if (clients.size() != Round.Actions.size())
	{
		throw logic_error("결투장은 두 명이 함께 입장해야 합니다.");
	}

	m_Navigation.Load(vector<string>(12, string(24, '.')));
	Round.State.remaining = 3 * Shared::DUEL_FPS;

	for (size_t i = 0; i < clients.size(); ++i)
	{
		// 저장된 장비와 직업 체력은 그대로 두고 이번 방의 배우만 같은 최대 체력으로 맞춘다.
		auto& Player = *clients[i];
		Player.actor["maxHp"] = 1000;
		Reset_Actor(Player.actor, {i == 0 ? 9 : 14, 6});
		Player.actor["facing"] = i == 0 ? 1 : -1;
		Round.State.fighters.emplace_back().id = Player.account;
		Round.Actions[i].CooldownFrames.resize(Get_Skills(Player).size());
	}
}

NS_END
