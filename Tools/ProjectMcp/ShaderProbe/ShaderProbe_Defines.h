#pragma once

#include <Windows.h>
#include "Engine_StdDefines.h"
#include "Engine_Typedef.h"

#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <nlohmann/json.hpp>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3DX11Effect;

NS_BEGIN(ShaderProbe)

using namespace Engine;
using JSON = nlohmann::ordered_json;
using RGBA = array<uint8_t, 4>;

// 음수 HRESULT를 받은 지점을 구별한다. 실패 후에는 부분 결과를 성공 값으로 돌려주지 않는다.
void Check_Result(HRESULT hr, const char* pOperation);

// 기법과 패스는 호출자가 넘긴 Effect가 소유한다. 별도 창이나 게임 객체는 생성하지 않는다.
JSON Test_TexturePixel(ID3D11Device* pDevice, ID3D11DeviceContext* pContext, ID3DX11Effect* pEffect);

NS_END
