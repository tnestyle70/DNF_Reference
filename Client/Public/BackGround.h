#pragma once

#include "Client_Defines.h"
#include "UIWidgetState.h"

#include "UIObject.h"

NS_BEGIN(Engine)

class CShader;
class CVIBufferRect;
class CTexture;
NS_END

NS_BEGIN(Client)

class CBackGround final : public Engine::CUIObject
{
public:
	struct BACKGROUND_DESC : public Engine::CUIObject::UIOBJECT_DESC
	{
		wstring textureTag;
		shared_ptr<UI_WIDGET_STATE> state;
		uint32_t textureLevel{};
		float4_t vColor{1.f, 1.f, 1.f, 1.f};
	};

private:
	CBackGround(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pDeviceContext);
	CBackGround(const CBackGround& Prototype);

public:
	~CBackGround() override;

public:
	// 보이는 배경만 UI 그룹에 등록하고 실제 그리기는 Renderer가 호출할 때 수행한다.
	void Update_Late(f32_t fTimeDelta) override;
	HRESULT Render() override;

private:
	// Render에서 사각형을 그리기 전에 행렬과 SRV를 바인딩한다.
	HRESULT Bind_ShaderResources();

private:
	shared_ptr<Engine::CShader> m_pShaderCom{};
	shared_ptr<Engine::CTexture> m_pTextureCom;
	// 상태를 공유한 위젯은 복제 후에도 위치와 UV, 영상 프레임을 바꿀 수 있다.
	shared_ptr<UI_WIDGET_STATE> m_pState;
	shared_ptr<Engine::CVIBufferRect> m_pVIBufferCom{};
	float4_t m_vColor{1.f, 1.f, 1.f, 1.f};

	// 원형을 등록한 뒤 사본마다 배경의 크기, 위치와 텍스처를 정한다.
public:
	HRESULT Initialize_Prototype() override;
	HRESULT Initialize(void* pArg) override;

private:
	HRESULT Ready_Components();

public:
	static unique_ptr<CBackGround> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pDeviceContext);
	shared_ptr<Engine::CPrototype> Clone(void* pArg) override;
};

NS_END
