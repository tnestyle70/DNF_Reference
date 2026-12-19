#include "Camera.h"
#include "GameInstance.h"

NS_BEGIN(Engine)

CCamera::CCamera(float2_t canvasSize) : m_CanvasSize(canvasSize) {}

void CCamera::Update_Priority() const
{
	const auto view = DirectX::XMMatrixScaling(m_Scale, m_Scale, 1.f) *
					  DirectX::XMMatrixTranslation((m_Scale - 1.f) * m_CanvasSize.x * .5f + m_Offset.x,
												   (1.f - m_Scale) * m_CanvasSize.y * .5f - m_Offset.y, 0.f);
	auto& game = CGameInstance::Get();
	game.Set_Transform(D3D_TRANSFORM::VIEW, view);
	game.Set_Transform(D3D_TRANSFORM::PROJ, DirectX::XMMatrixOrthographicLH(m_CanvasSize.x, m_CanvasSize.y, 0.f, 1.f));
}

void CCamera::Follow(float2_t target, float2_t anchor, float4_t bounds)
{
	// 확대 후에도 좌·상단 및 우·하단 경계 밖의 빈 공간이 보이지 않도록 이동 범위를 제한한다.
	const f32_t factor = 1.f - m_Scale;

	m_Offset.x = clamp(anchor.x - target.x * m_Scale, bounds.z * factor, bounds.x * factor);
	m_Offset.y = clamp(anchor.y - target.y * m_Scale, bounds.w * factor, bounds.y * factor);
}

bool_t CCamera::Set_Zoom(f32_t scale)
{
	if (!isfinite(scale) || scale < 1.f)
	{
		return false;
	}

	m_Scale = scale;

	return true;
}

f32_t CCamera::Get_Zoom() const
{
	return m_Scale;
}

float2_t CCamera::World_ToCanvas(float2_t world) const
{
	return {world.x * m_Scale + m_Offset.x, world.y * m_Scale + m_Offset.y};
}

float2_t CCamera::Canvas_ToWorld(float2_t canvas) const
{
	return {(canvas.x - m_Offset.x) / m_Scale, (canvas.y - m_Offset.y) / m_Scale};
}

NS_END
