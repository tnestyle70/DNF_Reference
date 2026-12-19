#include "ShaderProbe_Defines.h"

#include <Fx11/d3dx11effect.h>

NS_BEGIN(ShaderProbe)

struct TEXTURE_VERTEX
{
	float3_t vPosition;
	float2_t vTexcoord;
};

static ComPtr<ID3D11Texture2D> Create_PixelTexture(
	ID3D11Device* pDevice,
	D3D11_USAGE eUsage,
	UINT iBindFlags,
	const RGBA* pColor = nullptr)
{
	D3D11_TEXTURE2D_DESC Desc{};
	Desc.Width = 1;
	Desc.Height = 1;
	Desc.MipLevels = 1;
	Desc.ArraySize = 1;
	Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	Desc.SampleDesc.Count = 1;
	Desc.Usage = eUsage;
	Desc.BindFlags = iBindFlags;
	Desc.CPUAccessFlags = eUsage == D3D11_USAGE_STAGING ? D3D11_CPU_ACCESS_READ : 0;

	D3D11_SUBRESOURCE_DATA Input{};
	Input.pSysMem = pColor;
	Input.SysMemPitch = sizeof(RGBA);

	ComPtr<ID3D11Texture2D> pTexture;
	Check_Result(pDevice->CreateTexture2D(&Desc, pColor ? &Input : nullptr, &pTexture), "CreateTexture2D");

	return pTexture;
}

static void Bind_Texture(ID3DX11Effect* pEffect, ID3D11ShaderResourceView* pView)
{
	auto matIdentity = DirectX::XMMatrixIdentity();
	float4x4_t matTransform{};
	DirectX::XMStoreFloat4x4(&matTransform, matIdentity);

	for (const char* pName : {"g_WorldMatrix", "g_ViewMatrix", "g_ProjMatrix"})
	{
		auto* pVariable = pEffect->GetVariableByName(pName)->AsMatrix();

		Check_Result(pVariable->SetMatrix(&matTransform._11), pName);
	}

	f32_t vUVRect[]{0.f, 0.f, 1.f, 1.f};
	f32_t vColor[]{1.f, 1.f, 1.f, 1.f};

	Check_Result(pEffect->GetVariableByName("g_vUVRect")->AsVector()->SetFloatVector(vUVRect), "g_vUVRect");
	Check_Result(pEffect->GetVariableByName("g_vColor")->AsVector()->SetFloatVector(vColor), "g_vColor");
	Check_Result(pEffect->GetVariableByName("g_Texture")->AsShaderResource()->SetResource(pView), "g_Texture");
}

static void Draw_Triangle(ID3D11Device* pDevice, ID3D11DeviceContext* pContext, ID3DX11EffectPass* pPass)
{
	D3DX11_PASS_DESC Desc{};
	Check_Result(pPass->GetDesc(&Desc), "Default");

	D3D11_INPUT_ELEMENT_DESC Elements[]{
		{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
		{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0}
	};

	ComPtr<ID3D11InputLayout> pLayout;
	Check_Result(
		pDevice->CreateInputLayout(
			Elements,
			static_cast<UINT>(size(Elements)),
			Desc.pIAInputSignature,
			Desc.IAInputSignatureSize,
			&pLayout),
		"CreateInputLayout");

	// 시계 방향 삼각형의 내부에 한 픽셀의 중심을 둔다. 세 정점이 같은 텍셀 중심을 가리킨다.
	const TEXTURE_VERTEX Vertices[]{
		{{-1.f, 1.f, .5f}, {.5f, .5f}},
		{{3.f, 1.f, .5f}, {.5f, .5f}},
		{{-1.f, -3.f, .5f}, {.5f, .5f}}
	};
	D3D11_BUFFER_DESC Buffer{};
	Buffer.ByteWidth = sizeof(Vertices);
	Buffer.Usage = D3D11_USAGE_IMMUTABLE;
	Buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;

	D3D11_SUBRESOURCE_DATA Input{};
	Input.pSysMem = Vertices;
	ComPtr<ID3D11Buffer> pVertices;
	Check_Result(pDevice->CreateBuffer(&Buffer, &Input, &pVertices), "CreateBuffer");

	const UINT iStride = sizeof(TEXTURE_VERTEX);
	const UINT iOffset = 0;
	const D3D11_VIEWPORT Viewport{0.f, 0.f, 1.f, 1.f, 0.f, 1.f};

	pContext->RSSetViewports(1, &Viewport);
	pContext->IASetInputLayout(pLayout.Get());
	pContext->IASetVertexBuffers(0, 1, pVertices.GetAddressOf(), &iStride, &iOffset);
	pContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	Check_Result(pPass->Apply(0, pContext), "Default::Apply");
	pContext->Draw(3, 0);
}

JSON Test_TexturePixel(ID3D11Device* pDevice, ID3D11DeviceContext* pContext, ID3DX11Effect* pEffect)
{
	auto* pTechnique = pEffect->GetTechniqueByName("DefaultTechnique");
	auto* pPass = pTechnique->GetPassByName("Default");

	if (!pTechnique->IsValid() || !pPass->IsValid())
	{
		throw runtime_error("DefaultTechnique의 Default 패스를 찾을 수 없습니다.");
	}

	// 각 채널을 구별한다. 흰색 배율과 블렌딩이 꺼진 패스에서는 원본 네 값이 그대로 남아야 한다.
	const RGBA Input{37, 91, 183, 229};
	const auto pTexture = Create_PixelTexture(pDevice, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, &Input);
	const auto pTarget = Create_PixelTexture(pDevice, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET);
	const auto pReadback = Create_PixelTexture(pDevice, D3D11_USAGE_STAGING, 0);

	ComPtr<ID3D11ShaderResourceView> pView;
	ComPtr<ID3D11RenderTargetView> pOutput;
	Check_Result(pDevice->CreateShaderResourceView(pTexture.Get(), nullptr, &pView), "CreateShaderResourceView");
	Check_Result(pDevice->CreateRenderTargetView(pTarget.Get(), nullptr, &pOutput), "CreateRenderTargetView");

	const f32_t vClear[4]{};
	pContext->ClearRenderTargetView(pOutput.Get(), vClear);
	pContext->OMSetRenderTargets(1, pOutput.GetAddressOf(), nullptr);

	Bind_Texture(pEffect, pView.Get());
	Draw_Triangle(pDevice, pContext, pPass);

	pContext->OMSetRenderTargets(0, nullptr, nullptr);
	pContext->CopyResource(pReadback.Get(), pTarget.Get());

	D3D11_MAPPED_SUBRESOURCE Mapped{};
	Check_Result(pContext->Map(pReadback.Get(), 0, D3D11_MAP_READ, 0, &Mapped), "Map");

	RGBA Actual{};
	memcpy(Actual.data(), Mapped.pData, Actual.size());
	pContext->Unmap(pReadback.Get(), 0);

	return {
		{"executed", true},
		{"passed", Input == Actual},
		{"driver", "WARP"},
		{"format", "R8G8B8A8_UNORM"},
		{"technique", "DefaultTechnique"},
		{"pass", "Default"},
		{"inputRgba", Input},
		{"expectedRgba", Input},
		{"actualRgba", Actual}
	};
}

NS_END
