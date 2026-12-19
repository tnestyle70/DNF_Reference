#include "WindowFlowFixture.h"
#include "CharacterSelection.h"
#include "LevelLobby.h"
#include "ObjectManager.h"
#include "PrototypeManager.h"
#include "../../Test_Defines.h"

using namespace Client;
using namespace Engine;

#define REQUIRE(expr)                                                                                                  \
	do                                                                                                                 \
	{                                                                                                                  \
		if (!(expr))                                                                                                   \
		{                                                                                                              \
			std::printf("Lobby failure line %d: %s\n", __LINE__, #expr);                                               \
			return false;                                                                                              \
		}                                                                                                              \
	} while (false)

bool CWindowFlowFixture::Check_Lobby(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context)
{
	auto& game = CGameInstance::Get();
	auto& ui = CUIInputRouter::Get();
	auto& selection = CCharacterSelection::Get();
	const auto level = To_Index(LEVEL::LOBBY);

	// 후속 캐릭터 선택 검사에 입력 이력, 로비 원형과 위젯이 남지 않도록 별도 저장소를 사용한다.
	CObjectManager::SLOT objects;
	CPrototypeManager::SLOT prototypes;
	game.m_pObjectManager->Swap_Slot(level, objects);
	game.m_pPrototypeManager->Swap_Slot(level, prototypes);

	auto savedInput = std::exchange(ui, CUIInputRouter{});
	const bool returning = std::exchange(selection.returnToSlots, false);

	const bool passed = [&]() -> bool
	{
		// Initialize의 Connect_Default는 기존 TCP 연결을 닫는다. 레이아웃과 위젯만 실제 코드로 구성한다.
		CLevelLobby lobby(device, context);
		auto& screen = lobby.m_Screen;
		CLobbyScreen::LOBBY_DESC layout{};
		REQUIRE(SUCCEEDED(CLobbyScreen::Load_Layout(layout)));
		screen.m_Builder.Initialize(device, context, level);
		REQUIRE(
			SUCCEEDED(screen.m_Builder.Register_Image("lobby.background", L"Resource/UI/Lobby/ServerBackground.png")));
		REQUIRE(SUCCEEDED(screen.Ready_Widgets(layout)));
		REQUIRE(SUCCEEDED(screen.Ready_ServerRows(layout)));
		screen.m_Requested = true; // 현재 연결에서 이미 서버 목록과 카인 슬롯을 받았다.

		REQUIRE(screen.m_Rows.size() == 8 && screen.Get_SelectedServer() == "cain");

		const auto& cain = screen.m_Rows[0];
		const auto& siroco = screen.m_Rows[2];
		const UI_COMMAND row{UI_ACTION::SERVER_ROW, 2};
		const auto nearValue = [](float a, float b)
		{
			return std::abs(a - b) < .0001f;
		};
		const auto& r = siroco.rect;
		REQUIRE(siroco.id == "siroco" && nearValue(r.x, 424.f) && nearValue(r.y, 296.4f));
		REQUIRE(nearValue(r.w, 432.f) && nearValue(r.h, 26.4f));

		const auto& image = siroco.hover->rect;
		REQUIRE(
			nearValue(image.x, r.x) && nearValue(image.y, r.y) && nearValue(image.w, r.w) && nearValue(image.h, r.h));

		auto frame = [&](float y, float elapsed, bool down = false, bool up = false)
		{
			ui.Begin_Frame({640.f, y}, true, down, up);
			lobby.Update_Priority(elapsed);
			ui.End_Frame();
		};

		// 첫 프레임은 등록만 한다. 다음 프레임부터 직전 화면의 행을 찾아 130ms 동안 강조한다.
		frame(310.f, .065f);
		REQUIRE(!ui.Is_Hovered(row) && siroco.hover->color.w == 0.f);
		frame(310.f, .065f);
		REQUIRE(ui.Is_Hovered(row) && nearValue(siroco.hover->color.w, .5f));
		REQUIRE(screen.Get_SelectedServer() == "cain" && cain.selected->visible && !siroco.selected->visible);
		frame(324.f, .021f); // 시로코 아래 322.8과 프레이 위 325.2 사이의 빈틈
		REQUIRE(!ui.Has_PointerOwner() && nearValue(siroco.hover->color.w, .3f));

		frame(310.f, .130f, true);
		REQUIRE(siroco.hover->color.w == 1.f && screen.Get_SelectedServer() == "cain");
		frame(252.f, 0.f, false, true); // 다른 행에서 놓은 클릭은 취소된다.
		REQUIRE(screen.Get_SelectedServer() == "cain");
		frame(310.f, .016f, true);
		REQUIRE(screen.Get_SelectedServer() == "cain");
		frame(310.f, .016f, false, true);
		REQUIRE(screen.Get_SelectedServer() == "siroco" && siroco.selected->visible && siroco.spark->visible);
		REQUIRE(!cain.selected->visible && !cain.spark->visible);
		frame(324.f, .110f);
		REQUIRE(siroco.hover->color.w == 0.f && siroco.selected->visible);
		REQUIRE(!CNetworkManager::Get().Is_WaitingForLogin());

		return true;
	}();

	selection.returnToSlots = returning;
	ui = std::move(savedInput);
	game.m_pObjectManager->Swap_Slot(level, objects);
	game.m_pPrototypeManager->Swap_Slot(level, prototypes);

	if (passed)
	{
		std::puts("PASS lobby priority update: Siroco hit, hover 0 -> 0.5 -> 0.3, click and fade-out");
	}

	return passed;
}
