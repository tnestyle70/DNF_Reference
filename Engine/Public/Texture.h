#pragma once

#include "Component.h"

NS_BEGIN(Engine)

class CShader;

// 원형이 파일별로 SRV를 만든다. Clone은 같은 GPU 텍스처를 가리키는 ComPtr만 복사한다.
class ENGINE_DLL CTexture final : public CComponent
{
private:
	CTexture(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CTexture(const CTexture& Prototype) = default;

public:
	~CTexture() override;

public:
	// iTextureIndex는 파일 번호다. 한 파일 안의 애니메이션 프레임은 셰이더의 UV로 고른다.
	HRESULT Bind_ShaderResource(CShader* pShader, const char* pName, uint32_t iTextureIndex) const;

	// 미리보기에 쓸 SRV를 빌린다. 그리기가 끝날 때까지 호출자가 CTexture를 보유한다.
	ID3D11ShaderResourceView* Get_ResourceView(uint32_t iTextureIndex) const;

private:
	// GPU로 복사할 때까지 보관한다. 텍셀당 4바이트이며 Format에 기록된 순서로 채운다.
	struct WIC_IMAGE
	{
		UINT iWidth{};
		UINT iHeight{};
		UINT iRowBytes{};
		DXGI_FORMAT eFormat{DXGI_FORMAT_R8G8B8A8_UNORM};
		unique_ptr<BYTE[]> pPixels{};
	};

private:
	// 파일을 읽은 순서대로 보관해 매번 파일 경로를 찾지 않고 번호로 접근한다.
	vector<ComPtr<ID3D11ShaderResourceView>> m_Views{};

public:
	using CComponent::Initialize_Prototype;

private:
	HRESULT Initialize_Prototype(const wstring& strPath, uint32_t iNumTextures);
	static HRESULT Load_WicTexture(ID3D11Device* pDevice, const wstring& strPath,
		ComPtr<ID3D11ShaderResourceView>& pOutView);
	static HRESULT Decode_WicImage(const wstring& strPath, WIC_IMAGE& pOutImage);

public:
	static unique_ptr<CTexture> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext,
		const wstring& strPath, uint32_t iNumTextures);
	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END
