#include "MichaelaBrain.h"
#include "GameRoom.h"
#include "VenusGems.h"
#include "VenusAreas.h"
#include "World.h"

NS_BEGIN(Server)

void CMichaelaBrain::Update_Action(CGameRoom& room, Json& boss, Json* target)
{
	// 관문 도입부와 기믹 도중에는 추적·평타가 지정 경로와 안전 지대를 덮지 않는다.
	if (room.Is_VenusBattle() && (!m_Occurrences.empty() || !m_Prisons.empty() ||
		(room.m_iVenusGate == 3 && room.m_Age < 100)))
	{
		m_Action = "idle";
		return;
	}

	if (boss.at("hp") <= 0 || !target)
	{
		m_Action = "idle";
		return;
	}

	const MapCell from = Cell_Of(boss), to = Cell_Of(*target);

	if (Distance(from, to) > 1 || !room.m_Navigation.Visible(from, to))
	{
		m_Action = "chase";

		if (room.m_Age % Step_Ticks(boss) == 0)
		{
			room.Chase(boss, *target);
		}

		return;
	}

	if (room.m_Age >= boss.at("nextHit").get<int64_t>())
	{
		const int damage = room.m_World.Catalog.Monsters.at("warden").iDamage;

		room.Hit_Player(*target, damage, Shared::STAT::PHYSICAL_DEFENSE);
		boss["nextHit"] = room.m_Age + 30;
		m_Action = "strike";

		return;
	}

	m_Action = "recover";
}

void CMichaelaBrain::Update_Sequence(CGameRoom& room)
{
	Json* pBoss = nullptr;

	for (Json& enemy : room.m_Enemies)
	{
		if (enemy.at("kind") == "warden" && enemy.at("hp") > 0)
		{
			pBoss = &enemy;
			break;
		}
	}

	if (!pBoss)
	{
		Update_Prisons(room, true);
		Clear();
		return;
	}

	const int64_t tick = room.m_World.tick;

	if (tick == m_LastSequenceTick)
	{
		return;
	}

	m_LastSequenceTick = tick;
	Update_Prisons(room, false);

	for (auto it = m_Occurrences.begin(); it != m_Occurrences.end();)
	{
		if (tick >= it->end || (it->pDefinition->strFormation == "prison" && tick > it->hit &&
			none_of(m_Prisons.begin(), m_Prisons.end(), [](const auto& Pair) { return !Pair.second.iShatter; })))
		{
			it = m_Occurrences.erase(it);
		}
		else
		{
			++it;
		}
	}

	// 같은 틱의 모든 전조 중심을 먼저 확정해야 앞선 패턴의 피해가 다음 패턴의 표적을 바꾸지 않는다.
	const auto& Catalog = room.m_World.Catalog;
	const auto& Sequence = Catalog.Boss;
	const int64_t iMaxHP = max<int64_t>(1, pBoss->at("maxHp").get<int64_t>());
	const int64_t iHP = clamp<int64_t>(pBoss->at("hp").get<int64_t>(), 1, iMaxHP);
	// 외형 선택은 CSpriteAsset::Venus_PhaseIndex와 같은 정수 경계다. 이미 시작한 발생은 다시 고르지 않는다.
	const int32_t iPhase = room.m_iVenusGate == 3 ? 1 + int32_t((iMaxHP - iHP) * 4 / iMaxHP) : 1;
	const auto Branch = Catalog.VenusPatterns.find({room.m_iVenusGate, iPhase});
	const auto& Patterns = Branch == Catalog.VenusPatterns.end() ? Sequence.Patterns : Branch->second;

	// 앞 외형의 구속·타격을 끝까지 처리한 뒤 다음 외형의 0틱을 연다. 일반 vault의 시계는 그대로다.
	const bool bVenus = Branch != Catalog.VenusPatterns.end();
	if (bVenus && m_iPhase != iPhase && m_Occurrences.empty())
	{
		m_iPhase = iPhase;
		// 루디스는 로딩 중에 이미 시간표의 입장 구간을 지났다. 첫 전조까지 같은 구간을 두 번 기다리지 않는다.
		m_iPhaseStart = room.m_iVenusGate == 2 ? 0 : room.m_Age;
	}

	const int64_t iElapsed = bVenus ? room.m_Age - m_iPhaseStart : room.m_Age;
	for (const BOSS_PATTERN& Pattern : Patterns)
	{
		const int32_t iPeriod = Pattern.iPeriodTicks ? Pattern.iPeriodTicks : Sequence.iPeriodTicks;
		if (bVenus && (m_iPhase != iPhase || (!room.m_strPracticeVenusID.empty() &&
			room.m_strPracticeVenusID != Pattern.strID)))
		{
			continue;
		}

		if ((room.m_iPracticeVenusPhase ? iElapsed : iElapsed % iPeriod) == Pattern.iStartTick)
		{
			Start_Pattern(room, Pattern);
		}
	}

	for (Occurrence& Active : m_Occurrences)
	{
		if (bVenus)
		{
			if (Active.pDefinition->strFormation == "constellation")
			{
				Update_Constellation(room, Active);
			}
			Update_Formation(room, *pBoss, Active);
		}

		// 매 틱 이동이 끝난 뒤 검사해야 처음에는 바깥에 있다가 뒤늦게 들어온 사람도 맞는다.
		// 타격 그림이 더 오래 남더라도 로직의 종료 틱부터는 피해를 입히지 않는다.
		if (Active.hit <= tick && tick < Active.logicEnd)
		{
			Apply_Impact(room, Active);
		}
	}
}

