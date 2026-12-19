#include "WindowFlowFixture.h"
#include "GameInstance.h"
#include "InputDevice.h"
#include "FontManager.h"
#include "Renderer.h"
#include "PipeLine.h"
#include "LevelManager.h"
#include "LevelWorld.h"
#include "LevelDuel.h"
#include "LevelTraining.h"
#include "DuelPresentation.h"
#include "UIInventory.h"
#include "UIAuction.h"
#include "UITrade.h"
#include "UIWorldMap.h"
#include "UIShop.h"
#include "UISettings.h"
#include "UIMenu.h"
#include "PlayerController.h"
#include <wincodec.h>
#include "../../Test_Defines.h"

using namespace Engine;
using namespace Client;

#define REQUIRE(expr)                                                                                                  \
	do                                                                                                                 \
	{                                                                                                                  \
		if (!(expr))                                                                                                   \
		{                                                                                                              \
			std::printf("Window failure line %d: %s\n", __LINE__, #expr);                                              \
			return false;                                                                                              \
		}                                                                                                              \
	} while (false)

// DirectInput이 폴링한 직후의 두 표본을 메모리에 넣는다. 윈도우 포커스나 바탕 화면 입력은 사용하지 않는다.
// 그 뒤에는 제품의 UI 라우터와 레벨 프레임을 같은 순서로 호출해 창의 히트 테스트, 캡처, 전환을 실행한다.
void CWindowFlowFixture::Frame(CLevelWorld& field, float x, float y, bool down, int key, bool right)
{
	auto& game = CGameInstance::Get();
	auto& input = *game.m_pInputDevice;
	input.m_LastKeys = input.m_Keys;
	input.m_Keys.fill(0);

	const auto code = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);

	if (key >= VK_PRIOR && key <= VK_DOWN)
	{
		// 제품의 CUIWindow와 같이 숫자패드와 독립된 탐색 키 8개의 확장 코드를 넣는다.
		constexpr uint8_t
			NavigationKeys[]{DIK_PRIOR, DIK_NEXT, DIK_END, DIK_HOME, DIK_LEFT, DIK_UP, DIK_RIGHT, DIK_DOWN};

		input.m_Keys[NavigationKeys[key - VK_PRIOR]] = 0x80;
	}
	else if (key && code)
	{
		input.m_Keys[static_cast<uint8_t>((code & 255) | ((code >> 8) == 0xe0 ? 0x80 : 0))] = 0x80;
	}

	input.m_LastPointer = input.m_Pointer;
	input.m_Pointer = {};
	input.m_Pointer.rgbButtons[0] = down ? 0x80 : 0;
	input.m_Pointer.rgbButtons[To_Index(MOUSE_BUTTON::RB)] = right ? 0x80 : 0;
	input.m_Cursor = {x, y};
	input.m_InCanvas = true;

	auto& ui = CUIInputRouter::Get();
	ui.Begin_Frame();
	CNetworkManager::Get().Tick();
	game.m_pRenderer->Clear();
	field.Update_Priority(0.f);
	field.Update(0.f);
	ui.End_Frame();
}

bool CWindowFlowFixture::Click(CLevelWorld& f, Client::WINDOW_ACTION action, int index)
{
	Frame(f);
	REQUIRE(f.m_Window);

	for (const auto& button : f.m_Window->m_Buttons)
	{
		if (button.action != action || (index != -9999 && button.index != index))
		{
			continue;
		}

		const auto r = button.rect;
		const float x = std::floor(r.x + r.w * .5f), y = std::floor(r.y + r.h * .5f);
		Frame(f, x, y, true);
		Frame(f, x, y, false);

		if (action != Client::WINDOW_ACTION::BUY && action != Client::WINDOW_ACTION::ENTER &&
			action != Client::WINDOW_ACTION::VENUS_START)
		{
			Frame(f);
		}

		return true;
	}

	std::printf("missing action %d index %d\n", static_cast<int>(action), index);

	return false;
}

static json Document(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);

	return json::parse(file, nullptr, false);
}

