#include "ShaderProbe_Defines.h"

#include <Fx11/d3dx11effect.h>
#include <bcrypt.h>
#include <d3dcompiler.h>

NS_BEGIN(ShaderProbe)

void Check_Result(HRESULT hr, const char* pOperation)
{
	if (FAILED(hr))
	{
		char szCode[16]{};
		sprintf_s(szCode, "0x%08X", static_cast<unsigned>(hr));

		throw runtime_error(string(pOperation) + " 실패 (" + szCode + ")");
	}
}

static vector<uint8_t> Read_Bytecode(const filesystem::path& File)
{
	const auto Extension = File.extension().wstring();
	const wchar_t* Extensions[]{L".cso", L".dxbc", L".fxo", L".fx", L".bin"};

	if (none_of(begin(Extensions), end(Extensions), [&](const wchar_t* pName)
		{
			return _wcsicmp(pName, Extension.c_str()) == 0;
		}))
	{
		throw runtime_error("저장된 .cso, .dxbc, .fxo, .fx, .bin 파일만 지원합니다.");
	}

	// 디바이스 경로와 네트워크 경로는 열지 않는다. 바이너리의 길이도 읽기 전에 제한한다.
	if (!File.is_absolute() || File.root_name().wstring().size() != 2 || !filesystem::is_regular_file(File))
	{
		throw runtime_error("로컬 셰이더 파일의 절대 경로가 필요합니다.");
	}

	const auto iSize = filesystem::file_size(File);

	if (iSize < 32 || iSize > 16 * 1024 * 1024)
	{
		throw runtime_error("지원하는 셰이더 크기는 32바이트부터 16 MiB까지입니다.");
	}

	vector<uint8_t> Bytes(static_cast<size_t>(iSize));
	ifstream Input(File, ios::binary);

	if (!Input.read(reinterpret_cast<char*>(Bytes.data()), static_cast<streamsize>(iSize)) || Input.peek() != EOF)
	{
		throw runtime_error("파일을 읽지 못했거나 읽는 동안 길이가 바뀌었습니다.");
	}

	return Bytes;
}

