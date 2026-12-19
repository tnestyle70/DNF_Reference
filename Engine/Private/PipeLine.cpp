#include "PipeLine.h"

NS_BEGIN(Engine)

CPipeLine::CPipeLine()
{
	for (auto& value : m_Pending)
	{
		DirectX::XMStoreFloat4x4(&value, DirectX::XMMatrixIdentity());
	}

	Update();
}

void CPipeLine::Update()
{
	m_Frame = m_Pending;
}

void XM_CALLCONV CPipeLine::Set_Transform(D3D_TRANSFORM state, fmatrix_t value)
{
	DirectX::XMStoreFloat4x4(&m_Pending.at(To_Index(state)), value);
}

const float4x4_t& CPipeLine::Get_TransformFloat4x4(D3D_TRANSFORM state) const
{
	return m_Frame.at(To_Index(state));
}

NS_END
