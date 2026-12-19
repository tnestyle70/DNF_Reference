#include "Shader.h"

#include "Fx11/d3dx11effect.h"

#include <d3dcompiler.h>

NS_BEGIN(Engine)

CShader::CShader(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CComponent(move(pDevice), move(pContext))
{
}

CShader::CShader(const CShader& Prototype)
	: CComponent(Prototype), m_pProgram(Prototype.m_pProgram)
{
}

CShader::~CShader() = default;

// FX11 변수는 사본끼리 공유한다. 잘못된 이름이나 타입이면 이전 객체의 값으로 그리지 않도록 실패를 알린다.
HRESULT CShader::Bind_Matrix(const char* pName, const float4x4_t* pMatrix)
{
	if (!m_pProgram || !pName || !pMatrix)
	{
		return E_FAIL;
	}

	auto* pVariable = m_pProgram->pEffect->GetVariableByName(pName)->AsMatrix();

	if (!pVariable->IsValid() || FAILED(pVariable->SetMatrix(&pMatrix->_11)))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CShader::Bind_Vector(const char* pName, const float4_t* pValue)
{
	if (!m_pProgram || !pName || !pValue)
	{
		return E_FAIL;
	}

	auto* pVariable = m_pProgram->pEffect->GetVariableByName(pName)->AsVector();

	if (!pVariable->IsValid() || FAILED(pVariable->SetFloatVector(&pValue->x)))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CShader::Bind_ShaderResourceView(const char* pName, ID3D11ShaderResourceView* pView)
{
	// 빈 뷰를 설정하면 이전 텍스처 연결을 해제할 수 있다.
	if (!m_pProgram || !pName)
	{
		return E_FAIL;
	}

	auto* pVariable = m_pProgram->pEffect->GetVariableByName(pName)->AsShaderResource();

	if (!pVariable->IsValid() || FAILED(pVariable->SetResource(pView)))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CShader::Begin(uint32_t iPassIndex)
{
	if (!m_pProgram || iPassIndex >= m_pProgram->Passes.size())
	{
		return E_FAIL;
	}

	// 같은 번호의 입력 배치와 패스를 적용하면 다음 DrawIndexed가 직전에 바인딩한 값으로 그린다.
	// 패스 탐색은 초기화 때 끝냈다. 같은 패스라도 부위마다 SRV와 행렬이 달라져 Apply는 생략할 수 없다.
	const auto& Pass = m_pProgram->Passes[iPassIndex];

	m_pContext->IASetInputLayout(Pass.pInputLayout.Get());

	if (FAILED(Pass.pPass->Apply(0, m_pContext.Get())))
	{
		return E_FAIL;
	}

	return S_OK;
}

// MainApp이 예를 들어 Shader_VtxTex와 VTXTEX::Elements를 넘긴다.
// 두 입력이 맞아야 Begin에서 패스 번호 하나로 정점 해석 방법과 실행할 셰이더를 함께 고를 수 있다.
HRESULT CShader::Initialize_Prototype(const wstring& strName, span<const D3D11_INPUT_ELEMENT_DESC> Elements)
{
	// 예외 1. 장치로 입력 배치를 만들고 컨텍스트로 적용한다. 둘 중 하나라도 없으면 원형을 등록할 수 없다.
	if (!m_pDevice || !m_pContext)
	{
		return E_FAIL;
	}

	// 예외 2. 정점 요소 수를 DX11이 허용하는 범위에서 확인한 뒤에만 UINT로 변환한다.
	if (Elements.empty() || Elements.size() > D3D11_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT)
	{
		return E_FAIL;
	}

	// 판단 1. 한 패스라도 맞지 않으면 지역 사본과 함께 앞서 만든 COM 자원까지 정리한다.
	// 모든 패스의 준비가 끝나야 Clone이 완성된 프로그램을 공유할 수 있다.
	auto pProgram = make_shared<PROGRAM>();

	if (FAILED(Load_Effect(strName, *pProgram)))
	{
		return E_FAIL;
	}

	if (FAILED(Ready_InputLayouts(Elements, *pProgram)))
	{
		return E_FAIL;
	}

	m_pProgram = move(pProgram);

	return S_OK;
}

HRESULT CShader::Load_Effect(const wstring& strName, PROGRAM& pOutProgram)
{
	// 빌드에서 실행 파일 옆 ShaderFiles에 .cso를 배포한다. 호출자는 경로나 확장자 없이 이름만 지정한다.
	const filesystem::path Name(strName);

	if (strName.empty() || Name.has_parent_path() || Name != Name.filename() || Name.has_extension())
	{
		return E_FAIL;
	}

	// 작업 폴더가 달라져도 같은 셰이더를 연다. 경로가 잘렸다면 다른 파일을 찾지 않도록 중단한다.
	wchar_t szModulePath[32768]{};
	const DWORD iLength = GetModuleFileNameW(nullptr, szModulePath, static_cast<DWORD>(size(szModulePath)));

	if (iLength == 0 || iLength == size(szModulePath))
	{
		return E_FAIL;
	}

	const auto Directory = filesystem::path(szModulePath).parent_path() / L"ShaderFiles";
	const auto FilePath = Directory / (strName + L".cso");
	ComPtr<ID3DBlob> pByteCode{};

	if (FAILED(D3DReadFileToBlob(FilePath.c_str(), pByteCode.GetAddressOf())))
	{
		return E_FAIL;
	}

	// 파일 바이트는 Effect를 만드는 동안만 필요하다. 이후에는 Effect에서 패스와 변수를 찾는다.
	if (FAILED(D3DX11CreateEffectFromMemory(pByteCode->GetBufferPointer(), pByteCode->GetBufferSize(),
		0, m_pDevice.Get(), pOutProgram.pEffect.GetAddressOf())))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CShader::Ready_InputLayouts(span<const D3D11_INPUT_ELEMENT_DESC> Elements, PROGRAM& pOutProgram)
{
	// FX11이 반환한 기법과 패스는 Effect가 소유한다. 없는 항목도 객체를 돌려줄 수 있어 IsValid로 확인한다.
	auto* pTechnique = pOutProgram.pEffect->GetTechniqueByIndex(0);
	D3DX11_TECHNIQUE_DESC TechniqueDesc{};

	if (!pTechnique->IsValid() || FAILED(pTechnique->GetDesc(&TechniqueDesc)) || TechniqueDesc.Passes == 0)
	{
		return E_FAIL;
	}

	const UINT iNumElements = static_cast<UINT>(Elements.size());
	pOutProgram.Passes.resize(TechniqueDesc.Passes);

	for (UINT iPass = 0; iPass < TechniqueDesc.Passes; ++iPass)
	{
		auto* pPass = pTechnique->GetPassByIndex(iPass);
		D3DX11_PASS_DESC PassDesc{};

		if (!pPass->IsValid() || FAILED(pPass->GetDesc(&PassDesc)))
		{
			return E_FAIL;
		}

		// POSITION, TEXCOORD 등의 형식과 오프셋을 해당 정점 셰이더의 입력 서명과 대조한다.
		// 실패한 패스를 건너뛰면 Begin의 패스 번호와 입력 배치의 첨자가 어긋난다.
		auto& Pass = pOutProgram.Passes[iPass];
		Pass.pPass = pPass;

		if (FAILED(m_pDevice->CreateInputLayout(Elements.data(), iNumElements,
			PassDesc.pIAInputSignature, PassDesc.IAInputSignatureSize, Pass.pInputLayout.GetAddressOf())))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

unique_ptr<CShader> CShader::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext,
	const wstring& strName, span<const D3D11_INPUT_ELEMENT_DESC> Elements)
{
	auto pInstance = unique_ptr<CShader>(new CShader(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype(strName, Elements)))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CShader::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CShader>(new CShader(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
