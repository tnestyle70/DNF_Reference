#include "WindowFlowFixture.h"
#include "FontManager.h"
#include "UIFont.h"
#include "GraphicDevice.h"
#include "../../Test_Defines.h"
#include <wincodec.h>

using namespace Engine;

#define REQUIRE(expr)                                                                                                  \
	do                                                                                                                 \
	{                                                                                                                  \
		if (!(expr))                                                                                                   \
		{                                                                                                              \
			std::printf("Text clip failure line %d: %s\n", __LINE__, #expr);                                           \
			return false;                                                                                              \
		}                                                                                                              \
	} while (false)

bool CWindowFlowFixture::Check_TextClip()
{
	// 게임의 스왑 체인 대신 메모리 비트맵을 쓴다. Begin_Text와 End_Text는 별도 WARP 컨텍스트에서 실행한다.
	constexpr UINT width = 400, height = 216, margin = 8, scale = 2;
	CGraphicDevice graphics;
	REQUIRE(SUCCEEDED(D3D11CreateDevice(
		nullptr,
		D3D_DRIVER_TYPE_WARP,
		nullptr,
		D3D11_CREATE_DEVICE_BGRA_SUPPORT,
		nullptr,
		0,
		D3D11_SDK_VERSION,
		graphics.m_Device.GetAddressOf(),
		nullptr,
		graphics.m_Context.GetAddressOf())));
	graphics.m_Canvas = {192.f, 100.f};
	graphics.m_Viewport = {8.f, 8.f, 384.f, 200.f, 0.f, 1.f};
	graphics.m_Context->RSSetViewports(1, &graphics.m_Viewport);

	ComPtr<IWICImagingFactory> wic;
	ComPtr<IWICBitmap> bitmap;
	REQUIRE(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))));
	REQUIRE(SUCCEEDED(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap)));

	CFontManager fonts;
	fonts.m_Device = &graphics;
	REQUIRE(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, fonts.m_Factory.GetAddressOf())));
	REQUIRE(SUCCEEDED(DWriteCreateFactory(
		DWRITE_FACTORY_TYPE_SHARED,
		__uuidof(IDWriteFactory),
		reinterpret_cast<IUnknown**>(fonts.m_Write.GetAddressOf()))));

	const auto properties = D2D1::RenderTargetProperties(
		D2D1_RENDER_TARGET_TYPE_SOFTWARE,
		D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
		96.f,
		96.f);

	REQUIRE(SUCCEEDED(fonts.m_Factory->CreateWicBitmapRenderTarget(bitmap.Get(), &properties, &fonts.m_Target)));
	fonts.m_Target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
	REQUIRE(SUCCEEDED(fonts.m_Target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &fonts.m_Brush)));
	// 다른 서체가 들어 있는 TTC라도 지정한 이름이 빠지면 실패해야 하며 같은 태그로 다시 등록할 수 있어야 한다.
	REQUIRE(fonts.Add_FileFont(L"test", DnfUI::DefaultPath, 32.f, L"AbsentTestFamily") == HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
	REQUIRE(SUCCEEDED(fonts.Add_FileFont(L"test", DnfUI::DefaultPath, 32.f, DnfUI::DefaultFamily)));
	REQUIRE(fonts.m_Formats.at(L"test")->GetFontWeight() == DWRITE_FONT_WEIGHT_NORMAL);

	// 같은 묶음에서 첫 줄만 자른다. 다음 줄의 Draw_Text가 첫 줄의 clip을 물려받으면 화면에 글자가 남지 않는다.
	const TEXT_CLIP clip{35.f, 16.f, 95.f, 27.f};
	auto draw = [&](bool clipped, std::vector<uint32_t>& pixels) -> bool
	{
		REQUIRE(SUCCEEDED(fonts.Begin_Text()));
		fonts.m_Target->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));

		TEXT_DESC label{L"test", L"시로코 서버", {8.f, 4.f}};

		if (clipped)
		{
			label.clip = clip;
		}

		REQUIRE(SUCCEEDED(fonts.Draw_Text(label)));
		label.clip.reset();
		label.vPosition.y += 50.f;
		REQUIRE(SUCCEEDED(fonts.Draw_Text(label)));
		REQUIRE(SUCCEEDED(fonts.End_Text()));
		pixels.resize(width * height);

		return SUCCEEDED(
			bitmap->CopyPixels(nullptr, width * 4, width * height * 4, reinterpret_cast<BYTE*>(pixels.data())));
	};

	std::vector<uint32_t> reference, actual;
	REQUIRE(draw(false, reference));
	REQUIRE(draw(true, actual));

	UINT kept{}, removed{}, following{};

	for (UINT y = margin; y < height - margin; ++y)
	{
		for (UINT x = margin; x < width - margin; ++x)
		{
			const UINT i = y * width + x;
			const bool second = y >= margin + 50 * scale;
			const bool inside = x >= margin + scale * clip.left && x < margin + scale * clip.right &&
								y >= margin + scale * clip.top && y < margin + scale * clip.bottom;
			const uint32_t expected = (second || inside) ? reference[i] : 0;

			if (actual[i] != expected)
			{
				std::printf("Text clip mismatch (%u,%u) expected=%08x actual=%08x\n", x, y, expected, actual[i]);

				return false;
			}

			if (reference[i])
			{
				++(second ? following : inside ? kept : removed);
			}
		}
	}

	REQUIRE(kept && removed && following);
	std::printf("PASS text clip WIC: kept=%u removed=%u next line=%u\n", kept, removed, following);

	// 캐릭터 카드와 같은 폭에 한글·영문 최대 길이를 그려 양쪽 끝과 가운데 정렬을 픽셀로 확인한다.
	REQUIRE(SUCCEEDED(fonts.Add_FileFont(L"slot", DnfUI::DefaultPath, 16.f, DnfUI::DefaultFamily)));

	for (const auto* name : {L"Lv.115  가나다라마바사아자차", L"Lv.115  WWWWWWWWWW"})
	{
		REQUIRE(SUCCEEDED(fonts.Begin_Text()));
		fonts.m_Target->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));

		TEXT_DESC label{L"slot", name, {96.f, 10.f}};
		label.eAlign = TEXT_ALIGN::CENTER;
		label.fMaxWidth = 158.f;
		REQUIRE(SUCCEEDED(fonts.Draw_Text(label)));
		REQUIRE(SUCCEEDED(fonts.End_Text()));
		REQUIRE(SUCCEEDED(
			bitmap->CopyPixels(nullptr, width * 4, width * height * 4, reinterpret_cast<BYTE*>(actual.data()))));

		UINT left = width, right = 0;

		for (UINT i = 0; i < actual.size(); ++i)
		{
			if (actual[i])
			{
				left = std::min(left, i % width);
				right = std::max(right, i % width);
			}
		}

		// 바탕체의 영문은 한글의 반폭이다. 영문 18자는 144px에 들어가므로 158px까지 늘어나면 안 된다.
		const UINT textWidth = name[8] == L'W' ? 144 : 158;
		const UINT center = margin + 96 * scale;
		const UINT half = textWidth * scale / 2;
		std::printf("slot text: width=%u, left=%u, right=%u\n", textWidth, left, right);
		REQUIRE(left >= center - half - scale && left <= center - half + 5 * scale);
		REQUIRE(right >= center + half - 5 * scale && right <= center + half + scale);
		REQUIRE(std::abs(int(left + right) - int(2 * center)) <= 3 * int(scale));
		REQUIRE(fonts.m_Formats.at(L"slot")->GetFontSize() == 16.f);
	}

	std::puts("PASS fitted character names (10 Hangul, 10 half-width Latin)");

	return true;
}
