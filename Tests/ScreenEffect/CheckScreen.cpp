#include "ScreenEffect.h"
#include "Shader.h"
#include "VIBufferRect.h"
#include "Sprite.h"
#include "Texture.h"

#include <objbase.h>

#include "../Test_Defines.h"

using Engine::ComPtr;
using Engine::CScreenEffect;
using Engine::SCREEN_EFFECT;
using PIXEL = std::array<uint8_t, 4>;

static void Check(bool bPassed, const char* pWhat)
{
	if (!bPassed)
	{
		throw std::runtime_error(pWhat);
	}
}

// 3종 원색과 알파가 서로 다른 패턴으로 바뀌어 좌표·채널 오류를 구별할 수 있다.
static PIXEL Source(int32_t iX, int32_t iY)
{
	return {uint8_t(iX * 3), uint8_t(iY * 5), uint8_t((iX * 29 + iY * 41) % 231), 184};
}

static void Check_Pixel(PIXEL Color, int32_t iX, int32_t iY, SCREEN_EFFECT eMode)
{
	const auto Before = Source(iX, iY);

	if (iX < 4 || iX >= 68 || iY < 5 || iY >= 41 || eMode == SCREEN_EFFECT::OFF)
	{
		Check(Color == Before, "outside viewport modified");

		return;
	}

	const auto [r, g, b, a] = Before;

	if (eMode != SCREEN_EFFECT::RADIAL_BLUR)
	{
		Check(Color[3] == a, "alpha mismatch");
	}

	if (eMode == SCREEN_EFFECT::GRAY)
	{
		Check(
			Color[0] == Color[1] && Color[1] == Color[2] && std::abs(Color[0] - (r * .30 + g * .59 + b * .11)) < .51,
			"gray coefficients");
	}

	if (eMode == SCREEN_EFFECT::SEPIA)
	{
		Check(
			std::abs(Color[0] - std::min(255., r * .393 + g * .769 + b * .189)) < .51 &&
				std::abs(Color[1] - (r * .349 + g * .686 + b * .168)) < .51 &&
				std::abs(Color[2] - (r * .272 + g * .534 + b * .131)) < .51,
			"sepia coefficients");
	}

	if (eMode == SCREEN_EFFECT::RETRO)
	{
		Check(Color == Source(iX - (iX - 4) % 5, iY - (iY - 5) % 5), "retro anchor");
	}

	if (eMode == SCREEN_EFFECT::BLUR)
	{
		int32_t iTotal = 0;

		for (int32_t iDX = -3; iDX <= 3; iDX += 2)
		{
			for (int32_t iDY = -3; iDY <= 3; iDY += 2)
			{
				iTotal += Source(std::clamp(iX + iDX, 4, 67), std::clamp(iY + iDY, 5, 40))[2];
			}
		}

		Check(std::abs(Color[2] - iTotal / 16.) < .51, "blur taps");
	}

	if (eMode == SCREEN_EFFECT::WAVE)
	{
		Check(Color[1] == g && std::abs(Color[0] - r) <= 15, "wave directions");
	}

	if (eMode == SCREEN_EFFECT::DARK && iX == 4)
	{
		Check(std::abs(Color[1] - .85 * (.4 * g + .15 * (r + g + b))) <= .51, "dark mask");
	}

	if (eMode == SCREEN_EFFECT::GLITCH)
	{
		Check(Color[1] == g && Color[0] >= r && Color[0] <= r + 15, "glitch channels");
	}

	if (eMode == SCREEN_EFFECT::DISSOLVE && iX == 4)
	{
		Check(Color[0] == 8 && Color[1] == 5 && Color[2] == 13, "dissolve threshold");
	}

	if (eMode == SCREEN_EFFECT::SCENE_TRANSITION && iX == 67)
	{
		Check(Color == Before, "transition trailing edge");
	}

	if (eMode == SCREEN_EFFECT::COLOR_CORRECTION)
	{
		Check(Color[0] == r, "correction red channel");
	}

	if (eMode == SCREEN_EFFECT::RADIAL_BLUR)
	{
		Check(Color[3] == 255 && (iX >= 12 || Color[0] > r), "radial motion");
	}
}

