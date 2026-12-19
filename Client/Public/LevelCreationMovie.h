#pragma once

#include "Level.h"
#include "UIWidgetBuilder.h"
#include "AdvancementMovie.h"

NS_BEGIN(Client)

// 서버가 체험 캐릭터 생성을 확정한 직후 한 번 열린다. 기존 캐릭터의 로그인은 마을로 이어진다.
class CLevelCreationMovie final : public Engine::CLevel
{
private:
	CLevelCreationMovie(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CLevelCreationMovie() override = default;

public:
	void Update(f32_t) override;

private:
	CAdvancementMovie m_Movie;
	shared_ptr<UI_WIDGET_STATE> m_Surface, m_Original, m_Skip;
	// 영상 종료와 건너뛰기가 겹쳐도 한 번만 장면을 바꾼다.
	bool_t m_Changing{};

public:
	// 생성 영상과 원본 보기, 건너뛰기 위젯을 함께 준비한다.
	HRESULT Initialize() override;

	static unique_ptr<CLevelCreationMovie> Create(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context);
};

NS_END