// 한 발생 안에서도 보석과 연속 타격은 원마다 다른 시각에 닿는다. 그림과 판정은 같은 Area를 읽는다.
void CMichaelaBrain::Write_Snapshot(int64_t iTick, Shared::S2C_STATE& OutState) const
{
	OutState.bossAction = m_Action;

	for (const Occurrence& Active : m_Occurrences)
	{
		const auto& Definition = *Active.pDefinition;
		const auto& Form = Definition.strFormation;
		if (Form == "prison" && iTick >= Active.hit && !Prison_Target(OutState.me))
		{
			continue;
		}

		for (size_t i = 0; i < Active.Areas.size(); ++i)
		{
			const auto& Area = Active.Areas[i];
			const bool bStar = Form == "constellation";
			const bool bLine = bStar && Area.iStarIndex >= Shared::VENUS_STAR_LINE_INDEX;
			const int64_t iHit = Active.hit + Area.iDelay;
			const int32_t iVisible = bStar ? Shared::VENUS_STAR_TAIL : max(8, Area.iDuration);
			const int64_t iEnd = !bLine && Area.iDuration ? min(Active.end, iHit + iVisible) : Active.end;
			if (iTick >= iEnd)
			{
				continue;
			}

			const bool bTelegraph = iTick < iHit;
			const double dRadius = bLine ? Definition.dRadius * Shared::VENUS_STAR_LINE_RADIUS_SCALE :
				Form == "threads" ? 1. :
				Form == "spotlight" || Form == "corridor" || (Form == "mirror" && !i) ? 2. : Definition.dRadius;

			// 띠와 입구, 안전 링은 일반 원형 빨간 경고와 겹치지 않게 전용 cue만 보낸다.
			if (bTelegraph && !bStar && Form != "mirror" && Form != "spotlight" && Form != "threads" &&
				Form != "corridor" && Form != "prison")
			{
				auto& Warning = OutState.warnings.emplace_back();
				Warning.x = Area.Center.x;
				Warning.y = Area.Center.y;
				Warning.radius = dRadius;
				Warning.left = static_cast<int32_t>(iHit - iTick);
				Warning.total = static_cast<int32_t>(iHit - Active.start);
			}

			auto& Cue = OutState.bossCues.emplace_back();
			Cue.x = bLine ? static_cast<int32_t>(round(Shared::Venus_StarLineX(double(iTick - Active.start)))) : Area.Center.x;
			Cue.y = Area.Center.y;
			Cue.radius = dRadius;
			Cue.patternId = Definition.strID;
			Cue.sequenceId = Definition.strSequenceID.empty() ? "michaela." + Definition.strID : Definition.strSequenceID;
			Cue.occurrenceId = Active.id;
			Cue.circleIndex = bStar ? Area.iStarIndex : static_cast<uint32_t>(i);
			Cue.stage = bTelegraph ? "telegraph" : "impact";
			Cue.effectId = bTelegraph ? Definition.strTelegraphEffectID : Definition.strImpactEffectID;
			Cue.startTick = Active.start;
			Cue.hitTick = iHit;
			Cue.endTick = iEnd;
		}

		// 실패한 사람의 ID·발 위치는 판정 시작 때 한 번 고정한다. 안전자에게는 구속이 생기지 않는다.
		for (const auto& [ID, Cell] : Active.Bound)
		{
			auto& Cue = OutState.bossCues.emplace_back();
			Cue.x = Cell.x;
			Cue.y = Cell.y;
			Cue.patternId = Definition.strID;
			Cue.sequenceId = Definition.strSequenceID;
			Cue.occurrenceId = ID;
			Cue.stage = "impact";
			Cue.effectId = "venus.bind";
			Cue.startTick = Active.hit;
			Cue.hitTick = Active.logicEnd - 14;
			Cue.endTick = Active.logicEnd;
		}
	}

	const auto It = m_Prisons.find(OutState.me);
	if (It != m_Prisons.end() && It->second.iShatter && iTick < It->second.iShatter + 18)
	{
		const auto& Prison = It->second;
		auto& Cue = OutState.bossCues.emplace_back();
		Cue.x = static_cast<int32_t>(round(Prison.dReturnX));
		Cue.y = static_cast<int32_t>(round(Prison.dReturnY));
		Cue.patternId = Prison.pDefinition->strID;
		Cue.sequenceId = Prison.pDefinition->strSequenceID;
		Cue.occurrenceId = OutState.me;
		Cue.stage = "impact";
		Cue.effectId = "venus.shatter";
		Cue.startTick = Cue.hitTick = Prison.iShatter;
		Cue.endTick = Prison.iShatter + 18;
	}
}

