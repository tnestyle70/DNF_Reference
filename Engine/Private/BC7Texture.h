#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

// 디스크에 기록한 DDS 파일 서명 4바이트, 기본 헤더 124바이트, DX10 확장 20바이트 순서다.
// 읽지 않는 예약 필드도 위치를 보존한다. 헤더가 끝나는 곳부터 한 장의 BC7 블록이 이어진다.
struct BC7_FILE_HEADER
{
	uint32_t iMagic{};
	uint32_t iHeaderSize{};
	uint32_t iFlags{};
	uint32_t iHeight{};
	uint32_t iWidth{};
	uint32_t iLinearSize{};
	uint32_t iDepth{};
	uint32_t iMipCount{};
	uint32_t iReserved[11]{};

	uint32_t iPixelFormatSize{};
	uint32_t iPixelFlags{};
	uint32_t iFourCC{};
	uint32_t iRGBBitCount{};
	uint32_t iChannelMasks[4]{};
	uint32_t iCaps{};
	uint32_t iCaps2{};
	uint32_t iOtherCaps[3]{};

	uint32_t iFormat{};
	uint32_t iDimension{};
	uint32_t iMiscFlags{};
	uint32_t iArraySize{};
	uint32_t iAlphaMode{};
};
static_assert(sizeof(BC7_FILE_HEADER) == 148);

// 기대 크기가 0이면 DDS 자체의 크기를 쓴다. 크기를 아는 호출자는 PNG의 폭과 높이를 전달해 대조할 수 있다.
bool_t Load_BC7Texture(ID3D11Device* pDevice, const wstring& strPath, UINT iExpectedWidth, UINT iExpectedHeight,
	ComPtr<ID3D11ShaderResourceView>& pOutView);

NS_END
