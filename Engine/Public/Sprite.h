#pragma once

#include "Component.h"

NS_BEGIN(Engine)

class CShader;
class CTexture;
class CVIBufferRect;

// 왼쪽 위와 폭·높이다. Source는 시트의 픽셀, Rect는 월드 또는 화면의 기준 좌표다.
struct SPRITE_RECT
{
	f32_t x{}, y{}, w{}, h{};
};

// 동작 표의 한 자세다. 발에서 그림의 왼쪽 위까지의 거리는 원본 배율로 저장한다.
struct SPRITE_FRAME
{
	SPRITE_RECT Source{};
	f32_t fLeft{};
	f32_t fTop{};
};

// 한 부위를 조립할 때 채운다. SpriteObject가 Render까지 텍스처 키와 그리기 순서를 보존한다.
struct SPRITE_LAYER
{
	SPRITE_RECT Rect{};

	string strTexture;

	float4_t vUV{0.f, 0.f, 1.f, 1.f};    // 시작 U, V와 폭, 높이
	float4_t vColor{1.f, 1.f, 1.f, 1.f}; // 원본 RGBA에 곱할 값

	VTXTEX_PASS ePass{VTXTEX_PASS::POINT_SPRITE};

	f32_t fStroke{};   // 타원 테두리 두께, 0이면 내부를 채운다.
	f32_t fRotation{}; // 사각형 중심 기준 시계 방향 라디안
};

// 부위 한 장을 그리는 동안 텍스처를 빌린다. 단색과 타원은 텍스처를 생략할 수 있다.
struct SPRITE_DRAW
{
	SPRITE_RECT Rect{};

	const CTexture* pTexture{};

	float4_t vUV{0.f, 0.f, 1.f, 1.f};
	float4_t vColor{1.f, 1.f, 1.f, 1.f};

	VTXTEX_PASS ePass{VTXTEX_PASS::POINT_SPRITE};

	f32_t fStroke{};
	f32_t fRotation{};
};

// 발이 (0, 0)에 있어도 픽셀에 맞출 수 있으므로 보정 여부와 좌표를 따로 둔다.
struct SPRITE_ANCHOR
{
	bool_t bEnabled{};
	float2_t vFeet{};
};

// 한 객체의 모든 부위가 같은 카메라를 쓴다. 두 행렬은 Bind_Resources 호출 동안 원본을 읽는다.
// 화면 고정과 발 위치 보정은 그 안에서 만든 matDrawView에만 적용한다.
struct SPRITE_CAMERA
{
	const float4x4_t& matView;
	const float4x4_t& matProj;

	D3D11_VIEWPORT ViewPort{}; // 실제 픽셀 단위의 출력 영역

	bool_t bFixedToScreen{};   // HUD는 카메라가 움직이거나 확대돼도 화면에 고정한다.
	SPRITE_ANCHOR Anchor{};
};

// 시트는 레벨별로 한 번 읽는다. 각 사본은 같은 표를 읽되 재생 시간은 따로 갖는다.
using SPRITE_TEXTURES = map<string, shared_ptr<CTexture>>;

// 한 객체의 그림을 그리는 컴포넌트다. 객체 간 정렬은 CRenderer가 끝낸 상태다.
class ENGINE_DLL CSprite final : public CComponent
{
public:
	struct SPRITE_DESC
	{
		shared_ptr<const SPRITE_TEXTURES> pTextures;
	};

private:
	CSprite(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CSprite(const CSprite& Prototype);
	CSprite& operator=(const CSprite&) = delete;

public:
	~CSprite() override;

	// 한 번 선택한 동작에서 프레임을 고른 뒤 모든 부위에 같은 시트 첨자를 쓴다.
public:
	HRESULT Set_Animation(span<const uint32_t> Frames, f64_t fFrameSeconds, bool_t bLoop);
	HRESULT Play_Animation(f32_t fTimeDelta);
	uint32_t Get_CurrentFrame() const;

	// 한 객체의 카메라와 단위 사각형은 한 번 묶고, 부위마다 World와 모양을 바꾼다.
public:
	HRESULT Render_Layers(
		span<const SPRITE_LAYER> Layers,
		const SPRITE_ANCHOR& Anchor,
		bool_t bFixedToScreen = false) const;

	HRESULT Bind_Resources(bool_t bFixedToScreen, const SPRITE_ANCHOR& Anchor) const;
	HRESULT Bind_Resources(const SPRITE_CAMERA& Camera) const;
	HRESULT Render(const SPRITE_DRAW& Sprite) const;

private:
	HRESULT Bind_World(const SPRITE_RECT& Rect, f32_t fRotation) const;
	HRESULT Bind_Appearance(const SPRITE_DRAW& Sprite) const;

	// 외부에서도 셰이더와 버퍼 없이 계산할 수 있는 좌표 변환
public:
	static float4_t Atlas_UV(
		SPRITE_RECT Source,
		float2_t vSheetSize,
		bool_t bFlip);

	static SPRITE_RECT Frame_Rect(
		const SPRITE_FRAME& Frame,
		float2_t vAnchor,
		f32_t fScale,
		bool_t bFlip);

	static void Align_SpriteFeet(
		float4x4_t& matDrawView,
		float2_t vFeet,
		float2_t vReferenceSize,
		const D3D11_VIEWPORT& ViewPort);

private:
	// STATIC 원형에서 준비한 자원이다. 같은 장치와 즉시 컨텍스트에서 순서대로 사용한다.
	shared_ptr<CShader> m_pShaderCom;
	shared_ptr<CVIBufferRect> m_pVIBufferCom;
	float2_t m_vReferenceSize{};

	// 사본이 레벨의 시트를 공유한다. 선택한 순번만 복사해 호출자 목록의 수명에 의존하지 않는다.
	shared_ptr<const SPRITE_TEXTURES> m_pTextures;
	vector<uint32_t> m_Frames;
	f64_t m_fFrameSeconds{};
	f64_t m_fElapsed{};
	bool_t m_bLoop{};

private:
	HRESULT Initialize_Prototype(
		shared_ptr<CShader> pShader,
		shared_ptr<CVIBufferRect> pRect,
		float2_t vReferenceSize);

public:
	HRESULT Initialize(void* pArg) override;
	static unique_ptr<CSprite> Create(
		ComPtr<ID3D11Device> pDevice,
		ComPtr<ID3D11DeviceContext> pContext,
		shared_ptr<CShader> pShader,
		shared_ptr<CVIBufferRect> pRect,
		float2_t vReferenceSize);

	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END