void CMichaelaBrain::Clear(bool bResetPhase)
{
	m_Action = "idle";
	m_Occurrences.clear();
	m_Prisons.clear();
	if (bResetPhase)
	{
		m_iPhase = 0;
	}
}

void CMichaelaBrain::Start_Pattern(CGameRoom& room, const BOSS_PATTERN& Pattern)
{
	// 방 나이로 예약을 찾더라도 패킷에는 월드 틱을 쓴다. 새 외형이 열려도 이미 고정한 전조는 움직이지 않는다.
	Occurrence Active{};
	Active.pDefinition = &Pattern;
	Active.id = room.m_Id + "/" + to_string(room.m_Age) + "/" + Pattern.strID;
	Active.start = room.m_World.tick;
	Active.hit = Active.start + Pattern.iWindupTicks;
	Active.logicEnd = Active.hit + Pattern.iLogicDurationTicks;
	const int32_t iPeriod = Pattern.iPeriodTicks ? Pattern.iPeriodTicks : room.m_World.Catalog.Boss.iPeriodTicks;
	Active.end = max(Active.hit + min(8, iPeriod), Active.logicEnd);

	const auto& Form = Pattern.strFormation;
	if (Form == "constellation")
	{
		// 정적 녹화의 다섯 점 대신 같은 틱의 이동이 끝나면 실제 발밑을 기록한다.
		m_Occurrences.push_back(move(Active));
		return;
	}

	const auto Add = [&](MapCell Cell, int32_t iDelay = 0, int32_t iDuration = 0)
	{
		if (room.m_Navigation.Walkable(Cell))
		{
			// 짧게 편집한 경우에도 마지막 원이 판정 종료 뒤에 발동하지 않는다.
			Active.Areas.push_back({Cell, min(iDelay, Pattern.iLogicDurationTicks - 1), iDuration});
		}
	};

	if (const auto Areas = Shared::Venus_Areas(Form); !Areas.empty())
	{
		for (const auto& Area : Areas)
		{
			Add({Area.x, Area.y}, Area.delay, Area.duration);
		}
	}
	else
	{
		for (const Json* pActor : room.m_Players)
		{
			if (pActor->at("hp") > 0)
			{
				Add(Cell_Of(*pActor), 0, Form == "hearts" ? 8 : 0);
				if (Pattern.eTarget == PATTERN_TARGET::FIRST_LIVING)
				{
					break;
				}
			}
		}

		if (Form == "hearts")
		{
			const size_t iCount = Active.Areas.size();
			for (size_t i = 0; i < iCount; ++i)
			{
				const auto Cell = Active.Areas[i].Center;
				Add({Cell.x - 3, Cell.y}, 12, 8);
				Add({Cell.x + 3, Cell.y}, 12, 8);
			}
		}
		else if (room.m_iVenusGate == 3 && Pattern.strID == "tide" && Pattern.eTarget == PATTERN_TARGET::ALL_LIVING)
		{
			// 관문 전용 표가 없는 구형 게시본은 생존자 발밑과 겹치지 않는 보석만 추가한다.
			for (const auto& Cell : VenusGems)
			{
				if (none_of(Active.Areas.begin(), Active.Areas.end(), [Cell](const auto& Area) { return Area.Center == Cell; }))
				{
					Add(Cell);
				}
			}
		}
	}

	if (!Active.Areas.empty())
	{
		m_Occurrences.push_back(move(Active));
	}
}

