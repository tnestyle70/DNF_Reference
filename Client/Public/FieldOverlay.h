#pragma once

#include "Client_Defines.h"
#include "Sprite.h"
#include "UIObject.h"

NS_BEGIN(Client)

// 고정 HUD와 각성 컷인은 월드 카메라를 적용하지 않고 UI 층에서 제출한다.
class CFieldOverlay final : public CUIObject
{
private:
	CFieldOverlay(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CFieldOverlay(const CFieldOverlay& Prototype);

public:
	~CFieldOverlay() override = default;

public:
	HRESULT Render() override;

	// 이 사본을 다음에 그릴 그림 또는 글자 한 건으로 갱신한다.
	void Set_Sprite(int layer, SPRITE_LAYER quad);
	void Set_Label(
		int layer,
		float2_t point,
		wstring text,
		wstring font,
		float4_t color,
		TEXT_ALIGN align);

private:
	shared_ptr<CSprite> m_pSpriteCom;
	SPRITE_LAYER m_Quad;
	wstring m_Text, m_Font;
	float2_t m_Point{};
	float4_t m_Color{};
	TEXT_ALIGN m_Align{};

public:
	HRESULT Initialize(void* pArg) override;

	static unique_ptr<CFieldOverlay> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END