// 창이 실제 대기열에 넣은 사각형 하나를 WARP에 그린다. 원본 PNG에서 불투명한 픽셀을 독립적으로 해독해
// 대응 좌표의 RGBA 네 채널을 검사한다. 점 샘플링에서 경계에 걸리는 부동소수점 좌표는 제외한다.
bool CWindowFlowFixture::Verify_Image(
	CLevelWorld& f, ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context, const std::string& preferred)
{
	const std::string key = "window/" + preferred;

	for (size_t i = 0; i < f.m_UsedOverlays; ++i)
	{
		const auto& object = f.m_Overlays[i];
		const auto& q = object->m_Quad;

		if (q.strTexture != key || object->Is_Text() || q.vColor.w != 1.f)
		{
			continue;
		}

		const std::map<std::string, std::string> referencePaths{
			{"shop/npc-button", "UI/Shop/npc-button.png"},
			{"invcell", "UI/Inventory/invcell.png"},
			{"shop/button-skin", "UI/Shop/button-skin.png"},
			{"menu.row", "UI/Menu/row.png"},
			{"market/auction-slot", "UI/Market/auction-slot.png"},
			{"market/trade-window", "UI/Market/trade-window.png"},
			{"job0", "UI/Classes/job0.png"},
			{"warden", "Actor/warden.png"}};
		const auto source = std::filesystem::path("Resource") / referencePaths.at(preferred);
		ComPtr<IWICImagingFactory> factory;
		ComPtr<IWICBitmapDecoder> decoder;
		ComPtr<IWICBitmapFrameDecode> image;
		ComPtr<IWICFormatConverter> rgba;
		REQUIRE(SUCCEEDED(
			CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))));
		REQUIRE(SUCCEEDED(factory->CreateDecoderFromFilename(
			source.c_str(),
			nullptr,
			GENERIC_READ,
			WICDecodeMetadataCacheOnLoad,
			&decoder)));
		REQUIRE(SUCCEEDED(decoder->GetFrame(0, &image)) && SUCCEEDED(factory->CreateFormatConverter(&rgba)));
		REQUIRE(SUCCEEDED(rgba->Initialize(
			image.Get(),
			GUID_WICPixelFormat32bppRGBA,
			WICBitmapDitherTypeNone,
			nullptr,
			0,
			WICBitmapPaletteTypeCustom)));

		UINT width{}, height{};
		REQUIRE(SUCCEEDED(rgba->GetSize(&width, &height)));

		std::vector<unsigned char> pixels(width * height * 4);
		REQUIRE(SUCCEEDED(rgba->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data())));

		D3D11_TEXTURE2D_DESC d{};
		d.Width = 1280;
		d.Height = 720;
		d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
		d.BindFlags = D3D11_BIND_RENDER_TARGET;

		ComPtr<ID3D11Texture2D> target, staging;
		ComPtr<ID3D11RenderTargetView> rtv;
		REQUIRE(
			SUCCEEDED(device->CreateTexture2D(&d, nullptr, &target)) &&
			SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, &rtv)));
		context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);

		D3D11_VIEWPORT vp{0, 0, 1280, 720, 0, 1};
		context->RSSetViewports(1, &vp);

		const float clear[4]{};
		context->ClearRenderTargetView(rtv.Get(), clear);
		REQUIRE(SUCCEEDED(object->Render()));
		d.BindFlags = 0;
		d.Usage = D3D11_USAGE_STAGING;
		d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		REQUIRE(SUCCEEDED(device->CreateTexture2D(&d, nullptr, &staging)));
		context->CopyResource(staging.Get(), target.Get());

		D3D11_MAPPED_SUBRESOURCE mapped{};
		REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));

		unsigned matched{}, compared{};

		for (int y = std::max(0, int(q.Rect.y) + 1); y < std::min(720, int(q.Rect.y + q.Rect.h) - 1); y += 2)
		{
			for (int x = std::max(0, int(q.Rect.x) + 1); x < std::min(1280, int(q.Rect.x + q.Rect.w) - 1); x += 2)
			{
				const double u = (q.vUV.x + double((x + .5 - q.Rect.x) / q.Rect.w) * q.vUV.z) * width;
				const double v = (q.vUV.y + double((y + .5 - q.Rect.y) / q.Rect.h) * q.vUV.w) * height;

				if (std::abs(u - std::round(u)) < .005 || std::abs(v - std::round(v)) < .005)
				{
					continue;
				}

				const auto sx = std::clamp(int(u), 0, int(width) - 1), sy = std::clamp(int(v), 0, int(height) - 1);
				const auto* expected = pixels.data() + (width * sy + sx) * 4;

				if (expected[3] != 255)
				{
					continue;
				}

				const auto* actual = static_cast<const unsigned char*>(mapped.pData) + y * mapped.RowPitch + x * 4;
				++compared;

				if (std::memcmp(expected, actual, 4) == 0)
				{
					++matched;
				}
			}
		}

		context->Unmap(staging.Get(), 0);
		std::printf("WARP %s exact RGBA %u/%u\n", preferred.c_str(), matched, compared);
		REQUIRE(compared >= 8 && compared == matched);

		return true;
	}

	std::printf("missing sprite %s\n", preferred.c_str());

	return false;
}

static uint64_t Owned(const Shared::PLAYER_PROFILE& profile, const std::string& item)
{
	for (const auto& row : profile.items)
	{
		if (row.item == item)
		{
			return row.quantity;
		}
	}

	return 0;
}

// 최초 전송 전에 기록된 거래 ID와 서버의 승인 ID, 지갑·가방의 반영 여부를 같은 요청에 대해 확인한다.
bool CWindowFlowFixture::Drain_Purchase(CLevelWorld& f, const std::string& item)
{
	const std::filesystem::path path = "Save/Buy-p1-0.json";
	const auto journal = Document(path);
	REQUIRE(journal.is_object() && journal.at("item") == item && f.m_Purchase.Pending());

	const auto request = journal.at("id").get<std::string>();
	REQUIRE(request.size() == 32);

	const auto deadline = GetTickCount64() + 5000;
	auto& net = CNetworkManager::Get();

	while (GetTickCount64() < deadline)
	{
		net.Tick();
		f.m_Purchase.Update();

		if (!f.m_Purchase.Pending() && Owned(net.Get_Replication().Get_State()->profile, item) > 0)
		{
			break;
		}

		Sleep(2);
	}

	const auto& receipt = net.Get_Replication().Get_Receipt();
	REQUIRE(receipt && receipt->ok && receipt->requestId && !std::filesystem::exists(path));

	std::string got;

	for (const auto byte : receipt->requestId->Bytes)
	{
		constexpr char digits[] = "0123456789abcdef";
		got += digits[byte >> 4];
		got += digits[byte & 15];
	}

	REQUIRE(got == request && Owned(net.Get_Replication().Get_State()->profile, item) == 1);
	std::printf("receipt %s and typed item %s confirmed\n", got.c_str(), item.c_str());

	return true;
}

// 8열 6행 가방의 원본 중심에서 실제 1280×720 HUD 확대 전 캔버스 좌표를 얻는다.
static float2_t BagCenter(int index)
{
	return {738.f + (42.f + 47 * (index % 8)) * .70f, 75.f + (384.f + 43 * (index / 8)) * .70f};
}