void CMichaelaBrain::Update_Constellation(CGameRoom& room, Occurrence& Active)
{
	const int64_t iElapsed = room.m_World.tick - Active.start;
	if (iElapsed == Shared::VENUS_STAR_LINE_READY)
	{
		// 세로줄은 전장 왼쪽에 먼저 나타나고, 오른쪽 끝에 닿은 뒤에는 잔광만 남긴다.
		uint32_t iIndex = Shared::VENUS_STAR_LINE_INDEX;
		const int32_t iDelay = Shared::VENUS_STAR_LINE_HIT - Active.pDefinition->iWindupTicks;
		for (int32_t iY : Shared::VENUS_STAR_LINE_Y)
		{
			Active.Areas.push_back({{0, iY}, iDelay, Shared::VENUS_STAR_LINE_END - Shared::VENUS_STAR_LINE_HIT + 1, iIndex++});
		}
		return;
	}

	if (iElapsed >= Shared::VENUS_STAR_LINE_READY || iElapsed % Shared::VENUS_STAR_STEP != 0 ||
		Active.hit + iElapsed >= Active.logicEnd)
	{
		return;
	}

	// 격자마다 도착한 플레이어의 좌표를 복사한다. 예고 도중 이동하거나 이탈해도 이미 찍힌 원은 움직이지 않는다.
	// 4인 파티에서 최대 16점을 기록하지만, 20틱 잔광이 끝난 점은 다음 전송에서 제외한다.
	for (const auto* pPlayer : room.clients)
	{
		if (pPlayer->actor.at("hp") > 0)
		{
			const auto iIndex = static_cast<uint32_t>(Active.Areas.size());
			Active.Areas.push_back({Cell_Of(pPlayer->actor), static_cast<int32_t>(iElapsed), 4, iIndex});
			if (Active.pDefinition->eTarget == PATTERN_TARGET::FIRST_LIVING)
			{
				break;
			}
		}
	}
}

void CMichaelaBrain::Update_Formation(CGameRoom& room, Json& Boss, const Occurrence& Active)
{
	const auto& Form = Active.pDefinition->strFormation;
	const int64_t iElapsed = room.m_World.tick - Active.hit;
	m_Action = iElapsed < 0 ? "idle" : "strike";

	if (Form == "threads")
	{
		// 첫 가로띠는 왼쪽에서 오른쪽으로, 다음 띠는 반대로 가른다.
		const bool bBack = iElapsed >= 16;
		const double dStep = clamp(double(iElapsed - (bBack ? 16 : 0)) / 15., 0., 1.);
		Boss["x"] = bBack ? 21. - dStep * 19. : 2. + dStep * 19.;
		Boss["y"] = bBack ? 8 : 3;
		Boss["facing"] = bBack ? -1 : 1;
		Boss["stepTicks"] = 1;
	}
	else if (Form == "spotlight" || Form == "corridor" || Form == "vortex" || Form == "stomp")
	{
		Boss["x"] = 12;
		Boss["y"] = Form == "spotlight" ? 4 : 6;
		Boss["stepTicks"] = 1;
	}

	if (Form == "vortex" && iElapsed < 0)
	{
		for (auto* pActor : room.m_Players)
		{
			if (pActor->at("hp") > 0 && !Is_Bound(pActor->at("id").get_ref<const string&>()))
			{
				room.m_Navigation.Move(*pActor, 12. - pActor->at("x").get<double>(),
					6. - pActor->at("y").get<double>(), .14);
				(*pActor)["stepTicks"] = 1;
			}
		}
	}
}

