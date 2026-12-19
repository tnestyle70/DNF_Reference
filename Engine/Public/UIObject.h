#pragma once

#include "GameObject.h"

NS_BEGIN(Engine)

class CShader;

// 캔버스 좌표(왼쪽 위 0,0, 아래로 +Y)로 배치하는 2D 객체의 부모. 시점은 단위 행렬, 투영은 캔버스 크기의 직교 투영이라
// 창 크기와 무관하게 같은 캔버스 자리에 그려지고 레터박스 뷰포트가 실제 픽셀로 늘린다.
class ENGINE_DLL CUIObject abstract : public CGameObject
{
public:
	// fX·fY는 사각형 중심의 캔버스 좌표, fSizeX·fSizeY는 캔버스 픽셀 크기다.
	// iSortLayer가 클수록 위에 그린다. 같은 층은 등록 순서를 따른다.
	// bText가 켜져 있으면 Renderer가 Render 호출 전에 글자 그리기를 시작한다.
	struct UIOBJECT_DESC : public GAMEOBJECT_DESC
	{
		f32_t fX{};
		f32_t fY{};
		f32_t fSizeX{};
		f32_t fSizeY{};
		int32_t iSortLayer{};
		bool_t bText{};
	};

protected:
	CUIObject(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pDeviceContext);
	CUIObject(const CUIObject& Prototype);

public:
	~CUIObject() override;

public:
	int32_t Get_SortLayer() const;
	bool_t Is_Text() const override;

protected:
	// 월드 행렬은 Transform에서 가져오고, 시점·투영은 UI에 보관한 두 행렬을 사용한다.
	HRESULT Bind_ShaderResource(CShader* pShader, const char* pConstantName, D3D_TRANSFORM eTransform) const;
	void Set_CanvasRect(f32_t fX, f32_t fY, f32_t fSizeX, f32_t fSizeY);

protected:
	f32_t m_fX{};
	f32_t m_fY{};
	f32_t m_fSizeX{};
	f32_t m_fSizeY{};
	int32_t m_iSortLayer{};
	bool_t m_bText{};

	// 시점·투영 행렬. 캔버스 크기는 실행 중 바뀌지 않으므로 Initialize에서 한 번 정한다.
	float4x4_t m_TransformMatrices[To_Index(D3D_TRANSFORM::END)]{};

public:
	HRESULT Initialize_Prototype() override;
	HRESULT Initialize(void* pArg) override;
};

NS_END
