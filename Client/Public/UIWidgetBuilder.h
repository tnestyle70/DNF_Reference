#pragma once

#include "UIWidgetState.h"

NS_BEGIN(Client)

// 현재 레벨에 등록한 이미지 키를 원형 태그로 연결하고 Layer_UI에 위젯 사본을 넣는다.
class CUIWidgetBuilder final
{
public:
	void Use_RegisteredImage(const string& strKey, const wstring& strTag);
	HRESULT Register_Image(const string& strKey, const filesystem::path& Path);

	// 성공하면 호출자와 위젯이 같은 상태를 보유한다. 호출자가 rect를 바꾸면 다음 배치와 피킹에 반영된다.
	HRESULT Sprite(const string& strKey, UI_RECT Rect, int32_t iLayer, shared_ptr<UI_WIDGET_STATE>& pOutState);
	HRESULT Text(const wstring& strText, UI_RECT Rect, int32_t iLayer, shared_ptr<UI_WIDGET_STATE>& pOutState,
				 const wchar_t* pFontTag = L"Font_Default");

private:
	// 위젯을 복제할 때마다 파일을 다시 읽지 않도록 그림 키에서 텍스처 원형의 태그를 찾는다.
	map<string, wstring, less<>> m_Tags{};
	ComPtr<ID3D11Device> m_pDevice{};
	ComPtr<ID3D11DeviceContext> m_pContext{};
	uint32_t m_iLevel{};
public:
	void Initialize(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext, uint32_t iLevel);
};

NS_END
