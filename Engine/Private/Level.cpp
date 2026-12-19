#include "Level.h"

NS_BEGIN(Engine)

CLevel::CLevel(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: m_pDevice(move(pDevice)), m_pContext(move(pContext))
{
}

CLevel::~CLevel() = default;

HRESULT CLevel::Render()
{
	return S_OK;
}

NS_END