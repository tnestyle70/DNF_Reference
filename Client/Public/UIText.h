#pragma once

#include "Client_Defines.h"
#include "UIWidgetState.h"
#include "UIObject.h"

NS_BEGIN(Client)

class CUIText final : public Engine::CUIObject
{
public:
	struct UITEXT_DESC : UIOBJECT_DESC
	{
		wstring text, font;
		shared_ptr<UI_WIDGET_STATE> state;
		float4_t color{1, 1, 1, 1};
		Engine::TEXT_ALIGN align{Engine::TEXT_ALIGN::LEFT};
	};

private:
	CUIText(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CUIText(const CUIText& Prototype);

public:
	~CUIText() override = default;

public:
	// 화면에 보이는 텍스트를 UI 그룹에 등록하고 Render에서 정렬과 잘림 영역을 적용한다.
	void Update_Late(f32_t) override;
	HRESULT Render() override;

private:
	wstring m_Text, m_Font;
	shared_ptr<UI_WIDGET_STATE> m_State;
	float4_t m_Color{};
	Engine::TEXT_ALIGN m_Align{};

public:
	// 새 레벨을 열 때도 이미 준비한 글꼴은 같은 태그로 다시 쓴다.
	static HRESULT Add_Font(const wstring& strTag, f32_t fSize);

	// 글꼴과 정렬을 정하고 가변 텍스트가 있으면 해당 위젯의 상태를 공유한다.
	HRESULT Initialize(void* pArg) override;

	static unique_ptr<CUIText> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	shared_ptr<Engine::CPrototype> Clone(void* pArg) override;
};

NS_END
