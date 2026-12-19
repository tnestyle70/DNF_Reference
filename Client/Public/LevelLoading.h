#pragma once

#include "Client_Defines.h"
#include "Level.h"
#include "Loader.h"
#include "UIWidgetState.h"

NS_BEGIN(Client)

class CLevelLoading final : public Engine::CLevel
{
private:
	CLevelLoading(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLevelLoading() override = default;

public:
	// 로더가 성공하면 텍스처를 로비로 넘긴다. 실패하면 이 레벨에서 재시도를 받는다.
	void Update(f32_t) override;

private:
	unique_ptr<CLoader> m_Loader;
	wstring m_ImagePath;
	shared_ptr<UI_WIDGET_STATE> m_Retry;
	bool_t m_Failed{};
	LEVEL m_Next{LEVEL::END};
	// 레벨 교체를 요청한 뒤에는 같은 텍스처를 다시 꺼내지 않는다.
	bool_t m_Requested{};

public:
	// 로딩 그림은 즉시 등록하고 다음 레벨의 배경은 로더에 맡긴다.
	HRESULT Initialize() override;

	static unique_ptr<CLevelLoading> Create(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
											LEVEL next);
};

NS_END