static void Check_Format(
	ID3D11Device* pDevice, ID3D11DeviceContext* pContext, CScreenEffect& Effect, DXGI_FORMAT eFormat)
{
	D3D11_TEXTURE2D_DESC Desc{};
	Desc.Width = 80;
	Desc.Height = 50;
	Desc.ArraySize = Desc.MipLevels = Desc.SampleDesc.Count = 1;
	Desc.Format = eFormat;
	Desc.BindFlags = D3D11_BIND_RENDER_TARGET;

	ComPtr<ID3D11Texture2D> pFrame, pRead;
	ComPtr<ID3D11RenderTargetView> pTarget;
	Check(SUCCEEDED(pDevice->CreateTexture2D(&Desc, nullptr, &pFrame)), "frame");
	Check(SUCCEEDED(pDevice->CreateRenderTargetView(pFrame.Get(), nullptr, &pTarget)), "RTV");
	Desc.BindFlags = 0;
	Desc.Usage = D3D11_USAGE_STAGING;
	Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	Check(SUCCEEDED(pDevice->CreateTexture2D(&Desc, nullptr, &pRead)), "readback");

	std::vector<PIXEL> Pixels;

	for (int32_t iY = 0; iY < 50; ++iY)
	{
		for (int32_t iX = 0; iX < 80; ++iX)
		{
			auto Color = Source(iX, iY);

			if (eFormat == DXGI_FORMAT_B8G8R8A8_UNORM)
			{
				std::swap(Color[0], Color[2]);
			}

			Pixels.push_back(Color);
		}
	}

	const D3D11_VIEWPORT Screen{0, 0, 80, 50, 0, 1}, Region{4, 5, 64, 36, 0, 1};
	pContext->RSSetViewports(1, &Screen);

	for (uint32_t iMode = 0; iMode < Engine::To_Index(SCREEN_EFFECT::END); ++iMode)
	{
		const auto eMode = static_cast<SCREEN_EFFECT>(iMode);
		pContext->UpdateSubresource(pFrame.Get(), 0, nullptr, Pixels.data(), 80 * sizeof(PIXEL), 0);
		pContext->OMSetRenderTargets(1, pTarget.GetAddressOf(), nullptr);
		Check(SUCCEEDED(Effect.Apply(pContext, pTarget.Get(), eMode, Region)), "apply");

		D3D11_VIEWPORT After{};
		UINT iCount = 1;
		pContext->RSGetViewports(&iCount, &After);
		Check(iCount == 1 && After.Width == 80 && After.Height == 50, "viewport restoration");
		pContext->OMSetRenderTargets(0, nullptr, nullptr);
		pContext->CopyResource(pRead.Get(), pFrame.Get());

		D3D11_MAPPED_SUBRESOURCE Read{};
		Check(SUCCEEDED(pContext->Map(pRead.Get(), 0, D3D11_MAP_READ, 0, &Read)), "map");

		int32_t iChanged = 0;

		for (int32_t iY = 0; iY < 50; ++iY)
		{
			const auto* pRow = static_cast<const uint8_t*>(Read.pData) + iY * Read.RowPitch;

			for (int32_t iX = 0; iX < 80; ++iX)
			{
				PIXEL Color{};
				std::memcpy(Color.data(), pRow + iX * sizeof(PIXEL), sizeof(PIXEL));

				if (eFormat == DXGI_FORMAT_B8G8R8A8_UNORM)
				{
					std::swap(Color[0], Color[2]);
				}

				Check_Pixel(Color, iX, iY, eMode);
				iChanged += Color != Source(iX, iY);
			}
		}

		pContext->Unmap(pRead.Get(), 0);
		Check((iChanged == 0) == (eMode == SCREEN_EFFECT::OFF), "unexpected changed pixel count");
	}
}