static string Get_SHA256(span<const uint8_t> Bytes)
{
	BCRYPT_ALG_HANDLE hProvider{};

	if (BCryptOpenAlgorithmProvider(&hProvider, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
	{
		throw runtime_error("SHA-256 공급자를 열 수 없습니다.");
	}

	array<uint8_t, 32> Digest{};
	const auto Status = BCryptHash(
		hProvider,
		nullptr,
		0,
		const_cast<PUCHAR>(Bytes.data()),
		static_cast<ULONG>(Bytes.size()),
		Digest.data(),
		static_cast<ULONG>(Digest.size()));

	BCryptCloseAlgorithmProvider(hProvider, 0);

	if (Status < 0)
	{
		throw runtime_error("셰이더 바이트의 SHA-256 계산에 실패했습니다.");
	}

	constexpr char szHex[] = "0123456789abcdef";
	string strHash;

	for (const auto iByte : Digest)
	{
		strHash.push_back(szHex[iByte >> 4]);
		strHash.push_back(szHex[iByte & 15]);
	}

	return strHash;
}

// 파일 이름만 같은 다른 프로젝트나 교체된 바이트코드에는 Draw를 제출하지 않는다.
static bool_t Is_ReferenceShader(const filesystem::path& File, const string& strHash)
{
	if (strHash != "9ea53566594257a646531a3a918200b187ab8327540b7d144b68fcf1205a6da1")
	{
		return false;
	}

	wchar_t szPath[32768]{};
	const DWORD iSize = GetModuleFileNameW(nullptr, szPath, static_cast<DWORD>(size(szPath)));

	if (iSize == 0 || iSize >= size(szPath))
	{
		return false;
	}

	const auto Root = filesystem::path(szPath).parent_path().parent_path().parent_path();
	const auto Reference = Root / L"Bin" / L"ShaderFiles" / L"Shader_VtxTex.cso";

	return _wcsicmp(File.lexically_normal().c_str(), Reference.c_str()) == 0;
}

static JSON Read_Signature(ID3D11ShaderReflection* pShader, UINT iCount, bool_t bInput)
{
	JSON Parameters = JSON::array();

	for (UINT i = 0; i < iCount; ++i)
	{
		D3D11_SIGNATURE_PARAMETER_DESC Desc{};

		if (bInput)
		{
			Check_Result(pShader->GetInputParameterDesc(i, &Desc), "GetInputParameterDesc");
		}
		else
		{
			Check_Result(pShader->GetOutputParameterDesc(i, &Desc), "GetOutputParameterDesc");
		}

		Parameters.push_back({
			{"semantic", Desc.SemanticName ? Desc.SemanticName : ""},
			{"index", Desc.SemanticIndex},
			{"register", Desc.Register},
			{"mask", Desc.Mask},
			{"componentType", Desc.ComponentType}
		});
	}

	return Parameters;
}

static JSON Read_ConstantBuffers(ID3D11ShaderReflection* pShader, UINT iCount)
{
	JSON Buffers = JSON::array();

	for (UINT i = 0; i < iCount; ++i)
	{
		auto* pBuffer = pShader->GetConstantBufferByIndex(i);
		D3D11_SHADER_BUFFER_DESC Desc{};
		Check_Result(pBuffer->GetDesc(&Desc), "GetConstantBufferByIndex");

		JSON Variables = JSON::array();

		for (UINT j = 0; j < Desc.Variables; ++j)
		{
			D3D11_SHADER_VARIABLE_DESC Variable{};
			Check_Result(pBuffer->GetVariableByIndex(j)->GetDesc(&Variable), "GetVariableByIndex");

			Variables.push_back({
				{"name", Variable.Name},
				{"offset", Variable.StartOffset},
				{"size", Variable.Size},
				{"used", (Variable.uFlags & D3D_SVF_USED) != 0}
			});
		}

		Buffers.push_back({{"name", Desc.Name}, {"size", Desc.Size}, {"variables", std::move(Variables)}});
	}

	return Buffers;
}

// 텍스처, 샘플러와 상수 버퍼의 번호가 같더라도 서로 다른 레지스터 공간에 묶인다.
static string Get_Register(const D3D11_SHADER_INPUT_BIND_DESC& Binding)
{
	const auto strIndex = to_string(Binding.BindPoint);

	switch (Binding.Type)
	{
	case D3D_SIT_CBUFFER:
		return "b" + strIndex;
	case D3D_SIT_SAMPLER:
		return "s" + strIndex;
	case D3D_SIT_UAV_RWTYPED:
	case D3D_SIT_UAV_RWSTRUCTURED:
	case D3D_SIT_UAV_RWBYTEADDRESS:
	case D3D_SIT_UAV_APPEND_STRUCTURED:
	case D3D_SIT_UAV_CONSUME_STRUCTURED:
	case D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER:
		return "u" + strIndex;
	default:
		return "t" + strIndex;
	}
}

static JSON Reflect_Shader(const void* pBytes, size_t iByteLength)
{
	ComPtr<ID3D11ShaderReflection> pShader;
	Check_Result(D3DReflect(pBytes, iByteLength, IID_PPV_ARGS(&pShader)), "D3DReflect");

	D3D11_SHADER_DESC Desc{};
	Check_Result(pShader->GetDesc(&Desc), "ID3D11ShaderReflection::GetDesc");

	const char* Stages[]{"ps", "vs", "gs", "hs", "ds", "cs"};
	const UINT iStage = D3D11_SHVER_GET_TYPE(Desc.Version);

	if (iStage >= size(Stages))
	{
		throw runtime_error("지원하지 않는 DX11 셰이더 단계입니다.");
	}

	const string strProfile = string(Stages[iStage]) + "_" + to_string(D3D11_SHVER_GET_MAJOR(Desc.Version)) + "_" +
		to_string(D3D11_SHVER_GET_MINOR(Desc.Version));
	JSON Resources = JSON::array();
	JSON Samplers = JSON::array();

	for (UINT i = 0; i < Desc.BoundResources; ++i)
	{
		D3D11_SHADER_INPUT_BIND_DESC Binding{};
		Check_Result(pShader->GetResourceBindingDesc(i, &Binding), "GetResourceBindingDesc");

		auto& Bindings = Binding.Type == D3D_SIT_SAMPLER ? Samplers : Resources;

		Bindings.push_back({
			{"name", Binding.Name},
			{"type", Binding.Type},
			{"slot", Get_Register(Binding)},
			{"bindPoint", Binding.BindPoint},
			{"bindCount", Binding.BindCount},
			{"dimension", Binding.Dimension}
		});
	}

	return {
		{"stage", Stages[iStage]},
		{"profile", strProfile},
		{"inputs", Read_Signature(pShader.Get(), Desc.InputParameters, true)},
		{"outputs", Read_Signature(pShader.Get(), Desc.OutputParameters, false)},
		{"constantBuffers", Read_ConstantBuffers(pShader.Get(), Desc.ConstantBuffers)},
		{"resources", std::move(Resources)},
		{"samplers", std::move(Samplers)}
	};
}

static JSON Read_Pass(ID3DX11EffectPass* pPass)
{
	D3DX11_PASS_DESC Pass{};
	Check_Result(pPass->GetDesc(&Pass), "ID3DX11EffectPass::GetDesc");

	JSON Stages = JSON::array();
	const auto Getters = array{
		&ID3DX11EffectPass::GetVertexShaderDesc,
		&ID3DX11EffectPass::GetHullShaderDesc,
		&ID3DX11EffectPass::GetDomainShaderDesc,
		&ID3DX11EffectPass::GetGeometryShaderDesc,
		&ID3DX11EffectPass::GetPixelShaderDesc,
		&ID3DX11EffectPass::GetComputeShaderDesc
	};

	for (const auto Get_Stage : Getters)
	{
		D3DX11_PASS_SHADER_DESC Binding{};
		Check_Result((pPass->*Get_Stage)(&Binding), "ID3DX11EffectPass::GetShaderDesc");

		// 패스에서 NULL을 지정한 단계에는 유효한 셰이더가 없다.
		if (!Binding.pShaderVariable || !Binding.pShaderVariable->IsValid())
		{
			continue;
		}

		D3DX11_EFFECT_SHADER_DESC Shader{};
		Check_Result(
			Binding.pShaderVariable->GetShaderDesc(Binding.ShaderIndex, &Shader),
			"ID3DX11EffectShaderVariable::GetShaderDesc");

		if (Shader.pBytecode && Shader.BytecodeLength)
		{
			Stages.push_back(Reflect_Shader(Shader.pBytecode, Shader.BytecodeLength));
		}
	}

	return {{"name", Pass.Name ? Pass.Name : ""}, {"stages", std::move(Stages)}};
}

static void Inspect_Effect(span<const uint8_t> Bytes, bool_t bTestPixel, JSON& Result)
{
	// FX11은 패스에 들어 있는 셰이더 바이트를 읽을 때도 장치가 필요하다.
	ComPtr<ID3D11Device> pDevice;
	ComPtr<ID3D11DeviceContext> pContext;
	Check_Result(
		D3D11CreateDevice(
			nullptr,
			D3D_DRIVER_TYPE_WARP,
			nullptr,
			D3D11_CREATE_DEVICE_SINGLETHREADED | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS,
			nullptr,
			0,
			D3D11_SDK_VERSION,
			&pDevice,
			nullptr,
			&pContext),
		"D3D11CreateDevice(WARP)");

	ComPtr<ID3DX11Effect> pEffect;
	Check_Result(D3DX11CreateEffectFromMemory(Bytes.data(), Bytes.size(), 0, pDevice.Get(), &pEffect), "FX11");

	D3DX11_EFFECT_DESC Effect{};
	Check_Result(pEffect->GetDesc(&Effect), "ID3DX11Effect::GetDesc");

	for (UINT i = 0; i < Effect.Techniques; ++i)
	{
		auto* pTechnique = pEffect->GetTechniqueByIndex(i);
		D3DX11_TECHNIQUE_DESC Desc{};
		Check_Result(pTechnique->GetDesc(&Desc), "ID3DX11EffectTechnique::GetDesc");

		JSON Passes = JSON::array();

		for (UINT j = 0; j < Desc.Passes; ++j)
		{
			Passes.push_back(Read_Pass(pTechnique->GetPassByIndex(j)));
		}

		Result["techniques"].push_back({{"name", Desc.Name ? Desc.Name : ""}, {"passes", std::move(Passes)}});
	}

	if (bTestPixel)
	{
		try
		{
			Result["pixelTest"] = Test_TexturePixel(pDevice.Get(), pContext.Get(), pEffect.Get());
		}
		catch (const exception& Error)
		{
			Result["pixelTest"] = {{"executed", false}, {"reason", Error.what()}};
		}
	}
}

static JSON Inspect_File(const filesystem::path& File)
{
	const auto Bytes = Read_Bytecode(File);
	const auto strHash = Get_SHA256(Bytes);

	JSON Result = {
		{"ok", true},
		{"byteLength", Bytes.size()},
		{"sha256", strHash},
		{"stages", JSON::array()},
		{"techniques", JSON::array()},
		{"pixelTest", {{"executed", false}, {"reason", "지정된 DNF 참고본의 파일 경로와 해시만 그리기 검사에 사용합니다."}}}
	};

	uint32_t iTag{};
	memcpy(&iTag, Bytes.data(), sizeof(iTag));

	if (iTag == 0x43425844)
	{
		Result["format"] = "DXBC";
		Result["stages"].push_back(Reflect_Shader(Bytes.data(), Bytes.size()));
	}
	else if (iTag == 0xfeff2001 && Bytes.size() >= 96)
	{
		Result["format"] = "FX11";
		Inspect_Effect(Bytes, Is_ReferenceShader(File, strHash), Result);
	}
	else
	{
		throw runtime_error("DXBC 또는 FX11 바이너리가 아닙니다. 소스와 구형 효과는 실행하지 않습니다.");
	}

	return Result;
}

NS_END

int wmain(int iCount, wchar_t* pArguments[])
{
	ShaderProbe::JSON Result;

	try
	{
		if (iCount != 2)
		{
			throw std::runtime_error("검사할 바이너리의 절대 경로 한 개를 지정하세요.");
		}

		Result = ShaderProbe::Inspect_File(pArguments[1]);
	}
	catch (const std::exception& Error)
	{
		Result = {{"ok", false}, {"error", Error.what()}};
	}

	std::cout << Result.dump(-1, ' ', false, ShaderProbe::JSON::error_handler_t::replace) << '\n';

	return Result.at("ok").get<bool>() ? 0 : 1;
}
