#include "LevelDungeon.h"
#include "LevelVillage.h"
#include "GameInstance.h"
#include <dinput.h>

NS_BEGIN(Client)

static bool_t Is_ParadoxVictory(const Shared::S2C_STATE& State)
{
	return State.phase == "victory" && State.paradox && State.paradox->gate > 0 &&
		   State.paradox->gate <= Shared::PARADOX_GATE_COUNT;
}

static uint64_t Item_Count(const Shared::PLAYER_PROFILE& Profile, const string& strItem)
{
	for (const auto& Entry : Profile.items)
	{
		if (Entry.item == strItem)
		{
			return Entry.quantity;
		}
	}

	return 0;
}

CLevelDungeon::CLevelDungeon(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CLevelCombat(pDevice, pContext, LEVEL::DUNGEON)
{
}

void CLevelDungeon::On_StateRoute(const Shared::S2C_STATE& State)
{
	if (!m_iBridgeChannel && State.paradox && State.paradox->gate)
	{
		// 직접 입장한 세션에는 이전에 선택한 지역 번호가 없다.
		m_iBridgeChannel = 73;
	}

	if (m_Result.eStep == RESULT_STEP::RETURNING || m_Result.eStep == RESULT_STEP::ENTERING ||
		m_Result.eStep == RESULT_STEP::RETURN_ERROR)
	{
		Route_Return(State);
		return;
	}

	if (!Is_ParadoxVictory(State))
	{
		if (m_Result.iCard)
		{
			m_Result = {};
		}

		Route_Destination(State);
		return;
	}

	if (m_Result.eStep == RESULT_STEP::PICKUP || m_Result.eStep == RESULT_STEP::FAILED)
	{
		Check_Pickup(State);
	}
	else if (m_Result.eStep == RESULT_STEP::REVEAL && GetTickCount64() >= m_Result.iDeadlineMs)
	{
		m_Result.eStep = RESULT_STEP::CONTINUE_MENU;
	}
}

bool_t CLevelDungeon::Accepts_GameInput() const
{
	// 공통 X 획득과 ESC 창은 카드 선택을 건너뛸 수 없다. 실패 시에는 I로 가방을 확인할 수 있다.
	const auto* pState = IGameSession::Get().Get_Replication().Get_State();

	return CLevelCombat::Accepts_GameInput() && (!pState || !Is_ParadoxVictory(*pState)) && !m_Result.iRetryGate;
}

void CLevelDungeon::Draw_CombatHUD(const Shared::S2C_STATE& State, f64_t)
{
	Draw_HUD(State);

	if (Is_ParadoxVictory(State))
	{
		if (m_Result.eStep == RESULT_STEP::CONTINUE_MENU || m_Result.eStep == RESULT_STEP::RETURNING)
		{
			Bind({0, 0, 1280, 720}, {COMBAT_ACTION::SURFACE}, 90);
			Draw_Continue();
		}
		else
		{
			Draw_Cards(State, m_Result);
		}

		return;
	}

	if (State.paradox && State.paradox->gate && State.phase == "battle")
	{
		const auto& Gate = *State.paradox;
		const auto& Look = m_Assets->Paradox_Look(Gate.gate);
		const auto iSeconds = (Gate.ticksLeft + Shared::TICKS_PER_SECOND - 1) / Shared::TICKS_PER_SECOND;
		const auto Time = to_wstring(100 + iSeconds / 60).substr(1) + L":" +
			to_wstring(100 + iSeconds % 60).substr(1);
		const auto Draw = [&](const string& Key, Engine::SPRITE_RECT Rect, int iLayer)
		{
			if (SUCCEEDED(m_Assets->Load_Texture(Key, CSpriteAsset::To_Wide(Key))))
			{
				Image(Key, Rect, iLayer);
			}
		};

		// 오른쪽 위 미니맵에는 서버의 남은 틱과 실제 입장한 층만 표시한다.
		Draw("Paradox/Board/mini/1.png", {1121, 25, 154, 115}, 75);
		Fill({1122, 2, 153, 22}, {.02f, .02f, .03f, .78f}, 75);
		Label(Look.strTitle, {1113, 2, 167, 22}, 14, 77, {1, .88f, .64f, 1});
		Label(Time, {1126, 29, 142, 24}, 16, 77, {1, .85f, .57f, 1});
		Draw("Paradox/Board/mini/2.png", {1183, 61, 30, 30}, 77);
		Label(to_wstring(Shared::Paradox_Page(Gate.gate)) + L"구역  " + to_wstring(Shared::Paradox_Floor(Gate.gate)) + L"층",
			{1125, 105, 146, 24}, 14, 78, {1, .85f, .57f, 1});

		const auto Boss = find_if(State.enemies.begin(), State.enemies.end(),
			[](const auto& Actor) { return Actor.kind == "warden" && Actor.maxHp > 0; });

		if (Boss != State.enemies.end())
		{
			const auto iHP = clamp(Boss->hp, 0, Boss->maxHp);
			const auto iCurrent = Shared::Pve_CombatValue(iHP);
			const auto iMaximum = Shared::Pve_CombatValue(Boss->maxHp);
			const f64_t fRatio = static_cast<f64_t>(iCurrent) / iMaximum;
			const f32_t fHP = static_cast<f32_t>(fRatio);

			// 디소와 난티아는 한 HP를 공유한다. 몸과 초상을 같은 시점에 바꾼다.
			const size_t iBoss = Look.BossIndex(iHP, Boss->maxHp);
			constexpr SPRITE_RECT Bar{57, 109, 489, 20};

			Draw("Raid/Hud/frame.png", {16, 87, 534, 65}, 75);

			if (iBoss < Look.RecordedPortraits.size())
			{
				Draw(Look.RecordedPortraits[iBoss], {28, 106, 24, 24}, 76);
			}

			const string strHP = "Paradox/Board/hp/17.png";

			if (SUCCEEDED(m_Assets->Load_Texture(strHP, CSpriteAsset::To_Wide(strHP))))
			{
				Gauge(strHP, Bar, fHP, 77);
			}

			const auto& strName = iBoss < Look.BossNames.size() ? Look.BossNames[iBoss] : Look.strRecordedNames;

			Queue_CanvasLabel(79, {Bar.x + 2, 90}, L"Lv145 보스- " + strName, 12, {1, 1, 1, 1}, TEXT_ALIGN::LEFT);
			const auto vMouse = CGameInstance::Get().Get_MouseCanvasPos();
			const bool_t bHover = vMouse.x >= Bar.x && vMouse.x < Bar.x + Bar.w && vMouse.y >= Bar.y && vMouse.y < Bar.y + Bar.h;
			Label(bHover ? format(L"{} / {}", iCurrent, iMaximum) : format(L"{:.2f}%", fRatio * 100.), Bar, 15, 79);
		}
	}

	if (State.phase != "battle")
	{
		Draw_Result(State, State.phase == "roomClear");
	}
}

void CLevelDungeon::Handle_CombatKeys(const Shared::S2C_STATE& State)
{
	if (Is_ParadoxVictory(State))
	{
		auto& Game = Engine::CGameInstance::Get();

		if (const int iCard = Read_CardKey())
		{
			Activate(State, {COMBAT_ACTION::RESULT_CARD, iCard});
			return;
		}

		if (Game.Is_KeyDown(DIK_F10))
		{
			Activate(State, {COMBAT_ACTION::PARADOX_RETRY});
		}
		else if (Game.Is_KeyDown(DIK_F12))
		{
			Activate(State, {COMBAT_ACTION::TOWN});
		}
		else if (Game.Is_KeyDown(DIK_RETURN) || Game.Is_KeyDown(DIK_NUMPADENTER))
		{
			Activate(State, {COMBAT_ACTION::RESULT_CONTINUE});
		}
		else if (Game.Is_KeyDown(DIK_ESCAPE))
		{
			m_Result.bConfirmLeave = false;
		}
		else if (m_Result.eStep == RESULT_STEP::FAILED && Game.Is_KeyDown(DIK_I))
		{
			m_Result.bConfirmLeave = false;
			Open_UIWindow("inventory");
		}

		return;
	}

	if (State.phase != "roomClear")
	{
		CLevelCombat::Handle_CombatKeys(State);
		return;
	}

	if (Engine::CGameInstance::Get().Is_KeyDown(DIK_RETURN))
	{
		Activate(State, {COMBAT_ACTION::NEXT});
	}
}

void CLevelDungeon::Activate(const Shared::S2C_STATE& State, const COMBAT_CLICK& Hit)
{
	if (Is_ParadoxVictory(State))
	{
		if (Hit.action == COMBAT_ACTION::RESULT_CARD)
		{
			Select_Card(State, Hit.index);
		}
		else if (Hit.action == COMBAT_ACTION::RESULT_CONTINUE && m_Result.eStep == RESULT_STEP::REVEAL)
		{
			m_Result.eStep = RESULT_STEP::CONTINUE_MENU;
		}
		else if (Hit.action == COMBAT_ACTION::PARADOX_RETRY || Hit.action == COMBAT_ACTION::TOWN)
		{
			Leave_Result(State, Hit.action == COMBAT_ACTION::PARADOX_RETRY);
		}

		return;
	}

	if (Hit.action != COMBAT_ACTION::NEXT)
	{
		CLevelCombat::Activate(State, Hit);
		return;
	}

	// 클릭은 이전 프레임의 버튼에서 왔다. 서버가 이미 다음 방으로 이동했다면 다시 요청하지 않는다.
	if (State.phase == "roomClear")
	{
		IGameSession::Get().Send(Shared::C2S_NEXT_STAGE{});
	}
}

void CLevelDungeon::Draw_Continue()
{
	const bool_t bReady = m_Result.eStep == RESULT_STEP::CONTINUE_MENU;
	Draw_ReturnMenu(32.f, bReady ? RETURN_MENU::RETRY : RETURN_MENU::LEAVING);

	if (!m_Result.strMessage.empty())
	{
		Fill({843, 146, 430, 35}, {.02f, .03f, .05f, .83f}, 95);
		Label(m_Result.strMessage, {843, 146, 430, 35}, 15, 96, {1, .83f, .52f, 1});
	}
}

void CLevelDungeon::Select_Card(const Shared::S2C_STATE& State, int iCard)
{
	auto& Result = m_Result;

	if (iCard < 1 || iCard > 4 || (Result.iCard && iCard != Result.iCard) ||
		(Result.eStep != RESULT_STEP::SELECT && Result.eStep != RESULT_STEP::FAILED))
	{
		return;
	}

	Result.bConfirmLeave = false;

	if (!Result.Pending.id.empty())
	{
		// 지연 응답이 와서 ID가 사라졌는데 수량까지 확인하지 못했으면 다음 물건으로 넘어가지 않는다.
		if (none_of(State.drops.begin(), State.drops.end(), [&](const auto& Drop) { return Drop.id == Result.Pending.id; }))
		{
			return;
		}
	}

	Result.iCard = iCard;
	Result.strMessage.clear();

	if (State.drops.empty())
	{
		Reveal_Card(Result, iCard);
		return;
	}

	// 번호는 결과를 표시할 열만 고른다. 보상 종류·수량·골드·소유자는 이미 서버가 결정했다.
	if (Result.Pending.id.empty())
	{
		Result.Pending = State.drops.front();
		Result.iBeforeCount = Item_Count(State.profile, Result.Pending.item);
		Result.iBeforeGold = State.profile.gold;
	}

	auto& Session = IGameSession::Get();
	Result.iNotice = Session.Get_Replication().Get_NoticeRevision();

	if (Result.Pending.id.empty() || !Session.Send(Shared::C2S_PICKUP{Result.Pending.id}))
	{
		Result.eStep = RESULT_STEP::FAILED;
		Result.strMessage = L"전리품 수령 요청을 보내지 못했습니다.";
		return;
	}

	Result.eStep = RESULT_STEP::PICKUP;
	Result.iDeadlineMs = GetTickCount64() + 6000;
}

void CLevelDungeon::Check_Pickup(const Shared::S2C_STATE& State)
{
	auto& Result = m_Result;
	const auto& Pending = Result.Pending;
	const auto& Replication = IGameSession::Get().Get_Replication();

	if (Pending.id.empty() || any_of(State.drops.begin(), State.drops.end(),
		[&](const auto& Drop) { return Drop.id == Pending.id; }))
	{
		if (Result.eStep == RESULT_STEP::PICKUP)
		{
			if (Replication.Get_NoticeRevision() != Result.iNotice && !Replication.Get_Notice().empty())
			{
				Result.eStep = RESULT_STEP::FAILED;
				Result.strMessage = CSpriteAsset::To_Wide(Replication.Get_Notice());
			}
			else if (GetTickCount64() >= Result.iDeadlineMs)
			{
				Result.eStep = RESULT_STEP::FAILED;
				Result.strMessage = L"전리품 수령 응답이 늦어지고 있습니다.";
			}
		}

		return;
	}

	const auto iCount = Item_Count(State.profile, Pending.item);

	if (!Pending.qty || iCount < Result.iBeforeCount || iCount - Result.iBeforeCount != Pending.qty ||
		State.profile.gold < Result.iBeforeGold || State.profile.gold - Result.iBeforeGold != Pending.gold)
	{
		Result.eStep = RESULT_STEP::FAILED;
		Result.strMessage = L"가방과 골드의 변동을 확인할 수 없습니다.";
		return;
	}

	Result.Items[Pending.item] += Pending.qty;
	Result.iGold += Pending.gold;
	Result.Pending = {};
	Result.eStep = RESULT_STEP::SELECT;
	Select_Card(State, Result.iCard);
}

void CLevelDungeon::Leave_Result(const Shared::S2C_STATE& State, bool_t bRetry)
{
	auto& Result = m_Result;

	if (Result.eStep == RESULT_STEP::FAILED && !bRetry)
	{
		if (!Result.bConfirmLeave)
		{
			Result.bConfirmLeave = true;
			return;
		}
	}
	else if (Result.eStep != RESULT_STEP::CONTINUE_MENU)
	{
		return;
	}

	Result.bConfirmLeave = false;

	// F10은 별도의 결제 확인이 없으므로 이 관문의 실제 돌파 기록이 있을 때만 무료로 재도전한다.
	if (bRetry && !Shared::Is_ParadoxCleared(State.paradox->gate, State.paradox->cleared))
	{
		Result.strMessage = L"돌파 기록을 확인할 수 없습니다. 마을에서 다시 입장하세요.";
		return;
	}

	auto& Session = IGameSession::Get();

	if (!Session.Send(Shared::C2S_RETURN_TOWN{}))
	{
		Result.strMessage = L"마을 복귀 요청을 보내지 못했습니다.";
		return;
	}

	Result.iRetryGate = bRetry ? State.paradox->gate : 0;
	Result.eStep = RESULT_STEP::RETURNING;
	Result.iNotice = Session.Get_Replication().Get_NoticeRevision();
	Result.iDeadlineMs = GetTickCount64() + 6000;
	Result.strMessage.clear();
}

void CLevelDungeon::Route_Return(const Shared::S2C_STATE& State)
{
	auto& Result = m_Result;
	auto& Session = IGameSession::Get();

	const auto& Replication = Session.Get_Replication();
	const auto iNow = GetTickCount64();
	const bool_t bRejected = Replication.Get_NoticeRevision() != Result.iNotice && !Replication.Get_Notice().empty();

	if (Is_ParadoxVictory(State))
	{
		if (Result.eStep == RESULT_STEP::RETURNING && (bRejected || iNow >= Result.iDeadlineMs))
		{
			Result.iRetryGate = 0;
			Result.eStep = Result.Pending.id.empty() ? RESULT_STEP::CONTINUE_MENU : RESULT_STEP::FAILED;
			Result.strMessage = bRejected ? CSpriteAsset::To_Wide(Replication.Get_Notice()) :
											L"마을 복귀 응답이 늦어지고 있습니다.";
		}

		return;
	}

	// F10도 마을 응답이 먼저다. 같은 방에 있는 동안 반복 전송하지 않고 실제 재입장 검사는 서버가 한다.
	if (State.phase == "town" && Result.iRetryGate)
	{
		if (Result.eStep == RESULT_STEP::RETURNING)
		{
			if (!State.paradox || State.paradox->gate || !Shared::Is_ParadoxCleared(Result.iRetryGate, State.paradox->cleared))
			{
				Result.strMessage = L"관문 입장 조건을 확인할 수 없어 마을로 돌아갑니다.";
			}
			else if (!Session.Send(Shared::Paradox_Enter(Result.iRetryGate)))
			{
				Result.strMessage = L"재도전 요청을 보내지 못해 마을로 돌아갑니다.";
			}
			else
			{
				Result.eStep = RESULT_STEP::ENTERING;
				Result.iDeadlineMs = iNow + 6000;
				Result.iNotice = Replication.Get_NoticeRevision();
				return;
			}

			Result.eStep = RESULT_STEP::RETURN_ERROR;
			Result.iDeadlineMs = iNow + 2000;
		}
		else if (Result.eStep == RESULT_STEP::ENTERING)
		{
			if (!bRejected && iNow < Result.iDeadlineMs)
			{
				return;
			}

			Result.strMessage = bRejected ? CSpriteAsset::To_Wide(Replication.Get_Notice()) :
											L"재도전 응답이 늦어 마을로 돌아갑니다.";
			Result.eStep = RESULT_STEP::RETURN_ERROR;
			Result.iDeadlineMs = iNow + 2000;
		}

		if (iNow < Result.iDeadlineMs)
		{
			Fill({350, 320, 580, 46}, {.025f, .04f, .07f, .9f}, 94);
			Label(Result.strMessage, {350, 320, 580, 46}, 18, 95);
			return;
		}
	}

	Result = {};
	Route_Destination(State);
}

void CLevelDungeon::Route_Destination(const Shared::S2C_STATE& State)
{
	// F10은 중간 마을 응답을 Route_Return에서 소비한다. 최종 귀환만 다리에서 시작한다.
	if (!m_Changing && m_iBridgeChannel && State.phase == "town" && !State.venus.lobby && !State.trial)
	{
		Request_Level(LEVEL::VILLAGE, CLevelVillage::Create(m_pDevice, m_pContext, m_iBridgeChannel));
		return;
	}

	CLevelCombat::On_StateRoute(State);
}

unique_ptr<CLevelDungeon> CLevelDungeon::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext,
												int iBridgeChannel)
{
	auto pDungeon = unique_ptr<CLevelDungeon>(new CLevelDungeon(pDevice, pContext));
	pDungeon->m_iBridgeChannel = iBridgeChannel;
	return pDungeon;
}

NS_END
