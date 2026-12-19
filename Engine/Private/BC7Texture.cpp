#include "BC7Texture.h"

NS_BEGIN(Engine)

static bool_t Is_BC7Image(const BC7_FILE_HEADER& Header)
{
	constexpr uint32_t iDDS = 0x20534444;
	constexpr uint32_t iDX10 = 0x30315844;
	constexpr uint32_t iFourCCFlag = 0x4;

	// 예외 1. DX10 확장이 있어야 BC7과 2D 텍스처 여부를 확인할 수 있다.
	if (Header.iMagic != iDDS || Header.iHeaderSize != 124 || Header.iPixelFormatSize != 32 ||
		!(Header.iPixelFlags & iFourCCFlag) || Header.iFourCC != iDX10)
	{
		return false;
	}

	// 판단 1. 한 장만 저장한 파일은 깊이와 밉 개수를 0으로 생략하거나 1로 기록한다.
	// 배열, 볼륨, 큐브맵과 추가 밉은 이 경로의 한 장짜리 초기 데이터로 표현할 수 없다.
	if (Header.iDepth > 1 || Header.iMipCount > 1 || Header.iCaps2 != 0 ||
		Header.iFormat != DXGI_FORMAT_BC7_UNORM || Header.iDimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D ||
		Header.iMiscFlags != 0 || Header.iArraySize != 1)
	{
		return false;
	}

	// 기존 알파 블렌드와 함께 쓰는 미지정, 일반 알파, 불투명 형식만 허용한다.
	if (Header.iAlphaMode != 0 && Header.iAlphaMode != 1 && Header.iAlphaMode != 3)
	{
		return false;
	}

	return Header.iWidth > 0 && Header.iWidth <= 8192 && Header.iHeight > 0 && Header.iHeight <= 8192;
}

bool_t Load_BC7Texture(ID3D11Device* pDevice, const wstring& strPath, UINT iExpectedWidth, UINT iExpectedHeight,
	ComPtr<ID3D11ShaderResourceView>& pOutView)
{
	// 판단 1. 이 장치에서 텍스처를 만들고 셰이더가 읽을 수 있어야 한다.
	// 지원하지 않으면 호출자가 PNG를 선택할 수 있도록 기존 뷰를 바꾸지 않고 실패를 알린다.
	UINT iSupport = 0;
	constexpr UINT iRequired = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE;

	if (!pDevice || FAILED(pDevice->CheckFormatSupport(DXGI_FORMAT_BC7_UNORM, &iSupport)) ||
		(iSupport & iRequired) != iRequired)
	{
		return false;
	}

	ifstream File(filesystem::path(strPath), ios::binary);
	BC7_FILE_HEADER Header{};

	if (!File.read(reinterpret_cast<char*>(&Header), sizeof(Header)) || !Is_BC7Image(Header))
	{
		return false;
	}

	if ((iExpectedWidth && Header.iWidth != iExpectedWidth) || (iExpectedHeight && Header.iHeight != iExpectedHeight))
	{
		return false;
	}

	// 4×4 텍셀당 16바이트다. 헤더가 밉 개수를 생략했어도 실제 파일 끝이 첫 이미지 끝과 일치해야 한다.
	// 원본 RGBA8의 16픽셀은 64바이트다. BC7은 색과 알파를 근사하는 값과 보간 인덱스를 16바이트에 담는다.
	// SysMemPitch는 압축된 블록 한 행의 길이다. 텍셀 한 행의 길이를 넣으면 다음 블록 행부터 위치가 밀린다.
	constexpr UINT iBlockSide = 4;
	constexpr UINT iBlockBytes = 16;
	const UINT iColumns = (Header.iWidth + iBlockSide - 1) / iBlockSide;
	const UINT iRows = (Header.iHeight + iBlockSide - 1) / iBlockSide;
	const UINT iPitch = iColumns * iBlockBytes;
	const UINT iByteCount = iPitch * iRows;
	constexpr UINT iLinearSizeFlag = 0x80000;

	if ((Header.iFlags & iLinearSizeFlag) && Header.iLinearSize != iByteCount)
	{
		return false;
	}

	const auto DataOffset = File.tellg();
	File.seekg(0, ios::end);

	if (File.tellg() - DataOffset != iByteCount)
	{
		return false;
	}

	File.seekg(DataOffset);

	// 파일 읽기가 버퍼 전체를 채운다. 먼저 0을 쓰거나 CPU에서 RGBA8로 풀면 큰 컷인일수록 복사량이 커진다.
	// 파일이 중간에 잘리면 초기화되지 않은 부분까지 GPU가 읽지 않도록 즉시 중단한다.
	auto pBlocks = make_unique_for_overwrite<char[]>(iByteCount);

	if (!File.read(pBlocks.get(), iByteCount))
	{
		return false;
	}

	// 가로·세로에는 원본 텍셀 수를 넣는다. 압축은 저장 방식만 바꾸므로 PNG와 같은 UV를 사용할 수 있다.
	D3D11_TEXTURE2D_DESC TextureDesc{};
	TextureDesc.Width = Header.iWidth;
	TextureDesc.Height = Header.iHeight;
	TextureDesc.ArraySize = 1;
	TextureDesc.MipLevels = 1;
	TextureDesc.SampleDesc.Count = 1;
	TextureDesc.Format = DXGI_FORMAT_BC7_UNORM;
	TextureDesc.Usage = D3D11_USAGE_IMMUTABLE;
	TextureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	D3D11_SUBRESOURCE_DATA InitialData{pBlocks.get(), iPitch, 0};
	ComPtr<ID3D11Texture2D> pTexture{};

	if (FAILED(pDevice->CreateTexture2D(&TextureDesc, &InitialData, pTexture.GetAddressOf())))
	{
		return false;
	}

	// SRV를 통해 샘플링할 때 GPU가 해당 블록의 텍셀을 해석한다. 픽셀 셰이더에는 별도 복원 코드가 필요 없다.
	// 뷰가 텍스처 수명을 연장하므로 함수가 끝날 때 CPU 블록과 지역 텍스처 포인터를 놓아도 된다.
	ComPtr<ID3D11ShaderResourceView> pView{};

	if (FAILED(pDevice->CreateShaderResourceView(pTexture.Get(), nullptr, pView.GetAddressOf())))
	{
		return false;
	}

	pOutView = move(pView);

	return true;
}

NS_END
