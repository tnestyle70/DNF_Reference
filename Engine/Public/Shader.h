#pragma once

#include "Component.h"

struct ID3DX11Effect;
struct ID3DX11EffectPass;

NS_BEGIN(Engine)

// 원형이 셰이더 파일을 한 번 읽는다. 사본은 같은 Effect와 패스별 입력 배치를 사용한다.
class ENGINE_DLL CShader final : public CComponent
{
private:
	CShader(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CShader(const CShader& Prototype);

public:
	~CShader() override;

public:
	// 렌더 스레드에서 이번 사각형의 변수를 모두 지정하고 Begin으로 해당 패스를 적용한다.
	HRESULT Bind_Matrix(const char* pName, const float4x4_t* pMatrix);
	HRESULT Bind_Vector(const char* pName, const float4_t* pValue);
	HRESULT Bind_ShaderResourceView(const char* pName, ID3D11ShaderResourceView* pView);
	HRESULT Begin(uint32_t iPassIndex);

private:
	// 초기화 때 같은 번호의 패스와 입력 배치를 한 쌍으로 검증한다.
	// 패스 포인터는 FX11 Effect의 내부 주소다. PROGRAM 밖에 보관하거나 별도로 Release하지 않는다.
	struct PASS
	{
		ID3DX11EffectPass* pPass{};
		ComPtr<ID3D11InputLayout> pInputLayout{};
	};

	// 같은 원형의 모든 Clone이 공유한다. Passes가 먼저 파괴되고 마지막에 Effect가 해제된다.
	struct PROGRAM
	{
		ComPtr<ID3DX11Effect> pEffect{};
		vector<PASS> Passes{};
	};

private:
	// FX11 구현 헤더는 CPP에서만 포함한다. 마지막 사본이 사라질 때 Effect와 입력 배치가 함께 해제된다.
	shared_ptr<const PROGRAM> m_pProgram{};

public:
	using CComponent::Initialize_Prototype;

private:
	HRESULT Initialize_Prototype(const wstring& strName, span<const D3D11_INPUT_ELEMENT_DESC> Elements);
	HRESULT Load_Effect(const wstring& strName, PROGRAM& pOutProgram);
	HRESULT Ready_InputLayouts(span<const D3D11_INPUT_ELEMENT_DESC> Elements, PROGRAM& pOutProgram);

public:
	static unique_ptr<CShader> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext,
		const wstring& strName, span<const D3D11_INPUT_ELEMENT_DESC> Elements);
	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END
