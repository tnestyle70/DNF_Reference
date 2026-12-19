#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

class CShader;
class CVIBufferRect;

// 게임 화면과 도구 미리보기는 각자 후처리용 복사본을 보관한다.
// 입력 RTV는 호출 동안만 빌린다. 화면 복사본만 보관하므로 창 크기를 바꿀 때 백 버퍼를 붙잡지 않는다.
class ENGINE_DLL CScreenEffect final
{
	NO_COPY(CScreenEffect)

public:
	CScreenEffect();
	~CScreenEffect();

public:
	// 현재 대상의 지정 영역에만 그린다. 호출 후 뷰포트는 복구하고 다음 패스에서 사용할 대상은 그대로 둔다.
	HRESULT Apply(ID3D11DeviceContext* pContext, ID3D11RenderTargetView* pTarget,
				  SCREEN_EFFECT eMode, const D3D11_VIEWPORT& Viewport);

private:
	HRESULT Draw_Effect(SCREEN_EFFECT eMode);

private:
	ComPtr<ID3D11DeviceContext> m_pContext;
	unique_ptr<CShader> m_pShader;
	unique_ptr<CVIBufferRect> m_pRect;
	// 같은 영역 크기와 포맷이면 기존 복사 텍스처와 SRV를 재사용한다.
	ComPtr<ID3D11Texture2D> m_pCopy;
	ComPtr<ID3D11ShaderResourceView> m_pView;
	D3D11_TEXTURE2D_DESC m_CopyDesc{};

private:
	HRESULT Ready_Program(ID3D11DeviceContext* pContext);
	HRESULT Ready_Copy(uint32_t iWidth, uint32_t iHeight, DXGI_FORMAT eFormat);
};

NS_END
