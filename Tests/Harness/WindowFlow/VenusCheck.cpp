#include "WindowFlowFixture.h"
#include "GraphicDevice.h"
#include "Renderer.h"
#include "PrototypeManager.h"
#include "Character.h"
#include "UIWorldMap.h"
#include "LevelRaid.h"
#include "UIInventory.h"
#include "../../Test_Defines.h"

using namespace Client;
using namespace Engine;

#define REQUIRE(expr)                                                                                                  \
	do                                                                                                                 \
	{                                                                                                                  \
		if (!(expr))                                                                                                   \
		{                                                                                                              \
			std::printf("Raid check failed at %d: %s\n", __LINE__, #expr);                                             \
			return false;                                                                                              \
		}                                                                                                              \
	} while (false)

bool CWindowFlowFixture::Check_Venus(CLevelWorld& town, uint16_t port, uint16_t udp, const Capture& capture)
{
	using enum Client::WINDOW_ACTION;
	using Action = Shared::VENUS_ACTION;
	auto& main = CNetworkManager::Get();
	CNetworkManager peer;
	const auto& mine = main.Get_Replication();
	const auto& other = peer.Get_Replication();

	// 방이 바뀌는 중에는 이전 장면을 갱신하지 않는다. 두 TCP 연결의 새 상태가 도착한 뒤 해당 레벨을 그린다.
	const auto wait = [&](auto ready)
	{
		const auto deadline = GetTickCount64() + 6500;

		do
		{
			main.Tick();
			peer.Tick();

			if (main.Get_Status() == CNetworkManager::STATUS::FAILED ||
				peer.Get_Status() == CNetworkManager::STATUS::FAILED)
			{
				return false;
			}

			if (ready())
			{
				return true;
			}

			Sleep(4);
		} while (GetTickCount64() < deadline);

		return false;
	};
	const auto both = [&](auto ready)
	{
		return wait(
			[&]
			{
				const auto* a = mine.Get_State();
				const auto* b = other.Get_State();

				return a && b && ready(*a, *b);
			});
	};
	const auto inTown = [&](bool lobby)
	{
		return both(
			[&](const auto& a, const auto& b)
			{
				return a.phase == "town" && b.phase == "town" && a.venus.lobby == lobby && b.venus.lobby == lobby &&
					   a.players.size() == 2 && b.players.size() == 2;
			});
	};
	const auto clickTown = [&](float x, float y)
	{
		Frame(town, x, y);
		Frame(town, x, y, true);
		Frame(town, x, y);
		Frame(town);
	};

	// p2의 0번 저장 칸은 다음 거래·결투 검사의 브레이커가 사용한다. 검귀는 1번 칸에 생성한다.
	REQUIRE(peer.Connect("127.0.0.1", port, udp));
	REQUIRE(wait(
		[&]
		{
			return peer.Get_Status() == CNetworkManager::STATUS::ONLINE;
		}));
	REQUIRE(peer.Send(Shared::C2S_TRIAL{"p2", "cain", 1, uint8_t{2}}));
	REQUIRE(wait(
		[&]
		{
			return other.Get_State() && other.Get_State()->trial && other.Get_State()->phase == "battle";
		}));
	REQUIRE(peer.Send(Shared::C2S_CREATE_CHARACTER{"검귀모험가"}));
	REQUIRE(inTown(false));
	REQUIRE(other.Get_State()->job == 2 && other.Get_State()->profile.created);

	const auto leader = mine.Get_State()->me;
	const auto guest = other.Get_State()->me;
	REQUIRE(leader != guest);

	// 상점 필터를 바꿔도 주문하는 품목은 표시 행의 순번이 아니라 실제 카탈로그의 ID다.
	town.Open_UIWindow("shop-arms");
	REQUIRE(Click(town, NPC_CATEGORY, 1) && Click(town, SELECT_WEAPON, 7));
	REQUIRE(Click(town, BUY, 7) && Drain_Purchase(town, "odyssey"));
	town.Open_UIWindow({});
	Frame(town, 2, 2, false, 'I');
	Frame(town);

	auto* weaponBag = dynamic_cast<CUIInventory*>(town.m_Window.get());
	REQUIRE(weaponBag && Click(town, BAG_TAB, 1));

	const auto& items = weaponBag->m_Data.at("items");
	REQUIRE(
		weaponBag->Show_InTab(items.at(7)) && !weaponBag->Show_InTab(items.at(0)) &&
		!weaponBag->Show_InTab(items.at(9)));
	REQUIRE(
		std::find(weaponBag->m_BagCells.begin(), weaponBag->m_BagCells.end(), "odyssey") !=
		weaponBag->m_BagCells.end());

	town.Open_UIWindow({});
	REQUIRE(main.Send(Shared::C2S_EQUIP{"odyssey"}));
	REQUIRE(wait(
		[&]
		{
			return mine.Get_State()->profile.weapon == "odyssey";
		}));
	Frame(town);
	Frame(town, 2, 2, false, VK_ESCAPE);
	Frame(town);
	REQUIRE(town.m_strWindowKey == "menu" && Click(town, MENU_PICK, 32));

	// Esc 메뉴와 N은 같은 지도다. 알림이 뜨면 뒤쪽 슬롯과 미궁 단축키는 눌리지 않는다.
	const auto travelPrompt = [&]
	{
		if (!town.m_Window || town.m_strWindowKey != "worldmap")
		{
			return false;
		}

		const auto& buttons = town.m_Window->m_Buttons;

		return buttons.size() == 3 &&
			   std::any_of(
				   buttons.begin(),
				   buttons.end(),
				   [](const auto& button)
				   {
					   return button.action == VENUS_TRAVEL && button.index == 1 && button.rect.Contains({606, 430});
				   }) &&
			   std::count_if(
				   buttons.begin(),
				   buttons.end(),
				   [](const auto& button)
				   {
					   return button.action == CLOSE_PANEL;
				   }) == 2;
	};

	REQUIRE(town.m_strWindowKey == "worldmap");
	REQUIRE(capture(town, L"venus-worldmap.png", L"월드맵(N)", {108, 90, 290, 296}));
	REQUIRE(Click(town, VENUS_TRAVEL, 0) && travelPrompt());
	REQUIRE(capture(town, L"venus-confirm.png", L"선택한 지역으로 이동하시겠습니까?", {482, 264, 798, 456}));
	clickTown(218, 266);
	Frame(town, 2, 2, false, 'P');
	Frame(town);
	REQUIRE(travelPrompt() && !mine.Get_State()->venus.lobby);
	Frame(town, 2, 2, false, VK_ESCAPE);
	Frame(town);
	REQUIRE(!travelPrompt() && town.m_strWindowKey == "worldmap" && !mine.Get_State()->venus.lobby);
	Frame(town, 2, 2, false, VK_RETURN);
	Frame(town);
	REQUIRE(travelPrompt() && Click(town, CLOSE_PANEL, 1));
	REQUIRE(!travelPrompt() && town.m_strWindowKey == "worldmap" && !mine.Get_State()->venus.lobby);

	// 실제 세 번째 즐겨찾기 좌표로 알림을 다시 열고 확인 버튼으로만 이동한다.
	clickTown(218, 266);
	REQUIRE(travelPrompt() && Click(town, VENUS_TRAVEL, 1));
	REQUIRE(peer.Send(Shared::C2S_VENUS{Action::TRAVEL}));
	REQUIRE(inTown(true));

	// 외부 채팅창에 이력을 표시하는 경우 게임 화면에는 별도 대화 미리보기도 없다.
	auto& input = CUIInputRouter::Get();
	const bool showPreview = input.Shows_ChatPreview();
	input.Show_ChatPreview(false);
	Frame(town);
	REQUIRE(!town.m_Window && town.m_Actors.contains(leader) && town.m_Actors.contains(guest));
	REQUIRE(capture(town, L"venus-town.png", L"베누스", {1056, 2, 1277, 26}));
	clickTown(1120, 14);
	Frame(town);
	REQUIRE(town.m_Window && town.m_strWindowKey == "channel");
	REQUIRE(capture(town, L"venus-channel.png", L"채널선택", {550, 63, 729, 85}));
	for (const auto& button : town.m_Window->m_Buttons)
	{
		REQUIRE(button.action != PARADOX_OPEN);
	}
	Frame(town, 2, 2, false, VK_ESCAPE);
	Frame(town);
	REQUIRE(!town.m_Window && mine.Get_State()->venus.lobby);

	// 테아스 위와 아래에 있던 단축키 박스가 클릭을 가로채지 않는다.
	for (const auto x : {80.f, 207.f, 310.f})
	{
		clickTown(x, 300);
		REQUIRE(!town.m_Window && !input.Take_ChatRequest());
	}

	clickTown(74, 604);
	REQUIRE(!town.m_Window);
	input.Show_ChatPreview(showPreview);

	const auto rewardVisible = [&]
	{
		for (size_t i = 0; i < town.m_UsedOverlays; ++i)
		{
			const auto& item = town.m_Overlays[i];

			if (!item->Is_Text() && item->m_Quad.strTexture == "venus.silk")
			{
				return true;
			}
		}

		return false;
	};

	REQUIRE(rewardVisible());
	clickTown(1255, 49);
	REQUIRE(!rewardVisible());
	clickTown(1255, 49);
	REQUIRE(rewardVisible());
	Frame(town, 1100, 232);
	REQUIRE(capture(town, L"venus-rewards.png", L"조각난 찬사의 비단 1개", {846, 198, 1067, 259}));

	// 포털만 열었다 닫아도 파티를 만들지 않는다. 카드 선택 뒤에는 결성 승인을 먼저 받은 다음 한 번만 입장한다.
	clickTown(762, 213);
	REQUIRE(town.m_strWindowKey == "venus");
	Frame(town, 2, 2, false, VK_ESCAPE);
	Frame(town);
	REQUIRE(!town.m_Window && mine.Get_State()->venus.leader.empty());
	clickTown(762, 213);
	REQUIRE(Click(town, VENUS_START, 1));
	REQUIRE(wait(
		[&]
		{
			return mine.Get_State() && mine.Get_State()->venus.leader == leader;
		}));
	Frame(town);
	REQUIRE(both(
		[&](const auto& a, const auto& b)
		{
			return a.phase == "battle" && a.venus.gate == 1 && a.venus.difficulty == 1 && a.players.size() == 1 &&
				   b.phase == "town" && b.venus.lobby && b.players.size() == 1 && b.venus.leader.empty();
		}));
	REQUIRE(main.Send(Shared::C2S_RETURN_TOWN{}));
	REQUIRE(inTown(true));
	CUIInputRouter::Get().Reset();
	town.Open_UIWindow({});
	Frame(town);
	REQUIRE(mine.Get_State()->venus.leader.empty());
	std::puts("PASS solo Venus portal, cancel, create acknowledgement, difficulty 1, isolated peer and return");

	clickTown(100, 20);
	REQUIRE(town.m_strWindowKey == "party" && Click(town, VENUS_CREATE));
	REQUIRE(wait(
		[&]
		{
			return mine.Get_State() && mine.Get_State()->venus.leader == leader;
		}));
	Frame(town);
	REQUIRE(capture(town, L"venus-invite.png", L"검귀모험가", {425, 248, 914, 355}));
	REQUIRE(Click(town, VENUS_INVITE, 2));
	REQUIRE(wait(
		[&]
		{
			return other.Get_State() && other.Get_State()->venus.inviteFrom == leader;
		}));
	REQUIRE(peer.Send(Shared::C2S_VENUS{Action::ACCEPT}));

	const auto joined = [&](const auto& party)
	{
		const auto& ids = party.members;

		return party.leader == leader && ids.size() == 2 && std::find(ids.begin(), ids.end(), leader) != ids.end() &&
			   std::find(ids.begin(), ids.end(), guest) != ids.end();
	};

	REQUIRE(both(
		[&](const auto& a, const auto& b)
		{
			return joined(a.venus) && joined(b.venus) && b.venus.inviteFrom.empty();
		}));
	Frame(town);
	REQUIRE(capture(town, L"venus-party.png", L"2 / 4", {554, 178, 914, 212}));
	Frame(town, 2, 2, false, VK_ESCAPE);
	REQUIRE(!town.m_Window);

	clickTown(762, 213);
	REQUIRE(town.m_strWindowKey == "venus");
	Frame(town, 640, 626);
	REQUIRE(town.m_Window);

	for (int i = 1; i <= 3; ++i)
	{
		const auto& buttons = town.m_Window->m_Buttons;
		REQUIRE(
			std::any_of(
				buttons.begin(),
				buttons.end(),
				[i](const auto& button)
				{
					return button.action == VENUS_START && button.index == i &&
						   button.rect.Contains({350 + 290 * (i - 1), 626});
				}));
	}

	REQUIRE(capture(town, L"venus-difficulty.png", L"2인 파티", {225, 295, 1055, 650}));

	constexpr uint8_t difficulty = 2;
	REQUIRE(Click(town, VENUS_START, difficulty));

	const auto inBattle = [&](const Shared::S2C_STATE& state)
	{
		return state.phase == "battle" && Get_WorldLevel(state) == LEVEL::RAID && joined(state.venus) &&
			   state.venus.gate == 1 && state.venus.difficulty == difficulty && state.players.size() == 2 &&
			   !state.venus.rewarded;
	};

	REQUIRE(both(
		[&](const auto& a, const auto& b)
		{
			return inBattle(a) && inBattle(b) && a.map == b.map;
		}));

	// 결투장 검사와 같이 하네스의 마을은 유지한 채 제품 레이드 레벨로 실제 두 배우를 그린다.
	REQUIRE(!town.m_Window);

	auto& graphics = *CGameInstance::Get().m_pGraphicDevice;
	auto raid = CLevelRaid::Create(graphics.Get_Device(), graphics.Get_Context());
	REQUIRE(raid && SUCCEEDED(raid->Initialize()));
	CUIInputRouter::Get().Reset();
	Frame(*raid);
	REQUIRE(raid->m_Actors.contains(leader) && raid->m_Actors.contains(guest));
	REQUIRE(capture(*raid, L"venus-gate1.png", L"자조하는 세레이나", {24, 8, 558, 72}));

	std::optional<Shared::S2C_STATE> sample;

	if (GetEnvironmentVariableW(L"WINDOWFLOW_SCREENSHOTS", nullptr, 0))
	{
		sample = *mine.Get_State();
	}

	// 기존 전투 중 귀환 버튼 자리를 눌러도 이동하지 않는다. 두 테스트 연결은 명시적으로 퇴장한다.
	Frame(*raid, 1188, 36, true);
	Frame(*raid, 1188, 36);
	REQUIRE(mine.Get_State() && mine.Get_State()->phase == "battle");
	REQUIRE(main.Send(Shared::C2S_RETURN_TOWN{}));
	REQUIRE(peer.Send(Shared::C2S_RETURN_TOWN{}));
	REQUIRE(inTown(true));
	CUIInputRouter::Get().Reset();
	Frame(town, 2, 2, false, 'N');
	Frame(town);
	REQUIRE(town.m_strWindowKey == "worldmap" && Click(town, VENUS_RETURN, 0) && travelPrompt());
	REQUIRE(capture(town, L"venus-return.png", L"선택한 지역으로 이동하시겠습니까?", {482, 264, 798, 456}));
	REQUIRE(Click(town, CLOSE_PANEL, 2) && !travelPrompt() && mine.Get_State()->venus.lobby);
	Frame(town, 2, 2, false, VK_RETURN);
	Frame(town);
	REQUIRE(travelPrompt());
	Frame(town, 2, 2, false, VK_RETURN);
	REQUIRE(!town.m_Window);
	REQUIRE(peer.Send(Shared::C2S_VENUS{Action::RETURN}));
	REQUIRE(inTown(false));
	peer.Close();

	// 서버가 기존 p2의 로그아웃을 처리한 뒤에야 거래 검사가 같은 계정으로 접속할 수 있다.
	REQUIRE(wait(
		[&]
		{
			return mine.Get_State() && mine.Get_State()->players.size() == 1;
		}));
	Frame(town);
	std::puts("PASS Venus world map, two-player party, difficulty 2, gate 1 and both town returns");

	if (sample)
	{
		// 서버의 전투 시간과 PNG 인코딩 속도가 서로 영향을 주지 않도록 실제 귀환 후 복사본을 재생한다.
		REQUIRE(Check_Effects(*raid, std::move(*sample), capture));
		CUIInputRouter::Get().Reset();
		Frame(town);
	}

	return true;
}

bool CWindowFlowFixture::Check_Harbor(CLevelWorld& town, uint16_t port, uint16_t udp, const Capture& capture)
{
	using enum Client::WINDOW_ACTION;
	using Action = Shared::VENUS_ACTION;
	CNetworkManager peer;
	const auto& other = peer.Get_Replication();
	auto& net = CNetworkManager::Get();
	const auto& rep = net.Get_Replication();
	auto& game = CGameInstance::Get();
	auto& graphics = *game.m_pGraphicDevice;
	const auto wait = [&](auto ready)
	{
		const auto until = GetTickCount64() + 7500;
		do
		{
			net.Tick();
			peer.Tick();
			if (const auto* state = rep.Get_State(); state && ready(*state))
			{
				return true;
			}
			Sleep(4);
		} while (GetTickCount64() < until);
		return false;
	};

	// 바로 앞 베누스 검사에서 만든 p2의 검귀로 다시 접속한다.
	REQUIRE(peer.Connect("127.0.0.1", port, udp));
	REQUIRE(wait([&](const auto&) { return peer.Get_Status() == CNetworkManager::STATUS::ONLINE; }));
	REQUIRE(peer.Send(Shared::C2S_LOGIN{"p2", "cain", 1}));
	REQUIRE(wait([&](const auto& state) {
		return state.players.size() == 2 && other.Get_State() && other.Get_State()->phase == "town";
	}));
	const auto leader = rep.Get_State()->me;
	const auto guest = other.Get_State()->me;

	// N의 베누스 바로 위 행을 클릭한다. 이동을 취소한 경우에는 서버에 입장 요청이 없어야 한다.
	Frame(town, 2, 2, false, 'N');
	Frame(town, 197, 225);
	Frame(town, 197, 225, true);
	Frame(town, 197, 225);
	Frame(town);
	REQUIRE(capture(town, L"harbor-confirm.png", L"선택한 지역으로 이동하시겠습니까?", {482, 264, 798, 456}));
	REQUIRE(Click(town, CLOSE_PANEL, 1) && rep.Get_State()->phase == "town");
	// 즐겨찾기를 누르지 않고 H로도 같은 이동 창을 열 수 있다.
	Frame(town, 2, 2, false, 'H');
	Frame(town);
	auto* map = dynamic_cast<CUIWorldMap*>(town.m_Window.get());
	REQUIRE(map && map->m_Travel == HARBOR_TRAVEL);
	REQUIRE(Click(town, CLOSE_PANEL, 1) && rep.Get_State()->phase == "town");
	REQUIRE(Click(town, HARBOR_TRAVEL, 0) && Click(town, HARBOR_TRAVEL, 1));
	REQUIRE(!town.m_Window && wait([](const auto& state) {
		return state.phase == "town" && state.venus.harborLobby && !state.venus.lobby && state.players.size() == 1;
	}));
	REQUIRE(peer.Send(Shared::C2S_VENUS{Action::HARBOR_TRAVEL}));
	const auto together = [&](const auto& state) {
		const auto* otherState = other.Get_State();
		return state.venus.harborLobby && state.players.size() == 2 && otherState &&
			   otherState->venus.harborLobby && otherState->players.size() == 2;
	};
	REQUIRE(wait(together));
	Frame(town);
	REQUIRE(town.m_Background == "harbor-deck" && town.m_Actors.contains(leader) && town.m_Actors.contains(guest));
	REQUIRE(capture(town, L"harbor-deck.png", L"항구 · 디레지에 레이드", {990, 5, 1275, 116}));

	// 공유 갑판에서도 캐릭터의 발을 기준으로 메뉴를 열고 상대가 거절하면 소유권은 그대로 남는다.
	const auto vGuest = town.Get_ActorFeet(guest);
	REQUIRE(vGuest);
	const auto vMouse = town.World_ToCanvas({vGuest->x, vGuest->y - 47});
	Frame(town, vMouse.x, vMouse.y, false, 0, true);
	Frame(town);
	REQUIRE(town.m_strWindowKey == "trade" && Click(town, TRADE_MENU) && Click(town, TRADE_INVITE, 0));
	REQUIRE(wait([&](const auto&) {
		return other.Get_Trade() && other.Get_Trade()->state == Shared::TRADE_STATE::INCOMING &&
			   rep.Get_Trade() && rep.Get_Trade()->state == Shared::TRADE_STATE::OUTGOING;
	}));
	REQUIRE(other.Get_Trade()->partnerItems.empty());
	REQUIRE(peer.Send(Shared::C2S_TRADE{Shared::TRADE_ACTION::CANCEL, other.Get_Trade()->revision}));
	REQUIRE(wait([&](const auto&) { return rep.Get_Trade()->state == Shared::TRADE_STATE::CLOSED; }));
	Frame(town);
	Frame(town, 2, 2, false, VK_ESCAPE);
	Frame(town);
	REQUIRE(!town.m_Window && together(*rep.Get_State()));

	// 기존 파티창에서 결성·초대를 거쳐 상대 클라이언트가 수락한 서버 표본을 양쪽에서 확인한다.
	Frame(town, 100, 20);
	Frame(town, 100, 20, true);
	Frame(town, 100, 20);
	REQUIRE(town.m_strWindowKey == "party" && Click(town, VENUS_CREATE));
	REQUIRE(wait([&](const auto& state) { return state.venus.leader == leader; }));
	REQUIRE(Click(town, VENUS_INVITE, 2));
	REQUIRE(wait([&](const auto&) { return other.Get_State() && other.Get_State()->venus.inviteFrom == leader; }));
	REQUIRE(peer.Send(Shared::C2S_VENUS{Action::ACCEPT}));
	REQUIRE(wait([&](const auto& state) {
		return together(state) && state.venus.leader == leader && state.venus.members.size() == 2 &&
			   other.Get_State()->venus.members == state.venus.members;
	}));
	Frame(town);
	REQUIRE(capture(town, L"harbor-party.png", L"2 / 4", {554, 178, 914, 212}));
	REQUIRE(Click(town, VENUS_PORTAL) && town.m_strWindowKey == "harbor-boarding");
	REQUIRE(Click(town, PARADOX_BACK) && !town.m_Window);

	// 실제 방향키를 유지한다. 서버의 위치를 두 연결에서 받고, 포털 접근과 실제 카메라의 스크롤을 확인한다.
	const auto start = town.World_ToCanvas({0, 0}).x;
	const auto until = GetTickCount64() + 6500;
	while (!town.m_Window && GetTickCount64() < until)
	{
		peer.Tick();
		Frame(town, 2, 2, false, VK_RIGHT);
		Sleep(12);
	}
	Frame(town);
	REQUIRE(town.World_ToCanvas({0, 0}).x < start && town.m_strWindowKey == "harbor-boarding");
	REQUIRE(wait([&](const auto& state) {
		return together(state) && std::any_of(other.Get_State()->players.begin(), other.Get_State()->players.end(),
			[&](const auto& actor) { return actor.id == leader && actor.World_X() >= 20; });
	}));
	REQUIRE(capture(town, L"harbor-boarding.png", L"비정의 셀게이퍼", {414, 197, 866, 523}));
	REQUIRE(Click(town, PARADOX_BACK) && rep.Get_State()->phase == "town");
	Frame(town, 2, 2, false, VK_SPACE);
	Frame(town);
	REQUIRE(town.m_strWindowKey == "harbor-boarding");

	// 입장 클릭 뒤에는 서버가 보낸 로딩 표본을 읽을 때까지 이전 마을 프레임을 돌리지 않는다.
	Frame(town, 506, 474, true);
	Frame(town, 506, 474);
	REQUIRE(!town.m_Window && wait([&](const auto& state) {
		return state.map == "harbor" && state.phase == "loading" && Get_WorldLevel(state) == LEVEL::RAID &&
			   state.players.size() == 2 && state.venus.leader == leader && other.Get_State() &&
			   other.Get_State()->map == "harbor" && other.Get_State()->players.size() == 2;
	}));
	REQUIRE(rep.Get_State()->enemies.size() == 1 && rep.Get_State()->enemies.front().id == "rubra");

	// WARP에서 새 맵과 시트를 올리는 동안 실시간 전조가 지나갈 수 있다.
	// 같은 서버의 수신본을 먼저 모은 뒤 각 단계를 원래 순서로 제품 복제기에 넘긴다.
	Shared::TCP_MESSAGE loading = *rep.Get_State();
	Shared::TCP_MESSAGE samples[2];
	for (const bool impact : {false, true})
	{
		const auto received = wait([&](const auto& state) {
			return state.phase == "battle" && !state.bossCues.empty() &&
				state.bossCues.front().patternId == "harbor.rubra.lanes" &&
				state.bossCues.front().stage == (impact ? "impact" : "telegraph");
		});
		if (!received && rep.Get_State())
		{
			const auto& last = *rep.Get_State();
			std::printf("Harbor wait stage=%d phase=%s age=%llu cues=%zu\n", int(impact), last.phase.c_str(),
				static_cast<unsigned long long>(last.tick), last.bossCues.size());
		}
		REQUIRE(received);
		samples[impact] = *rep.Get_State();
	}
	REQUIRE(net.m_Replication.Apply(loading));
	// 하네스는 레벨 매니저 없이 Initialize하므로 이전 베누스 전용 원형 슬롯을 먼저 정리한다.
	game.m_pPrototypeManager->Clear(To_Index(LEVEL::RAID));
	auto raid = CLevelRaid::Create(graphics.Get_Device(), graphics.Get_Context());
	REQUIRE(raid && SUCCEEDED(raid->Initialize()) && raid->m_Background == "Harbor/rubra/map");
	CUIInputRouter::Get().Reset();
	for (const bool impact : {false, true})
	{
		REQUIRE(net.m_Replication.Apply(samples[impact]));
		// Frame은 네트워크를 폴링하므로 검사할 수신본을 새 표본으로 덮어쓴다.
		auto& ui = CUIInputRouter::Get();
		ui.Begin_Frame();
		game.m_pRenderer->Clear();
		raid->Update_Priority(0.f);
		raid->Update(0.f);
		ui.End_Frame();
		REQUIRE(raid->m_Camera.Get_Zoom() > 1.f && raid->m_Actors.contains("rubra"));
		const auto& body = raid->m_Actors.at("rubra")->m_Quads;
		REQUIRE(std::any_of(body.begin(), body.end(), [impact](const auto& layer) {
			return layer.strTexture == "Harbor/rubra/lanes.png" && (layer.vUV.y >= .5f) == impact;
		}));
		const std::string key = impact ? "Harbor/rubra/fx-lanes.png" : "Harbor/rubra/fx-lanes-ready.png";
		bool found = false;
		for (size_t i = 0; i < raid->m_Used; ++i)
		{
			for (const auto& quad : raid->m_Sprites[i]->m_Quads)
			{
				found |= quad.strTexture == key && quad.Rect.w > 0 && quad.Rect.h > 0 && quad.vColor.w > 0;
			}
		}
		REQUIRE(found);
		REQUIRE(capture(*raid, impact ? L"harbor-impact.png" : L"harbor-ready.png", L"왜곡된 욕신, 루브라", {24, 8, 558, 72}));
	}
	auto State = *rep.Get_State();
	Frame(*raid, 2, 2, false, VK_F12);
	REQUIRE(wait([](const auto& state) { return state.phase == "town" && state.venus.harborLobby; }));
	REQUIRE(peer.Send(Shared::C2S_RETURN_TOWN{}));
	REQUIRE(wait(together));
	CUIInputRouter::Get().Reset();
	Frame(town);
	REQUIRE(town.m_Background == "harbor-deck" && !town.m_Window);
	REQUIRE(capture(town, L"harbor-reunion.png", L"항구 · 디레지에 레이드", {990, 5, 1275, 116}));
	Frame(town, 2, 2, false, 'N');
	Frame(town);
	REQUIRE(Click(town, VENUS_RETURN, 0) && Click(town, VENUS_TRAVEL, 1));
	REQUIRE(peer.Send(Shared::C2S_VENUS{Action::RETURN}));
	REQUIRE(wait([&](const auto& state) {
		return state.phase == "town" && !state.venus.harborLobby && state.players.size() == 2 &&
			   other.Get_State() && !other.Get_State()->venus.harborLobby;
	}));
	peer.Close();
	REQUIRE(wait([](const auto& state) { return state.players.size() == 1; }));

	// 실제 방을 나온 후 같은 전투의 사본에서 지도를 누른다. 성공·실패 표본의 요청은 실서버에 보내지 않는다.
	{
		struct CHarborSession final : IGameSession
		{
			CReplication Replica;
			std::vector<Shared::TCP_MESSAGE> Requests;
			std::wstring Error;

			~CHarborSession() override
			{
				IGameSession::Set_Local(nullptr);
			}
			const CReplication& Get_Replication() const override
			{
				return Replica;
			}
			bool Send(const Shared::TCP_MESSAGE& Message) override
			{
				Requests.push_back(Message);
				return true;
			}
			bool Send_Move(int, int) override
			{
				return true;
			}
			STATUS Get_Status() const override
			{
				return STATUS::ONLINE;
			}
			bool Is_WaitingForLogin() const override
			{
				return false;
			}
			const std::wstring& Get_Error() const override
			{
				return Error;
			}
			bool Connect_Default() override
			{
				return false;
			}
		} Session;
		Session.Replica = rep;
		IGameSession::Set_Local(&Session);
		const auto show = [&]
		{
			++State.tick;
			Shared::TCP_MESSAGE packet{State};
			if (!Session.Replica.Apply(packet))
			{
				return false;
			}
			Frame(*raid);
			return true;
		};
		const auto click = [&](float x, float y)
		{
			Frame(*raid, x, y, true);
			Frame(*raid, x, y);
			Frame(*raid);
		};
		State.bossCues.clear();
		State.bossAction = "idle";
		CUIInputRouter::Get().Reset();
		REQUIRE(show());
		click(1256, 20);
		REQUIRE(capture(*raid, L"harbor-map-battle.png", L"전투 중에는 이동할 수 없습니다.", {481, 540, 1279, 598}));
		click(882, 389);
		REQUIRE(Session.Requests.empty());
		Frame(*raid, 2, 2, false, 'N');
		REQUIRE(raid->m_eHarborMap == CLevelRaid::HARBOR_MAP::CLOSED);

		const auto Boss = State.enemies.front();
		State.phase = "roomClear";
		State.enemies.clear();
		State.venus.leader = guest;
		REQUIRE(show());
		Frame(*raid, 2, 2, false, VK_RETURN);
		REQUIRE(Session.Requests.empty());
		State.venus.leader = leader;
		REQUIRE(show());
		click(1210, 90);
		REQUIRE(capture(*raid, L"harbor-map-open.png", L"이동할 지역을 선택하세요.", {481, 540, 1279, 598}));
		click(882, 389);
		REQUIRE(Session.Requests.empty());
		REQUIRE(capture(*raid, L"harbor-map-selected.png", L"이동 [Enter]", {481, 540, 1279, 598}));
		click(1160, 568);
		REQUIRE(Session.Requests.size() == 1 && std::holds_alternative<Shared::C2S_NEXT_STAGE>(Session.Requests.back()));
		State.enemies.push_back(Boss);
		State.enemies.front().id = "selgeiper";
		State.phase = "battle";
		REQUIRE(show() && raid->m_Background == "Harbor/selgeiper/map");
		REQUIRE(capture(*raid, L"harbor-selgeiper.png", L"비정의 셀게이퍼", {24, 8, 558, 72}));

		State.phase = "defeat";
		State.players.front().hp = 0;
		REQUIRE(show());
		REQUIRE(capture(*raid, L"harbor-revive.png", L"부활", {1000, 32, 1279, 204}));
		click(1120, 180);
		REQUIRE(Session.Requests.size() == 2 && std::holds_alternative<Shared::C2S_REVIVE>(Session.Requests.back()));
		State.players.front().hp = State.players.front().maxHp;
		State.enemies.clear();
		State.phase = "victory";
		State.drops = {{"harbor-loot", "prism", 1, 300, 12, 6}};
		REQUIRE(show());
		REQUIRE(capture(*raid, L"harbor-loot.png", L"300 G", {424, 130, 856, 243}));
		click(784, 204);
		REQUIRE(Session.Requests.size() == 3 && std::holds_alternative<Shared::C2S_PICKUP>(Session.Requests.back()) &&
				std::get<Shared::C2S_PICKUP>(Session.Requests.back()).dropId == "harbor-loot");
		State.drops.clear();
		REQUIRE(show());
		REQUIRE(capture(*raid, L"harbor-return.png", L"마을로 돌아가기", {1000, 175, 1279, 254}));
		click(1120, 231);
		REQUIRE(Session.Requests.size() == 4 && std::holds_alternative<Shared::C2S_RETURN_TOWN>(Session.Requests.back()));
	}
	CUIInputRouter::Get().Reset();
	Frame(town);
	std::puts("PASS Harbor shared deck, two-player party and movement, raid loading, Rubra warning/impact, leader and return");
	return true;
}
