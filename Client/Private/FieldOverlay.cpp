#include "FieldOverlay.h"
#include "GameInstance.h"

NS_BEGIN(Client)

CFieldOverlay::CFieldOverlay(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CUIObject(pDevice, pContext)
{
}

CFieldOverlay::CFieldOverlay(const CFieldOverlay& Prototype) : CUIObject(Prototype)
{
}

HRESULT CFieldOverlay::Render()
{
	if (m_bText)
	{
		if (FAILED(CGameInstance::Get().Draw_Text({m_Font, m_Text, m_Point, m_Color, m_Align})))
		{
			return E_FAIL;
		}
	}
	else if (!m_pSpriteCom || FAILED(m_pSpriteCom->Render_Layers({&m_Quad, 1}, {}, true)))
	{
		return E_FAIL;
	}

	return S_OK;
}

void CFieldOverlay::Set_Sprite(int layer, SPRITE_LAYER quad)
{
	m_bText = false;
	m_iSortLayer = layer;
	m_Quad = move(quad);
}

void CFieldOverlay::Set_Label(
	int layer,
	float2_t point,
	wstring text,
	wstring font,
	float4_t color,
	TEXT_ALIGN align)
{
	m_bText = true;
	m_iSortLayer = layer;
	m_Point = point;
	m_Text = move(text);
	m_Font = move(font);
	m_Color = color;
	m_Align = align;
}

HRESULT CFieldOverlay::Initialize(void* pArg)
{
	// UI의 위치는 Set_Sprite에서 매번 바꾼다. 사본을 만들 때는 레벨의 텍스처 표만 연결한다.
	UIOBJECT_DESC Desc{};
	Desc.fSizeX = Desc.fSizeY = 1.f;

	if (!pArg || FAILED(CUIObject::Initialize(&Desc)))
	{
		return E_FAIL;
	}

	if (FAILED(Add_Component(g_iStaticLevelIndex, L"Prototype_Component_Sprite",
		L"Com_Sprite", pArg, m_pSpriteCom)))
	{
		return E_FAIL;
	}

	return S_OK;
}

unique_ptr<CFieldOverlay> CFieldOverlay::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	auto pInstance = unique_ptr<CFieldOverlay>(new CFieldOverlay(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CFieldOverlay::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CFieldOverlay>(new CFieldOverlay(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
