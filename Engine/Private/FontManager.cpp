#include "FontManager.h"
#include "GraphicDevice.h"
#include <dwrite_3.h>

NS_BEGIN(Engine)

HRESULT CFontManager::Begin_Text()
{
	if (m_Drawing || !m_Target)
	{
		return E_UNEXPECTED;
	}

	auto context = m_Device->Get_Context();

	// 그리기 순서는 Renderer가 소유한다. 연속된 텍스트 묶음 동안만 DXGI 표면을 D2D에 넘긴다.
	context->OMGetRenderTargets(1, m_SavedRTV.ReleaseAndGetAddressOf(), m_SavedDSV.ReleaseAndGetAddressOf());
	m_NumViewports = 1;
	context->RSGetViewports(&m_NumViewports, &m_SavedViewport);
	context->OMSetRenderTargets(0, nullptr, nullptr);

	const auto& viewport = m_Device->Get_Viewport();
	const auto canvas = m_Device->Get_CanvasSize();

	m_Target->BeginDraw();
	m_Target->SetTransform(D2D1::Matrix3x2F::Scale(viewport.Width / canvas.x, viewport.Height / canvas.y) *
						   D2D1::Matrix3x2F::Translation(viewport.TopLeftX, viewport.TopLeftY));
	m_Target->PushAxisAlignedClip(D2D1::RectF(0, 0, canvas.x, canvas.y), D2D1_ANTIALIAS_MODE_ALIASED);
	m_Drawing = true;

	return S_OK;
}

