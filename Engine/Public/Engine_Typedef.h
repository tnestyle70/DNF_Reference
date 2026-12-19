#pragma once

#include "Core_Macro.h"
#include <DirectXMath.h>
#include <wrl/client.h>

// 수업에서 쓰는 기본형과 DirectX 형식의 별칭은 여기서 선언한다.
NS_BEGIN(Engine)

using Microsoft::WRL::ComPtr;

using f32_t = float;
using f64_t = double;
using bool_t = bool;

// 멤버와 구조체에 저장하는 형식. 정렬 제약이 없어 값 멤버로 둘 수 있다.
using float2_t = DirectX::XMFLOAT2;
using float3_t = DirectX::XMFLOAT3;
using float4_t = DirectX::XMFLOAT4;
using float4x4_t = DirectX::XMFLOAT4X4;

// 계산용 SIMD 형식. 16바이트 정렬이 필요해 멤버로 저장하지 않고 함수 안에서만 쓴다.
using vector_t = DirectX::XMVECTOR;
using matrix_t = DirectX::XMMATRIX;

// 매개변수 전용 별칭. XM_CALLCONV와 함께 써야 레지스터로 넘어간다.
// vector는 1~3번째 fvector_t, 4번째 gvector_t, 5~6번째 hvector_t, 7번째부터 cvector_t다.
// matrix는 첫 번째만 fmatrix_t이고 나머지는 DirectX::CXMMATRIX를 그대로 쓴다.
using fvector_t = DirectX::FXMVECTOR;
using gvector_t = DirectX::GXMVECTOR;
using hvector_t = DirectX::HXMVECTOR;
using cvector_t = DirectX::CXMVECTOR;
using fmatrix_t = DirectX::FXMMATRIX;
NS_END