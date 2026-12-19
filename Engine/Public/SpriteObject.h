#pragma once

#include "GameObject.h"
#include "Sprite.h"

NS_BEGIN(Engine)

// 한 객체의 정렬 위치는 Transform에, 이번에 그릴 부위는 추가한 순서대로 보관한다.
class ENGINE_DLL CSpriteObject : public CGameObject
{
	// 생성자, 복사 생성자, 소멸자
protected:
	CSpriteObject(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CSpriteObject(const CSpriteObject& Prototype);
	CSpriteObject& operator=(const CSpriteObject&) = delete;

public:
	~CSpriteObject() override;

	// 매 프레임 Renderer가 호출한다. 그림과 이름표의 출력 경로를 여기서 결정한다.
public:
	HRESULT Render() final;

	// 외부 호출 · 등록 전에 지난 목록을 비우고 그림을 순서대로 쌓는다.
public:
	void Begin_Sprite(f32_t fSortY, const SPRITE_ANCHOR& Anchor = {});
	void Add_Quad(SPRITE_LAYER Layer);

	// 다음 Begin_Sprite나 Add_Quad 전까지 현재 자세를 구성하는 부위만 빌린다.
	std::span<const SPRITE_LAYER> Get_Layers() const;

	// 이름표는 별도 사본에 설정한다. Renderer는 등록할 때 글자 여부를 읽는다.
public:
	void Set_Label(float2_t vScreenPos, wstring strText, wstring strFont, float4_t vColor);
	bool_t Is_Text() const final;

	// 저장된 정보와 자주 수행하는 연산에 따른 자료구조
private:
	// 발이 있는 객체만 모든 부위에 같은 픽셀 보정을 적용한다.
	SPRITE_ANCHOR m_Anchor{};
	// 뒤에 추가하고 앞에서부터 그린다. 다음 Begin_Sprite에서 용량은 재사용한다.
	vector<SPRITE_LAYER> m_Quads;

	// 글꼴이 비어 있으면 이름표의 위치와 색은 읽지 않는다.
	wstring m_Text, m_Font;
	float2_t m_vLabelPosition{};
	float4_t m_vLabelColor{};

protected:
	// 이 객체의 Com_Sprite 사본이다. m_Components에도 같은 포인터가 등록된다.
	shared_ptr<CSprite> m_pSpriteCom;

protected:
	HRESULT Ready_Sprite(uint32_t iPrototypeLevelIndex, shared_ptr<const SPRITE_TEXTURES> pTextures);

	// 필드 배경과 이름표는 이 클래스 자체를 복제한다. 캐릭터는 직업별 원형에서 복제한다.
public:
	HRESULT Initialize(void* pArg) override;
	static unique_ptr<CSpriteObject> Create(
		ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END
