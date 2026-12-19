#pragma once

#include <Windows.h>
#include <d3d11.h>

#include "Engine_StdDefines.h"
#include "Engine_Enums.h"
#include "Engine_Typedef.h"

NS_BEGIN(Engine)

// MainApp이 Engine을 시작할 때 한 번 넘긴다. 창은 Client가 만들고 Engine은 핸들만 받는다(4.4).
// 캔버스는 UI 배치와 마우스 좌표의 기준 크기이고, 창 크기가 달라도 16:9 뷰포트에 맞춰 그린다.
struct ENGINE_DESC
{
	HINSTANCE hInstance{};
	HWND hWnd{};
	WINMODE eWinMode{WINMODE::WIN};
	uint32_t iNumLevels{};
	uint32_t iWinSizeX{};
	uint32_t iWinSizeY{};
	uint32_t iCanvasSizeX{};
	uint32_t iCanvasSizeY{};
};

// 사각형 하나의 정점. CShader가 Elements로 입력 배치를 만든다.
struct VTXTEX
{
	float3_t vPosition{};
	float2_t vTexcoord{};

	// 배열 크기를 초기화 식에서 정하므로 수업과 같이 =를 쓴다. CShader::Create가 span으로 크기까지 받는다.
	static constexpr D3D11_INPUT_ELEMENT_DESC Elements[] = {
		{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
		{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
	};
};

// 스크롤 중에도 글자의 시작점은 고정하고 이 캔버스 영역 안에 들어온 획만 표시한다.
struct TEXT_CLIP
{
	f32_t left{}, top{}, right{}, bottom{};
};

// 글자 한 줄. Draw_Text가 끝날 때까지만 문자열을 빌려 쓰므로 view로 받는다. 좌표는 캔버스 기준이다.
struct TEXT_DESC
{
	wstring_view strFontTag{};
	wstring_view strText{};
	float2_t vPosition{};
	float4_t vColor{1.f, 1.f, 1.f, 1.f};
	TEXT_ALIGN eAlign{TEXT_ALIGN::LEFT};
	std::optional<TEXT_CLIP> clip{};
	// 0이면 원래 크기를 유지한다. 스크롤로 잘려 보이는 폭과 한 줄을 배치할 전체 폭은 별개다.
	f32_t fMaxWidth{};
};

// 원형을 복제해 층에 넣는 입력. 입력이 다섯 개라 하나로 묶는다(DNF 1-8).
struct LAYER_OBJECT_DESC
{
	uint32_t iPrototypeLevelIndex{};
	wstring strPrototypeTag{};
	uint32_t iLayerLevelIndex{};
	wstring strLayerTag{};
	void* pArg{};
};

NS_END
