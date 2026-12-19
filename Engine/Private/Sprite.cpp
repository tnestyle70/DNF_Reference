#include "Sprite.h"

#include "GameInstance.h"
#include "Shader.h"
#include "Texture.h"
#include "VIBufferRect.h"

NS_BEGIN(Engine)

CSprite::CSprite(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CComponent{ pDevice, pContext }
{
}

CSprite::CSprite(const CSprite& Prototype)
	: CComponent{ Prototype }
	, m_pShaderCom{ Prototype.m_pShaderCom }
	, m_pVIBufferCom{ Prototype.m_pVIBufferCom }
	, m_vReferenceSize{ Prototype.m_vReferenceSize }
{
}

CSprite::~CSprite() = default;

HRESULT CSprite::Set_Animation(span<const uint32_t> Frames, f64_t fFrameSeconds, bool_t bLoop)
{
	// 유효한 동작을 받은 뒤에만 기존 순번과 재생 시간을 바꾼다.
	if (Frames.empty() || !(fFrameSeconds > 0.) || !isfinite(fFrameSeconds * static_cast<f64_t>(Frames.size())))
	{
		return E_FAIL;
	}

	m_Frames.assign(Frames.begin(), Frames.end());
	m_fFrameSeconds = fFrameSeconds;
	m_fElapsed = 0.;
	m_bLoop = bLoop;

	return S_OK;
}

HRESULT CSprite::Play_Animation(f32_t fTimeDelta)
{
	if (m_Frames.empty() || !isfinite(fTimeDelta) || fTimeDelta < 0.f)
	{
		return E_FAIL;
	}

	// 반복 동작은 한 바퀴를 넘긴 나머지 시간을 보존한다. 단발 동작은 마지막 그림에서 멈춘다.
	const f64_t fDuration = m_fFrameSeconds * static_cast<f64_t>(m_Frames.size());
	const f64_t fNext = m_fElapsed + fTimeDelta;

	m_fElapsed = m_bLoop ? fmod(fNext, fDuration) : (min)(fNext, fDuration);

	return S_OK;
}

uint32_t CSprite::Get_CurrentFrame() const
{
	if (m_Frames.empty())
	{
		return 0;
	}

	const size_t iStep = static_cast<size_t>(m_fElapsed / m_fFrameSeconds);

	return m_Frames[(min)(iStep, m_Frames.size() - 1)];
}

HRESULT CSprite::Render_Layers(
	span<const SPRITE_LAYER> Layers,
	const SPRITE_ANCHOR& Anchor,
	bool_t bFixedToScreen) const
{
	if (Layers.empty())
	{
		return S_OK;
	}

	if (!m_pTextures || FAILED(Bind_Resources(bFixedToScreen, Anchor)))
	{
		return E_FAIL;
	}

	for (const SPRITE_LAYER& Layer : Layers)
	{
		const CTexture* pTexture = nullptr;

		if (!Layer.strTexture.empty())
		{
			const auto iter = m_pTextures->find(Layer.strTexture);

			if (iter == m_pTextures->end() || !iter->second)
			{
				return E_FAIL;
			}

			pTexture = iter->second.get();
		}

		const SPRITE_DRAW Draw{
			Layer.Rect, pTexture, Layer.vUV, Layer.vColor,
			Layer.ePass, Layer.fStroke, Layer.fRotation};

		if (FAILED(Render(Draw)))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

HRESULT CSprite::Bind_Resources(bool_t bFixedToScreen, const SPRITE_ANCHOR& Anchor) const
{
	if (!m_pShaderCom || !m_pVIBufferCom)
	{
		return E_FAIL;
	}

	auto& Game = CGameInstance::Get();

	const float4x4_t& matView = Game.Get_TransformFloat4x4(D3D_TRANSFORM::VIEW);
	const float4x4_t& matProj = Game.Get_TransformFloat4x4(D3D_TRANSFORM::PROJ);

	// 실제 뷰포트는 월드의 발을 픽셀에 맞출 때만 필요하다.
	D3D11_VIEWPORT ViewPort{};

	if (!bFixedToScreen && Anchor.bEnabled)
	{
		ViewPort = Game.Get_Viewport();
	}

	const SPRITE_CAMERA Camera{matView, matProj, ViewPort, bFixedToScreen, Anchor};

	return Bind_Resources(Camera);
}

HRESULT CSprite::Bind_Resources(const SPRITE_CAMERA& Camera) const
{
	if (!m_pShaderCom || !m_pVIBufferCom)
	{
		return E_FAIL;
	}

	// 다음 객체도 같은 카메라를 읽는다. 이번 객체의 모든 부위에 쓸 View만 복사한다.
	float4x4_t matDrawView = Camera.matView;

	if (Camera.bFixedToScreen)
	{
		DirectX::XMStoreFloat4x4(&matDrawView, DirectX::XMMatrixIdentity());
	}
	else if (Camera.Anchor.bEnabled)
	{
		Align_SpriteFeet(matDrawView, Camera.Anchor.vFeet, m_vReferenceSize, Camera.ViewPort);
	}

	if (FAILED(m_pShaderCom->Bind_Matrix("g_ViewMatrix", &matDrawView)) ||
		FAILED(m_pShaderCom->Bind_Matrix("g_ProjMatrix", &Camera.matProj)))
	{
		return E_FAIL;
	}

	// 모든 부위가 같은 단위 사각형을 쓰므로 정점 버퍼와 인덱스 버퍼는 한 번만 연결한다.
	if (FAILED(m_pVIBufferCom->Bind_Resources()))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CSprite::Render(const SPRITE_DRAW& Sprite) const
{
	if (!m_pShaderCom || !m_pVIBufferCom)
	{
		return E_FAIL;
	}

	if (FAILED(Bind_World(Sprite.Rect, Sprite.fRotation)) || FAILED(Bind_Appearance(Sprite)))
	{
		return E_FAIL;
	}

	// Begin은 FX11 변수에 지정한 값을 현재 패스에 적용한다. 다음 부위가 변수를 바꾸기 전에 그린다.
	if (FAILED(m_pShaderCom->Begin(To_Index(Sprite.ePass))))
	{
		return E_FAIL;
	}

	if (FAILED(m_pVIBufferCom->Render()))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CSprite::Bind_World(const SPRITE_RECT& Rect, f32_t fRotation) const
{
	if (!(Rect.w > 0.f && Rect.h > 0.f))
	{
		return E_FAIL;
	}

	// 위치는 왼쪽 위 기준이고 정점은 원점 중심이다. 사각형 중심을 구하고 아래로 증가하던 Y를 위로 바꾼다.
	const f32_t fCenterX = Rect.x + Rect.w * .5f - m_vReferenceSize.x * .5f;
	const f32_t fCenterY = m_vReferenceSize.y * .5f - Rect.y - Rect.h * .5f;

	// 단위 사각형을 늘린 후 자체 중심에서 회전하고 마지막에 이동한다. Y축이 뒤집혀 회전 부호도 바뀐다.
	matrix_t matLocal = DirectX::XMMatrixScaling(Rect.w, Rect.h, 1.f);

	if (fRotation != 0.f)
	{
		matLocal = matLocal * DirectX::XMMatrixRotationZ(-fRotation);
	}

	float4x4_t matWorld{};
	DirectX::XMStoreFloat4x4(&matWorld, matLocal * DirectX::XMMatrixTranslation(fCenterX, fCenterY, 0.f));

	if (FAILED(m_pShaderCom->Bind_Matrix("g_WorldMatrix", &matWorld)))
	{
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CSprite::Bind_Appearance(const SPRITE_DRAW& Sprite) const
{
	if (FAILED(m_pShaderCom->Bind_Vector("g_vColor", &Sprite.vColor)) ||
		FAILED(m_pShaderCom->Bind_Vector("g_vUVRect", &Sprite.vUV)))
	{
		return E_FAIL;
	}

	// 판단 1. 한 시트에서 UV로 프레임을 고른다. 시트가 필요한 패스에서 이전 부위의 SRV를 재사용하지 않는다.
	if (Sprite.pTexture)
	{
		if (FAILED(Sprite.pTexture->Bind_ShaderResource(m_pShaderCom.get(), "g_Texture", 0)))
		{
			return E_FAIL;
		}
	}
	else if (Sprite.ePass != VTXTEX_PASS::COLOR && Sprite.ePass != VTXTEX_PASS::ELLIPSE)
	{
		return E_FAIL;
	}

	// 판단 2. 그림자와 선택 테두리는 사각형 크기와 선 두께로 타원을 만든다.
	if (Sprite.ePass == VTXTEX_PASS::ELLIPSE)
	{
		const float4_t vShape{Sprite.Rect.w, Sprite.Rect.h, Sprite.fStroke, 0.f};

		if (FAILED(m_pShaderCom->Bind_Vector("g_vShape", &vShape)))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

// 시트의 픽셀 영역을 0~1 범위의 시작점과 크기로 바꾼다. 반전하면 오른쪽 끝에서 왼쪽으로 읽는다.
float4_t CSprite::Atlas_UV(
	SPRITE_RECT Source,
	float2_t vSheetSize,
	bool_t bFlip)
{
	const f32_t fStartX = bFlip ? Source.x + Source.w : Source.x;
	const f32_t fWidth = bFlip ? -Source.w : Source.w;

	return {fStartX / vSheetSize.x, Source.y / vSheetSize.y, fWidth / vSheetSize.x, Source.h / vSheetSize.y};
}

SPRITE_RECT CSprite::Frame_Rect(
	const SPRITE_FRAME& Frame,
	float2_t vAnchor,
	f32_t fScale,
	bool_t bFlip)
{
	// 반전 전 오른쪽 끝(left + width)이 기준점 반대편의 새 왼쪽 끝이다.
	const f32_t fRight = Frame.fLeft + Frame.Source.w;
	const f32_t fLeft = bFlip ? -fRight : Frame.fLeft;

	return {vAnchor.x + fLeft * fScale, vAnchor.y + Frame.fTop * fScale,
			Frame.Source.w * fScale, Frame.Source.h * fScale};
}

void CSprite::Align_SpriteFeet(
	float4x4_t& matDrawView,
	float2_t vFeet,
	float2_t vReferenceSize,
	const D3D11_VIEWPORT& ViewPort)
{
	if (ViewPort.Width <= 0.f || ViewPort.Height <= 0.f || vReferenceSize.x <= 0.f || vReferenceSize.y <= 0.f)
	{
		return;
	}

	// 월드의 발 위치를 먼저 화면 기준 좌표로 바꾸고, 뷰포트의 실제 픽셀로 옮긴다.
	// 창의 여백과 배율까지 반영한 뒤 반올림해야 이동 한 칸이 실제 화면의 한 픽셀이 된다.
	const f32_t fScaleX = ViewPort.Width / vReferenceSize.x;
	const f32_t fScaleY = ViewPort.Height / vReferenceSize.y;
	const f32_t fHalfWidth = vReferenceSize.x * .5f;
	const f32_t fHalfHeight = vReferenceSize.y * .5f;
	const f32_t fScreenX = (vFeet.x - fHalfWidth) * matDrawView._11 + matDrawView._41 + fHalfWidth;
	const f32_t fScreenY = (vFeet.y - fHalfHeight) * matDrawView._22 - matDrawView._42 + fHalfHeight;
	const f32_t fPixelX = ViewPort.TopLeftX + fScreenX * fScaleX;
	const f32_t fPixelY = ViewPort.TopLeftY + fScreenY * fScaleY;

	// 화면 Y는 아래쪽, View의 Y는 위쪽으로 증가한다. 이 차이만 되돌려 모든 부위에 같은 보정량을 쓴다.
	// 머리와 몸을 따로 반올림하면 같은 발 위치에서도 레이어 사이가 한 픽셀 벌어질 수 있다.
	matDrawView._41 += (round(fPixelX) - fPixelX) / fScaleX;
	matDrawView._42 -= (round(fPixelY) - fPixelY) / fScaleY;
}

HRESULT CSprite::Initialize_Prototype(
	shared_ptr<CShader> pShader,
	shared_ptr<CVIBufferRect> pRect,
	float2_t vReferenceSize)
{
	// 레벨 로딩 중 원형 복제에 실패하면 일부만 교체된 상태로 그리지 않는다.
	if (!m_pDevice || !m_pContext || !pShader || !pRect || !(vReferenceSize.x > 0.f && vReferenceSize.y > 0.f) ||
		!isfinite(vReferenceSize.x) || !isfinite(vReferenceSize.y))
	{
		return E_FAIL;
	}

	m_pShaderCom = move(pShader);
	m_pVIBufferCom = move(pRect);
	m_vReferenceSize = vReferenceSize;

	return S_OK;
}

HRESULT CSprite::Initialize(void* pArg)
{
	const auto* pDesc = static_cast<const SPRITE_DESC*>(pArg);

	if (!pDesc || !pDesc->pTextures)
	{
		return E_FAIL;
	}

	m_pTextures = pDesc->pTextures;

	return S_OK;
}

unique_ptr<CSprite> CSprite::Create(
	ComPtr<ID3D11Device> pDevice,
	ComPtr<ID3D11DeviceContext> pContext,
	shared_ptr<CShader> pShader,
	shared_ptr<CVIBufferRect> pRect,
	float2_t vReferenceSize)
{
	auto pInstance = unique_ptr<CSprite>(new CSprite(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype(move(pShader), move(pRect), vReferenceSize)))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CSprite::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CSprite>(new CSprite(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
