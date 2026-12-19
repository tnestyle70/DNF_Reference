#include "SpriteObject.h"
#include "GameInstance.h"

NS_BEGIN(Engine)

CSpriteObject::CSpriteObject(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CGameObject(pDevice, pContext)
{
}

// 부모가 장치와 컨텍스트를 공유한다. 사본의 부위 목록과 이름표는 비어 있는 상태로 시작한다.
CSpriteObject::CSpriteObject(const CSpriteObject& Prototype)
	: CGameObject(Prototype)
{
}

CSpriteObject::~CSpriteObject() = default;

HRESULT CSpriteObject::Render()
{
	if (Is_Text())
	{
		if (FAILED(CGameInstance::Get().Draw_Text(
			{m_Font, m_Text, m_vLabelPosition, m_vLabelColor, TEXT_ALIGN::CENTER})))
		{
			return E_FAIL;
		}
	}
	else if (!m_pSpriteCom || FAILED(m_pSpriteCom->Render_Layers(m_Quads, m_Anchor)))
	{
		return E_FAIL;
	}

	return S_OK;
}

void CSpriteObject::Begin_Sprite(f32_t fSortY, const SPRITE_ANCHOR& Anchor)
{
	// 발을 쓰지 않는 그림으로 재사용할 때는 기본값 {}가 이전 발 보정도 끈다.
	m_Anchor = Anchor;
	m_Quads.clear();
	m_Font.clear();
	m_Text.clear();

	// WORLD 등록 시 Renderer가 -Y를 읽는다. 부위별 중심은 나중에 Bind_World에서 계산한다.
	const float2_t vReferenceSize = CGameInstance::Get().Get_CanvasSize();

	const f32_t fX = Anchor.bEnabled ? Anchor.vFeet.x - vReferenceSize.x * .5f : 0.f;
	const f32_t fY = vReferenceSize.y * .5f - fSortY;

	m_pTransformCom->Set_State(STATE::POSITION, DirectX::XMVectorSet(fX, fY, 0.f, 1.f));
}

void CSpriteObject::Add_Quad(SPRITE_LAYER Layer)
{
	m_Quads.push_back(move(Layer));
}

std::span<const SPRITE_LAYER> CSpriteObject::Get_Layers() const
{
	return m_Quads;
}

void CSpriteObject::Set_Label(float2_t vScreenPos, wstring strText, wstring strFont, float4_t vColor)
{
	m_vLabelPosition = vScreenPos;
	m_Text = move(strText);
	m_Font = move(strFont);
	m_vLabelColor = vColor;
}

bool_t CSpriteObject::Is_Text() const
{
	return !m_Font.empty();
}

HRESULT CSpriteObject::Ready_Sprite(
	uint32_t iPrototypeLevelIndex,
	shared_ptr<const SPRITE_TEXTURES> pTextures)
{
	CSprite::SPRITE_DESC Desc{ move(pTextures) };

	if (FAILED(Add_Component(iPrototypeLevelIndex, L"Prototype_Component_Sprite",
		L"Com_Sprite", &Desc, m_pSpriteCom)))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CSpriteObject::Initialize(void* pArg)
{
	const auto* pDesc = static_cast<const CSprite::SPRITE_DESC*>(pArg);

	if (!pDesc || !pDesc->pTextures || FAILED(CGameObject::Initialize(nullptr)))
	{
		return E_FAIL;
	}

	if (FAILED(Ready_Sprite(g_iStaticLevelIndex, pDesc->pTextures)))
	{
		return E_FAIL;
	}

	return S_OK;
}

unique_ptr<CSpriteObject> CSpriteObject::Create(
	ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	auto pInstance = unique_ptr<CSpriteObject>(new CSpriteObject(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CSpriteObject::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CSpriteObject>(new CSpriteObject(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
