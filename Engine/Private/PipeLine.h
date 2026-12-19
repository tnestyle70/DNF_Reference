#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

// 카메라가 우선 갱신에서 쓴 행렬을 한 번 확정해 같은 프레임의 모든 월드 객체에 제공한다.
class CPipeLine final
{
public:
	CPipeLine();

public:
	void Update();

public:
	void XM_CALLCONV Set_Transform(D3D_TRANSFORM state, fmatrix_t value);
	const float4x4_t& Get_TransformFloat4x4(D3D_TRANSFORM state) const;

private:
	// 시점·투영을 열거형 첨자로 찾는다. Update 이후에 쓴 값은 다음 프레임에서 읽힌다.
	array<float4x4_t, To_Index(D3D_TRANSFORM::END)> m_Pending{};
	array<float4x4_t, To_Index(D3D_TRANSFORM::END)> m_Frame{};
};

NS_END
