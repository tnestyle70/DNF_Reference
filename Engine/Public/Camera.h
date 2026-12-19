#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

// 월드 좌표는 캔버스 왼쪽 위에서 오른쪽·아래로 증가한다. D3D의 월드 원점은 캔버스 중심이다.
class ENGINE_DLL CCamera final
{
public:
	explicit CCamera(float2_t canvasSize);

public:
	// Follow에서 구한 이동량과 현재 배율로 이번 프레임의 시점·투영 행렬을 등록한다.
	void Update_Priority() const;

public:
	void Follow(float2_t target, float2_t anchor, float4_t bounds);
	bool_t Set_Zoom(f32_t scale);
	f32_t Get_Zoom() const;

	// 이름표의 기준점은 월드에서 화면으로, 클릭 위치는 화면에서 월드로 옮긴다.
	float2_t World_ToCanvas(float2_t world) const;
	float2_t Canvas_ToWorld(float2_t canvas) const;

private:
	float2_t m_CanvasSize{};
	// 캔버스 좌표 = 월드 좌표 × 배율 + 이동량. 캔버스 크기는 확대해도 바뀌지 않는다.
	float2_t m_Offset{};
	f32_t m_Scale{1.f};
};

NS_END
