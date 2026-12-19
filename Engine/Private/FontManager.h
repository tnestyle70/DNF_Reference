#pragma once

#include "Engine_Defines.h"
#include <d2d1.h>
#include <dwrite.h>

NS_BEGIN(Engine)

class CGraphicDevice;

class CFontManager final
{
public:
	// Renderer가 연속된 글자 묶음의 시작과 끝에서 한 번씩 D3D와 D2D를 전환한다.
	HRESULT Begin_Text();
	HRESULT Draw_Text(const TEXT_DESC& desc);
	HRESULT End_Text();
	bool_t Is_Drawing() const;

public:
	HRESULT Add_Font(const wstring& tag, const wstring& family, f32_t size, bool_t bold);
	HRESULT Add_FileFont(const wstring& strFontTag, const wstring& strFile, f32_t fSize,
					 const wstring& strFamily = {});
	void Release_Target();

private:
	CGraphicDevice* m_Device{};
	ComPtr<ID2D1Factory> m_Factory;
	ComPtr<IDWriteFactory> m_Write;
	ComPtr<ID2D1RenderTarget> m_Target;
	ComPtr<ID2D1SolidColorBrush> m_Brush;
	// 직접 연 글꼴은 장치와 함께 소유한다. 같은 파일을 크기마다 다시 등록하지 않는다.
	map<wstring, ComPtr<IDWriteFontCollection>, less<>> m_FileFonts;
	// 태그가 같은 글자는 글꼴·크기·굵기를 공유한다. 문자열 배치는 Draw_Text마다 정한다.
	map<wstring, ComPtr<IDWriteTextFormat>, less<>> m_Formats;
	// Begin_Text에서 빌린 렌더 대상과 뷰포트를 End_Text에서 돌려놓는다.
	ComPtr<ID3D11RenderTargetView> m_SavedRTV;
	ComPtr<ID3D11DepthStencilView> m_SavedDSV;
	D3D11_VIEWPORT m_SavedViewport{};
	UINT m_NumViewports{};
	bool_t m_Drawing{};

private:
	HRESULT Initialize(CGraphicDevice* pDevice);

public:
	// 창 크기가 바뀌면 기존 D2D 타깃을 해제하고 새 백 버퍼에 연결한다.
	HRESULT Ready_Target();
	static unique_ptr<CFontManager> Create(CGraphicDevice* pDevice);
};

NS_END