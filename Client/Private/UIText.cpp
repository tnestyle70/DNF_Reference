#include "UIText.h"
#include "GameInstance.h"
#include "UIFont.h"
using namespace Engine;

NS_BEGIN(Client)

CUIText::CUIText(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext) : CUIObject(pDevice, pContext)
{
}

CUIText::CUIText(const CUIText& Prototype) : CUIObject(Prototype)
{
}

void CUIText::Update_Late(f32_t)
{
	if (m_State)
	{
		if (!m_State->visible || m_State->color.w <= 0)
		{
			return;
		}

		m_Text = m_State->text;
		m_Color = m_State->color;
		m_fX = m_State->rect.x + m_State->rect.w * .5f;
		m_fY = m_State->rect.y;
	}

	CGameInstance::Get().Add_RenderObject(RENDERGROUP::UI, static_pointer_cast<CGameObject>(shared_from_this()));
}

HRESULT CUIText::Render()
{
	const TEXT_DESC desc{m_Font, m_Text, {m_fX, m_fY}, m_Color, m_Align, m_State ? m_State->textClip : nullopt,
						 m_State && m_State->bFitTextToWidth ? m_State->rect.w : 0.f};

	return CGameInstance::Get().Draw_Text(desc);
}

HRESULT CUIText::Add_Font(const wstring& strTag, f32_t fSize)
{
	const HRESULT hr = CGameInstance::Get().Add_FileFont(strTag, DnfUI::DefaultPath, fSize, DnfUI::DefaultFamily);

	return hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) ? S_OK : hr;
}

HRESULT CUIText::Initialize(void* pArg)
{
	if (!pArg)
	{
		return E_POINTER;
	}

	const auto& desc = *static_cast<const UITEXT_DESC*>(pArg);

	if (!desc.bText || desc.font.empty() || FAILED(CUIObject::Initialize(pArg)))
	{
		return E_INVALIDARG;
	}

	m_Text = desc.text;
	m_State = desc.state;
	m_Font = desc.font;
	m_Color = desc.color;
	m_Align = desc.align;

	return S_OK;
}

unique_ptr<CUIText> CUIText::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	auto pInstance = unique_ptr<CUIText>(new CUIText(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<Engine::CPrototype> CUIText::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CUIText>(new CUIText(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