static void Clear_Input(Session& Player)
{
	Player.destination = nullptr;
	Player.actor["move"] = nullptr;
	Player.actor["input"] = nullptr;
}

void CMichaelaBrain::Apply_Impact(CGameRoom& room, Occurrence& Active)
{
	const auto& Definition = *Active.pDefinition;
	const auto& Form = Definition.strFormation;
	const int64_t iNow = room.m_World.tick;

	for (auto* pPlayer : room.clients)
	{
		auto& Actor = pPlayer->actor;
		const auto& ID = pPlayer->account;
		if (Actor.at("hp") <= 0 || Active.HitActorIDs.contains(ID) || Prison_Target(ID))
		{
			continue;
		}

		const MapCell Position = Cell_Of(Actor);
		// 안전 링 경계는 이동 중의 실제 발 위치로 검사한다. 인접 칸으로 반올림해 면제하지 않는다.
		const auto DistanceTo = [&](MapCell Center)
		{
			return hypot(Actor.at("x").get<double>() - Center.x, Actor.at("y").get<double>() - Center.y);
		};

		if (Form == "prison")
		{
			if (iNow == Active.hit)
			{
				Enter_Prison(room, Active, Actor);
			}
			continue;
		}

		if (Form == "spotlight")
		{
			// 판정 틱에 두 번째 링 안에 있었다면 이후 어디로 움직여도 이번 구속과 피해를 면한다.
			if (iNow == Active.hit && DistanceTo(Active.Areas.at(1).Center) > 2. + 1e-10)
			{
				Active.Bound.emplace(ID, Position);
				Clear_Input(*pPlayer);
			}

			if (iNow == Active.logicEnd - 14 && Active.Bound.contains(ID))
			{
				Active.HitActorIDs.insert(ID);
				room.Hit_Player(Actor, Definition.iDamage, Shared::STAT::MAGIC_DEFENSE);
			}
			continue;
		}

		for (size_t i = 0; i < Active.Areas.size(); ++i)
		{
			const auto& Area = Active.Areas[i];
			const int64_t iElapsed = iNow - Active.hit - Area.iDelay;
			if (iElapsed < 0 || (Area.iDuration && iElapsed >= Area.iDuration))
			{
				continue;
			}

			bool bHit = Distance(Position, Area.Center) <= Definition.dRadius;
			if (Form == "constellation")
			{
				// 한 발생에서 앞선 별과 뒤의 이동 열이 겹쳐도 같은 사람에게는 한 번만 피해를 준다.
				if (Area.iStarIndex >= Shared::VENUS_STAR_LINE_INDEX)
				{
					const double dX = Shared::Venus_StarLineX(double(iNow - Active.start));
					bHit = hypot(Actor.at("x").get<double>() - dX, Actor.at("y").get<double>() - Area.Center.y)
						<= Definition.dRadius * Shared::VENUS_STAR_LINE_RADIUS_SCALE;
				}
				else
				{
					bHit = DistanceTo(Area.Center) <= Definition.dRadius;
				}
			}
			else if (Form == "threads" || Form == "corridor")
			{
				bHit = abs(Position.y - Area.Center.y) <= (Form == "threads" ? 1 : 2);
			}
			else if (Form == "mirror")
			{
				// 첫 문은 대피 위치다. 붉은 범위 없이 반대쪽 기둥에서만 빛이 터진다.
				bHit = i == 1 && DistanceTo(Area.Center) <= Definition.dRadius &&
					DistanceTo(Active.Areas.front().Center) > 2. + 1e-10;
			}

			if (bHit)
			{
				Active.HitActorIDs.insert(ID);
				room.Hit_Player(Actor, Definition.iDamage, Shared::STAT::MAGIC_DEFENSE);
				break;
			}
		}
	}
}

bool CMichaelaBrain::Is_Bound(const string& strActorID) const
{
	for (const auto& Active : m_Occurrences)
	{
		if (Active.Bound.contains(strActorID) && !Active.HitActorIDs.contains(strActorID))
		{
			return true;
		}
	}

	return false;
}

