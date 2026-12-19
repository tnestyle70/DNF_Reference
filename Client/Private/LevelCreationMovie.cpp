#include "LevelCreationMovie.h"
#include "GameInstance.h"
#include "LevelVillage.h"

NS_BEGIN(Client)

CLevelCreationMovie::CLevelCreationMovie(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CLevel(pDevice, pContext)
{
}

void CLevelCreationMovie::Update(f32_t)
{
	auto& game = Engine::CGameInstance::Get();

	auto& ui = CUIInputRouter::Get();

	if (m_Changing && SUCCEEDED(game.Get_LastLevelChangeResult()))
	{
		return;
	}

	m_Changing = false;
	m_Movie.Update(*m_Surface);
	m_Surface->color = m_Surface->movieView ? Engine::float4_t{1, 1, 1, 1} : Engine::float4_t{0, 0, 0, 1};
	m_Original->visible = !m_Movie.Has_LocalSource();

	const UI_COMMAND original{UI_ACTION::OPEN_ORIGINAL_MOVIE, 0}, skip{UI_ACTION::SKIP_MOVIE, 0};
	auto click = ui.Pop_Click();

	if (m_Original->visible)
	{
		ui.Register(original, m_Original->rect, 3);

		if (click == original)
		{
			m_Movie.Open_Original(g_hWnd);
		}
	}

	ui.Register(skip, m_Skip->rect, 4);

	if (click == skip || game.Is_KeyDown(0x01) || m_Movie.Is_Finished())
	{
		auto town = CLevelVillage::Create(m_pDevice, m_pContext);

		if (town)
		{
			m_Changing = SUCCEEDED(game.Request_ChangeLevel(Engine::To_Index(LEVEL::VILLAGE), move(town)));
		}
	}
}

HRESULT CLevelCreationMovie::Initialize()
{
	CUIWidgetBuilder widgets;
	widgets.Initialize(m_pDevice, m_pContext, Engine::To_Index(LEVEL::CREATION_MOVIE));

	if (FAILED(widgets.Sprite("", {0, 0, 1280, 720}, 1, m_Surface)) ||
		FAILED(widgets.Text(L"원본 영상 열기", {440, 323, 400, 64}, 3, m_Original)) ||
		FAILED(widgets.Text(L"건너뛰기 (Esc)", {1080, 645, 180, 48}, 4, m_Skip)))
	{
		return E_FAIL;
	}

	m_Movie.Show(CAdvancementMovie::CLIP::CREATION);
	m_Original->visible = !m_Movie.Has_LocalSource();
	m_Surface->color = {0, 0, 0, 1};
	CUIInputRouter::Get().Reset();

	return S_OK;
}

unique_ptr<CLevelCreationMovie> CLevelCreationMovie::Create(ComPtr<ID3D11Device> device,
															ComPtr<ID3D11DeviceContext> context)
{
	return unique_ptr<CLevelCreationMovie>(new CLevelCreationMovie(device, context));
}

NS_END
