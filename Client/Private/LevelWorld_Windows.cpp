#include "LevelWorld.h"
#include "SceneAudio.h"
#include "UIWindow.h"
#include <dinput.h>
#include "CharacterSelection.h"
#include "GameInstance.h"
#include "LevelLoading.h"

NS_BEGIN(Client)

CLevelWorld::~CLevelWorld() = default;

// 창 교체는 입력 처리가 끝날 때까지 미룬다. 그동안 현재 창은 필드가 소유한다.
bool_t CLevelWorld::UIWindow_Open() const
{
	return bool_t(m_Window);
}
void CLevelWorld::Open_UIWindow(const string& key)
{
	if (m_Window)
	{
		CUIInputRouter::Get().Enable_Text(false);
	}

	if (key.empty())
	{
		CSceneAudio::Get().On_Window({});
		m_strWindowKey.clear();
		m_Window.reset();
		return;
	}

	// 외부에서 창을 직접 열더라도 대기 중에는 취소만, 결투 중에는 기권 확인만 허용한다.
	const auto* pState = IGameSession::Get().Get_Replication().Get_State();

	if (pState &&
		((pState->phase == "duel_queue" && key != "duel-queue") || (pState->map == "arena" && key != "duel-forfeit")))
	{
		return;
	}

	auto next = CUIWindow::Create(*this, key);

	if (next)
	{
		CSceneAudio::Get().On_Window(key);
		m_strWindowKey = key;
		m_Window = move(next);
	}
}
void CLevelWorld::Compose_UIWindows()
{
	// 클릭을 읽기 전에 서버의 최신 위상에 맞춘다. 취소 직전에 매칭되거나 기권 확인 중에
	// 승패가 결정되어도 이전 창의 버튼을 다음 위상의 명령으로 처리하지 않는다.
	const auto* pState = IGameSession::Get().Get_Replication().Get_State();

	const bool_t bArena = pState && pState->map == "arena";
	const bool_t bQueue = pState && pState->phase == "duel_queue";

	if (bQueue && m_strWindowKey != "duel-queue")
	{
		CUIInputRouter::Get().Cancel_Pointer();
		Open_UIWindow("duel-queue");
	}
	else if (!bQueue && m_Window)
	{
		const bool_t bForfeit = bArena && (pState->phase == "loading" || pState->phase == "battle");

		if (m_strWindowKey == "duel-queue" || (m_strWindowKey == "duel-forfeit" && !bForfeit) ||
			(bArena && m_strWindowKey != "duel-forfeit"))
		{
			CUIInputRouter::Get().Cancel_Pointer();
			Open_UIWindow({});
		}
	}

	if (m_Window)
	{
		m_Window->Compose();
	}

	const auto notice = IGameSession::Get().Get_Replication().Get_RecentNotice();

	// 레이드의 전투와 정산 화면에 이전 창의 알림이나 중복 보상 문구를 덮지 않는다.
	if (!notice.empty() && !(pState && pState->venus.gate))
	{
		// 상점 전체 화면을 포함해 가장 앞에서 읽을 수 있게 공통 캔버스에 올린다.
		constexpr int layer = 20000;

		// 대전의 상단 80픽셀은 양쪽 체력과 남은 시간 표시가 차지한다.
		const f32_t fTop = bArena ? 90.f : 8.f;

		Queue_CanvasSprite(layer, {310, fTop, 660, 44}, {}, {0, 0, 1, 1}, {.62f, .53f, .33f, .95f},
						   Engine::VTXTEX_PASS::COLOR);
		Queue_CanvasSprite(layer + 1, {311, fTop + 1, 658, 42}, {}, {0, 0, 1, 1}, {.071f, .055f, .039f, .95f},
						   Engine::VTXTEX_PASS::COLOR);
		Queue_CanvasLabel(layer + 2, {640, fTop + 10}, CSpriteAsset::To_Wide(notice), 16, {.953f, .953f, .91f, 1});
	}
}
// I/U는 생성 전 체험에서 차단한다. 마을·수련장의 K는 브레이커 분기 선택 또는 귀검사 스킬 조회를 연다.
// Esc는 같은 필드 레벨 안에서도 서버의 전투/결과 위상에 따라 다른 창을 연다.
const char* Read_FieldWindowShortcut(const Shared::S2C_STATE& state)
{
	const auto& game = Engine::CGameInstance::Get();

	if (state.map == "arena")
	{
		const bool_t bCanForfeit = state.phase == "loading" || state.phase == "battle";

		return bCanForfeit && game.Is_KeyDown(DIK_ESCAPE) ? "duel-forfeit" : nullptr;
	}

	if (state.phase == "duel_queue")
	{
		return "duel-queue";
	}

	if (game.Is_KeyDown(DIK_ESCAPE))
	{
		return state.phase == "town" || state.phase == "battle" ? "menu" : "settings";
	}

	if ((state.phase == "town" || state.phase == "battle") && game.Is_KeyDown(DIK_M))
	{
		return "character";
	}

	if (!state.trial && state.phase == "town")
	{
		if (game.Is_KeyDown(DIK_N))
		{
			return "worldmap";
		}

		if (state.venus.harborLobby && game.Is_KeyDown(DIK_INSERT))
		{
			return "party";
		}

		if (state.venus.lobby && game.Is_KeyDown(DIK_INSERT))
		{
			return state.venus.leader.empty() ? "party" : "venus";
		}

		if (game.Is_KeyDown(DIK_P))
		{
			return "duel";
		}

		if (game.Is_KeyDown(DIK_B))
		{
			return "auction";
		}

		if (game.Is_KeyDown(DIK_F5))
		{
			return "shop";
		}

		if (game.Is_KeyDown(DIK_T))
		{
			return "trade";
		}
	}

	if (!state.trial && game.Is_KeyDown(DIK_I))
	{
		return "inventory";
	}

	if (!state.trial && game.Is_KeyDown(DIK_U))
	{
		return "avatar";
	}

	if ((state.phase == "town" || (state.phase == "battle" && state.practice)) &&
		game.Is_KeyDown(DIK_K))
	{
		return "tree";
	}

	return nullptr;
}
bool_t CLevelWorld::Handle_UIWindows()
{
	// 판단 1. 초대가 도착한 프레임의 클릭을 새 창의 수락으로 해석하지 않는다.
	// 이미 열어 둔 교환창은 상대가 제안을 바꿔도 내 미제출 금액과 아이템 선택을 보존한다.
	const auto& replication = IGameSession::Get().Get_Replication();

	if (m_iTradeRevision != replication.Get_TradeRevision())
	{
		m_iTradeRevision = replication.Get_TradeRevision();

		const auto& trade = replication.Get_Trade();
		const auto* pState = replication.Get_State();

		if (pState && pState->phase == "town" && trade && trade->state != Shared::TRADE_STATE::CLOSED &&
			m_strWindowKey != "trade")
		{
			Open_UIWindow("trade");
			return true;
		}
	}

	if (m_Window)
	{
		m_Window->Handle_Input();

		const auto next = m_Window->Next_Window();

		if (next && *next == "return-slots")
		{
			auto loading = CLevelLoading::Create(m_pDevice, m_pContext, LEVEL::LOBBY);

			if (loading && SUCCEEDED(Engine::CGameInstance::Get().Request_ChangeLevel(Engine::To_Index(LEVEL::LOADING),
																					  move(loading))))
			{
				CCharacterSelection::Get().returnToSlots = true;

				// 로비 초기화가 현재 세션의 Connect_Default를 호출한다. 슬롯 이동 중에는 기존 계정을 유지한다.
				Open_UIWindow({});
			}
		}
		else if (next)
		{
			Open_UIWindow(*next);
		}

		return true;
	}

	const auto* state = IGameSession::Get().Get_Replication().Get_State();

	if (!state || CUIInputRouter::Get().Accepts_Text() || !Accepts_GameInput())
	{
		return false;
	}

	if (const char* key = Read_FieldWindowShortcut(*state))
	{
		Open_UIWindow(key);
	}

	return bool_t(m_Window);
}

NS_END
