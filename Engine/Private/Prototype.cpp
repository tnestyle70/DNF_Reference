#include "Prototype.h"

NS_BEGIN(Engine)

CPrototype::CPrototype(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: m_pDevice(move(pDevice)), m_pContext(move(pContext))
{
}

CPrototype::CPrototype(const CPrototype& Prototype)
	: enable_shared_from_this<CPrototype>(), m_pDevice(Prototype.m_pDevice), m_pContext(Prototype.m_pContext)
{
}

CPrototype::~CPrototype() = default;

NS_END