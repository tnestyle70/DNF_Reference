#pragma once

#include <Windows.h>
#include <d3d11_1.h>

#include "Engine_StdDefines.h"
#include "Engine_Macro.h"
#include "Engine_Typedef.h"
#include "Engine_Enums.h"
#include "Engine_Struct.h"
#include "Engine_Function.h"

// ENGINE_DLL 클래스가 ComPtr·unique_ptr·map 같은 표준 형식 멤버를 가지면 C4251 경고가 난다.
// Engine과 Client를 같은 툴셋·같은 /MD(d) CRT로 빌드한다는 전제(4.3)에서만 끈다.
#pragma warning(disable : 4251)

// dinput.h, d3dx11effect.h(FX11), DirectXTK, d2d1·dwrite는 cpp에서만 include한다.
// Public 헤더에 외부 형식이 필요하면 struct ID3DX11Effect;처럼 앞선 선언만 둔다.

NS_BEGIN(Engine)

// 모든 GameObject가 가진 Transform 컴포넌트의 태그. 헤더의 static wstring과 달리 번역 단위마다 복사·초기화되지 않는다.
inline constexpr wchar_t g_szTransformComTag[]{L"Com_Transform"};

// 모든 레벨이 함께 쓰는 원형·객체 자리. 이 번호로는 레벨을 만들지 않으므로 레벨이 바뀌어도 비워지지 않는다(4.6).
inline constexpr uint32_t g_iStaticLevelIndex{};

NS_END