// 정수·비정수 확대와 상하 여백이 있는 경우를 비교한다. 발을 맞춘 뒤에도 확대율은 변하지 않아야 한다.
static void Check_FootAlignment()
{
	const Engine::float2_t Canvas{1280.f, 720.f};

	for (const auto& Area :
		 {D3D11_VIEWPORT{0, 0, 1280, 720, 0, 1},
		  D3D11_VIEWPORT{0, 0, 1920, 1080, 0, 1},
		  D3D11_VIEWPORT{.25f, 83.5f, 1400, 787.5f, 0, 1}})
	{
		for (const float fZoom : {1.f, 1.35f})
		{
			for (int i = 0; i < 64; ++i)
			{
				const Engine::float2_t Feet{153.25f + i * .325f, 336.34f - i * .19f};
				Engine::float4x4_t View{};
				DirectX::XMStoreFloat4x4(
					&View,
					DirectX::XMMatrixScaling(fZoom, fZoom, 1.f) * DirectX::XMMatrixTranslation(-55.2f, 32.1f, 0.f));

				const auto WorldPoint = DirectX::XMVectorSet(Feet.x - 640.f, 360.f - Feet.y, 0.f, 1.f);
				const auto Projection = DirectX::XMMatrixOrthographicLH(1280.f, 720.f, 0.f, 1.f);
				Engine::CSprite::Align_SpriteFeet(View, Feet, Canvas, Area);

				const auto Pixel = DirectX::XMVector3Project(
					WorldPoint,
					Area.TopLeftX,
					Area.TopLeftY,
					Area.Width,
					Area.Height,
					0.f,
					1.f,
					Projection,
					DirectX::XMLoadFloat4x4(&View),
					DirectX::XMMatrixIdentity());
				const float x = DirectX::XMVectorGetX(Pixel), y = DirectX::XMVectorGetY(Pixel);
				Check(std::abs(x - std::round(x)) < .001f && std::abs(y - std::round(y)) < .001f, "pixel anchor");
				Check(View._11 == fZoom && View._22 == fZoom, "zoom changed");
			}
		}
	}
}

