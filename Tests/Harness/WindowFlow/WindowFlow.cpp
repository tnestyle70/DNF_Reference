#include "WindowFlowFixture.h"
#include "GameInstance.h"
#include "FontManager.h"
#include "CharacterSelectScreen.h"
#include "LevelCharacterSelect.h"
#include "LevelManager.h"
#include "ObjectManager.h"
#include "PrototypeManager.h"
#include "BackGround.h"
#include "UIText.h"
#include "NetworkManager.h"
#include "UIInputRouter.h"
#include "KeyBindings.h"
#include "Shader.h"
#include "SpriteAsset.h"
#include "Transform.h"
#include "Texture.h"
#include "VIBufferRect.h"
#include <d3d11.h>
#include "../../Test_Defines.h"

HWND g_hWnd{};
HINSTANCE g_hInstance{};

using namespace Client;
using namespace Engine;
using namespace DirectX;

#define CHECK(x)                                                                                                       \
	do                                                                                                                 \
	{                                                                                                                  \
		++checks;                                                                                                      \
		if (!(x))                                                                                                      \
		{                                                                                                              \
			std::printf("FAILED line=%d\n", __LINE__);                                                                 \
			return 1;                                                                                                  \
		}                                                                                                              \
	} while (false)

static bool Wait(unsigned step)
{
	auto& net = CNetworkManager::Get();
	const auto limit = GetTickCount64() + 7000;

	while (GetTickCount64() < limit)
	{
		net.Tick();

		const auto& rep = net.Get_Replication();

		if (net.Get_Status() == CNetworkManager::STATUS::FAILED)
		{
			return false;
		}

		if (step == 0 && net.Get_Status() == CNetworkManager::STATUS::ONLINE)
		{
			return true;
		}

		if (step == 1 && rep.Get_Servers().size() == 8)
		{
			return true;
		}

		if (step == 2 && rep.Get_Slots() && !rep.Get_Slots()->slots.empty())
		{
			return true;
		}

		if (step == 3 && rep.Get_Token() && rep.Get_State() && rep.Get_State()->trial &&
			rep.Get_State()->phase == "battle")
		{
			return true;
		}

		if (step == 4 && rep.Get_State() && rep.Get_State()->profile.created &&
			rep.Get_State()->profile.name == "가나다")
		{
			return true;
		}

		Sleep(1);
	}

	return false;
}

// 슬롯 위젯이 전 프레임에 등록한 영역 안에서 누르고 떼어 실제 선택 명령을 발생시킨다.
void CWindowFlowFixture::Choose(Client::CCharacterSelectScreen& stage, Client::CUIInputRouter& ui, float x, float y)
{
	ui.Begin_Frame({x, y}, true, false, false);
	stage.Update(.016f);
	ui.End_Frame();
	ui.Begin_Frame({x, y}, true, true, false);
	stage.Update(.016f);
	ui.End_Frame();
	ui.Begin_Frame({x, y}, true, false, true);
	stage.Update(.016f);
	ui.End_Frame();
}

