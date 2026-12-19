#include "LevelRaid.h"
#include "Effect_Venus.h"
#include "Effect_Harbor.h"
#include "HarborAreas.h"
#include "VenusAreas.h"
#include "VenusReward.h"
#include "GameInstance.h"
#include "SceneAudio.h"
#include "Sprite.h"
#include <dinput.h>

NS_BEGIN(Client)

static bool_t Received_VenusRewards(const Shared::S2C_STATE& State)
{
	// 일반 레이드 방에서 마지막 보스만 상대해도 지급 원장에 남는 상자 ID는 같다.
	return State.phase == "victory" && State.clearWeapon == Shared::VENUS_BOX &&
		   (!State.venus.gate || (State.venus.gate == 3 && State.venus.rewarded));
}

static bool_t Waiting_VenusRewards(const Shared::S2C_STATE& State)
{
	return State.phase == "victory" && State.venus.gate == 3 && !Received_VenusRewards(State);
}

CLevelRaid::CLevelRaid(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CLevelCombat(pDevice, pContext, LEVEL::RAID)
{
}

void CLevelRaid::Draw_CombatHUD(const Shared::S2C_STATE& State, f64_t fNowMs)
{
	if (State.map == "harbor")
	{
		Draw_HUD(State);
		Draw_Harbor(State, fNowMs);
		return;
	}

	// 전환 함수가 전투 종료 시 관문 번호를 지우기 전에 마지막 서버 틱을 잡는다.
	Update_VenusRecords(State);
	if (Draw_VenusTransition(State, Elapsed_Ticks(fNowMs)))
	{
		return;
	}

	Draw_HUD(State);

	// 처치와 지급 확정이 서로 다른 표본으로 올 수 있다. 직전 회차의 가방 수량으로 카드를 열지 않는다.
	if (!Received_VenusRewards(State))
	{
		m_bRewardBookOpen = false;
		if (m_VenusCards.eStep != RESULT_STEP::SELECT)
		{
			m_VenusCards = {};
		}
		if (Waiting_VenusRewards(State))
		{
			Bind({0, 0, 1280, 720}, {COMBAT_ACTION::SURFACE}, 90);
			Fill({485, 318, 310, 56}, {.025f, .03f, .07f, .9f}, 91);
			Label(L"보상 지급 확인 중", {485, 318, 310, 56}, 17, 92, {1, .84f, .49f, 1});
			return;
		}
	}
	else
	{
		if (m_VenusCards.eStep == RESULT_STEP::REVEAL && GetTickCount64() >= m_VenusCards.iDeadlineMs)
		{
			m_VenusCards.eStep = RESULT_STEP::CONTINUE_MENU;
		}
		if (m_VenusCards.eStep != RESULT_STEP::CONTINUE_MENU)
		{
			Draw_Cards(State, m_VenusCards);
			return;
		}
	}

	if (State.phase == "battle")
	{
		Draw_BossHUD(State, fNowMs);
		if (State.venus.gate && Shared::Can_Revive(State))
		{
			Draw_DeathMenu(State);
		}
		return;
	}

	if (!State.venus.gate)
	{
		Draw_Result(State, false);

		if (Received_VenusRewards(State))
		{
			Draw_VenusRewards(State);
		}

		return;
	}

	if (State.phase == "roomClear" && State.venus.leader == State.me)
	{
		Draw_NextGate();
	}
	else if (Received_VenusRewards(State))
	{
		Draw_VenusRecords();
		Draw_VenusRewards(State);
		Draw_ReturnMenu(20.f);
	}
	else if (State.phase == "defeat")
	{
		Draw_DeathMenu(State);
	}
}

// NEXT의 index로 지도 조작을 구분한다. 실제 전송은 이동을 확정한 경우에만 한다.
static constexpr int HarborToggle = 1;
static constexpr int HarborSelect = 2;
static constexpr int HarborMove = 3;

static bool_t Can_MoveHarbor(const Shared::S2C_STATE& State)
{
	// 연습 세션은 파티장이 없다. 실제 레이드에서는 서버가 지정한 현재 파티장만 다음 관문을 연다.
	return State.phase == "roomClear" && (State.venus.leader.empty() || State.venus.leader == State.me);
}

void CLevelRaid::Draw_Harbor(const Shared::S2C_STATE& State, f64_t fNowMs)
{
	const auto iGate = Shared::Harbor_Gate(State);
	const bool_t bNext = State.phase == "roomClear";
	const bool_t bBattle = State.phase == "battle";
	const bool_t bVictory = State.phase == "victory";
	constexpr float4_t Gold{1, .81f, .43f, 1};
	constexpr float4_t Ink{.02f, .03f, .08f, .91f};

	if (State.phase == "loading")
	{
		m_eHarborMap = HARBOR_MAP::CLOSED;
		Fill({0, 0, 1280, 720}, {.01f, .01f, .02f, .58f}, 90);
		Label(L"디레지에 레이드  ·  " + to_wstring(iGate) + L"관문", {240, 285, 800, 46}, 24, 91, Gold);
		Label(CEffect_Harbor::Title(State), {240, 335, 800, 55}, 31, 91);
		return;
	}

	if (bBattle)
	{
		Draw_BossHUD(State, fNowMs);
	}
	if (State.phase == "defeat" || Shared::Can_Revive(State))
	{
		m_eHarborMap = HARBOR_MAP::CLOSED;
		Draw_DeathMenu(State);
		return;
	}
	if (bVictory)
	{
		m_eHarborMap = HARBOR_MAP::CLOSED;
		Draw_HarborLoot(State);
		Draw_ReturnMenu(175.f);
		return;
	}

	if (m_eHarborMap != HARBOR_MAP::CLOSED)
	{
		Draw_HarborRoute(State);
		return;
	}

	// 녹화 계정의 누적 진행률 대신 두 관문을 각각 절반으로 두고 서버의 현재 체력을 반영한다.
	f32_t fHealth = bNext ? 0.f : 1.f;
	if (!State.enemies.empty() && State.enemies.front().maxHp > 0)
	{
		const auto& Boss = State.enemies.front();
		fHealth = clamp(f32_t(Boss.hp) / Boss.maxHp, 0.f, 1.f);
	}
	const f32_t fProgress = (f32_t(iGate) - fHealth) * .5f;
	Image("Harbor/entrance/nav1.png", {1010, 0, 270, 144}, 90);
	Gauge("Harbor/entrance/gauge0.png", {1021, 17, 169, 18}, fProgress, 91);
	Label(format(L"{:.2f}%", fProgress * 100), {1024, 14, 162, 23}, 13, 92);
	Label(to_wstring(iGate), {1124, 45, 16, 18}, 12, 92, Gold);

	// 내비게이션의 두 원과 아래 작은 지도를 각각 누를 수 있다. 전투 중에도 열람은 허용한다.
	Label(L"이동", {1189, 6, 44, 31}, 13, 92, Can_MoveHarbor(State) ? Gold : float4_t{.58f, .55f, .55f, 1});
	if (Can_MoveHarbor(State))
	{
		Bind({1189, 0, 44, 44}, {COMBAT_ACTION::NEXT, HarborSelect}, 96);
	}
	Label(L"열기", {1234, 3, 44, 22}, 13, 92, {1, .52f, 1, 1});
	Label(L"Ins", {1234, 22, 44, 16}, 11, 92);
	Bind({1234, 0, 46, 44}, {COMBAT_ACTION::NEXT, HarborToggle}, 96);
	Bind({1142, 45, 138, 99}, {COMBAT_ACTION::NEXT, HarborToggle}, 96);

	constexpr float4_t Link{.51f, .49f, .77f, .75f};
	for (int i = 0; i < 3; ++i)
	{
		Fill({1151, 54.f + i * 40, 117, 1}, Link, 92);
		Fill({1151.f + i * 58, 54, 1, 81}, Link, 92);
		for (int j = 0; j < 3; ++j)
		{
			Fill({1149.f + i * 58, 52.f + j * 40, 5, 5}, Link, 93);
		}
	}
	// 테두리 시트 가운데는 불투명한 검정이다. 안쪽에 초상을 한 단계 위로 그린다.
	if (iGate == 1 && bBattle)
	{
		Image("Harbor/entrance/slot91.png", {1187, 66, 44, 43}, 94);
	}
	Image(iGate == 1 ? "Harbor/rubra/portrait.png" : "Harbor/entrance/slot5.png", {1191, 70, 36, 36}, 95);
	Fill({1176, 109, 66, 12}, Ink, 94);
	if (bBattle)
	{
		Fill({1177, 110, 64 * fHealth, 10}, {.74f, .08f, .14f, 1}, 95);
		Label(format(L"{:.1f}%", fHealth * 100), {1176, 108, 66, 13}, 11, 96);
		return;
	}

	if (bNext)
	{
		Label(L"돌파", {1176, 108, 66, 13}, 11, 96, Gold);
		if (!Can_MoveHarbor(State))
		{
			Label(L"파티장 이동 대기 중", {1000, 145, 260, 27}, 15, 86, Gold);
			Draw_ReturnMenu(175.f);
			return;
		}
		const int frame = int(fNowMs / 120.) % 9;
		for (const float2_t point : {float2_t{67, 306}, float2_t{1213, 578}})
		{
			Queue_CanvasSprite(85, {point.x - 95, point.y - 116, 190, 132},
				"Paradox/Entrance/bridge/blue" + to_string(frame) + ".png", {0, 0, 1, 1},
				{1, 1, 1, 1}, VTXTEX_PASS::ADDITIVE);
			Fill({point.x - 66, point.y - 121, 132, 27}, Ink, 86);
			Label(L"버려진 사막", {point.x - 66, point.y - 121, 132, 27}, 15, 87, Gold);
			Bind({point.x - 66, point.y - 121, 132, 146}, {COMBAT_ACTION::NEXT, HarborSelect}, 87);
		}
		Draw_ReturnMenu(175.f);
	}
}

void CLevelRaid::Draw_HarborRoute(const Shared::S2C_STATE& State)
{
	const bool_t bNext = State.phase == "roomClear";
	const bool_t bSecond = Shared::Harbor_Gate(State) == 2;
	const bool_t bSelected = Can_MoveHarbor(State) && m_eHarborMap == HARBOR_MAP::DESERT;
	constexpr float4_t Gold{1, .81f, .43f, 1};
	constexpr float4_t Ink{.014f, .02f, .05f, .88f};
	constexpr SPRITE_RECT Route{480, 0, 800, 600};
	constexpr SPRITE_RECT Destination{831, 341, 104, 101};

	// 원본 800×600 지도. 오른쪽의 루브라와 왼쪽의 셀게이퍼만 실제 관문이다.
	Image("Harbor/entrance/nav0.png", Route, 82);
	Bind(Route, {COMBAT_ACTION::SURFACE}, 83);
	Fill({481, 1, 798, 50}, Ink, 83);
	Label(L"디레지에 레이드", {495, 6, 183, 38}, 18, 84, Gold);
	Button({1153, 10, 111, 30}, L"닫기 [Ins]", {COMBAT_ACTION::NEXT, HarborToggle}, 88);

	constexpr float4_t Link{.61f, .62f, .89f, .82f};
	const auto Grid = [&](float2_t vOrigin, float4_t vLine)
	{
		for (int i = 0; i < 3; ++i)
		{
			Fill({vOrigin.x, vOrigin.y + i * 50, 101, 1}, vLine, 84);
			Fill({vOrigin.x + i * 50, vOrigin.y, 1, 101}, vLine, 84);
			for (int j = 0; j < 3; ++j)
			{
				Fill({vOrigin.x + i * 50 - 2, vOrigin.y + j * 50 - 2, 5, 5}, vLine, 85);
			}
		}
	};
	Grid({832, 341}, bSelected ? Gold : Link);
	Grid({1032, 391}, Link);
	Grid({1082, 241}, Link);
	Fill({932, 391, 100, 1}, bSelected ? Gold : Link, 84);
	Fill({1082, 341, 1, 50}, Link, 84);

	Fill({799, 421, 166, 24}, Ink, 85);
	Fill({997, 469, 170, 24}, Ink, 85);
	Image("Harbor/entrance/slot5.png", {854, 362, 56, 56}, 86);
	Image("Harbor/rubra/portrait.png", {1062, 421, 40, 40}, 86);
	Label(L"비정의 셀게이퍼", {799, 421, 166, 24}, 14, 87, bSelected || bSecond ? Gold : float4_t{1, 1, 1, 1});
	Label(bSecond || bNext ? L"루브라  ·  돌파" : L"루브라", {997, 469, 170, 24}, 14, 87, bSecond || bNext ? Link : Gold);

	if (Can_MoveHarbor(State))
	{
		Bind(Destination, {COMBAT_ACTION::NEXT, HarborSelect}, 88);
		Bind({799, 421, 166, 24}, {COMBAT_ACTION::NEXT, HarborSelect}, 88);
	}
	Fill({481, 542, 798, 57}, Ink, 87);
	if (bSelected)
	{
		Label(L"버려진 사막  ·  비정의 셀게이퍼", {498, 550, 370, 38}, 17, 88, Gold);
		Button({1094, 550, 169, 38}, L"이동 [Enter]", {COMBAT_ACTION::NEXT, HarborMove}, 89);
	}
	else
	{
		const auto* pMessage = !bNext ? L"전투 중에는 이동할 수 없습니다." :
			Can_MoveHarbor(State) ? L"이동할 지역을 선택하세요." : L"파티장이 지역을 선택하면 함께 이동합니다.";
		Label(pMessage, {493, 550, 774, 38}, 16, 88, Gold);
	}
}

void CLevelRaid::Draw_HarborLoot(const Shared::S2C_STATE& State)
{
	constexpr float4_t Gold{1, .81f, .43f, 1};
	Fill({424, 130, 432, 113}, {.018f, .025f, .06f, .88f}, 90);
	Fill({424, 130, 432, 1}, {.79f, .62f, .36f, .88f}, 91);
	Label(L"디레지에 토벌 성공", {424, 137, 432, 43}, 24, 92, Gold);
	if (State.drops.empty())
	{
		Label(L"전리품 획득 완료", {424, 186, 432, 40}, 16, 92);
		return;
	}

	// 마지막 관문의 개인 전리품이다. 획득 전까지 서버가 보낸 수량과 골드를 그대로 표시한다.
	const auto& Drop = State.drops.front();
	Image("item/" + Drop.item, {440, 185, 40, 40}, 92);
	Label(format(L"{} ×{}", Get_ItemName(Drop.item), Drop.qty), {483, 181, 237, 22}, 15, 92);
	Label(format(L"{} G", Drop.gold), {483, 203, 237, 22}, 14, 92, Gold);
	Button({723, 187, 117, 36}, L"획득 [X]", {COMBAT_ACTION::PICKUP, 0, Drop.id}, 92);
}

static f32_t Ease_Venus(f32_t fTime, f32_t fStart, f32_t fEnd)
{
	const f32_t t = clamp((fTime - fStart) / (fEnd - fStart), 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

// PrepareVenusStages.py의 8열 시트다. 0~13 옥좌, 14~25 루디스, 26~33 베누스, 34~56 파편, 57 자일.
static float4_t Venus_Cell(int iCell)
{
	return {(iCell % 8) / 8.f, (iCell / 8) / 8.f, .125f, .125f};
}

bool_t CLevelRaid::Draw_MonsterTransition(const Shared::S2C_STATE& State, const Shared::STATE_ACTOR& Actor,
										 f64_t fNowMs)
{
	// 로딩 표본에도 다음 관문의 본체가 있다. 컷인과 착지 중에는 연출용 사본만 그린다.
	if (State.venus.gate >= 2 && Actor.kind == "warden" && Shows_RaidEntrance() &&
		(State.phase == "loading" || (State.phase == "battle" && m_bEntering)))
	{
		return true;
	}

	if (State.venus.gate == 1 && Actor.id.starts_with("zile."))
	{
		// 감금된 본인에게만 자일이 보인다. 구체와 잠금장치는 전용 효과에서 그린다.
		const auto vFeet = Sample_ActorFeet(Actor, fNowMs);
		Queue_Label(vFeet.y, {vFeet.x, vFeet.y - 190}, L"러블리 자일", 13, {1, .77f, .91f, 1});
		return true;
	}

	if (State.venus.gate != 3 || Actor.kind != "warden" || State.phase != "battle" || Actor.hp <= 0)
	{
		return false;
	}

	for (const auto& Cue : State.bossCues)
	{
		if (Cue.circleIndex != 0 || State.tick < Cue.startTick || State.tick >= Cue.endTick)
		{
			continue;
		}

		const auto* pRow = CEffect_Venus::Find_Branch(*m_Assets, Cue, State.venus.gate);
		if (!pRow || pRow->value("formation", "") != "mirror")
		{
			continue;
		}

		// 첫 원은 피난용 거울 입구다. 서버가 확정한 문 좌표로 흡입한 뒤 타격이 끝날 때까지 숨긴다.
		const f32_t fTime = f32_t(State.tick - Cue.startTick) + Elapsed_Ticks(fNowMs);
		const auto* pLook = m_Assets->Venus_Look(3, Actor.hp, Actor.maxHp);
		if (fTime < 16.f && pLook)
		{
			const f32_t t = Ease_Venus(fTime, 0, 16);
			const auto vFrom = Sample_ActorFeet(Actor, fNowMs);
			const auto vDoor = Cell_ToWorld(f32_t(Cue.x), f32_t(Cue.y));
			const float2_t vAnchor{lerp(vFrom.x, vDoor.x, t), lerp(vFrom.y, vDoor.y - 74.f, t)};
			const auto& Clip = pLook->idle;
			const auto& Frame = Clip.sheet.Frames[size_t(fTime * Clip.fps / Shared::TICKS_PER_SECOND) % Clip.sheet.Frames.size()];
			const bool_t bFlip = vFrom.x < vDoor.x;
			const auto Rect = CSprite::Frame_Rect(Frame, vAnchor, pLook->scale * (1.f - .94f * t), bFlip);
			const auto UV = CSprite::Atlas_UV(Frame.Source, Clip.sheet.vSheetSize, bFlip);

			Queue_Sprite(RENDERGROUP::WORLD, vAnchor.y, Rect, Clip.sheet.strTexture, UV,
						 {1, 1, 1, 1.f - Ease_Venus(t, .68f, 1.f)});
		}
		return true;
	}
	return false;
}

bool_t CLevelRaid::Draw_VenusTransition(const Shared::S2C_STATE& State, f32_t fExtraTicks)
{
	const auto iGate = State.venus.gate;
	if (iGate == 2 && State.phase == "loading" && Shows_RaidEntrance())
	{
		if (!m_iLudisStart || State.tick < *m_iLudisStart)
		{
			m_iLudisStart = State.tick;
		}

		const f32_t fTime = f32_t(State.tick - *m_iLudisStart) + fExtraTicks;
		m_iSceneGate = 0;
		m_bEntering = true;
		if (fTime < Shared::VENUS_CUTIN_TICKS)
		{
			Draw_LudisCutIn(fTime / Shared::VENUS_CUTIN_TICKS);
		}
		else
		{
			Draw_VenusEntrance(2, min(1.f, (fTime - Shared::VENUS_CUTIN_TICKS) / Shared::LUDIS_ENTRY_TICKS));
		}
		return true;
	}

	m_iLudisStart.reset();
	if (!iGate || State.phase != "battle")
	{
		m_bEntering = false;
		m_iSceneGate = 0;
		return false;
	}

	if (m_iSceneGate != iGate || State.tick < m_iEntranceTick)
	{
		m_iSceneGate = iGate;
		m_iEntranceTick = State.tick;
		m_iPlazaTick.reset();
		m_bInChapel = false;
		m_bEntering = iGate == 3 && Shows_RaidEntrance() && any_of(State.enemies.begin(), State.enemies.end(),
			[](const auto& Actor) { return Actor.kind == "warden" && Actor.hp > 0 && Actor.hp == Actor.maxHp; });
	}

	if (m_bEntering)
	{
		constexpr f32_t fDuration = 100.f;
		const f32_t fProgress = (f32_t(State.tick - m_iEntranceTick) + fExtraTicks) / fDuration;

		// 도중에 합류했거나 실제 전조가 시작됐으면 표적이나 위험 범위를 가리지 않는다.
		if (fProgress < 1.f && State.bossCues.empty() && State.casts.empty())
		{
			Draw_VenusEntrance(iGate, fProgress);
			return true;
		}

		m_bEntering = false;
	}

	if (iGate == 1)
	{
		for (const auto& Cue : State.bossCues)
		{
			if (Cue.effectId == "venus.shatter" && State.tick >= Cue.startTick && State.tick < Cue.endTick)
			{
				const f32_t fTime = f32_t(State.tick - Cue.startTick) + fExtraTicks;
				Draw_Glass(fTime / f32_t(Cue.endTick - Cue.startTick), false);
				break;
			}
		}
	}
	else if (iGate == 3)
	{
		// 처음부터 광장에 합류한 동료에게는 지나간 전환을 재생하지 않는다.
		const bool_t bChapel = World_Background(State) == m_Assets->Venus_Background(3);
		if (m_bInChapel && !bChapel && Shows_RaidEntrance())
		{
			m_iPlazaTick = State.tick;
		}
		m_bInChapel = bChapel;

		if (m_iPlazaTick && State.tick >= *m_iPlazaTick && !bChapel)
		{
			const f32_t fTime = f32_t(State.tick - *m_iPlazaTick) + fExtraTicks;
			if (fTime < 30.f)
			{
				Draw_Glass(fTime / 30.f, true);
			}
			else
			{
				m_iPlazaTick.reset();
			}
		}
	}
	return false;
}

void CLevelRaid::Draw_LudisCutIn(f32_t fProgress)
{
	// 원본 컷인의 종횡비를 유지한다. 띠가 걷힌 뒤 오른쪽에서 입장 동작을 시작한다.
	const f32_t fFade = 1.f - Ease_Venus(fProgress, .76f, 1.f);
	const f32_t fSlide = Ease_Venus(fProgress, 0.f, .32f);
	const f32_t x = 316.f + (1.f - fSlide) * 400.f - 125.f * fProgress;
	Fill({0, 0, 1280, 720}, {.018f, .014f, .063f, .58f * fFade}, 70);
	Fill({0, 267, 1280, 186}, {.045f, .03f, .15f, .96f * fFade}, 71);
	for (const f32_t y : {267.f, 451.f})
	{
		Fill({0, y, 1280, 2}, {.92f, .76f, .51f, fFade}, 72);
	}
	Queue_CanvasSprite(73, {x, 269, 794, 182}, "Raid/ludis/cutin.png", {0, 0, 1, 1},
		{1, 1, 1, fFade}, VTXTEX_PASS::POINT_SPRITE);
}

void CLevelRaid::Draw_VenusEntrance(uint8_t iGate, f32_t fProgress)
{
	constexpr SPRITE_RECT Canvas{0, 0, 1280, 720};
	const f32_t fAlpha = 1.f - Ease_Venus(fProgress, .9f, 1.f);
	const auto Draw_Map = [&](uint8_t iMap, f32_t x, f32_t y, f32_t w, f32_t fOpacity)
	{
		// 원본 폭 1568, 높이 840(전당)·960(예배당). 화면비를 유지하며 카메라 창만 옮긴다.
		const f32_t h = w * 882.f / (iMap == 3 ? 960.f : 840.f);
		const float4_t UV{clamp(x - w * .5f, 0.f, 1.f - w), clamp(y - h * .5f, 0.f, 1.f - h), w, h};

		Queue_CanvasSprite(70, Canvas, "Map/" + m_Assets->Venus_Background(iMap) + ".png", UV,
						   {1, 1, 1, fOpacity}, VTXTEX_PASS::ALPHA_BLEND);
	};
	const auto Draw_Body = [&](int iCell, f32_t x, f32_t y, f32_t fSize, f32_t fOpacity)
	{
		Queue_CanvasSprite(71, {x - fSize * .5f, y - fSize, fSize, fSize}, "Map/venus-actors.png",
						   Venus_Cell(iCell), {1, 1, 1, fOpacity}, VTXTEX_PASS::POINT_SPRITE);
	};

	if (iGate == 2)
	{
		// 루디스가 오른쪽에서 가위를 타고 들어온다. 착지 직전에 확대했다가 원래 전장으로 풀어 준다.
		const f32_t fTravel = Ease_Venus(fProgress, .02f, .65f);
		const f32_t fZoom = Ease_Venus(fProgress, 0, .49f) - Ease_Venus(fProgress, .63f, 1.f);
		Draw_Map(2, .65f - .29f * fTravel, .455f, .63f - .24f * fZoom, fAlpha);

		const f32_t x = 1420.f - 974.f * fTravel;
		const f32_t y = 299.f + 229.f * fTravel * fTravel;
		const f32_t fSize = 354.f + 254.f * fZoom;
		if (fProgress < .66f)
		{
			const int iCell = 14 + min(3, int(fTravel * 4));
			Draw_Body(iCell, x + 102, y - 24, fSize, .12f * (1.f - fTravel));
			Draw_Body(iCell, x, y, fSize, fAlpha);
		}
		else
		{
			Draw_Body(18 + min(7, int((fProgress - .66f) * 24)), x, y, fSize, fAlpha);
		}
	}
	else
	{
		const f32_t fReveal = Ease_Venus(fProgress, .67f, .81f);
		if (fReveal < 1.f)
		{
			const f32_t fZoom = Ease_Venus(fProgress, 0, .65f);
			Draw_Map(1, .5f, .318f, .63f - .21f * fZoom, 1.f);
			Draw_Body(min(13, int(fZoom * 14)), 640, 397, 218 + 127 * fZoom, 1.f - fReveal);
		}
		if (fReveal > 0.f)
		{
			const f32_t fZoom = Ease_Venus(fProgress, .72f, 1.f);
			Draw_Map(3, .5f, .38f + .1f * fZoom, .43f + .31f * fZoom, fAlpha * fReveal);
			Draw_Body(26 + min(7, int((fProgress - .67f) * 25.f)), 640, 509, 443 - 106 * fZoom, fAlpha * fReveal);
		}
	}

	const f32_t h = 54.f * fAlpha;
	Fill({0, 0, 1280, h}, {0, 0, 0, fAlpha}, 72);
	Fill({0, 720 - h, 1280, h}, {0, 0, 0, fAlpha}, 72);

	if (iGate == 3 && fProgress >= .08f && fProgress < .8f)
	{
		// 옥좌 위로 확대된 실루엣과 금빛 선이 겹친 뒤 보랏빛 잔상만 남는다.
		const int iFrame = min(35, int((fProgress - .08f) * 50.f));
		Queue_CanvasSprite(73, Canvas, "Map/venus-entry.png",
						   {(iFrame % 6) / 6.f, (iFrame / 6) / 6.f, 1.f / 6.f, 1.f / 6.f});
	}
}

void CLevelRaid::Draw_Glass(f32_t fProgress, bool_t bGold)
{
	const f32_t fBurst = Ease_Venus(fProgress, .12f, .8f);
	const f32_t fFade = 1.f - Ease_Venus(fProgress, .37f, 1.f);
	const auto& Previous = bGold ? m_Assets->Venus_Background(3) : m_Assets->Venus_Background(1, 1, true);
	if (fProgress < .39f)
	{
		// 이전 공간만 카메라를 따라가게 겹친다. 이동 중인 배우와 새 전조는 계속 위에 보인다.
		Queue_Sprite(RENDERGROUP::PRIORITY, 0, {0, 0, 1280, 720}, "Map/" + Previous + ".png", {0, 0, 1, 1},
					 {1, 1, 1, 1.f - Ease_Venus(fProgress, 0, .39f)}, VTXTEX_PASS::ALPHA_BLEND);
	}

	// 좌우 두 균열의 원점이 화면 중앙에서 만나도록 반대 방향으로 벌린다.
	const float4_t vTint = bGold ? float4_t{1, .74f, .27f, fFade} : float4_t{.85f, .88f, 1, fFade};
	constexpr f32_t fSplit = 910.f / 1845.f;
	const f32_t w = 933.f + 430 * fBurst;
	const f32_t h = 744.f + 285 * fBurst;
	for (int i = 0; i < 2; ++i)
	{
		const auto Part = i ? float4_t{fSplit, 0, 1.f - fSplit, 1} : float4_t{0, 0, fSplit, 1};
		const f32_t x = i ? 640.f - w * .21f : 640.f - w * .76f;
		Queue_CanvasSprite(47, {x + (i ? 155.f : -155.f) * fBurst, 397 - h * .71f, w, h},
						   "Map/venus-glass.png", Part, vTint, VTXTEX_PASS::ALPHA_BLEND);
	}

	const f32_t fFlash = Ease_Venus(fProgress, .05f, .24f) - Ease_Venus(fProgress, .24f, .66f);
	Fill({0, 0, 1280, 720}, bGold ? float4_t{1, .7f, .25f, fFlash * .68f} :
		 float4_t{.94f, .95f, 1, fFlash * .84f}, 48);
	const int iCell = bGold ? 45 + min(11, int(fProgress * 12)) : 34 + min(10, int(fProgress * 11));
	const f32_t fSize = 1040.f + 1050.f * fBurst;
	Queue_CanvasSprite(49, {640 - fSize * .5f, 355 - fSize * .5f, fSize, fSize}, "Map/venus-actors.png",
					   Venus_Cell(iCell), {1, 1, 1, fFade}, VTXTEX_PASS::ADDITIVE);
}

void CLevelRaid::Update_VenusRecords(const Shared::S2C_STATE& State)
{
	const auto iGate = State.venus.gate;
	if (!iGate || iGate > m_VenusTicks.size() || m_bVenusRecorded || State.practice || State.trial ||
		IGameSession::Is_Local())
	{
		return;
	}

	// 입장과 클리어 양쪽을 확인한 관문만 재고 보상 재시도 시간은 제외한다.
	if (m_iSceneGate == iGate && State.tick > m_iEntranceTick &&
		State.phase == (iGate == 3 ? "victory" : "roomClear"))
	{
		m_VenusTicks[iGate - 1] = State.tick - m_iEntranceTick;
	}
	if (iGate != 3 || !Received_VenusRewards(State))
	{
		return;
	}
	m_bVenusRecorded = true;

	const auto* pSlots = IGameSession::Get().Get_Replication().Get_Slots();
	const auto Valid = [](const string& strID)
	{
		return !strID.empty() && strID.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
									 string::npos;
	};
	if (!pSlots || !Valid(pSlots->server) || !Valid(State.me))
	{
		return;
	}

	const filesystem::path Path = "Save/VenusBest-" + State.me + "-" + pSlots->server + "-" +
								  to_string(State.venus.difficulty) + ".json";
	ifstream Input(Path);
	if (Input)
	{
		const auto Saved = json::parse(Input, nullptr, false);
		if (Saved.is_array() && Saved.size() == m_VenusBest.size())
		{
			for (size_t i = 0; i < m_VenusBest.size(); ++i)
			{
				if (Saved[i].is_number_unsigned())
				{
					m_VenusBest[i] = Saved[i].get<uint64_t>();
				}
			}
		}
		Input.close();
	}

	bool_t bChanged{};
	for (size_t i = 0; i < m_VenusBest.size(); ++i)
	{
		if (m_VenusTicks[i] && (!m_VenusBest[i] || m_VenusTicks[i] < m_VenusBest[i]))
		{
			m_VenusBest[i] = m_VenusTicks[i];
			m_VenusNew[i] = true;
			bChanged = true;
		}
	}
	if (!bChanged)
	{
		return;
	}

	error_code Error;
	filesystem::create_directories(Path.parent_path(), Error);
	const auto Temp = Path.wstring() + L"." + to_wstring(GetCurrentProcessId()) + L".tmp";
	ofstream Output(filesystem::path(Temp), ios::trunc);
	Output << json(m_VenusBest).dump(2) << '\n';
	Output.close();
	if (!Output || !MoveFileExW(Temp.c_str(), Path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		DeleteFileW(Temp.c_str());
		m_VenusNew.fill(false);
	}
}

void CLevelRaid::Draw_VenusRecords()
{
	constexpr const wchar_t* Names[]{L"미의 전당", L"대예배당 세바스티온", L"찬사의 광장"};
	constexpr float4_t Gold{.9f, .74f, .42f, 1}, Pink{1, .82f, .74f, 1}, Shadow{.012f, .01f, .03f, 1};
	Fill({310, 103, 660, 84}, {.012f, .03f, .084f, .93f}, 90);
	Fill({310, 104, 660, 28}, {.06f, .16f, .34f, .68f}, 91);
	for (f32_t y : {103.f, 186.f})
	{
		Fill({310, y, 660, 1}, {.63f, .46f, .18f, .9f}, 92);
	}

	const auto Caption = [&](const wstring& strText, f32_t x, f32_t y, int iSize, float4_t vColor)
	{
		Queue_CanvasLabel(93, {x + 1, y + 1}, strText, iSize, Shadow);
		Queue_CanvasLabel(94, {x, y}, strText, iSize, vColor);
	};
	for (size_t i = 0; i < m_VenusBest.size(); ++i)
	{
		const f32_t x = 420.f + 220.f * i;
		Caption(L"계정 최고 기록", x - (m_VenusNew[i] ? 27 : 0), 109, 15, Gold);
		if (m_VenusNew[i])
		{
			Caption(L"NEW!!", x + 58, 109, 15, {1, .58f, .43f, 1});
		}
		Caption(Names[i], x, 137, 14, {.83f, .72f, .51f, 1});
		const uint64_t iTicks = m_VenusBest[i];
		const auto iSeconds = iTicks / Shared::TICKS_PER_SECOND;
		const auto iFraction = (iTicks % Shared::TICKS_PER_SECOND) * 100 / Shared::TICKS_PER_SECOND;
		const wstring strTime = !iTicks ? L"–" :
			iSeconds >= 60 ? format(L"{:02}분 {:02}초 {:02}", iSeconds / 60, iSeconds % 60, iFraction) :
			format(L"{:02}초 {:02}", iSeconds, iFraction);
		Caption(strTime, x, 158, 17, Pink);
	}
}

// 결과 화면은 지급 원장에 기록된 이번 회차 아이템만 보여 준다. 가방의 누적 수량은 I에서 확인한다.
void CLevelRaid::Draw_VenusRewards(const Shared::S2C_STATE& State)
{
	constexpr SPRITE_RECT Book{990, 108, 279, 44};
	const auto vMouse = CGameInstance::Get().Get_MouseCanvasPos();

	const bool_t bHover = vMouse.x >= Book.x && vMouse.x < Book.x + Book.w &&
						  vMouse.y >= Book.y && vMouse.y < Book.y + Book.h;

	Fill({990, 108, 279, 162}, {.024f, .021f, .037f, .9f}, 90);
	Fill(Book, {.26f, .17f, .075f, bHover ? .96f : .54f}, 91);
	Fill({990, 108, 279, 1}, {.69f, .51f, .26f, .9f}, 91);
	Image("hud/reward-book", {999, 114, 32, 32}, 92);
	Queue_CanvasLabel(93, {1037, 121}, L"보상 내역", 14, {1, .86f, .53f, 1}, TEXT_ALIGN::LEFT);
	Queue_CanvasLabel(93, {1258, 122}, m_bRewardBookOpen ? L"직업 무기 닫기" : L"직업 무기 보기",
					  12, {.96f, .92f, .82f, 1}, TEXT_ALIGN::RIGHT);
	Bind(Book, {COMBAT_ACTION::VENUS_REWARDS}, 94);
	f32_t y = 158.f;
	const auto Draw_Item = [&](const string& strID, uint64_t iCount, const float4_t& vColor)
	{
		const bool_t bReceived = any_of(State.profile.items.begin(), State.profile.items.end(), [&](const auto& Entry)
		{
			return Entry.item == strID && Entry.quantity >= iCount;
		});

		if (bReceived)
		{
			if (strID == Shared::VENUS_BOX)
			{
				Draw_BoxContents(State, {1000, y, 30, 30}, m_bRewardBookOpen);
			}

			Image("item/" + strID, {1000, y, 30, 30}, 92);
			Queue_CanvasLabel(93, {1037, y + 6}, Get_ItemName(strID), 13, vColor, TEXT_ALIGN::LEFT);
			Queue_CanvasLabel(93, {1258, y + 6}, L"×" + to_wstring(iCount), 13, vColor, TEXT_ALIGN::RIGHT);
			y += 36.f;
		}
	};

	for (const auto& Reward : g_VenusRewards)
	{
		Draw_Item(Reward.pItem, Reward.iCount, Reward.vColor);
	}
}

void CLevelRaid::Draw_NextGate()
{
	const SPRITE_RECT Row{1000, 69, 260, 31};
	const auto vMouse = CGameInstance::Get().Get_MouseCanvasPos();

	const bool_t bHover = vMouse.x >= Row.x && vMouse.x < Row.x + Row.w &&
						  vMouse.y >= Row.y && vMouse.y < Row.y + Row.h;

	if (bHover)
	{
		constexpr f32_t fStart = 90.f / 243.f;

		Queue_CanvasSprite(91, {Row.x, Row.y, 130, Row.h}, "hud/exit", {1, 0, fStart - 1, 1});
		Queue_CanvasSprite(91, {Row.x + 130, Row.y, 130, Row.h}, "hud/exit", {fStart, 0, 1 - fStart, 1});
	}

	Bind(Row, {COMBAT_ACTION::NEXT}, 94);
	Label(L"다음 관문    (Enter)", Row, 16, 94, bHover ? float4_t{1, 1, 1, 1} :
		float4_t{.74f, .74f, .74f, 1});
}

bool_t CLevelRaid::Accepts_GameInput() const
{
	const auto* pState = IGameSession::Get().Get_Replication().Get_State();
	return CLevelCombat::Accepts_GameInput() && (!pState || !Showing_VenusCards(*pState));
}

bool_t CLevelRaid::Showing_VenusCards(const Shared::S2C_STATE& State) const
{
	return Waiting_VenusRewards(State) ||
		(Received_VenusRewards(State) && m_VenusCards.eStep != RESULT_STEP::CONTINUE_MENU);
}

void CLevelRaid::Handle_CombatKeys(const Shared::S2C_STATE& State)
{
	if (Showing_VenusCards(State))
	{
		auto& Game = CGameInstance::Get();
		if (const int iCard = Read_CardKey())
		{
			Activate(State, {COMBAT_ACTION::RESULT_CARD, iCard});
		}
		else if (Game.Is_KeyDown(DIK_RETURN) || Game.Is_KeyDown(DIK_NUMPADENTER))
		{
			Activate(State, {COMBAT_ACTION::RESULT_CONTINUE});
		}
		return;
	}

	if (State.map == "harbor")
	{
		auto& Game = CGameInstance::Get();
		if ((State.phase == "roomClear" || State.phase == "battle") &&
			(Game.Is_KeyDown(DIK_INSERT) || Game.Is_KeyDown(DIK_N)))
		{
			Activate(State, {COMBAT_ACTION::NEXT, HarborToggle});
		}
		else if (Can_MoveHarbor(State) && Game.Is_KeyDown(DIK_RETURN))
		{
			// 지도에서만 선택과 이동을 나눈다. 돌파 직후에는 Enter로 바로 출발할 수 있다.
			Activate(State, {COMBAT_ACTION::NEXT, m_eHarborMap == HARBOR_MAP::OPEN ? HarborSelect : HarborMove});
		}
		else if (State.phase != "loading" && Game.Is_KeyDown(DIK_F12))
		{
			Activate(State, {COMBAT_ACTION::TOWN});
		}
		else if (State.phase != "roomClear")
		{
			CLevelCombat::Handle_CombatKeys(State);
		}
		return;
	}

	if (!State.venus.gate || (State.phase == "battle" && !Shared::Can_Revive(State)))
	{
		CLevelCombat::Handle_CombatKeys(State);
		return;
	}

	auto& Game = CGameInstance::Get();

	if (State.phase == "roomClear" && Game.Is_KeyDown(DIK_RETURN))
	{
		Activate(State, {COMBAT_ACTION::NEXT});
	}
	else if (Game.Is_KeyDown(DIK_F12) || Game.Is_KeyDown(DIK_RETURN))
	{
		Activate(State, {COMBAT_ACTION::TOWN});
	}
}

void CLevelRaid::Activate(const Shared::S2C_STATE& State, const COMBAT_CLICK& Hit)
{
	if (Showing_VenusCards(State))
	{
		// 베누스는 서버가 이미 세 품목을 한 번에 지급했다. 카드 클릭으로 추가 획득 요청을 보내지 않는다.
		if (Received_VenusRewards(State) && Hit.action == COMBAT_ACTION::RESULT_CARD &&
			Hit.index >= 1 && Hit.index <= 4 && m_VenusCards.eStep == RESULT_STEP::SELECT)
		{
			Reveal_Card(m_VenusCards, Hit.index);
		}
		else if (Hit.action == COMBAT_ACTION::RESULT_CONTINUE && m_VenusCards.eStep == RESULT_STEP::REVEAL)
		{
			m_VenusCards.eStep = RESULT_STEP::CONTINUE_MENU;
		}
		return;
	}

	if (State.map == "harbor" && Hit.action == COMBAT_ACTION::NEXT)
	{
		if (Hit.index == HarborToggle && (State.phase == "roomClear" || State.phase == "battle") &&
			!Shared::Can_Revive(State))
		{
			m_eHarborMap = m_eHarborMap == HARBOR_MAP::CLOSED ? HARBOR_MAP::OPEN : HARBOR_MAP::CLOSED;
		}
		else if (Can_MoveHarbor(State) && Hit.index == HarborSelect)
		{
			m_eHarborMap = HARBOR_MAP::DESERT;
		}
		else if (Can_MoveHarbor(State) && Hit.index == HarborMove && m_eHarborMap != HARBOR_MAP::OPEN &&
				 IGameSession::Get().Send(Shared::C2S_NEXT_STAGE{}))
		{
			m_eHarborMap = HARBOR_MAP::CLOSED;
		}
		return;
	}

	// 책은 지급 내역 조회만 한다. 마을의 상자 사용 요청이나 다음 관문 입장 요청과 분리한다.
	if (Hit.action == COMBAT_ACTION::VENUS_REWARDS)
	{
		if (Received_VenusRewards(State))
		{
			m_bRewardBookOpen = !m_bRewardBookOpen;
			CSceneAudio::Get().Play(m_bRewardBookOpen ? L"VenusPopup" : L"VenusClose");
		}

		return;
	}

	if (Hit.action == COMBAT_ACTION::TOWN && State.venus.gate && State.phase != "defeat" &&
		!Shared::Can_Revive(State) && !Received_VenusRewards(State))
	{
		return;
	}

	if (Hit.action != COMBAT_ACTION::NEXT)
	{
		CLevelCombat::Activate(State, Hit);
		return;
	}

	if (State.phase == "roomClear" && State.venus.gate >= 1 && State.venus.gate < 3 && State.venus.leader == State.me)
	{
		IGameSession::Get().Send(Shared::C2S_NEXT_STAGE{});
	}
}

// monster_hp_ver2.img 11번의 원점. 내부에는 이미 검은 바탕과 초상화 틀이 있다.
static constexpr SPRITE_RECT Frame{24, 8, 534, 65};
static constexpr SPRITE_RECT Bar{Frame.x + 41, Frame.y + 22, 489, 20};
static constexpr const char* Colors[] = {"hp", "orange", "green", "blue", "purple"};
static constexpr const char* Parts[] = {
	"frame", "swords", "banner", "meterBase", "meterGold", "meterOff",
	"strip", "stripBase", "stripOrange", "stripOff"
};

void CLevelRaid::Draw_BossHUD(const Shared::S2C_STATE& State, f64_t fNowMs)
{
	for (const auto& Boss : State.enemies)
	{
		if (Boss.kind != "warden" || Boss.maxHp <= 0)
		{
			continue;
		}

		const int iHP = clamp(Boss.hp, 0, Boss.maxHp);
		const auto iCurrent = Shared::Pve_CombatValue(iHP);
		const auto iMaximum = Shared::Pve_CombatValue(Boss.maxHp);
		const f64_t fRatio = static_cast<f64_t>(iCurrent) / iMaximum;
		const auto* pLook = m_Assets->Venus_Look(State.venus.gate, iHP, Boss.maxHp);
		const bool_t bZile = State.venus.gate == 1 && Boss.id.starts_with("zile.");
		if (m_bTargetZile != bZile)
		{
			// 같은 관문에서 표적만 교체돼도 이전 상대의 잔여 체력을 이어 그리지 않는다.
			m_iTrailGate = 0;
			m_bTargetZile = bZile;
		}
		const auto iHarbor = Shared::Harbor_Gate(State);
		// 녹화의 루브라 95.07% ×93034, 셀게이퍼 100% ×216216을 게임의 실제 잔여 체력 비율로 환산한다.
		const int iMaxLines = iHarbor ? (iHarbor == 1 ? 97860 : 216216) : bZile ? 200 : pLook ? pLook->iMaxLines : 0;
		const f64_t fTrail = Update_HealthTrail(iHarbor ? iHarbor : State.venus.gate, fRatio, fNowMs);
		const auto fWidth = static_cast<f32_t>(fTrail);

		Image("hud/frame", Frame, 75);
		constexpr SPRITE_RECT Portrait{Frame.x + 12, Frame.y + 19, 24, 24};
		if (iHarbor)
		{
			Image(iHarbor == 1 ? "Harbor/rubra/portrait.png" : "Harbor/selgeiper/portrait.png", Portrait, 76);
		}
		else if (bZile)
		{
			Queue_CanvasSprite(76, Portrait, "Map/venus-actors.png", Venus_Cell(57));
		}
		else
		{
			Image(pLook ? pLook->portrait : "hud/boss-portrait", Portrait, 76);
		}

		if (iMaxLines > 0 && iHP > 0)
		{
			// 전체 잔량과 현재 한 줄의 잔량은 서로 다르다. 정수 경계에서는 한 줄을 가득 채운다.
			const f64_t fLines = fTrail * iMaxLines;
			const int iLines = max(1, static_cast<int>(ceil(fLines - 1e-9)));
			const size_t iColor = (iLines - 1) % size(Colors);

			if (iLines > 1)
			{
				const size_t iBelow = (iColor + size(Colors) - 1) % size(Colors);

				Gauge(string("hud/") + Colors[iBelow], Bar, fWidth, 76);
			}

			const auto fLast = static_cast<f32_t>(fLines - (iLines - 1));

			Gauge(string("hud/") + Colors[iColor], Bar, fWidth * fLast, 77);
			Draw_BossLines(iLines);
		}
		else
		{
			Gauge("hud/hp", Bar, static_cast<f32_t>(fRatio), 76);
		}

		auto strTitle = iHarbor ? wstring(L"Lv145 보스- ") + CEffect_Harbor::Title(State) :
			bZile ? L"러블리 자일" : pLook && pLook->iLevel > 0 ?
			format(L"Lv{} 보스- {}", pLook->iLevel, pLook->title) : (pLook ? pLook->title : m_strBossName);

		// 수선화 별자리와 쌍둥이 자리는 각각 표적명과 시전명이다. 표적이 유지되는 동안만 상단 이름을 교체한다.
		if (State.venus.gate == 3 && pLook)
		{
			for (const auto& Cue : State.bossCues)
			{
				if (State.tick < Cue.startTick || State.tick >= Cue.endTick)
				{
					continue;
				}
				const auto* pRow = CEffect_Venus::Find_Branch(*m_Assets, Cue, State.venus.gate);
				if (pRow && pRow->contains("targetName"))
				{
					const auto& strName = pRow->at("targetName").get_ref<const string&>();
					strTitle = format(L"Lv{} 보스- {}", pLook->iLevel, CSpriteAsset::To_Wide(strName));
					break;
				}
			}
		}

		Queue_CanvasLabel(79, {Bar.x + 2, Frame.y + 3}, strTitle, 12, {1, 1, 1, 1}, TEXT_ALIGN::LEFT);

		const auto vMouse = CGameInstance::Get().Get_MouseCanvasPos();
		const bool_t bHover = vMouse.x >= Bar.x && vMouse.x < Bar.x + Bar.w && vMouse.y >= Bar.y && vMouse.y < Bar.y + Bar.h;
		const auto strHP = bHover ? format(L"{} / {}", iCurrent, iMaximum) : format(L"{:.2f}%", fRatio * 100.);
		constexpr float2_t vCenter{Bar.x + Bar.w * .5f, Bar.y + 1};

		for (const float2_t vOffset : {float2_t{-1, 0}, float2_t{1, 0}, float2_t{0, -1}, float2_t{0, 1}})
		{
			Queue_CanvasLabel(78, {vCenter.x + vOffset.x, vCenter.y + vOffset.y}, strHP, 14, {0, 0, 0, 1});
		}

		Queue_CanvasLabel(79, vCenter, strHP, 14, {1, 1, 1, 1});

		if ((pLook || iHarbor) && !bZile)
		{
			Draw_BossMeters(m_BossMeters);
			Draw_VenusCast(State);
		}

		return;
	}
}

// 원마다 같은 자막을 반복하지 않는다. 보조 표적 이름과 시전 이름은 다른 정보다.
void CLevelRaid::Draw_VenusCast(const Shared::S2C_STATE& State)
{
	for (const auto& Event : State.bossCues)
	{
		if (Event.circleIndex || Event.stage != "telegraph" || Event.hitTick <= Event.startTick ||
			State.tick < Event.startTick || State.tick >= Event.hitTick)
		{
			continue;
		}

		const auto* pPattern = Shared::Find_HarborPattern(Event.patternId);
		const auto* pRow = pPattern ? nullptr : CEffect_Venus::Find_Branch(*m_Assets, Event, State.venus.gate);
		if (!pRow && !pPattern)
		{
			continue;
		}

		const auto strName = CSpriteAsset::To_Wide(pPattern ? pPattern->name : pRow->at("name").get_ref<const string&>());
		const bool_t bRecorded = pPattern || pRow->at("source") == "recorded";
		const f32_t fProgress = f32_t(State.tick - Event.startTick) / f32_t(Event.hitTick - Event.startTick);
		constexpr SPRITE_RECT GaugeRect{Frame.x + 45, Frame.y + 59, 249, 5};
		Image("hud/meterOff", GaugeRect, 77);
		Gauge("hud/meterGold", GaugeRect, fProgress, 78);
		Queue_CanvasLabel(79, {GaugeRect.x, GaugeRect.y - 16}, strName, 13,
						  bRecorded ? float4_t{1, .83f, .44f, 1} : float4_t{.83f, .89f, 1, 1}, TEXT_ALIGN::LEFT);
		return;
	}
}

void CLevelRaid::Draw_BossLines(int iLines)
{
	// 줄 수의 자릿수가 줄어도 체력 막대 오른쪽 여백과 중앙 백분율의 기준선을 유지한다.
	Queue_CanvasLabel(79, {Bar.x + Bar.w - 4, Bar.y + 1}, L"×" + to_wstring(iLines), 14,
					  {1, 1, 1, 1}, TEXT_ALIGN::RIGHT);
}

void CLevelRaid::Draw_BossMeters(const BOSS_METERS& Meters)
{
	constexpr SPRITE_RECT Meter{Frame.x + 331, Frame.y + 44, 139, 8};
	constexpr SPRITE_RECT Strip{Frame.x + 341, Frame.y + 56, 173, 3};

	Image("hud/banner", {Frame.x + 320, Frame.y + 44, 214, 16}, 76);
	Image("hud/strip", {Frame.x + 335, Frame.y + 53, 187, 10}, 77);
	Image(Meters.fStagger ? "hud/meterBase" : "hud/meterOff", Meter, 77);
	Image(Meters.fStrip ? "hud/stripBase" : "hud/stripOff", Strip, 78);
	Gauge("hud/meterGold", Meter, Meters.fStagger.value_or(0.f), 78);
	Gauge("hud/stripOrange", Strip, Meters.fStrip.value_or(0.f), 79);
	constexpr float4_t Gold{1, .77f, .15f, 1};

	Queue_CanvasSprite(78, {Frame.x + 474, Frame.y + 42, 14, 12}, "hud/swords", {0, 0, 1, 1}, Gold);
	Queue_CanvasLabel(79, {Frame.x + 488, Frame.y + 42}, to_wstring(Meters.iDamagePercent) + L"%",
					  10, Gold, TEXT_ALIGN::LEFT);
}

// 피격 직후 수치는 곧바로 갱신하고 막대만 따라온다. 새 관문, 회복, 시각 되감기에서는 잔상을 버린다.
f64_t CLevelRaid::Update_HealthTrail(uint8_t iGate, f64_t fRatio, f64_t fNowMs)
{
	if (iGate != m_iTrailGate || fRatio > m_fTrailTarget || fRatio == 0. || fNowMs < m_fTrailStartMs)
	{
		m_iTrailGate = iGate;
		m_fTrailStartMs = fNowMs;
		m_fTrailFrom = m_fTrailTarget = fRatio;
		return fRatio;
	}

	const f64_t fProgress = clamp((fNowMs - m_fTrailStartMs) / 550., 0., 1.);
	const f64_t fCurrent = lerp(m_fTrailFrom, m_fTrailTarget, fProgress);

	if (fRatio != m_fTrailTarget)
	{
		m_fTrailFrom = fCurrent;
		m_fTrailTarget = fRatio;
		m_fTrailStartMs = fNowMs;
	}

	return fCurrent;
}

// 게임과 편집기가 같은 HUD를 그린다. 장면을 바꾸는 동안 후보 레벨의 CSpriteAsset가
// 초상화와 막대를 소유하므로 하나라도 실패하면 기존 전투의 리소스를 건드리지 않고 복구할 수 있다.
HRESULT CLevelRaid::Ready_Combat(const Shared::S2C_STATE& State)
{
	// 첫 전조부터 거울과 보석을 그리므로 레이드의 텍스처 표에 미리 올린다.
	if (FAILED(m_Assets->Load_Texture("hud/reward-book", "UI/Venus/RewardBook.png")))
	{
		return E_FAIL;
	}

	if (State.venus.gate && (FAILED(m_Assets->Load_Venus()) ||
							 FAILED(CEffect_Venus::Ready_CutIns(*m_Assets)) ||
							 FAILED(m_Assets->Load_Texture("hud/exit", "Paradox/Result/highlight.png"))))
	{
		return E_FAIL;
	}

	// 한 레벨에서 세 관문을 계속 진행한다. 전환 프레임에도 직전 공간과 다음 공간을 동시에 참조한다.
	if (State.venus.gate)
	{
		const auto Load_Map = [&](const string& strKey)
		{
			const string strPath = "Map/" + strKey + ".png";
			return m_Assets->Load_Texture(strPath, strPath);
		};

		if (FAILED(Load_Map(m_Assets->Venus_Background(1))) || FAILED(Load_Map(m_Assets->Venus_Background(1, 1, true))) ||
			FAILED(Load_Map(m_Assets->Venus_Background(3))) || FAILED(Load_Map(m_Assets->Venus_Background(3, 3))) ||
			FAILED(Load_Map("venus-actors")) || FAILED(Load_Map("venus-glass")) ||
			(Shows_RaidEntrance() && FAILED(Load_Map("venus-entry"))))
		{
			return E_FAIL;
		}
	}

	string strPortrait;

	if (State.map == "harbor")
	{
		if (FAILED(CEffect_Harbor::Ready(*m_Assets, State.map)))
		{
			return E_FAIL;
		}
		for (const string file : {"nav0", "nav1", "gauge0", "slot5", "slot91"})
		{
			const string key = "Harbor/entrance/" + file + ".png";
			if (FAILED(m_Assets->Load_Texture(key, key)))
			{
				return E_FAIL;
			}
		}
		for (int i = 0; i < 9; ++i)
		{
			const string key = "Paradox/Entrance/bridge/blue" + to_string(i) + ".png";
			if (FAILED(m_Assets->Load_Texture(key, key)))
			{
				return E_FAIL;
			}
		}
		for (const string strActor : {"rubra", "selgeiper"})
		{
			for (const string strFile : {"map.png", "portrait.png"})
			{
				const string key = "Harbor/" + strActor + "/" + strFile;
				if (FAILED(m_Assets->Load_Texture(key, key)))
				{
					return E_FAIL;
				}
			}
		}
	}
	else if (FAILED(Ready_Boss(strPortrait, m_strBossName)))
	{
		return E_FAIL;
	}

	if (State.map != "harbor" && !State.venus.gate && FAILED(m_Assets->Load_Texture("hud/boss-portrait", strPortrait)))
	{
		return E_FAIL;
	}

	const auto Load = [&](const string& strPart)
	{
		return m_Assets->Load_Texture("hud/" + strPart, "Raid/Hud/" + strPart + ".png");
	};

	for (const auto* pPart : Parts)
	{
		if (FAILED(Load(pPart)))
		{
			return E_FAIL;
		}
	}

	for (const auto* pColor : Colors)
	{
		if (FAILED(Load(pColor)))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

// 기본 관문의 초상화와 이름을 준비한다. 매 프레임 파일이나 카탈로그를 다시 찾지 않는다.
HRESULT CLevelRaid::Ready_Boss(string& strPortrait, wstring& strName)
{
	strPortrait = "Raid/michaela/portrait.png";
	strName = m_Assets->Name("warden");

	return S_OK;
}

unique_ptr<CLevelRaid> CLevelRaid::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	return unique_ptr<CLevelRaid>(new CLevelRaid(pDevice, pContext));
}

NS_END
