#include "Texture.h"

#include "BC7Texture.h"
#include "Shader.h"

#include <wincodec.h>

NS_BEGIN(Engine)

CTexture::CTexture(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CComponent(move(pDevice), move(pContext))
{
}

CTexture::~CTexture() = default;

HRESULT CTexture::Bind_ShaderResource(CShader* pShader, const char* pName, uint32_t iTextureIndex) const
{
	ID3D11ShaderResourceView* pView = Get_ResourceView(iTextureIndex);

	if (!pShader || !pView)
	{
		return E_FAIL;
	}

	if (FAILED(pShader->Bind_ShaderResourceView(pName, pView)))
	{
		return E_FAIL;
	}

	return S_OK;
}

ID3D11ShaderResourceView* CTexture::Get_ResourceView(uint32_t iTextureIndex) const
{
	if (iTextureIndex >= m_Views.size())
	{
		return nullptr;
	}

	return m_Views[iTextureIndex].Get();
}

HRESULT CTexture::Initialize_Prototype(const wstring& strPath, uint32_t iNumTextures)
{
	// 여러 파일은 base%d.png처럼 0부터 번호를 끼워 넣는다. 파일이 하나라면 경로 그대로도 허용한다.
	const size_t iMarker = strPath.find(L"%d");

	if (!m_pDevice || strPath.empty() || iNumTextures == 0 ||
		(iNumTextures > 1 && iMarker == wstring::npos))
	{
		return E_FAIL;
	}

	vector<ComPtr<ID3D11ShaderResourceView>> Views;

	for (uint32_t i = 0; i < iNumTextures; ++i)
	{
		wstring strFilePath = strPath;

		if (iMarker != wstring::npos)
		{
			strFilePath.replace(iMarker, 2, to_wstring(i));
		}

		// 판단 1. 게시된 DDS는 BC7 압축을 유지한다. PNG는 WIC에서 4바이트 텍셀로 복원한다.
		// 부위별 도트와 UI는 가는 외곽선·알파를 보존하고, 큰 배경과 컷인은 제작 때 비교한 DDS를 사용한다.
		ComPtr<ID3D11ShaderResourceView> pView{};
		const auto strExtension = filesystem::path(strFilePath).extension().wstring();

		if (_wcsicmp(strExtension.c_str(), L".dds") == 0)
		{
			if (!Load_BC7Texture(m_pDevice.Get(), strFilePath, 0, 0, pView))
			{
				return E_FAIL;
			}
		}
		else if (FAILED(Load_WicTexture(m_pDevice.Get(), strFilePath, pView)))
		{
			return E_FAIL;
		}

		Views.push_back(move(pView));
	}

	// 중간 파일이 빠졌다면 지역 Views만 정리된다. 모든 번호가 준비된 경우에만 원형에 남긴다.
	m_Views = move(Views);

	return S_OK;
}

// Initialize_Prototype에서 파일 하나를 넘긴다. GPU에 픽셀을 복사하고 셰이더가 읽을 뷰만 호출자에게 돌려준다.
HRESULT CTexture::Load_WicTexture(ID3D11Device* pDevice, const wstring& strPath,
	ComPtr<ID3D11ShaderResourceView>& pOutView)
{
	WIC_IMAGE Image{};

	if (FAILED(Decode_WicImage(strPath, Image)))
	{
		return E_FAIL;
	}

	// 판단 1. 애니메이션은 UV 또는 SRV를 교체한다. 픽셀을 다시 쓰지 않으므로 생성 시 한 번만 업로드한다.
	D3D11_TEXTURE2D_DESC TextureDesc{};
	TextureDesc.Width = Image.iWidth;
	TextureDesc.Height = Image.iHeight;
	TextureDesc.MipLevels = 1;
	TextureDesc.ArraySize = 1;
	TextureDesc.Format = Image.eFormat;
	TextureDesc.SampleDesc.Count = 1;
	TextureDesc.Usage = D3D11_USAGE_IMMUTABLE;
	TextureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

	// SysMemPitch는 다음 행까지의 바이트 수다. WIC에 넘긴 행 간격을 그대로 사용해야 줄이 밀리지 않는다.
	D3D11_SUBRESOURCE_DATA InitialData{};
	InitialData.pSysMem = Image.pPixels.get();
	InitialData.SysMemPitch = Image.iRowBytes;
	ComPtr<ID3D11Texture2D> pTexture{};

	if (FAILED(pDevice->CreateTexture2D(&TextureDesc, &InitialData, pTexture.GetAddressOf())))
	{
		return E_FAIL;
	}

	// 뷰가 텍스처를 참조하므로 함수가 끝나 지역 pTexture가 해제된 뒤에도 Bind_ShaderResource에서 읽을 수 있다.
	if (FAILED(pDevice->CreateShaderResourceView(pTexture.Get(), nullptr, pOutView.GetAddressOf())))
	{
		return E_FAIL;
	}

	return S_OK;
}

// PNG와 같은 일반 이미지의 첫 프레임을 읽고 GPU가 해석할 채널 순서를 함께 기록한다.
// COM 초기화와 해제는 호출 스레드가 맡는다. WIC 객체는 픽셀 복사가 끝나면 모두 해제된다.
HRESULT CTexture::Decode_WicImage(const wstring& strPath, WIC_IMAGE& pOutImage)
{
	ComPtr<IWICImagingFactory> pFactory{};

	if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFactory))))
	{
		return E_FAIL;
	}

	// 예외 1. 파일에 접근할 수 없거나 지원하는 디코더가 없으면 다음 단계에 넘길 원본이 없다.
	ComPtr<IWICBitmapDecoder> pDecoder{};

	if (FAILED(pFactory->CreateDecoderFromFilename(strPath.c_str(), nullptr, GENERIC_READ,
		WICDecodeMetadataCacheOnLoad, pDecoder.GetAddressOf())))
	{
		return E_FAIL;
	}

	ComPtr<IWICBitmapFrameDecode> pFrame{};

	if (FAILED(pDecoder->GetFrame(0, pFrame.GetAddressOf())))
	{
		return E_FAIL;
	}

	// 판단 1. 이미 채널당 8비트인 RGBA와 BGRA는 원래 순서대로 올린다. BGRA를 RGBA로
	// 직접 바꿀 필요가 없다. DXGI 형식을 맞추면 셰이더의 Sample 결과는 두 경우 모두 RGBA 순서다.
	WICPixelFormatGUID PixelFormat{};

	if (FAILED(pFrame->GetPixelFormat(&PixelFormat)))
	{
		return E_FAIL;
	}

	IWICBitmapSource* pSource = pFrame.Get();
	ComPtr<IWICFormatConverter> pConverter{};

	if (IsEqualGUID(PixelFormat, GUID_WICPixelFormat32bppBGRA))
	{
		pOutImage.eFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
	}
	else if (!IsEqualGUID(PixelFormat, GUID_WICPixelFormat32bppRGBA))
	{
		// 판단 1-1. 팔레트, 회색조와 미리 알파를 곱한 형식은 RGBA로 변환한다.
		// 블렌드 단계에서 알파를 곱하므로 미리 곱한 색을 그대로 넘기면 반투명 가장자리가 어두워진다.
		if (FAILED(pFactory->CreateFormatConverter(pConverter.GetAddressOf())))
		{
			return E_FAIL;
		}

		if (FAILED(pConverter->Initialize(pFrame.Get(), GUID_WICPixelFormat32bppRGBA,
			WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
		{
			return E_FAIL;
		}

		pSource = pConverter.Get();
	}

	// pSource는 pFrame 또는 pConverter의 포인터를 빌린다. 둘 다 CopyPixels가 끝날 때까지 살아 있다.
	if (FAILED(pSource->GetSize(&pOutImage.iWidth, &pOutImage.iHeight)))
	{
		return E_FAIL;
	}

	// 예외 2. 빈 이미지와 DX11 최대 크기를 넘는 이미지는 메모리를 할당하기 전에 거른다.
	// 한 변이 최대 16384픽셀이므로 전체 바이트 수도 CopyPixels가 받는 UINT 범위에 든다.
	if (pOutImage.iWidth == 0 || pOutImage.iWidth > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
		pOutImage.iHeight == 0 || pOutImage.iHeight > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
	{
		return E_FAIL;
	}

	constexpr UINT iBytesPerPixel = 4;
	pOutImage.iRowBytes = pOutImage.iWidth * iBytesPerPixel;

	const UINT iBufferSize = pOutImage.iRowBytes * pOutImage.iHeight;

	// CopyPixels가 행 전체를 채우므로 버퍼를 먼저 0으로 쓰는 작업은 생략한다. 실패한 버퍼는 업로드하지 않는다.
	pOutImage.pPixels = make_unique_for_overwrite<BYTE[]>(iBufferSize);

	if (FAILED(pSource->CopyPixels(nullptr, pOutImage.iRowBytes, iBufferSize, pOutImage.pPixels.get())))
	{
		return E_FAIL;
	}

	return S_OK;
}

unique_ptr<CTexture> CTexture::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext,
	const wstring& strPath, uint32_t iNumTextures)
{
	auto pInstance = unique_ptr<CTexture>(new CTexture(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype(strPath, iNumTextures)))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CTexture::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CTexture>(new CTexture(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