HRESULT CFontManager::Draw_Text(const TEXT_DESC& desc)
{
	if (!m_Drawing || desc.strText.size() > UINT32_MAX || To_Index(desc.eAlign) >= To_Index(TEXT_ALIGN::END))
	{
		return E_INVALIDARG;
	}

	const auto it = m_Formats.find(desc.strFontTag);

	if (it == m_Formats.end())
	{
		return E_INVALIDARG;
	}

	if (desc.strText.empty())
	{
		return S_OK;
	}

	ComPtr<IDWriteTextLayout> layout;
	const auto canvas = m_Device->Get_CanvasSize();
	HRESULT hr = m_Write->CreateTextLayout(desc.strText.data(), static_cast<UINT32>(desc.strText.size()),
										   it->second.Get(), canvas.x, canvas.y, layout.GetAddressOf());

	if (FAILED(hr))
	{
		return hr;
	}

	DWRITE_TEXT_METRICS metrics{};

	if (FAILED(hr = layout->GetMetrics(&metrics)))
	{
		return hr;
	}

	// 글자 수가 같아도 영문과 한글의 폭이 다르다. 공유 서식은 유지하고 넘친 줄에서만 크기를 조정한다.
	f32_t fY = desc.vPosition.y;

	if (desc.fMaxWidth > 0.f && metrics.widthIncludingTrailingWhitespace > desc.fMaxWidth)
	{
		const f32_t fHeight = metrics.height;
		const f32_t fSize = it->second->GetFontSize() * desc.fMaxWidth / metrics.widthIncludingTrailingWhitespace;
		const DWRITE_TEXT_RANGE Range{0, static_cast<UINT32>(desc.strText.size())};

		if (FAILED(hr = layout->SetFontSize(fSize, Range)) || FAILED(hr = layout->GetMetrics(&metrics)))
		{
			return hr;
		}

		fY += (fHeight - metrics.height) * .5f;
	}

	f32_t offset = 0;

	if (desc.eAlign == TEXT_ALIGN::CENTER)
	{
		offset = metrics.widthIncludingTrailingWhitespace * .5f;
	}

	if (desc.eAlign == TEXT_ALIGN::RIGHT)
	{
		offset = metrics.widthIncludingTrailingWhitespace;
	}

	m_Brush->SetColor(D2D1::ColorF(desc.vColor.x, desc.vColor.y, desc.vColor.z, desc.vColor.w));

	if (desc.clip)
	{
		const auto& r = *desc.clip;

		if (!(r.left < r.right && r.top < r.bottom))
		{
			return S_OK;
		}

		m_Target->PushAxisAlignedClip(D2D1::RectF(r.left, r.top, r.right, r.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
	}

	m_Target->DrawTextLayout({desc.vPosition.x - offset, fY}, layout.Get(), m_Brush.Get());

	if (desc.clip)
	{
		m_Target->PopAxisAlignedClip();
	}

	return S_OK;
}

HRESULT CFontManager::End_Text()
{
	if (!m_Drawing)
	{
		return E_UNEXPECTED;
	}

	m_Target->PopAxisAlignedClip();

	const HRESULT hr = m_Target->EndDraw();

	m_Drawing = false;

	auto context = m_Device->Get_Context();
	context->OMSetRenderTargets(1, m_SavedRTV.GetAddressOf(), m_SavedDSV.Get());
	context->RSSetViewports(m_NumViewports, &m_SavedViewport);
	m_SavedRTV.Reset();
	m_SavedDSV.Reset();

	return hr;
}

bool_t CFontManager::Is_Drawing() const
{
	return m_Drawing;
}

HRESULT CFontManager::Add_Font(const wstring& tag, const wstring& family, f32_t size, bool_t bold)
{
	if (tag.empty() || family.empty() || !isfinite(size) || size <= 0)
	{
		return E_INVALIDARG;
	}

	ComPtr<IDWriteTextFormat> format;
	HRESULT hr = m_Write->CreateTextFormat(
		family.c_str(), nullptr, bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
		DWRITE_FONT_STRETCH_NORMAL, size, L"ko-kr", format.GetAddressOf());

	if (FAILED(hr))
	{
		return hr;
	}

	format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

	return m_Formats.emplace(tag, move(format)).second ? S_OK : HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
}

HRESULT CFontManager::Add_FileFont(const wstring& strFontTag, const wstring& strFile, f32_t fSize,
					 const wstring& strFamily)
{
	if (strFontTag.empty() || strFile.empty() || !isfinite(fSize) || fSize <= 0.f)
	{
		return E_INVALIDARG;
	}

	if (m_Formats.contains(strFontTag))
	{
		return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
	}

	// 응용 프로그램의 비공개 컬렉션만 만든다. 운영체제의 글꼴 목록은 변경하지 않는다.
	ComPtr<IDWriteFontCollection> pCollection;
	const auto Found = m_FileFonts.find(strFile);

	if (Found != m_FileFonts.end())
	{
		pCollection = Found->second;
	}
	else
	{
		error_code Error;
		const auto Path = filesystem::absolute(strFile, Error);
		ComPtr<IDWriteFactory5> pFactory;
		ComPtr<IDWriteFontFile> pFile;
		ComPtr<IDWriteFontSetBuilder1> pBuilder;
		ComPtr<IDWriteFontSet> pSet;
		ComPtr<IDWriteFontCollection1> pNew;

		if (Error || FAILED(m_Write.As(&pFactory)) ||
			FAILED(m_Write->CreateFontFileReference(Path.c_str(), nullptr, &pFile)) ||
			FAILED(pFactory->CreateFontSetBuilder(&pBuilder)) || FAILED(pBuilder->AddFontFile(pFile.Get())) ||
			FAILED(pBuilder->CreateFontSet(&pSet)) ||
			FAILED(pFactory->CreateFontCollectionFromFontSet(pSet.Get(), &pNew)) || !pNew->GetFontFamilyCount())
		{
			return E_FAIL;
		}

		pCollection = pNew;
	}

	// 파일명과 DirectWrite가 기대하는 패밀리 이름은 서로 다를 수 있다.
	ComPtr<IDWriteFontFamily> pFamily;
	ComPtr<IDWriteFont> pFont;
	ComPtr<IDWriteLocalizedStrings> pNames;
	wchar_t szName[256]{};
	ComPtr<IDWriteTextFormat> pFormat;

	// TTC에는 여러 서체가 들어 있다. 정렬 순서가 달라도 요청한 서체를 고르고, 누락된 경우 첫 서체로 바꾸지 않는다.
	UINT32 iFamily = 0;
	BOOL bFound = FALSE;

	if (!strFamily.empty() && (FAILED(pCollection->FindFamilyName(strFamily.c_str(), &iFamily, &bFound)) || !bFound))
	{
		return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
	}

	if (FAILED(pCollection->GetFontFamily(iFamily, &pFamily)) || FAILED(pFamily->GetFont(0, &pFont)) ||
		FAILED(pFamily->GetFamilyNames(&pNames)) ||
		FAILED(pNames->GetString(0, szName, 256)) ||
		FAILED(m_Write->CreateTextFormat(szName, pCollection.Get(), pFont->GetWeight(), pFont->GetStyle(),
										 pFont->GetStretch(), fSize, L"ko-kr", &pFormat)) ||
		FAILED(pFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)))
	{
		return E_FAIL;
	}

	m_FileFonts.try_emplace(strFile, pCollection);
	m_Formats.emplace(strFontTag, move(pFormat));

	return S_OK;
}

void CFontManager::Release_Target()
{
	m_Brush.Reset();
	m_Target.Reset();
}

HRESULT CFontManager::Initialize(CGraphicDevice* pDevice)
{
	// 글자도 같은 스왑 체인에 그린다. 장치는 GameInstance가 폰트 관리자보다 오래 보관한다.
	m_Device = pDevice;

	if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_Factory.GetAddressOf())))
	{
		return E_FAIL;
	}

	if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
		reinterpret_cast<IUnknown**>(m_Write.GetAddressOf()))))
	{
		return E_FAIL;
	}

	if (FAILED(Ready_Target()))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CFontManager::Ready_Target()
{
	ComPtr<IDXGISurface> surface;
	HRESULT hr = m_Device->Get_SwapChain()->GetBuffer(0, IID_PPV_ARGS(&surface));

	if (FAILED(hr))
	{
		return hr;
	}

	const auto properties = D2D1::RenderTargetProperties(
		D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
	ComPtr<ID2D1RenderTarget> target;

	if (FAILED(hr = m_Factory->CreateDxgiSurfaceRenderTarget(surface.Get(), &properties, &target)))
	{
		return hr;
	}

	ComPtr<ID2D1SolidColorBrush> brush;

	if (FAILED(hr = target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &brush)))
	{
		return hr;
	}

	target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
	m_Target = move(target);
	m_Brush = move(brush);

	return S_OK;
}

unique_ptr<CFontManager> CFontManager::Create(CGraphicDevice* pDevice)
{
	if (!pDevice)
	{
		return nullptr;
	}

	auto pInstance = make_unique<CFontManager>();

	if (FAILED(pInstance->Initialize(pDevice)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
