#pragma once

#include "Transform.h"

NS_BEGIN(Engine)

class ENGINE_DLL CGameObject : public CPrototype
{
public:
	struct GAMEOBJECT_DESC : CTransform::TRANSFORM_DESC
	{
	};

protected:
	CGameObject(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CGameObject(const CGameObject& Prototype);

public:
	~CGameObject() override;

public:
	// 우선 갱신 → 상태 갱신 → 마지막 갱신 순서다. 그릴 객체는 마지막 단계에서 자신을 등록할 수 있다.
	virtual void Update_Priority(f32_t) {}
	virtual void Update(f32_t) {}
	virtual void Update_Late(f32_t) {}
	virtual HRESULT Render() = 0;

public:
	// Renderer가 텍스트 구간을 열지 판단하고, 월드 객체의 정렬 위치를 읽는다.
	virtual bool_t Is_Text() const;
	CTransform* Get_Transform() const;
	CComponent* Find_Component(wstring_view strComponentTag) const;

protected:
	// 원형을 복제해 이 객체의 태그로 등록한다. 같은 태그가 있으면 기존 부품을 유지한다.
	template <typename T>
	HRESULT Add_Component(uint32_t iPrototypeLevelIndex, wstring_view strPrototypeTag,
		const wstring& strComponentTag, void* pArg, shared_ptr<T>& pOutComponent)
	{
		auto pComponent = dynamic_pointer_cast<T>(Clone_Component(iPrototypeLevelIndex, strPrototypeTag, pArg));
		if (!pComponent || !m_Components.emplace(strComponentTag, pComponent).second)
		{
			return E_FAIL;
		}
		pOutComponent = move(pComponent);
		return S_OK;
	}

private:
	static shared_ptr<CPrototype> Clone_Component(
		uint32_t iPrototypeLevelIndex, wstring_view strPrototypeTag, void* pArg);

protected:
	// 매 프레임 접근하는 Transform은 태그 검색 없이 바로 쓴다. 아래 맵에도 같은 사본이 등록된다.
	shared_ptr<CTransform> m_pTransformCom;

private:
	// 태그는 맵이 보관한다. less<> 덕분에 조회할 때는 wstring_view를 그대로 쓸 수 있다.
	map<wstring, shared_ptr<CComponent>, less<>> m_Components;

public:
	HRESULT Initialize_Prototype() override;
	HRESULT Initialize(void* pArg) override;
};

NS_END
