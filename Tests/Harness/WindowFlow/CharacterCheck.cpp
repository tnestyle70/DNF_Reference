#include "WindowFlowFixture.h"
#include "FontManager.h"
#include "GraphicDevice.h"
#include "PipeLine.h"
#include "Renderer.h"
#include "InputDevice.h"
#include "UIInventory.h"
#include "PotionQuick.h"
#include "../../Test_Defines.h"
#include <wincodec.h>

using namespace Engine;
using namespace Client;

#define REQUIRE(expr)                                                                                                  \
	do                                                                                                                 \
	{                                                                                                                  \
		if (!(expr))                                                                                                   \
		{                                                                                                              \
			std::printf("Character check failed at %d: %s\n", __LINE__, #expr);                                        \
			return false;                                                                                              \
		}                                                                                                              \
	} while (false)

// --screenshots를 지정한 경우에만 run.py가 만든 임시 폴더에 쓴다. 화면의 알파는 무시한다.
bool CWindowFlowFixture::Save_Frame(
	const wchar_t* name, const D3D11_MAPPED_SUBRESOURCE& pixels, UINT width, UINT height)
{
	wchar_t folder[32768]{};
	const DWORD length = GetEnvironmentVariableW(L"WINDOWFLOW_SCREENSHOTS", folder, 32768);

	if (!length)
	{
		return true;
	}

	REQUIRE(length < 32768);

	const auto path = std::filesystem::path(folder) / name;
	ComPtr<IWICImagingFactory> factory;
	ComPtr<IWICStream> stream;
	ComPtr<IWICBitmapEncoder> encoder;
	ComPtr<IWICBitmapFrameEncode> frame;
	ComPtr<IWICBitmap> bitmap;
	ComPtr<IWICBitmapSource> rgb;
	REQUIRE(
		SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))));
	REQUIRE(SUCCEEDED(factory->CreateBitmapFromMemory(
		width,
		height,
		GUID_WICPixelFormat32bppBGR,
		pixels.RowPitch,
		pixels.RowPitch * height,
		static_cast<BYTE*>(pixels.pData),
		&bitmap)));

	// 픽셀 검사는 1280×720에서 하고, 추가되는 연출 19장만 24비트 RGB 원본 기준 총 25.8 MB로 줄인다.
	ComPtr<IWICBitmapScaler> scaler;
	IWICBitmapSource* source = bitmap.Get();

	if (std::wstring_view(name).starts_with(L"effect-") && !std::wstring_view(name).starts_with(L"effect-venus") &&
		!std::wstring_view(name).starts_with(L"effect-stage-constellation"))
	{
		REQUIRE(SUCCEEDED(factory->CreateBitmapScaler(&scaler)));
		REQUIRE(SUCCEEDED(scaler->Initialize(source, 896, 504, WICBitmapInterpolationModeFant)));
		source = scaler.Get();
	}

	REQUIRE(SUCCEEDED(WICConvertBitmapSource(GUID_WICPixelFormat24bppBGR, source, &rgb)));
	REQUIRE(SUCCEEDED(factory->CreateStream(&stream)));
	REQUIRE(SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)));
	REQUIRE(SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)));
	REQUIRE(SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)));
	REQUIRE(SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)));
	REQUIRE(SUCCEEDED(frame->WriteSource(rgb.Get(), nullptr)));

	return SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