// 가운데 두 텍셀만 4배로 확대한다. 양옆의 녹색 여백이나 보간된 색이 보이면 아틀라스 경계 처리 오류다.
static void Check_PointSprite(ComPtr<ID3D11Device> Device, ComPtr<ID3D11DeviceContext> Context)
{
	// 실제 Create와 Clone이 함께 쓰는 FX11 프로그램과 정점 버퍼를 통과한다.
	auto Shader = Engine::CShader::Create(Device, Context, L"Shader_VtxTex", Engine::VTXTEX::Elements);
	auto Rect = Engine::CVIBufferRect::Create(Device, Context);
	auto Texture = Engine::CTexture::Create(Device, Context, L"out/ScreenEffect/PointAtlas.png", 1);
	Check(Shader && Rect && Texture, "sprite prototypes");

	auto Atlas = std::dynamic_pointer_cast<Engine::CTexture>(Texture->Clone(nullptr));
	Check(Atlas && Atlas->Get_ResourceView(0) == Texture->Get_ResourceView(0), "shared atlas SRV");

	auto pPrototype = Engine::CSprite::Create(
		Device,
		Context,
		std::dynamic_pointer_cast<Engine::CShader>(Shader->Clone(nullptr)),
		std::dynamic_pointer_cast<Engine::CVIBufferRect>(Rect->Clone(nullptr)),
		{8.f, 4.f});

	Check(pPrototype && !pPrototype->Clone(nullptr), "sprite prototype or invalid clone");

	auto pTextures = std::make_shared<Engine::SPRITE_TEXTURES>();
	pTextures->emplace("atlas", Atlas);

	Engine::CSprite::SPRITE_DESC SpriteDesc{pTextures};
	auto pSprite = std::dynamic_pointer_cast<Engine::CSprite>(pPrototype->Clone(&SpriteDesc));
	Check(pSprite != nullptr, "sprite component");

	// 동작표의 번호는 연속일 필요가 없다. 잘못된 요청은 진행 중인 동작을 유지한다.
	const uint32_t Frames[]{8, 9, 10, 11, 16};
	Check(SUCCEEDED(pSprite->Set_Animation(Frames, .125, true)), "set animation");
	Check(SUCCEEDED(pSprite->Play_Animation(.75f)) && pSprite->Get_CurrentFrame() == 9, "animation wrap");
	Check(
		FAILED(pSprite->Set_Animation({}, .125, true)) && FAILED(pSprite->Set_Animation(Frames, 0., true)) &&
			FAILED(pSprite->Play_Animation(-.1f)) && pSprite->Get_CurrentFrame() == 9,
		"invalid animation changed frame");
	Check(
		SUCCEEDED(pSprite->Set_Animation(Frames, .125, false)) && SUCCEEDED(pSprite->Play_Animation(2.f)) &&
			pSprite->Get_CurrentFrame() == 16,
		"hold last animation frame");

	auto pOther = std::dynamic_pointer_cast<Engine::CSprite>(pPrototype->Clone(&SpriteDesc));
	Check(
		pOther && pOther->Get_CurrentFrame() == 0 && FAILED(pOther->Play_Animation(0.f)),
		"clones must not inherit another component's playback");

	const PIXEL Red{255, 0, 0, 255}, Blue{0, 0, 255, 255};
	ComPtr<ID3D11Texture2D> Target, Read;
	ComPtr<ID3D11RenderTargetView> RTV;
	D3D11_TEXTURE2D_DESC Desc{};
	Desc.ArraySize = Desc.MipLevels = Desc.SampleDesc.Count = 1;
	Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	Desc.Width = 8;
	Desc.Height = 4;
	Desc.BindFlags = D3D11_BIND_RENDER_TARGET;
	Check(SUCCEEDED(Device->CreateTexture2D(&Desc, nullptr, &Target)), "point target");
	Check(SUCCEEDED(Device->CreateRenderTargetView(Target.Get(), nullptr, &RTV)), "point RTV");
	Desc.BindFlags = 0;
	Desc.Usage = D3D11_USAGE_STAGING;
	Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	Check(SUCCEEDED(Device->CreateTexture2D(&Desc, nullptr, &Read)), "point readback");

	const D3D11_VIEWPORT Area{0, 0, 8, 4, 0, 1};
	Context->RSSetViewports(1, &Area);

	// 원본 자료와 분리한 3×3 BGR 테스트 그림이다. 왼쪽 위 세 칸만 파랑이고 중심과 나머지는 빨강이다.
	// 24비트 BMP는 한 행을 4바이트 배수로 맞춘다. 음수 높이를 사용해 윗줄부터 기록한다.
	{
		constexpr uint8_t Pixels[3][12] = {
			{255, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 0},
			{255, 0, 0, 0, 0, 255, 0, 0, 255, 0, 0, 0},
			{0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0, 0}};
		BITMAPFILEHEADER File{};
		BITMAPINFOHEADER Info{};
		File.bfType = 0x4D42;
		File.bfOffBits = sizeof(File) + sizeof(Info);
		File.bfSize = File.bfOffBits + sizeof(Pixels);
		Info.biSize = sizeof(Info);
		Info.biWidth = 3;
		Info.biHeight = -3;
		Info.biPlanes = 1;
		Info.biBitCount = 24;
		Info.biSizeImage = sizeof(Pixels);

		std::ofstream Output("out/ScreenEffect/CornerAtlas.bmp", std::ios::binary);
		Output.write(reinterpret_cast<const char*>(&File), sizeof(File));
		Output.write(reinterpret_cast<const char*>(&Info), sizeof(Info));
		Output.write(reinterpret_cast<const char*>(Pixels), sizeof(Pixels));
		Check(Output.good(), "edge fixture");
	}

	auto Corner = Engine::CTexture::Create(Device, Context, L"out/ScreenEffect/CornerAtlas.bmp", 1);
	Check(Corner != nullptr, "edge texture");

	const auto Check_Atlas = [&](const Engine::SPRITE_CAMERA& Camera,
								 Engine::float2_t vStart,
								 Engine::bool_t bFlip,
								 Engine::VTXTEX_PASS ePass = Engine::VTXTEX_PASS::POINT_SPRITE,
								 Engine::bool_t bCorner = false)
	{
		const auto matOriginalView = Camera.matView;
		const auto matOriginalProj = Camera.matProj;
		const Engine::f32_t fClear[4]{};
		Context->ClearRenderTargetView(RTV.Get(), fClear);
		Context->OMSetRenderTargets(1, RTV.GetAddressOf(), nullptr);
		Check(SUCCEEDED(pSprite->Bind_Resources(Camera)), "shared IA/VP");
		Check(std::memcmp(&Camera.matView, &matOriginalView, sizeof(matOriginalView)) == 0, "view modified");
		Check(std::memcmp(&Camera.matProj, &matOriginalProj, sizeof(matOriginalProj)) == 0, "projection modified");

		const Engine::SPRITE_RECT Destination{vStart.x, vStart.y, bCorner ? 12.f : 8.f, bCorner ? 12.f : 4.f};
		const auto vUV = bCorner ? Engine::CSprite::Atlas_UV({0, 0, 3, 3}, {3, 3}, bFlip)
								 : Engine::CSprite::Atlas_UV({1, 0, 2, 1}, {4, 1}, bFlip);
		const auto* pAtlas = bCorner ? Corner.get() : Atlas.get();
		Check(SUCCEEDED(pSprite->Render({Destination, pAtlas, vUV, {1, 1, 1, 1}, ePass})), "atlas sprite draw");
		Check(FAILED(pSprite->Render({Destination, nullptr, vUV})), "missing texture reused");
		Context->OMSetRenderTargets(0, nullptr, nullptr);
		Context->CopyResource(Read.Get(), Target.Get());

		D3D11_MAPPED_SUBRESOURCE Data{};
		Check(SUCCEEDED(Context->Map(Read.Get(), 0, D3D11_MAP_READ, 0, &Data)), "point map");

		for (UINT y = 0; y < 4; ++y)
		{
			const auto* Row = static_cast<const uint8_t*>(Data.pData) + y * Data.RowPitch;

			for (UINT x = 0; x < 8; ++x)
			{
				if (bCorner)
				{
					// 중앙 텍셀 4×4의 꼭짓점 하나만 50% 보간된다. 좌우 반전하면 그 위치도 옮겨진다.
					if (x >= 2 && x < 6)
					{
						const auto* pPixel = Row + x * sizeof(PIXEL);
						const bool bMixed = y == 0 && x == (bFlip ? 5u : 2u);

						if (bMixed)
						{
							Check(
								std::abs(int(pPixel[0]) - 128) <= 1 && pPixel[1] == 0 &&
									std::abs(int(pPixel[2]) - 128) <= 1,
								"diagonal corner blend");
						}
						else
						{
							Check(std::memcmp(pPixel, Red.data(), 3) == 0, "flat texel changed");
						}
					}

					continue;
				}

				const auto& Expected = ((x < 4) != bFlip) ? Red : Blue;
				Check(std::memcmp(Row + x * sizeof(PIXEL), Expected.data(), 3) == 0, "point color or atlas bleed");
			}
		}

		Context->Unmap(Read.Get(), 0);
	};

	// 월드는 한 픽셀 이동하고 같은 카메라에서 HUD는 화면에 고정한다.
	Engine::float4x4_t matView{}, matProj{};
	DirectX::XMStoreFloat4x4(&matProj, DirectX::XMMatrixOrthographicLH(8.f, 4.f, 0.f, 1.f));
	DirectX::XMStoreFloat4x4(&matView, DirectX::XMMatrixTranslation(1.f, 0.f, 0.f));
	Check_Atlas({matView, matProj, Area, false}, {-1.f, 0.f}, false);
	Check_Atlas({matView, matProj, Area, true}, {0.f, 0.f}, true);

	for (const bool bFlip : {false, true})
	{
		Check_Atlas({matView, matProj, Area, true}, {0.f, 0.f}, bFlip, Engine::VTXTEX_PASS::SPRITE_EDGE_SCALE);
		Check_Atlas({matView, matProj, Area, true}, {-2.f, -4.f}, bFlip, Engine::VTXTEX_PASS::SPRITE_EDGE_SCALE, true);
	}

	std::cout << "Edge scale, 64 atlas guard pixels and 32 mirrored corner pixels OK\n";

	// 발 (0, 0)이 화면의 (1.375, 0.375)에서 (1, 0)으로 맞춰져야 한다.
	// 그림의 시작점이 (0.625, 0.625)에 남으면 첫 픽셀 중심 (0.5, 0.5)을 덮지 못한다.
	DirectX::XMStoreFloat4x4(&matView, DirectX::XMMatrixTranslation(1.375f, -.375f, 0.f));
	Check_Atlas({matView, matProj, Area, false, {true, {0.f, 0.f}}}, {-.75f, .25f}, false);

	// 한 번 연결한 카메라와 사각형으로 단색, 타원 테두리, 시계 방향 90도 회전한 두 텍셀을 겹친다.
	// 테두리 안과 바깥에는 먼저 그린 녹색이 남고, 회전한 사각형에서는 빨강이 파랑 위에 있어야 한다.
	Context->OMSetRenderTargets(1, RTV.GetAddressOf(), nullptr);
	Check(SUCCEEDED(pSprite->Bind_Resources({matView, matProj, Area, true})), "shape camera");

	const Engine::float4_t Entire{0, 0, 1, 1};
	const Engine::SPRITE_DRAW Back{{0, 0, 8, 4}, nullptr, Entire, {0, 1, 0, 1}, Engine::VTXTEX_PASS::COLOR};
	const Engine::SPRITE_DRAW Ring{{2, 0, 4, 4}, nullptr, Entire, {1, 0, 0, 1}, Engine::VTXTEX_PASS::ELLIPSE, 1};
	const auto Crop = Engine::CSprite::Atlas_UV({1, 0, 2, 1}, {4, 1}, false);
	const Engine::SPRITE_DRAW Rotated{
		{-1, 1, 4, 2},
		Atlas.get(),
		Crop,
		{1, 1, 1, 1},
		Engine::VTXTEX_PASS::POINT_SPRITE,
		0.f,
		DirectX::XM_PIDIV2};

	Check(SUCCEEDED(pSprite->Render(Back)), "color layer");
	Check(SUCCEEDED(pSprite->Render(Ring)), "ellipse layer");
	Check(SUCCEEDED(pSprite->Render(Rotated)), "rotated sprite");

	Context->OMSetRenderTargets(0, nullptr, nullptr);
	Context->CopyResource(Read.Get(), Target.Get());

	D3D11_MAPPED_SUBRESOURCE Data{};
	Check(SUCCEEDED(Context->Map(Read.Get(), 0, D3D11_MAP_READ, 0, &Data)), "layers map");

	const PIXEL Green{0, 255, 0, 255};

	for (UINT y = 0; y < 4; ++y)
	{
		const auto* Row = static_cast<const uint8_t*>(Data.pData) + y * Data.RowPitch;

		for (UINT x = 0; x < 8; ++x)
		{
			const bool bRing = ((x == 2 || x == 5) && (y == 1 || y == 2)) || ((x == 3 || x == 4) && (y == 0 || y == 3));
			const auto& Expected = x < 2 ? (y < 2 ? Red : Blue) : (bRing ? Red : Green);
			Check(std::memcmp(Row + x * sizeof(PIXEL), Expected.data(), 3) == 0, "layer colors or rotation");
		}
	}

	Context->Unmap(Read.Get(), 0);

	for (auto pass : {Engine::VTXTEX_PASS::SPRITE_DESATURATE, Engine::VTXTEX_PASS::SPRITE_BLOOM})
	{
		Context->OMSetRenderTargets(1, RTV.GetAddressOf(), nullptr);
		Check(SUCCEEDED(pSprite->Render({{0, 0, 8, 4}, Atlas.get(), Entire, {1, 1, 1, 1}, pass})), "icon draw");
		Context->OMSetRenderTargets(0, nullptr, nullptr);
		Context->CopyResource(Read.Get(), Target.Get());
		Check(SUCCEEDED(Context->Map(Read.Get(), 0, D3D11_MAP_READ, 0, &Data)), "icon map");

		const auto& color = static_cast<const PIXEL*>(Data.pData)[2];

		if (pass == Engine::VTXTEX_PASS::SPRITE_DESATURATE)
		{
			Check(color[0] == 133 && color[1] == 52 && color[2] == 52, "icon saturation");
		}
		else
		{
			Check(color[0] == 255 && color[1] > 0 && color[2] > 0, "icon bloom taps");
		}

		Context->Unmap(Read.Get(), 0);
	}

	// 가운데 두 칸만 골라 양옆의 초록색이 흐림·굴절·색 분리로 넘어오는지 검사한다.
	for (auto pass :
		 {Engine::VTXTEX_PASS::SPRITE_TRAIL,
		  Engine::VTXTEX_PASS::SPRITE_GHOST,
		  Engine::VTXTEX_PASS::SPRITE_CUTIN,
		  Engine::VTXTEX_PASS::SPRITE_MIRROR})
	{
		for (bool bFlip : {false, true})
		{
			const auto vUV = Engine::CSprite::Atlas_UV({1, 0, 2, 1}, {4, 1}, bFlip);
			const Engine::f32_t fClear[4]{};
			Context->ClearRenderTargetView(RTV.Get(), fClear);
			Context->OMSetRenderTargets(1, RTV.GetAddressOf(), nullptr);
			Check(SUCCEEDED(pSprite->Render({{0, 0, 8, 4}, Atlas.get(), vUV, {1, 1, 1, 1}, pass})), "clip pass");
			Context->OMSetRenderTargets(0, nullptr, nullptr);
			Context->CopyResource(Read.Get(), Target.Get());
			Check(SUCCEEDED(Context->Map(Read.Get(), 0, D3D11_MAP_READ, 0, &Data)), "clip readback");

			for (UINT y = 0; y < 4; ++y)
			{
				const auto* Row =
					reinterpret_cast<const PIXEL*>(static_cast<const uint8_t*>(Data.pData) + y * Data.RowPitch);

				for (UINT x = 0; x < 8; ++x)
				{
					const auto& Pixel = Row[x];
					Check(!Pixel[1], "adjacent atlas leaked");

					if (pass == Engine::VTXTEX_PASS::SPRITE_TRAIL)
					{
						Check(Pixel[0] == (((x < 4) != bFlip) ? 167 : 88) && Pixel[0] + Pixel[2] == 255, "7-tap echo");
					}
					else if (pass == Engine::VTXTEX_PASS::SPRITE_CUTIN)
					{
						Check(!Pixel[0] && !Pixel[2], "cut-in offsets");
					}
					else
					{
						Check(Pixel[0] + Pixel[2] == 255, "mirror or ghost color");
					}
				}
			}

			Context->Unmap(Read.Get(), 0);
		}
	}

	std::cout << "Combat sprite shaders, four passes x mirrored atlas x 32 pixels OK\n";
}