// 두 번째 계정의 실제 체험 방을 사용한다. 제목이 보이는 중에도 이동과 수동 가이드가 바로 동작해야 한다.
bool CWindowFlowFixture::Check_Training(
	CNetworkManager& Peer, ComPtr<ID3D11Device> Device, ComPtr<ID3D11DeviceContext> Context)
{
	auto Room = CLevelTraining::Create(Device, Context);
	REQUIRE(Room && SUCCEEDED(Room->Initialize()));

	CLevelWorld& Training = *Room;
	auto& Input = CUIInputRouter::Get();
	Input.Reset();
	Frame(Training, 2, 2, false, VK_RIGHT);
	REQUIRE(Training.Accepts_GameInput() && Training.m_LastDx == 1 && Training.m_LastDy == 0);
	Frame(Training, 2, 2, false, VK_RIGHT);
	REQUIRE(Training.m_LastDx == 1 && !CGameInstance::Get().Is_KeyDown(DIK_RIGHT));
	Frame(Training);
	REQUIRE(Training.m_LastDx == 0);

	const auto ClickButton = [&](float x, float y)
	{
		Frame(Training, x, y, true);
		Frame(Training, x, y);
	};

	ClickButton(1190, 75);
	Frame(Training, 2, 2, false, VK_RIGHT);
	REQUIRE(!Training.Accepts_GameInput() && Training.m_LastDx == 0);

	// 가이드가 보이기 전에 입력만 막히면 이 닫기 버튼을 누를 수 없다.
	ClickButton(640, 580);
	REQUIRE(Training.Accepts_GameInput());
	Frame(Training);
	ClickButton(1120, 475);
	Frame(Training, 2, 2, false, VK_RIGHT);
	REQUIRE(Input.Accepts_Text() && !Training.Accepts_GameInput() && Training.m_LastDx == 0);
	Frame(Training, 2, 2, false, VK_ESCAPE);
	REQUIRE(!Input.Accepts_Text() && Training.Accepts_GameInput());

	// 입력 한 번의 유효 시간보다 길게 누른다. 갱신이 끊기면 서버가 두 칸 거리까지 이동할 수 없다.
	Peer.Tick();

	const auto& Replication = Peer.Get_Replication();
	REQUIRE(Replication.Get_State() && Replication.Get_State()->players.size() == 1);

	// 직전 탭이 남긴 이동과 보간을 모두 마친 뒤, 새로 누른 키가 화면용 발 위치에 도달하는 시점을 잰다.
	const auto iSettle = GetTickCount64() + 300;

	while (GetTickCount64() < iSettle)
	{
		Peer.Tick();
		Frame(Training);
		Sleep(4);
	}

	REQUIRE(Replication.Get_State() && Replication.Get_State()->players.size() == 1);

	const auto strHero = Replication.Get_State()->players.front().id;
	const double fStart = Replication.Get_State()->players.front().World_X();
	const auto fInputMs = CActorMotion::Clock_Ms();
	double fReceivedMs = -1., fPoseMs = -1.;
	const auto iDeadline = GetTickCount64() + 2500;
	bool bBetweenCells = false;
	double fDistance = 0.;

	while (fDistance < 2. && GetTickCount64() < iDeadline)
	{
		Peer.Tick();
		REQUIRE(Replication.Get_State() && Replication.Get_State()->players.size() == 1);

		const auto& Player = Replication.Get_State()->players.front();
		bBetweenCells |= Player.offsetX != 0.;
		fDistance = Player.World_X() - fStart;

		if (fDistance > 0. && fReceivedMs < 0.)
		{
			fReceivedMs = CActorMotion::Clock_Ms() - fInputMs;
		}

		Frame(Training, 2, 2, false, VK_RIGHT);
		REQUIRE(Training.m_LastDx == 1 && Training.m_LastDy == 0);

		const auto fNowMs = CActorMotion::Clock_Ms();
		REQUIRE(Training.m_Actors.contains(strHero));

		const auto Pose = Training.m_Actors.at(strHero)->Sample(fNowMs);

		if (Pose.x > fStart + .001 && fPoseMs < 0.)
		{
			fPoseMs = fNowMs - fInputMs;
		}

		Sleep(8);
	}

	Frame(Training);
	REQUIRE(Training.m_LastDx == 0 && bBetweenCells && fDistance >= 2.);
	REQUIRE(fReceivedMs >= 0. && fPoseMs >= fReceivedMs);
	std::printf(
		"Training press: position %.2f ms, first interpolated pose %.2f ms, %.2f cells reached in %.2f ms\n",
		fReceivedMs,
		fPoseMs,
		fDistance,
		CActorMotion::Clock_Ms() - fInputMs);
	Input.Reset();
	puts("PASS training entry, held arrow through UDP refresh, fractional position, manual guide and name input");

	return true;
}

bool CWindowFlowFixture::Enter_Training(
	CNetworkManager& peer,
	ComPtr<ID3D11Device> device,
	ComPtr<ID3D11DeviceContext> context,
	uint16_t port,
	uint16_t udp)
{
	const auto& other = peer.Get_Replication();
	REQUIRE(peer.Connect("127.0.0.1", port, udp));

	auto deadline = GetTickCount64() + 22000;

	while (peer.Get_Status() != CNetworkManager::STATUS::ONLINE && GetTickCount64() < deadline)
	{
		peer.Tick();
		Sleep(2);
	}

	REQUIRE(peer.Send(Shared::C2S_TRIAL{"p2", "cain", 0, uint8_t{0}}));

	// 체험 방은 15틱의 loading을 거친다. 생성 요청은 battle이 된 뒤에만 서버가 받는다.
	while ((!other.Get_State() || other.Get_State()->phase != "battle") && GetTickCount64() < deadline)
	{
		peer.Tick();
		Sleep(2);
	}

	REQUIRE(other.Get_State() && other.Get_State()->trial && other.Get_State()->phase == "battle");
	IGameSession::Set_Local(&peer);

	const bool bTrainingOK = Check_Training(peer, device, context);
	IGameSession::Set_Local(nullptr);

	return bTrainingOK;
}