bool CWindowFlowFixture::With_Capture(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
									  const std::function<bool(const Capture&)>& run)
{
	// 스왑 체인 없이 게임의 사각형과 DirectWrite 글자를 같은 WARP 표면에 그린다.
	auto& game = CGameInstance::Get();
	game.m_pGraphicDevice = std::make_unique<CGraphicDevice>();

	auto& graphics = *game.m_pGraphicDevice;
	graphics.m_Device = device;
	graphics.m_Context = context;
	graphics.m_Canvas = {1280, 720};
	// 논리 좌표는 항상 1280×720이다. 두 번째 실행에서만 실제 표면을 150%로 만들어 다시 그린다.
	const bool bFullHD = GetEnvironmentVariableW(L"DNF_TEST_WARP_1080", nullptr, 0) != 0;
	const UINT width = bFullHD ? 1920 : 1280, height = bFullHD ? 1080 : 720;
	graphics.m_Viewport = {0, 0, float(width), float(height), 0, 1};

	D3D11_TEXTURE2D_DESC desc{
		width,
		height,
		1,
		1,
		DXGI_FORMAT_B8G8R8A8_UNORM,
		{1, 0},
		D3D11_USAGE_DEFAULT,
		D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
		0,
		0};
	ComPtr<ID3D11Texture2D> target, staging;
	ComPtr<IDXGISurface> surface;
	REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &target)));
	REQUIRE(SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, &graphics.m_Target)));
	REQUIRE(SUCCEEDED(target.As(&surface)));
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)));

	auto& fonts = *game.m_pFontManager;
	fonts.m_Device = &graphics;
	REQUIRE(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, fonts.m_Factory.ReleaseAndGetAddressOf())));

	const auto props = D2D1::RenderTargetProperties(
		D2D1_RENDER_TARGET_TYPE_DEFAULT,
		D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_IGNORE),
		96,
		96);

	REQUIRE(SUCCEEDED(fonts.m_Factory->CreateDxgiSurfaceRenderTarget(surface.Get(), &props, &fonts.m_Target)));
	REQUIRE(SUCCEEDED(fonts.m_Target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &fonts.m_Brush)));

	// 실제 출력에서 밝은 글자와 어두운 바탕을 함께 확인한다. 제출한 문구도 검사해 다른 창으로 통과하지 않는다.
	std::vector<uint32_t> reference;
	const Capture render = [&](const CLevelWorld& scene, const wchar_t* file, const wchar_t* label, RECT region) -> bool
	{
		// HUD가 꺼지는 입장 컷신은 호출자가 전용 시트를 확인한다. 일반 화면은 문구를 계속 검사한다.
		bool found = label == nullptr;

		for (size_t i = 0; label && i < scene.m_UsedOverlays; ++i)
		{
			const auto& item = scene.m_Overlays[i];
			found |= item->Is_Text() && item->m_Text.find(label) != std::wstring::npos;
		}

		REQUIRE(found);
		// 하네스는 Update_Engine을 건너뛴다. 이름표와 그림이 같은 프레임의 카메라를 사용하도록 반영한다.
		game.m_pPipeLine->Update();
		REQUIRE(SUCCEEDED(game.Render_Begin({0, 0, 0, 1})));
		REQUIRE(SUCCEEDED(game.m_pRenderer->Draw(&graphics, SCREEN_EFFECT::OFF)));
		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->CopyResource(staging.Get(), target.Get());

		D3D11_MAPPED_SUBRESOURCE mapped{};
		REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));

		// 파일명이 없는 프레임은 효과만 뺀 비교용이다. RGB 상위 4비트를 비교해 미세한 반올림을 무시한다.
		if (bFullHD)
		{
			region = {region.left * 3 / 2, region.top * 3 / 2, region.right * 3 / 2, region.bottom * 3 / 2};
		}
		const bool compare = file && std::wstring_view(file).starts_with(L"effect-");
		size_t cursor = 0, changed = 0;

		if (!file)
		{
			reference.resize(static_cast<size_t>(region.right - region.left) * (region.bottom - region.top));
		}

		int bright = 0, dark = 0;

		for (LONG y = region.top; y < region.bottom; ++y)
		{
			const auto* row = static_cast<const BYTE*>(mapped.pData) + y * mapped.RowPitch;

			for (LONG x = region.left; x < region.right; ++x)
			{
				bright += row[x * 4 + 2] > 150 && row[x * 4 + 1] > 105;
				dark += row[x * 4 + 2] < 75 && row[x * 4 + 1] < 75;

				if (!file || compare)
				{
					const auto color = reinterpret_cast<const uint32_t*>(row)[x] & 0x00f0f0f0;

					if (!file)
					{
						reference[cursor] = color;
					}
					else if (cursor < reference.size())
					{
						changed += reference[cursor] != color;
					}

					++cursor;
				}
			}
		}

		const bool saved = !file || Save_Frame(file, mapped, width, height);
		context->Unmap(staging.Get(), 0);

		if (compare)
		{
			std::printf("%ls: %zu changed pixels\n", file, changed);
			REQUIRE(cursor == reference.size() && changed >= 512);
			reference.clear();
		}

		REQUIRE(saved && (!file || (bright > 10 && dark > 40)));

		return true;
	};
	const bool ok = run(render);
	fonts.Release_Target();
	fonts.m_Device = nullptr;
	game.m_pGraphicDevice.reset();
	return ok;
}