int CWindowFlowFixture::Run(int argc, char** argv)
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);

	unsigned checks{};

	if (argc != 3)
	{
		return 2;
	}

	auto& net = CNetworkManager::Get();
	auto& ui = CUIInputRouter::Get();
	const UI_COMMAND low{UI_ACTION::SERVER_ROW, 1}, high{UI_ACTION::CONNECT, 0};
	ui.Register(low, {0, 0, 60, 60}, 1);
	ui.Register(high, {15, 15, 30, 30}, 4);
	ui.End_Frame();
	ui.Begin_Frame({20, 20}, true, true, false);
	CHECK(ui.Is_Hovered(high));
	ui.Register(low, {0, 0, 60, 60}, 1);
	ui.Register(high, {15, 15, 30, 30}, 4);
	ui.End_Frame();
	ui.Begin_Frame({20, 20}, true, false, true);
	CHECK(ui.Pop_Click() == high && !ui.Pop_Click());
	ui.Begin_Frame({20, 20}, false, true, true);
	CHECK(!ui.Pop_Click() && !ui.Has_PointerOwner());
	ui.Enable_Text(true);
	ui.On_Char(L'한');
	ui.On_Char(L'글');
	ui.On_Char(L'\b');
	ui.On_Char(L'국');
	CHECK(ui.Get_Text() == L"한국");
	ui.On_Char(L'\r');
	CHECK(ui.Take_Submit() && !ui.Take_Submit());
	ui.Reset();

	CKeyBindings keys;
	keys.Reset();

	const int before = keys.Get_Keys()[1];
	CHECK(keys.Try_Bind(0, before) && keys.Get_Keys()[0] == before && keys.Get_Keys()[1] == VK_LEFT);
	CHECK(!keys.Try_Bind(0, 'I'));

	const auto port = static_cast<uint16_t>(std::stoi(argv[1]));
	CHECK(net.Connect("127.0.0.1", port, static_cast<uint16_t>(std::atoi(argv[2]))) && Wait(0));
	CHECK(net.Send(Shared::C2S_SERVER_LIST{"p1"}) && Wait(1));
	CHECK(net.Send(Shared::C2S_SLOT_LIST{"p1", "cain"}) && Wait(2));
	CHECK(!net.Get_Replication().Get_Slots()->slots.front().created);

	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
	CHECK(SUCCEEDED(D3D11CreateDevice(
		nullptr,
		D3D_DRIVER_TYPE_WARP,
		nullptr,
		D3D11_CREATE_DEVICE_BGRA_SUPPORT,
		nullptr,
		0,
		D3D11_SDK_VERSION,
		&device,
		nullptr,
		&context)));

	// 접속과 슬롯 구성은 실제 구현을 부른다. 창을 열지 않고 원형·Layer 저장소와 WARP 장치만 준비한다.
	auto& game = CGameInstance::Get();
	game.m_vCanvasSize = {1280, 720};
	game.m_pPrototypeManager = std::make_unique<CPrototypeManager>(To_Index(LEVEL::END));
	game.m_pObjectManager = std::make_unique<CObjectManager>(To_Index(LEVEL::END));
	CHECK(
		SUCCEEDED(game.Add_Prototype(0, L"Prototype_Component_VIBuffer_Rect", CVIBufferRect::Create(device, context))));
	CHECK(SUCCEEDED(game.Add_Prototype(
		0,
		L"Prototype_Component_Shader_VtxTex",
		CShader::Create(device, context, L"Shader_VtxTex", VTXTEX::Elements))));
	CHECK(SUCCEEDED(game.Add_Prototype(
		g_iStaticLevelIndex,
		L"Prototype_Component_Sprite",
		CSpriteAsset::Create_SpritePrototype(device, context))));
	CHECK(SUCCEEDED(game.Add_Prototype(0, L"Prototype_GameObject_BackGround", CBackGround::Create(device, context))));
	CHECK(SUCCEEDED(game.Add_Prototype(0, L"Prototype_GameObject_Text", CUIText::Create(device, context))));
	game.m_pLevelManager = std::make_unique<CLevelManager>();
	CHECK(Check_TextClip());
	game.m_pFontManager = std::make_unique<CFontManager>();
	CHECK(SUCCEEDED(DWriteCreateFactory(
		DWRITE_FACTORY_TYPE_SHARED,
		__uuidof(IDWriteFactory),
		reinterpret_cast<IUnknown**>(game.m_pFontManager->m_Write.GetAddressOf()))));

	CHECK(Check_Lobby(device, context));

	auto previous = CLevelCharacterSelect::Create(device, context);
	CHECK(previous && SUCCEEDED(previous->Initialize()));

	auto& stage = previous->m_Screen;
	CHECK(stage.m_Profiles.size() == 25 && stage.m_Cards.size() == 50 && stage.m_PageTabs.size() == 12);

	CSlotViewport scroll;
	scroll.On_Wheel(-120, 25);
	scroll.Update(.18f);
	CHECK(scroll.Get_Position() == 1 && scroll.Get_Card(0).y == 591 && scroll.Get_Clip().h == 398);
	scroll.Go_ToRow(3, 25);
	scroll.Update(1);
	CHECK(scroll.First_VisibleRow() == 2);
	CHECK(scroll.Get_Card(24).x == 811.5f && scroll.Get_Card(24).y == 602.f);

	// 숲 위의 빈 슬롯은 생성 안내와 클릭을 유지하되, 목록의 불투명한 호버판을 그리지 않는다.
	ui.Begin_Frame({}, false, false, false);
	previous->Update_Priority(0.f);
	ui.End_Frame();
	ui.Begin_Frame({640, 340}, true, false, false);
	previous->Update_Priority(0.f);
	ui.End_Frame();

	const auto& focus = stage.m_Cards[1];
	CHECK(focus.focus && ui.Is_Hovered({UI_ACTION::SLOT, 0}) && focus.parts.back().view->visible);
	CHECK(
		std::none_of(
			focus.parts.begin(),
			focus.parts.end(),
			[](const auto& part)
			{
				return part.view->visible && part.local.w == 130.f && part.local.h == 212.f;
			}));

	// 목록의 실제 중간 배치를 검사한다. 목표 행으로 먼저 이동하면 두 교집합과 클릭 영역이 달라진다.
	auto& viewport = stage.m_Viewport;
	viewport.On_Wheel(-60, 25);
	viewport.On_Wheel(-60, 25);
	viewport.On_Wheel(-240, 25);
	ui.Begin_Frame({}, false, false, false);
	previous->Update_Priority(.45f);
	ui.End_Frame();

	const auto closeTo = [](float a, float b)
	{
		return std::abs(a - b) < .001f;
	};

	CHECK(viewport.Get_Target() == 3 && closeTo(viewport.Get_Position(), 2.5f));
	CHECK(closeTo(CSlotViewport::Intersect(viewport.Get_Card(14), viewport.Get_Clip()).h, 190.5f));
	ui.Begin_Frame({80, 150}, true, false, false);
	CHECK(ui.Is_Hovered({UI_ACTION::SLOT, 0}));
	previous->Update_Priority(0.f);
	ui.End_Frame();

	const auto& hover = *stage.m_Cards[0].parts[0].view;
	CHECK(hover.visible && closeTo(hover.rect.y, 214.f * 2 / 3) && closeTo(hover.uv.y, 186.5f / 378.f));

	// 빈 카드 생성 문구의 윗부분이 잘려도 문장 자체의 원점은 움직이지 않는다.
	ui.Begin_Frame({80, 150}, true, false, false);
	previous->Update_Priority(.072f);
	ui.End_Frame();

	const auto& label = *stage.m_Cards[0].parts.back().view;
	CHECK(closeTo(viewport.Get_Position(), 2.9f) && label.visible && label.textClip);
	CHECK(closeTo(label.textClip->top, 214.f * 2 / 3) && closeTo(label.textClip->bottom, 656.f));
	CHECK(label.rect.y < label.textClip->top && label.rect.y + label.rect.h > label.textClip->top);
	viewport.Go_ToRow(3, 25);
	ui.Begin_Frame({}, false, false, false);
	previous->Update_Priority(1.f);
	ui.End_Frame();
	ui.Begin_Frame({627, 527}, true, false, false);
	CHECK(ui.Is_Hovered({UI_ACTION::SLOT, 24}));
	ui.Begin_Frame({800, 527}, true, false, false);
	CHECK(!ui.Is_Hovered({UI_ACTION::SLOT, 24}) && !ui.Has_PointerOwner());
	viewport.Reset();
	ui.Reset();
	puts("PASS slot scrolling, partial UV and text clip, final row picking");
	Choose(stage, ui, 640, 340);
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::CLASSES);
	Choose(stage, ui, 130, 66);
	CHECK(CCharacterSelection::Get().job == 1);
	Choose(stage, ui, 306, 660);
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::ADVANCEMENT);

	// 오른쪽에서 들어오는 동안에는 전직 탭이 이동 중이므로 클릭을 받지 않는다.
	Choose(stage, ui, 1091, 91);
	CHECK(!stage.m_Slide.empty() && CCharacterSelection::Get().job == 1);
	stage.Update(.8f);
	CHECK(stage.m_Slide.empty());
	Choose(stage, ui, 1091, 91);
	CHECK(CCharacterSelection::Get().job == 2);
	Choose(stage, ui, 1200, 24);
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::CLASSES);
	Choose(stage, ui, 390, 320);
	CHECK(CCharacterSelection::Get().job == 0);
	Choose(stage, ui, 306, 660);
	stage.Update(.8f);
	Choose(stage, ui, 730, 505);
	CHECK(stage.m_Tier == 0);
	Choose(stage, ui, 925, 677);
	CHECK(stage.m_Waiting && CCharacterSelection::Get().createAfterTrial && Wait(3));
	stage.Show_Authenticated(*net.Get_Replication().Get_State());
	CHECK(ui.Accepts_Text() && stage.m_Page == CCharacterSelectScreen::PAGE::TRIAL);
	ui.On_Char(L'가');
	ui.On_Char(L'나');
	ui.On_Char(L'다');
	ui.On_Char(L'\r');
	stage.Update(.016f);
	CHECK(Wait(4));
	stage.Show_Authenticated(*net.Get_Replication().Get_State());
	CHECK(stage.m_Page == CCharacterSelectScreen::PAGE::TOWN && !ui.Accepts_Text());
	previous->Update(.016f);
	CHECK(
		game.m_pLevelManager->Has_PendingLevel() &&
		game.m_pLevelManager->Get_PendingLevelIndex() == To_Index(LEVEL::VILLAGE));
	CHECK(
		SUCCEEDED(game.m_pLevelManager->Apply_PendingLevel()) &&
		game.Get_CurrentLevelIndex() == To_Index(LEVEL::VILLAGE));

	const auto start = net.Get_Replication().Get_State()->players[0].World_X();
	CHECK(net.Send_Move(1, 0));

	const auto limit = GetTickCount64() + 2500;

	while (GetTickCount64() < limit && net.Get_Replication().Get_State()->players[0].World_X() == start)
	{
		net.Tick();
		Sleep(2);
	}

	CHECK(net.Get_Replication().Get_State()->players[0].World_X() > start);
	CHECK(net.Send_Move(0, 0));
	puts("PASS actual G06-to-G07 routed and initialized town assets on WARP and authoritative UDP movement");
	CHECK(Check_Windows(game, device, context, port, static_cast<uint16_t>(std::atoi(argv[2]))));
	net.Close();
	CHECK(net.Connect("127.0.0.1", port, static_cast<uint16_t>(std::atoi(argv[2]))) && Wait(0));
	CHECK(net.Send(Shared::C2S_LOGIN{"p1", "cain", 0}) && Wait(4));
	CHECK(net.Get_Replication().Get_State()->phase == "town");
	net.Close();

	auto shader = CShader::Create(device, context, L"Shader_VtxTex", VTXTEX::Elements);
	auto tex = CTexture::Create(device, context, L"Resource/UI/Lobby/ServerConnect.png", 1);
	auto rect = CVIBufferRect::Create(device, context);
	auto trans = CTransform::Create(device, context);
	CHECK(shader && tex && rect && trans);

	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = 340;
	desc.Height = 94;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET;

	ComPtr<ID3D11Texture2D> output, read;
	ComPtr<ID3D11RenderTargetView> rtv;
	CHECK(
		SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &output)) &&
		SUCCEEDED(device->CreateRenderTargetView(output.Get(), nullptr, &rtv)));
	context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);

	D3D11_VIEWPORT vp{0, 0, 340, 94, 0, 1};
	context->RSSetViewports(1, &vp);

	const float black[4]{};
	context->ClearRenderTargetView(rtv.Get(), black);

	float4x4_t view, projection;
	XMStoreFloat4x4(&view, XMMatrixIdentity());
	XMStoreFloat4x4(&projection, XMMatrixOrthographicLH(340, 94, 0, 1));
	trans->Scale(340, 94, 1);

	const float4_t white{1, 1, 1, 1}, uv{0, 0, 1, 1};
	CHECK(
		SUCCEEDED(trans->Bind_ShaderResource(shader.get(), "g_WorldMatrix")) &&
		SUCCEEDED(shader->Bind_Matrix("g_ViewMatrix", &view)) &&
		SUCCEEDED(shader->Bind_Matrix("g_ProjMatrix", &projection)) &&
		SUCCEEDED(shader->Bind_Vector("g_vColor", &white)) && SUCCEEDED(shader->Bind_Vector("g_vUVRect", &uv)) &&
		SUCCEEDED(tex->Bind_ShaderResource(shader.get(), "g_Texture", 0)) && SUCCEEDED(rect->Bind_Resources()) &&
		SUCCEEDED(shader->Begin(To_Index(VTXTEX_PASS::ALPHA_BLEND))) && SUCCEEDED(rect->Render()));
	desc.BindFlags = 0;
	desc.Usage = D3D11_USAGE_STAGING;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &read)));
	context->CopyResource(read.Get(), output.Get());

	D3D11_MAPPED_SUBRESOURCE mapped{};
	CHECK(SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped)));

	const auto* pixel = static_cast<const BYTE*>(mapped.pData) + 47 * mapped.RowPitch + 170 * 4;
	std::printf("button center RGBA=%u,%u,%u,%u\n", pixel[0], pixel[1], pixel[2], pixel[3]);
	CHECK(pixel[0] == 28 && pixel[1] == 46 && pixel[2] == 83 && pixel[3] == 255);
	context->Unmap(read.Get(), 0);
	game.Release_Engine();
	CoUninitialize();
	std::printf("checks=%u\n", checks);

	return 0;
}

int main(int argc, char** argv)
{
	return CWindowFlowFixture::Run(argc, argv);
}