// 운영체제 창을 띄우지 않고 마을 창의 버튼과 두 번째 소켓을 같은 서버에 연결한다.
bool CWindowFlowFixture::Check_Market(
	CLevelWorld& f, ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context, uint16_t port, uint16_t udp,
	const Capture& capture)
{
	using enum Client::WINDOW_ACTION;
	auto& main = CNetworkManager::Get();
	const auto& mine = main.Get_Replication();
	CNetworkManager peer;
	const auto& other = peer.Get_Replication();
	REQUIRE(Enter_Training(peer, device, context, port, udp));

	auto deadline = GetTickCount64() + 22000;
	REQUIRE(peer.Send(Shared::C2S_CREATE_CHARACTER{"둘째"}));

	while (mine.Get_State()->players.size() < 2 && GetTickCount64() < deadline)
	{
		peer.Tick();
		main.Tick();
		Sleep(2);
	}

	REQUIRE(mine.Get_State()->players.size() == 2);

	// 게임 창의 채팅 요청은 별도 채팅창이 한 번만 가져간다. 서버가 승인한 상대의 대화도 확인한다.
	f.Open_UIWindow({});

	auto& input = CUIInputRouter::Get();
	auto clickTown = [&](float x, float y)
	{
		Frame(f, x, y);
		Frame(f, x, y, true);
		Frame(f, x, y);
		Frame(f);
	};

	// 지운 세 버튼 자리는 동작하지 않고, 보이는 대화 미리보기는 여전히 채팅을 연다.
	for (const auto x : {80.f, 207.f, 310.f})
	{
		clickTown(x, 660.f);
		REQUIRE(!f.m_Window && !input.Take_ChatRequest());
	}

	input.Show_ChatPreview(true);
	clickTown(80.f, 580.f);
	REQUIRE(!f.m_Window && input.Can_OpenChat() && input.Take_ChatRequest() && !input.Take_ChatRequest());
	REQUIRE(peer.Send(Shared::C2S_CHAT{"마을에서 만나요"}));

	while (mine.Get_ChatMessages().empty() && GetTickCount64() < deadline)
	{
		peer.Tick();
		Frame(f);
		Sleep(2);
	}

	REQUIRE(!mine.Get_ChatMessages().empty() && mine.Get_ChatMessages().back().text == "마을에서 만나요");
	REQUIRE(Check_ChatLayout());

	if (GetEnvironmentVariableW(L"WINDOWFLOW_CHAT", nullptr, 0))
	{
		REQUIRE(Check_Chat(f, peer));
	}

	Frame(f, 2, 2, false, 'T');
	Frame(f);
	REQUIRE(dynamic_cast<CUITrade*>(f.m_Window.get()) && input.Can_OpenChat());
	f.Open_UIWindow({});

	const auto iFirstAuction = mine.Get_AuctionRevision();
	Frame(f, 2, 2, false, 'B');
	Frame(f);
	REQUIRE(dynamic_cast<CUIAuction*>(f.m_Window.get()) && input.Can_OpenChat());

	while (mine.Get_AuctionRevision() == iFirstAuction && GetTickCount64() < deadline)
	{
		Frame(f);
		Sleep(2);
	}

	REQUIRE(mine.Get_AuctionRevision() != iFirstAuction);
	f.Open_UIWindow({});
	Frame(f);

	Frame(f, 2, 2, false, VK_F5);
	Frame(f);
	REQUIRE(dynamic_cast<CUIShop*>(f.m_Window.get()));
	REQUIRE(Click(f, GIFT_OPEN, 1) && Click(f, GIFT_TARGET) && Click(f, GIFT_SEND));

	while ((f.m_Purchase.Pending() || !Owned(other.Get_State()->profile, "pony_b")) && GetTickCount64() < deadline)
	{
		peer.Tick();
		Frame(f);
		Sleep(2);
	}

	REQUIRE(mine.Get_Receipt() && mine.Get_Receipt()->ok && Owned(other.Get_State()->profile, "pony_b") == 1);
	REQUIRE(!Owned(mine.Get_State()->profile, "pony_b"));
	f.Open_UIWindow({});
	Frame(f, 2, 2, false, 'U');
	Frame(f);

	auto* bag = dynamic_cast<CUIInventory*>(f.m_Window.get());
	REQUIRE(bag && bag->avatar && bag->Show_InTab(bag->m_Data.at("items").at(9)));
	REQUIRE(!bag->Show_InTab(bag->m_Data.at("items").at(0)));

	f.Open_UIWindow({});

	// 첫 클릭으로 받은 캐시는 이미 있다. 다시 연 창의 검색 결과가 도착해야 판매 버튼이 열린다.
	const auto iPreviousPage = mine.Get_AuctionRevision();
	Frame(f, 2, 2, false, 'B');
	Frame(f);
	REQUIRE(dynamic_cast<CUIAuction*>(f.m_Window.get()));

	while (mine.Get_AuctionRevision() == iPreviousPage && GetTickCount64() < deadline)
	{
		Frame(f);
		Sleep(2);
	}

	REQUIRE(mine.Get_AuctionRevision() != iPreviousPage && mine.Get_Auction() && mine.Get_Auction()->rows.empty());
	REQUIRE(Click(f, AUCTION_REGISTER));
	REQUIRE(Verify_Image(f, device, context, "market/auction-slot"));
	const auto DragLens = [&](float x, float y)
	{
		Frame(f);
		for (const auto& Button : f.m_Window->m_Buttons)
		{
			if (Button.action == MARKET_ITEM && Button.index == 0)
			{
				const auto r = Button.rect;
				Frame(f, r.x + 20, r.y + 20, true);
				Frame(f, x, y, true);
				Frame(f, x, y, false);
				Frame(f);
				return true;
			}
		}

		return false;
	};
	REQUIRE(Click(f, MARKET_ITEM, 0) && Click(f, MARKET_CLEAR));
	REQUIRE(DragLens(610, 501) && mine.Get_Auction()->rows.empty());
	REQUIRE(Click(f, MARKET_AMOUNT));
	REQUIRE(!input.Can_OpenChat());
	REQUIRE(input.On_Char(L'8') && input.On_Char(L'0') && input.On_Char(L'\r'));
	Frame(f);
	REQUIRE(Click(f, AUCTION_SUBMIT, 1) && Click(f, AUCTION_ACCEPT));

	while (mine.Get_Auction()->rows.empty() && GetTickCount64() < deadline)
	{
		Frame(f);
		Sleep(2);
	}

	REQUIRE(mine.Get_Auction()->rows.size() == 1 && mine.Get_Auction()->rows[0].price == 80);
	REQUIRE(!Owned(mine.Get_State()->profile, "lens"));
	REQUIRE(Click(f, AUCTION_ROW, 0) && Click(f, AUCTION_SUBMIT, 0) && Click(f, AUCTION_ACCEPT));

	while (!mine.Get_Auction()->rows.empty() && GetTickCount64() < deadline)
	{
		Frame(f);
		Sleep(2);
	}

	REQUIRE(mine.Get_Auction()->rows.empty() && Owned(mine.Get_State()->profile, "lens") == 1);

	// 판매자 역할도 독립된 소켓으로 처리한다. 검색창에서 한글을 입력해 찾은 매물을 실제 구매한다.
	Shared::C2S_BUY potion;
	potion.requestId.Bytes[0] = 1;
	potion.item = "potion";

	Shared::C2S_AUCTION sale;
	sale.action = Shared::AUCTION_ACTION::REGISTER;
	sale.item = potion.item;
	sale.requestId.Bytes[0] = 2;
	sale.price = 100;

	const auto before = other.Get_State()->profile.gold;
	const auto wallet = mine.Get_State()->profile.gold;
	const auto potions = Owned(mine.Get_State()->profile, "potion");
	REQUIRE(peer.Send(potion) && peer.Send(sale));

	while (!other.Get_Auction() && GetTickCount64() < deadline)
	{
		peer.Tick();
		Frame(f);
		Sleep(2);
	}

	REQUIRE(other.Get_Auction() && other.Get_Auction()->total == 1);
	REQUIRE(Click(f, AUCTION_SEARCH) && !input.Can_OpenChat());
	REQUIRE(input.On_Char(L'포') && input.On_Char(L'션') && input.On_Char(L'\r'));

	while (mine.Get_Auction()->rows.empty() && GetTickCount64() < deadline)
	{
		Frame(f);
		Sleep(2);
	}

	REQUIRE(mine.Get_Auction()->rows.size() == 1 && !mine.Get_Auction()->rows[0].mine);
	REQUIRE(Click(f, AUCTION_ROW, 0) && Click(f, AUCTION_SUBMIT, 0) && Click(f, AUCTION_ACCEPT));

	while ((Owned(mine.Get_State()->profile, "potion") == potions || other.Get_State()->profile.gold != before - 15 + 97) &&
		   GetTickCount64() < deadline)
	{
		peer.Tick();
		Frame(f);
		Sleep(2);
	}

	REQUIRE(Owned(mine.Get_State()->profile, "potion") == potions + 1 && mine.Get_State()->profile.gold + 100 == wallet);
	REQUIRE(other.Get_State()->profile.gold == before - 15 + 97);
	puts("I weapon and Korean auction search, immediate purchase and 3 percent fee OK");

	f.Open_UIWindow({});
	// 상대의 실제로 그린 몸 위에서 우클릭한다. 메뉴를 닫으면 초대 패킷은 없어야 한다.
	Frame(f);
	const auto feet = f.Get_ActorFeet(other.Get_State()->me);
	REQUIRE(feet);
	const auto cursor = f.World_ToCanvas({feet->x, feet->y - 47});
	Frame(f, cursor.x, cursor.y);
	REQUIRE(f.m_strHoveredPlayer == other.Get_State()->me);
	Frame(f, cursor.x, cursor.y, false, 0, true);
	Frame(f);
	REQUIRE(dynamic_cast<CUITrade*>(f.m_Window.get()));
	REQUIRE(capture(f, L"trade-menu.png", L"아이템 교환", {2, 5, 1276, 714}));
	REQUIRE(Click(f, TRADE_MENU) && !other.Get_Trade());
	Frame(f);
	REQUIRE(capture(f, L"trade-invite.png", L"아이템 교환 신청", {405, 252, 875, 454}));
	REQUIRE(Click(f, TRADE_INVITE, 0));

	while (!other.Get_Trade() && GetTickCount64() < deadline)
	{
		peer.Tick();
		Frame(f);
		Sleep(2);
	}

	REQUIRE(other.Get_Trade() && other.Get_Trade()->state == Shared::TRADE_STATE::INCOMING);
	REQUIRE(peer.Send(Shared::C2S_TRADE{Shared::TRADE_ACTION::ACCEPT, other.Get_Trade()->revision}));

	while ((!mine.Get_Trade() || mine.Get_Trade()->state != Shared::TRADE_STATE::OPEN) && GetTickCount64() < deadline)
	{
		peer.Tick();
		Frame(f);
		Sleep(2);
	}

	Frame(f);
	REQUIRE(!mine.Get_Trade()->partnerItems.empty());
	REQUIRE(Verify_Image(f, device, context, "market/trade-window"));
	REQUIRE(DragLens(460, 259));
	const auto& items = f.m_Window->m_Data.at("items");
	const auto pot = std::find_if(items.begin(), items.end(), [](const auto& row){ return row.at("id") == "potion"; });
	REQUIRE(pot != items.end() && Click(f, MARKET_ITEM, int(pot - items.begin())));
	REQUIRE(Click(f, TRADE_REMOVE, 1) && Click(f, MARKET_ITEM, int(pot - items.begin())));
	REQUIRE(mine.Get_Trade()->mine.item.empty() && Owned(mine.Get_State()->profile, "lens") == 1);
	REQUIRE(Click(f, TRADE_SET));

	while (other.Get_Trade()->theirs.item != "lens" && GetTickCount64() < deadline)
	{
		peer.Tick();
		Frame(f);
		Sleep(2);
	}

	REQUIRE(other.Get_Trade()->theirs.item == "lens" && other.Get_Trade()->theirs.item2 == "potion");

	// 상대가 내가 누른 순간 조건을 바꾼다. 첫 클릭을 버리고 새 조건으로 다시 눌러야 한다.
	Frame(f, 800, 604, true);

	const auto revision = other.Get_Trade()->revision;
	REQUIRE(peer.Send(Shared::C2S_TRADE{Shared::TRADE_ACTION::OFFER, revision, {}, {}, 25}));

	while (mine.Get_Trade()->revision == revision && GetTickCount64() < deadline)
	{
		peer.Tick();
		main.Tick();
		Sleep(2);
	}

	Frame(f, 800, 604, false);
	REQUIRE(mine.Get_Trade()->theirs.gold == 25 && !mine.Get_Trade()->mine.confirmed);

	const auto gold = mine.Get_State()->profile.gold;
	Frame(f);
	REQUIRE(capture(f, L"trade-offer.png", L"상대 인벤토리", {80, 80, 1198, 640}));
	REQUIRE(Click(f, TRADE_CONFIRM));

	while (!other.Get_Trade()->theirs.confirmed && GetTickCount64() < deadline)
	{
		peer.Tick();
		Frame(f);
		Sleep(2);
	}

	REQUIRE(other.Get_Trade()->theirs.confirmed);
	REQUIRE(peer.Send(Shared::C2S_TRADE{Shared::TRADE_ACTION::CONFIRM, other.Get_Trade()->revision}));

	while ((!Owned(other.Get_State()->profile, "lens") || mine.Get_State()->profile.gold == gold) &&
		   GetTickCount64() < deadline)
	{
		peer.Tick();
		Frame(f);
		Sleep(2);
	}

	REQUIRE(mine.Get_Trade()->state == Shared::TRADE_STATE::CLOSED && mine.Get_State()->profile.gold == gold + 25);
	REQUIRE(Owned(other.Get_State()->profile, "lens") == 1 && Owned(mine.Get_State()->profile, "lens") == 0);
	REQUIRE(Owned(mine.Get_State()->profile, "potion") == potions);
	REQUIRE(Check_Duel(f, peer, device, context));
	peer.Close();
	puts("Market windows OK: F5 gift, U hair, B escrow and cancel, T revision and settlement");

	return true;
}