bool CWindowFlowFixture::Check_Character(CLevelWorld& field, uint16_t port, uint16_t udp, const Capture& render)
{
	auto& game = CGameInstance::Get();
	const auto capture = [&](const wchar_t* file, const wchar_t* label, RECT region)
	{
		return render(field, file, label, region);
	};

	Frame(field, 2, 2, false, VK_ESCAPE);
	Frame(field);
	REQUIRE(capture(L"menu.png", L"내정보", {175, 93, 500, 210}));
	REQUIRE(field.m_Window && Click(field, Client::WINDOW_ACTION::MENU_PICK, 0));
	REQUIRE(capture(L"character.png", L"장비 점수", {356, 218, 520, 244}));
	REQUIRE(field.m_Window && Click(field, Client::WINDOW_ACTION::INFO_DETAILS));
	Frame(field, 680, 349);
	REQUIRE(capture(L"detail.png", L"출혈로 주는 피해", {697, 327, 1000, 378}));
	Frame(field, 2, 2, false, VK_END);
	Frame(field);
	REQUIRE(capture(L"detail-end.png", L"지속피해", {590, 567, 798, 597}));
	Frame(field, 2, 2, false, 'M');
	REQUIRE(!field.m_Window);
	Frame(field, 2, 2, false, 'I');
	Frame(field, 957, 189);
	REQUIRE(capture(L"necklace.png", Shared::Epic_Items()[6].name, {620, 193, 940, 243}));

	const auto& rep = CNetworkManager::Get().Get_Replication();
	auto* bag = dynamic_cast<CUIInventory*>(field.m_Window.get());
	REQUIRE(bag);
	const auto drag = [&](float x, float y, float tx, float ty)
	{
		Frame(field, x, y, true);
		Frame(field, tx, ty, true);
		Frame(field, tx, ty, false);
		Frame(field);
	};
	const auto waitFor = [&](auto ready)
	{
		const auto deadline = GetTickCount64() + 5000;
		while (!ready() && GetTickCount64() < deadline)
		{
			Sleep(5);
			Frame(field);
		}
		return ready();
	};

	// 같은 귀속 부위를 우클릭으로 해제하고 가방에서 다시 장착한다. 서버 비트 변경까지 기다린다.
	auto& pointer = *game.m_pInputDevice;
	pointer.m_Pointer.rgbButtons[To_Index(MOUSE_BUTTON::RB)] = 0x80;
	field.m_Window->Handle_Input();
	Frame(field);
	REQUIRE(waitFor([&] { return bag->Bag_Quantity("dragon:6") == 1; }));
	Frame(field);
	REQUIRE(capture(L"bag-set-removed.png", L"장비 인벤토리", {740, 80, 1030, 516}));
	const auto itemCell = [&](const char* id)
	{
		const auto it = std::find(bag->m_BagCells.begin(), bag->m_BagCells.end(), id);
		return static_cast<int>(it - bag->m_BagCells.begin());
	};
	const auto slot = itemCell("dragon:6");
	REQUIRE(slot < 48);
	drag(767 + (slot % 8) * 32.9f, 344 + (slot / 8) * 30.1f, 957, 189);
	REQUIRE(waitFor([&] { return bag->Bag_Quantity("dragon:6") == 0; }));

	const auto weapon = rep.Get_State()->profile.weapon;
	REQUIRE(!weapon.empty() && bag->m_BagCells[47].empty());
	drag(963, 146, 997, 495);
	REQUIRE(waitFor([&] { return rep.Get_State()->profile.weapon.empty() && bag->m_BagCells[47] == weapon; }));
	Frame(field);
	REQUIRE(capture(L"bag-weapon-removed.png", L"무기 미장착", {740, 80, 1030, 516}));
	drag(997, 495, 963, 146);
	REQUIRE(waitFor([&] { return rep.Get_State()->profile.weapon == weapon; }));

	const auto potion = itemCell("potion");
	REQUIRE(potion < 48);
	drag(767 + (potion % 8) * 32.9f, 344 + (potion / 8) * 30.1f, 280, 700);
	REQUIRE(CPotionQuick::Get().Get_Slot() == 0);
	drag(280, 700, 446, 700);
	REQUIRE(CPotionQuick::Get().Get_Slot() == 5);
	drag(446, 700, 997, 495);
	REQUIRE(CPotionQuick::Get().Get_Slot() == -1 && itemCell("potion") == potion);
	std::puts("PASS equipped item right click, set/weapon drag and potion shortcut move/remove");

	const auto toggle = [&](bool equipped) -> bool
	{
		REQUIRE(field.m_Window && Click(field, Client::WINDOW_ACTION::SELECT_EPIC, 6));
		REQUIRE(field.m_Window && Click(field, Client::WINDOW_ACTION::TOGGLE_EPIC, 6));

		const auto deadline = GetTickCount64() + 5000;

		while (rep.Get_State() && GetTickCount64() < deadline)
		{
			const auto& stats = rep.Get_State()->stats;

			if (((stats.epicMask & (1u << 6)) != 0) == equipped)
			{
				return stats[Shared::STAT::STRENGTH] == (equipped ? 4334 : 4248);
			}

			Sleep(5);
			Frame(field);
		}

		return false;
	};

	REQUIRE(toggle(false));
	Frame(field, 2, 2, false, VK_ESCAPE);
	REQUIRE(!field.m_Window);
	Frame(field, 2, 2, false, 'M');
	Frame(field);
	REQUIRE(capture(L"without-necklace.png", L"4248", {281, 323, 433, 348}));
	Frame(field, 2, 2, false, 'M');
	Frame(field, 2, 2, false, VK_ESCAPE);
	REQUIRE(field.m_Window && Click(field, Client::WINDOW_ACTION::MENU_PICK, 27));
	REQUIRE(field.m_Window && Click(field, Client::WINDOW_ACTION::SHOP_PAGE, 2));
	REQUIRE(toggle(true));
	Frame(field);
	REQUIRE(capture(L"armory.png", Shared::Epic_Items()[6].name, {797, 160, 1127, 300}));
	Frame(field, 2, 2, false, VK_ESCAPE);
	REQUIRE(!field.m_Window);

	// 서버 상태가 갱신되기 전에 다음 클릭을 보내지 않는다. 이후 거래 검사를 위해 원래 채널로 돌아온다.
	REQUIRE(rep.Get_State() && rep.Get_State()->channel == 7);

	for (const int channel : {8, 7})
	{
		Frame(field, 1120, 14);
		Frame(field, 1120, 14, true);
		Frame(field, 1120, 14);

		// 입력을 처리한 다음 프레임에 열린 창의 글자와 버튼이 렌더 큐에 올라간다.
		Frame(field);
		REQUIRE(field.m_Window);

		if (channel == 8)
		{
			REQUIRE(capture(L"channel.png", L"채널선택", {550, 63, 729, 85}));
		}

		REQUIRE(Click(field, Client::WINDOW_ACTION::CHOOSE_CHANNEL, channel));
		REQUIRE(field.m_Window && rep.Get_State()->channel != channel);
		REQUIRE(Click(field, Client::WINDOW_ACTION::ENTER));

		const auto deadline = GetTickCount64() + 5000;

		while (field.m_Window && GetTickCount64() < deadline)
		{
			Sleep(5);
			Frame(field);
		}

		REQUIRE(!field.m_Window && rep.Get_State() && rep.Get_State()->channel == channel);

		if (channel == 8)
		{
			Frame(field, 1120, 14);
			REQUIRE(capture(L"town-8.png", L"ch08.", {1088, 2, 1252, 26}));
		}
	}

	REQUIRE(Check_Venus(field, port, udp, render));
	REQUIRE(Check_Harbor(field, port, udp, render));
	std::puts("PASS WARP character sheet, detail scroll, necklace tooltip and town channels 7 -> 8 -> 7");

	return true;
}
