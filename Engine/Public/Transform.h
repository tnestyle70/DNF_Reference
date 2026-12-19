#pragma once

#include "Component.h"

NS_BEGIN(Engine)

class CShader;

class ENGINE_DLL CTransform final : public CComponent
{
public:
	struct TRANSFORM_DESC
	{
		f32_t fSpeedPerSec{};
		f32_t fRotationPerSec{};
	};

private:
	CTransform(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CTransform(const CTransform& Prototype) = default;

public:
	~CTransform() override;

public:
	vector_t XM_CALLCONV Get_State(STATE state) const;
	void XM_CALLCONV Set_State(STATE state, fvector_t value);
	void Scale(f32_t x, f32_t y, f32_t z);
	HRESULT Bind_ShaderResource(CShader* pShader, const char* pName) const;

private:
	// 월드 행렬의 0~2행은 방향과 크기, 3행은 위치다. STATE를 행 번호로 쓴다.
	float4x4_t m_World{};
	TRANSFORM_DESC m_Desc{};

public:
	HRESULT Initialize(void* pArg) override;
	static unique_ptr<CTransform> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END