const Json* CMichaelaBrain::Prison_Target(const string& strActorID) const
{
	const auto It = m_Prisons.find(strActorID);
	return It == m_Prisons.end() || It->second.iShatter ? nullptr : &It->second.Target;
}

Json* CMichaelaBrain::Prison_Target(const string& strActorID)
{
	return const_cast<Json*>(as_const(*this).Prison_Target(strActorID));
}

void CMichaelaBrain::Leave(const string& strActorID)
{
	// 같은 방에 남은 사람과 자일은 그대로 둔다. 이탈자의 시전은 CGameRoom::Leave에서 먼저 지웠다.
	m_Prisons.erase(strActorID);
	for (auto& Active : m_Occurrences)
	{
		Active.Bound.erase(strActorID);
	}
}

void CMichaelaBrain::Enter_Prison(CGameRoom& room, const Occurrence& Active, Json& Actor)
{
	const auto& ID = Actor.at("id").get_ref<const string&>();
	auto& Prison = m_Prisons[ID];
	const auto Center = Active.Areas.front().Center;
	Prison.Target = {{"id", "zile." + ID}, {"kind", "warden"}, {"name", "러블리 자일"},
		{"hp", 90}, {"maxHp", 90}, {"x", Center.x}, {"y", Center.y}, {"facing", -1}};
	Prison.dReturnX = Actor.at("x").get<double>();
	Prison.dReturnY = Actor.at("y").get<double>();
	Prison.iRelease = Active.logicEnd - 18;
	Prison.iShatter = 0;
	Prison.pDefinition = Active.pDefinition;

	for (auto* pPlayer : room.clients)
	{
		if (&pPlayer->actor == &Actor)
		{
			Clear_Input(*pPlayer);
			break;
		}
	}

	// 감금 전에 시작한 각성이 본체에 뒤늦게 적중하거나 새 표적을 자동으로 공격하지 않게 한다.
	erase_if(room.m_PlayerAttacks, [&](const auto& Attack) { return Attack.Cast.pActor == &Actor; });
	for (auto& Cast : room.m_Casts)
	{
		if (Cast.pActor == &Actor)
		{
			Cast.pTarget = nullptr;
			Cast.Timing.iHitDelay = 0;
		}
	}

	Actor["x"] = Center.x - 3;
	Actor["y"] = Center.y;
	Actor["stepTicks"] = 1;
	Actor["facing"] = 1;
}

void CMichaelaBrain::Update_Prisons(CGameRoom& room, bool bCancel)
{
	const int64_t iNow = room.m_World.tick;
	for (auto* pPlayer : room.clients)
	{
		const auto It = m_Prisons.find(pPlayer->account);
		if (It == m_Prisons.end())
		{
			continue;
		}

		auto& Prison = It->second;
		if (Prison.iShatter)
		{
			if (iNow >= Prison.iShatter + 18)
			{
				m_Prisons.erase(It);
			}
			continue;
		}

		auto& Actor = pPlayer->actor;
		const bool bFailed = Prison.Target.at("hp") > 0;
		if (!bCancel && bFailed && iNow < Prison.iRelease && Actor.at("hp") > 0)
		{
			continue;
		}

		// 감금 안에서 시전한 장판도 해제 뒤 본체에 넘어가지 않게 한다.
		erase_if(room.m_PlayerAttacks, [&](const auto& Attack) { return Attack.Cast.pActor == &Actor; });
		for (auto& Cast : room.m_Casts)
		{
			if (Cast.pTarget == &Prison.Target)
			{
				Cast.pTarget = nullptr;
				Cast.Timing.iHitDelay = 0;
			}
		}

		Prison.iShatter = iNow;
		Actor["x"] = Prison.dReturnX;
		Actor["y"] = Prison.dReturnY;
		Actor["stepTicks"] = 1;
		Clear_Input(*pPlayer);

		if (!bCancel && bFailed && Actor.at("hp") > 0)
		{
			room.Hit_Player(Actor, Prison.pDefinition->iDamage, Shared::STAT::MAGIC_DEFENSE);
		}
	}
}

NS_END