// 두 계정은 기존 거래 검사가 만든 실제 TCP 연결을 유지한다. 로그인·마을·대전 사이에 전용 테스트 서버를 끼우지 않는다.
bool CWindowFlowFixture::Check_Duel(
	CLevelWorld& Town, CNetworkManager& Peer, ComPtr<ID3D11Device> Device, ComPtr<ID3D11DeviceContext> Context)
{
	using enum Client::WINDOW_ACTION;
	auto& Main = CNetworkManager::Get();
	const auto& Mine = Main.Get_Replication();
	const auto& Other = Peer.Get_Replication();
	auto iDeadline = GetTickCount64() + 18000;
	Town.Open_UIWindow({});
	Frame(Town, 2, 2, false, 'P');
	Frame(Town);
	REQUIRE(Town.m_strWindowKey == "duel" && Mine.Get_State()->skills.size() == 15);
	REQUIRE(Verify_Image(Town, Device, Context, "job0"));
	REQUIRE(Click(Town, DUEL_ENTER));

	while (Mine.Get_State()->phase != "duel_queue" && GetTickCount64() < iDeadline)
	{
		Frame(Town);
		Sleep(3);
	}

	Frame(Town);
	REQUIRE(Town.m_strWindowKey == "duel-queue" && Get_WorldLevel(*Mine.Get_State()) == LEVEL::VILLAGE);
	REQUIRE(Click(Town, DUEL_CANCEL));

	while (Mine.Get_State()->phase != "town" && GetTickCount64() < iDeadline)
	{
		Frame(Town);
		Sleep(3);
	}

	Frame(Town);
	REQUIRE(!Town.m_Window);
	Frame(Town, 2, 2, false, VK_ESCAPE);
	Frame(Town);
	REQUIRE(Click(Town, MENU_PICK, 44) && Town.m_strWindowKey == "duel");
	REQUIRE(Click(Town, DUEL_ENTER));

	while (Mine.Get_State()->phase != "duel_queue" && GetTickCount64() < iDeadline)
	{
		Main.Tick();
		Sleep(3);
	}

	REQUIRE(Mine.Get_State()->phase == "duel_queue" && Peer.Send(Shared::C2S_ENTER{Shared::ROOM_MODE::DUEL}));

	while (Mine.Get_State()->map != "arena" && GetTickCount64() < iDeadline)
	{
		Main.Tick();
		Peer.Tick();
		Sleep(3);
	}

	REQUIRE(Get_WorldLevel(*Mine.Get_State()) == LEVEL::DUEL && Mine.Get_State()->phase == "loading");

	// 하네스에는 게임 창이 없다. 제품의 전투 레벨을 별도로 초기화해 같은 HUD와 캐릭터를 WARP에 제출한다.
	// 이 동기 초기화 도중에는 두 소켓 모두 Tick을 못 한다. 실제 입장·판정·복귀의 대기 한도는 합쳐서 18초다.
	const auto iLoadStart = GetTickCount64();
	auto Arena = CLevelDuel::Create(Device, Context);
	REQUIRE(Arena && SUCCEEDED(Arena->Initialize()));

	const auto iLoadMs = GetTickCount64() - iLoadStart;
	const auto textures = Arena->m_Assets->Get_Textures();
	REQUIRE(textures && !textures->contains("effect/weaponmaster/handling"));
	REQUIRE(
		std::none_of(
			textures->begin(),
			textures->end(),
			[](const auto& entry)
			{
				return entry.first.starts_with("effect/rep/");
			}));
	std::printf("Arena loaded without PvE replay textures in %llu ms\n", iLoadMs);
	iDeadline += iLoadMs;
	CUIInputRouter::Get().Reset();

	const auto InBattle = [](const auto& Replication)
	{
		const auto* pState = Replication.Get_State();

		return pState && pState->map == "arena" && pState->phase == "battle" && pState->duel.has_value();
	};

	do
	{
		Frame(*Arena);
		Peer.Tick();
		Sleep(8);
	} while ((!InBattle(Mine) || !InBattle(Other)) && GetTickCount64() < iDeadline);

	REQUIRE(InBattle(Mine) && InBattle(Other) && Arena->m_Actors.size() == 2 && Arena->m_UsedOverlays > 30);

	const auto strTarget = Other.Get_State()->me;
	auto Target = Arena->m_Actors.at(strTarget);
	const float fGround = Target->Feet_Y();
	const float fLabel = Target->Label_Position().y;
	const auto iWalkStart = GetTickCount64();
	const auto iWalkTick = Mine.Get_State()->tick;
	REQUIRE(Peer.Send(Shared::C2S_WALK{11, 6}));

	bool bInRange = false;
	int x = -1, y = -1;

	// Send는 TCP 큐에 넣기만 한다. 한 번 이상 실제로 송수신한 뒤 상대방의 좌표를 검사한다.
	do
	{
		Peer.Tick();
		Frame(*Arena);
		REQUIRE(InBattle(Mine) && InBattle(Other));

		for (const auto& Actor : Mine.Get_State()->players)
		{
			if (Actor.id == strTarget)
			{
				x = Actor.x;
				y = Actor.y;
				bInRange = x == 11 && y == 6;
				break;
			}
		}

		Sleep(5);
	} while (!bInRange && GetTickCount64() < iDeadline);

	if (!bInRange)
	{
		std::printf(
			"Duel walk: WARP init=%llu ms, wait=%llu ms, ticks=%llu -> %llu, peer=(%d,%d) expected=(11,6)\n",
			iLoadMs,
			GetTickCount64() - iWalkStart,
			iWalkTick,
			Mine.Get_State()->tick,
			x,
			y);
	}

	REQUIRE(bInRange);

	// 8번째 카드는 슬롯 6 어퍼컷이다. 키 대신 HUD를 눌러 실제 클릭 → 명령 → 판정 → 자세를 잇는다.
	Frame(*Arena, 635, 657, true);
	Frame(*Arena, 635, 657, false);

	bool bAir = false;
	bool bDown = false;
	bool bRise = false;

	while (!bRise && GetTickCount64() < iDeadline)
	{
		Peer.Tick();
		Frame(*Arena);

		const auto* pFighter = Find_DuelFighter(*Mine.Get_State(), strTarget);
		REQUIRE(pFighter && Target->Feet_Y() == fGround);

		if (!bAir && pFighter->height > 95)
		{
			REQUIRE(pFighter->reaction == Shared::DUEL_REACTION::AIR);
			REQUIRE(Target->Label_Position().y < fLabel - 85.f && SUCCEEDED(Target->Render()));
			bAir = true;
		}

		if (pFighter->reaction == Shared::DUEL_REACTION::DOWN)
		{
			bDown = Target->Label_Position().y == fLabel;
		}

		bRise = pFighter->reaction == Shared::DUEL_REACTION::RISE;
		Sleep(5);
	}

	REQUIRE(bAir && bDown && bRise);
	Frame(*Arena, 2, 2, false, VK_ESCAPE);
	Frame(*Arena);
	REQUIRE(Arena->m_strWindowKey == "duel-forfeit");
	Frame(*Arena, 2, 2, false, VK_ESCAPE);
	REQUIRE(!Arena->m_Window && Peer.Send(Shared::C2S_RETURN_TOWN{}));

	while (Mine.Get_State()->phase == "battle" && GetTickCount64() < iDeadline)
	{
		Peer.Tick();
		Frame(*Arena);
		Sleep(4);
	}

	REQUIRE(Mine.Get_State()->phase == "win" && Mine.Get_State()->duel->forfeit);
	Frame(*Arena, 2, 2, false, VK_RETURN);

	while (Mine.Get_State()->phase != "town" && GetTickCount64() < iDeadline)
	{
		Main.Tick();
		Peer.Tick();
		Sleep(3);
	}

	REQUIRE(Mine.Get_State()->phase == "town" && !Mine.Get_State()->duel);
	CUIInputRouter::Get().Reset();
	Frame(Town);
	puts("Duel windows OK: P, Esc, queue/cancel, two TCP players, uppercut HUD, airborne, down, rise, forfeit, town");

	return true;
}

