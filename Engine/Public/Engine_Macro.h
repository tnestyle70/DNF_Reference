#pragma once

#include "Core_Macro.h"

// Engine.vcxproj만 ENGINE_EXPORTS를 정의한다. 같은 헤더를 읽는 Client에서는 dllimport가 된다.
#ifdef ENGINE_EXPORTS
#define ENGINE_DLL __declspec(dllexport)
#else
#define ENGINE_DLL __declspec(dllimport)
#endif

// 함수 안 정적 지역 변수로 하나만 만든다. 클래스 전체에 ENGINE_DLL이 붙어 있어야 Client와 Engine이
// 같은 Get()의 정적 변수를 쓴다(4.3).
#define DECLARE_SINGLETON(CLASSNAME)	\
	NO_COPY(CLASSNAME)					\
public:									\
	static CLASSNAME& Get()				\
	{									\
		static CLASSNAME Instance{};	\
		return Instance;				\
	}

// 실패 이유를 사용자에게 보여 줄 때만 쓴다. 쓰는 곳에서 Windows.h를 이미 include했다.
#define MSG_BOX(MESSAGE) ::MessageBox(nullptr, TEXT(MESSAGE), TEXT("System Message"), MB_OK)