int main()
{
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
	{
		return 1;
	}

	try
	{
		ComPtr<ID3D11Device> pDevice;
		ComPtr<ID3D11DeviceContext> pContext;
		Check(
			SUCCEEDED(D3D11CreateDevice(
				nullptr,
				D3D_DRIVER_TYPE_WARP,
				nullptr,
				0,
				nullptr,
				0,
				D3D11_SDK_VERSION,
				&pDevice,
				nullptr,
				&pContext)),
			"WARP");
		Check_FootAlignment();
		Check_PointSprite(pDevice, pContext);
		std::cout << "384 foot alignments, world/HUD, texture clone path, point sprite 4x and mirror (64 pixels) OK\n";
		std::cout << "Origin anchor (32 pixels), unchanged view and projection OK\n";
		std::cout << "Color, ellipse and clockwise sprite rotation (32 pixels) OK\n";

		CScreenEffect Effect;
		Check_Format(pDevice.Get(), pContext.Get(), Effect, DXGI_FORMAT_R8G8B8A8_UNORM);
		Check_Format(pDevice.Get(), pContext.Get(), Effect, DXGI_FORMAT_B8G8R8A8_UNORM);
		std::cout << "WARP screen effects, 2 formats x 13 modes x 4000 pixels + icon saturation/bloom OK\n";
	}
	catch (const std::exception& Error)
	{
		std::cerr << Error.what() << '\n';
		CoUninitialize();

		return 1;
	}

	CoUninitialize();

	return 0;
}