bool CWindowFlowFixture::Check_Windows(
	CGameInstance& game, ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context, uint16_t port, uint16_t udp)
{
	auto* field = dynamic_cast<CLevelWorld*>(game.m_pLevelManager->m_Current.get());
	REQUIRE(field);

	auto& f = *field;
	CUIInputRouter::Get().Reset();
	game.m_pInputDevice = std::make_unique<CInputDevice>();
	game.m_pFontManager = std::make_unique<CFontManager>();
	REQUIRE(SUCCEEDED(DWriteCreateFactory(
		DWRITE_FACTORY_TYPE_SHARED,
		__uuidof(IDWriteFactory),
		reinterpret_cast<IUnknown**>(game.m_pFontManager->m_Write.GetAddressOf()))));
	game.m_pRenderer = CRenderer::Create(game.m_pFontManager.get());
	game.m_pPipeLine = std::make_unique<CPipeLine>();
	game.m_pPipeLine->Set_Transform(D3D_TRANSFORM::PROJ, DirectX::XMMatrixOrthographicLH(1280, 720, 0, 1));
	game.m_pPipeLine->Update();
	REQUIRE(Check_Sprites(f, device, context));

	auto& controller = CPlayerController::Get();
	controller.Select_Profile(1);

	if (GetEnvironmentVariableW(L"WINDOWFLOW_MOVEMENT", nullptr, 0))
	{
		CNetworkManager peer;

		return Enter_Training(peer, device, context, port, udp);
	}

	REQUIRE(With_Capture(device, context, [&](const Capture& Draw) { return Check_Character(f, port, udp, Draw); }));
	f.Open_UIWindow("shop-magic");
	Frame(f);
	REQUIRE(dynamic_cast<CUIShop*>(f.m_Window.get()));
	REQUIRE(Verify_Image(f, device, context, "shop/npc-button"));

	const auto gold = CNetworkManager::Get().Get_Replication().Get_State()->profile.gold;
	REQUIRE(Click(f, Client::WINDOW_ACTION::BUY, 0) && Drain_Purchase(f, "lens"));
	REQUIRE(CNetworkManager::Get().Get_Replication().Get_State()->profile.gold + 100 == gold);
	f.Open_UIWindow("");
	Frame(f, 2, 2, false, 'I');
	Frame(f);

	auto* bag = dynamic_cast<CUIInventory*>(f.m_Window.get());
	REQUIRE(bag);
	REQUIRE(Verify_Image(f, device, context, "invcell"));

	const auto old = std::find(bag->m_BagCells.begin(), bag->m_BagCells.end(), "lens");
	REQUIRE(old != bag->m_BagCells.end());

	const int from = static_cast<int>(old - bag->m_BagCells.begin());
	// 장비 해제 검사에서 이미 사용한 마지막 칸에 다른 물건이 있을 수 있다.
	const auto empty = std::find(bag->m_BagCells.rbegin(), bag->m_BagCells.rend(), "");
	REQUIRE(empty != bag->m_BagCells.rend());
	const int to = static_cast<int>(empty.base() - bag->m_BagCells.begin()) - 1;
	const auto a = BagCenter(from), b = BagCenter(to);
	Frame(f, a.x, a.y, true);
	REQUIRE(bag->m_iDragCell == from);
	Frame(f, b.x, b.y, true);
	Frame(f, b.x, b.y, false);

	REQUIRE(bag->m_BagCells[to] == "lens" && bag->m_BagCells[from].empty());
	const auto saved = Document("Save/Bag-p1-0.json");
	REQUIRE(saved.is_array() && saved.size() == 48 && saved.at(to) == "lens" && saved.at(from) == "");
	f.Open_UIWindow("inventory");
	Frame(f);
	bag = dynamic_cast<CUIInventory*>(f.m_Window.get());
	REQUIRE(bag && bag->m_BagCells[to] == "lens");
	puts("48-cell inventory drag and disk-backed restore confirmed");
	f.Open_UIWindow("shop");
	Frame(f);
	REQUIRE(Verify_Image(f, device, context, "shop/button-skin"));

	auto* shop = dynamic_cast<CUIShop*>(f.m_Window.get());
	REQUIRE(shop);
	f.m_Window->Wheel(-120);
	Frame(f);

	// 휠을 굴린 뒤에도 두 행의 상품과 가격 버튼이 잘리지 않아야 한다. 오른쪽 피팅룸은 제외한다.
	for (const auto action : {Client::WINDOW_ACTION::HAIR_PREVIEW, Client::WINDOW_ACTION::HAIR_BUY_OPEN,
							  Client::WINDOW_ACTION::GIFT_OPEN, Client::WINDOW_ACTION::SHOP_ADD_CART})
	{
		unsigned int visible = 0;
		for (const auto& button : shop->m_Buttons)
		{
			if (button.action != action || button.rect.x >= 1000)
			{
				continue;
			}

			REQUIRE(button.index >= 0 && button.index < 8);
			REQUIRE(button.rect.y >= 144 && button.rect.y + button.rect.h <= 660);
			REQUIRE(button.rect.h >= 36 && button.rect.x + button.rect.w <= 1000);
			visible |= 1u << button.index;
		}
		REQUIRE(visible == 0xFFu);
	}

	REQUIRE(Click(f, Client::WINDOW_ACTION::HAIR_PREVIEW, 7) && shop->m_iHairPreview == 7);
	REQUIRE(Click(f, Client::WINDOW_ACTION::HAIR_PREVIEW, 0) && shop->m_iHairPreview == 0);
	REQUIRE(Click(f, Client::WINDOW_ACTION::SHOP_ADD_CART, 0));
	REQUIRE(std::find(shop->m_ShopCart.begin(), shop->m_ShopCart.end(), 0) != shop->m_ShopCart.end());

	// 확인창은 아래 상품의 입력을 가린다. 수신자를 고르지 않은 선물, 취소한 구매에는 주문 ID가 없어야 한다.
	const auto iSera = CNetworkManager::Get().Get_Replication().Get_State()->profile.sera;
	REQUIRE(Click(f, Client::WINDOW_ACTION::GIFT_OPEN, 0));

	for (const auto& Button : shop->m_Buttons)
	{
		REQUIRE(
			Button.action == Client::WINDOW_ACTION::GIFT_TARGET || Button.action == Client::WINDOW_ACTION::GIFT_BACK);
	}

	REQUIRE(Click(f, Client::WINDOW_ACTION::GIFT_BACK));
	REQUIRE(Click(f, Client::WINDOW_ACTION::HAIR_BUY_OPEN, 0));
	REQUIRE(Click(f, Client::WINDOW_ACTION::HAIR_BUY_BACK));
	REQUIRE(!f.m_Purchase.Pending() && !std::filesystem::exists("Save/Buy-p1-0.json"));
	REQUIRE(CNetworkManager::Get().Get_Replication().Get_State()->profile.sera == iSera);

	// 피팅룸의 0번 상품은 카탈로그 9번이다. 확인한 가격만 차감되고 영수증과 지급 아이템이 일치해야 한다.
	REQUIRE(Click(f, Client::WINDOW_ACTION::HAIR_BUY_OPEN, 0));

	const auto iPrice = shop->m_Data.at("items").at(9).at("price").get<uint64_t>();
	REQUIRE(Click(f, Client::WINDOW_ACTION::BUY, 9) && Drain_Purchase(f, "pony_a"));
	REQUIRE(CNetworkManager::Get().Get_Replication().Get_State()->profile.sera + iPrice == iSera);
	REQUIRE(With_Capture(device, context, [&](const Capture& Draw)
	{
		return Check_Market(f, device, context, port, udp, Draw);
	}));
	f.Open_UIWindow("");
	Frame(f, 2, 2, false, VK_ESCAPE);
	Frame(f);
	REQUIRE(dynamic_cast<CUIMenu*>(f.m_Window.get()));
	REQUIRE(Verify_Image(f, device, context, "menu.row"));
	REQUIRE(Click(f, Client::WINDOW_ACTION::MENU_PICK, 55) && dynamic_cast<CUISettings*>(f.m_Window.get()));
	REQUIRE(Click(f, Client::WINDOW_ACTION::SETTINGS, CSettingsPanel::EXPAND));
	REQUIRE(
		std::count_if(
			f.m_Window->m_Buttons.begin(),
			f.m_Window->m_Buttons.end(),
			[](const auto& b)
			{
				return b.action == Client::WINDOW_ACTION::WINDOW_SIZE;
			}) == 3);
	REQUIRE(Click(f, Client::WINDOW_ACTION::SETTINGS, CSettingsPanel::SHORTCUTS));
	REQUIRE(Click(f, Client::WINDOW_ACTION::BIND, 0));
	Frame(f, 2, 2, false, 'Z');
	Frame(f);
	REQUIRE(controller.Get_Bindings().Get_Keys()[0] == 'Z' && Document("Save/Keys-p1.json").at(0) == 'Z');
	REQUIRE(
		Click(f, Client::WINDOW_ACTION::SETTINGS, CSettingsPanel::RESET) &&
		Document("Save/Keys-p1.json").at(0) == VK_LEFT);
	f.Open_UIWindow("menu");
	Frame(f);
	REQUIRE(Click(f, Client::WINDOW_ACTION::MENU_PICK, 32) && dynamic_cast<CUIWorldMap*>(f.m_Window.get()));
	REQUIRE(!CUIWindow::Create(f, "raid"));
	f.Open_UIWindow("menu");
	Frame(f);
	REQUIRE(Click(f, Client::WINDOW_ACTION::MENU_PICK, 59) && f.m_strWindowKey == "channel");

	const auto ChannelRows = [&](int iFirst, int iLast)
	{
		int iNext = iFirst;

		for (const auto& Button : f.m_Window->m_Buttons)
		{
			if (Button.action == Client::WINDOW_ACTION::PARADOX_OPEN && !Button.rect.Contains({558, 362}))
			{
				return false;
			}
			if (Button.action == Client::WINDOW_ACTION::CHOOSE_CHANNEL &&
				(Button.index != iNext++ || Button.rect.x < 894 || Button.rect.y + Button.rect.h > 597))
			{
				return false;
			}
		}

		return iNext == iLast + 1;
	};

	REQUIRE(ChannelRows(1, Shared::CHANNEL_COUNT));

	const auto iCurrent = CNetworkManager::Get().Get_Replication().Get_State()->channel;
	REQUIRE(Click(f, Client::WINDOW_ACTION::CHOOSE_CHANNEL, iCurrent == 1 ? 2 : 1));
	REQUIRE(f.m_strWindowKey == "channel" && CNetworkManager::Get().Get_Replication().Get_State()->channel == iCurrent);
	REQUIRE(Click(f, Client::WINDOW_ACTION::PARADOX_OPEN) && f.m_strWindowKey == "paradox-channel");
	REQUIRE(ChannelRows(73, 88));
	REQUIRE(Click(f, Client::WINDOW_ACTION::CHOOSE_CHANNEL, 88));
	REQUIRE(Click(f, Client::WINDOW_ACTION::CHANNEL) && f.m_strWindowKey == "channel");
	REQUIRE(ChannelRows(1, Shared::CHANNEL_COUNT));
	for (const auto& Button : f.m_Window->m_Buttons)
	{
		using enum Client::WINDOW_ACTION;
		REQUIRE(Button.action == CLOSE_PANEL || Button.action == CHANNEL || Button.action == PARADOX_OPEN ||
				Button.action == CHOOSE_CHANNEL || Button.action == ENTER);
	}
	Frame(f, 2, 2, false, 'P');
	Frame(f);
	REQUIRE(f.m_strWindowKey == "paradox-channel");
	f.Open_UIWindow("menu");
	Frame(f);
	REQUIRE(Click(f, Client::WINDOW_ACTION::MENU_PICK, 0) && f.m_strWindowKey == "character");

	const auto* town = CNetworkManager::Get().Get_Replication().Get_State();
	REQUIRE(town && town->phase == "town");
	Frame(f, 2, 2, false, VK_ESCAPE);
	Frame(f);
	REQUIRE(!f.m_Window);
	puts("Sera shop, persisted bindings and map selection without a raid or AI party confirmed");

	return true;
}
