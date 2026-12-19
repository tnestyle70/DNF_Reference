#include "LevelLoading.h"
#include "BackGround.h"
#include "GameInstance.h"
#include "LevelLobby.h"
#include "UIWidgetBuilder.h"
using namespace Engine;

NS_BEGIN(Client)

CLevelLoading::CLevelLoading(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CLevel(pDevice, pContext)
{
}

// Data/lobby.json에 게시한 stable key를 읽는다. 잘못된 경로나 누락된 원본은 실패로 전파한다.
static bool_t Read_Image(const json& images, const char* key, wstring& path)
{
	const auto item = images.find(key);

	if (item == images.end() || !item->is_string())
	{
		return false;
	}

	const auto& name = item->get_ref<const string&>();
	const filesystem::path relative(u8string(name.begin(), name.end()));

	if (relative.empty() || relative.has_root_path() || relative.lexically_normal() != relative ||
		relative.extension() != L".png" || relative.begin()->wstring() != L"UI")
	{
		return false;
	}

	path = (filesystem::path(L"Resource") / relative).wstring();

	return true;
}

void CLevelLoading::Update(f32_t)
{
	auto& game = CGameInstance::Get();

	auto& ui = CUIInputRouter::Get();

	if (m_Requested && FAILED(game.Get_LastLevelChangeResult()))
	{
		m_Requested = false;
		m_Failed = true;
	}

	if (m_Failed)
	{
		m_Retry->visible = true;

		const UI_COMMAND retry{UI_ACTION::CONNECT, 0};
		ui.Register(retry, m_Retry->rect, 10);

		if (ui.Pop_Click() == retry)
		{
			// 같은 창에 준비 실패를 표시한다. 클릭하면 새 작업과 텍스처를 준비한 뒤에만 다음 레벨을 요청한다.
			m_Loader = CLoader::Create(m_pDevice, m_pContext, m_Next, m_ImagePath);
			m_Failed = !m_Loader;
			m_Retry->visible = m_Failed;
		}

		return;
	}

	if (m_Requested || !m_Loader->Is_Finished())
	{
		return;
	}

	auto lobby = CLevelLobby::Create(m_pDevice, m_pContext, m_Loader->Take_Texture());

	m_Requested = lobby && SUCCEEDED(game.Request_ChangeLevel(To_Index(m_Next), move(lobby)));
	m_Failed = !m_Requested;
}

HRESULT CLevelLoading::Initialize()
{
	ifstream stream("Data/lobby.json", ios::binary);
	const auto layout = json::parse(stream, nullptr, false);

	if (!layout.is_object())
	{
		return E_FAIL;
	}

	const auto images = layout.find("images");

	if (images == layout.end() || !images->is_object())
	{
		return E_FAIL;
	}

	wstring loadingPath, lobbyPath;

	if (!Read_Image(*images, "lobby.loading", loadingPath) || !Read_Image(*images, "lobby.background", lobbyPath))
	{
		return E_FAIL;
	}

	auto loadingImage = CTexture::Create(m_pDevice, m_pContext, loadingPath, 1);
	auto& game = CGameInstance::Get();

	const uint32_t level = To_Index(LEVEL::LOADING);
	const wstring textureTag = L"Prototype_Texture_Loading";

	if (FAILED(game.Add_Prototype(level, textureTag, move(loadingImage))))
	{
		return E_FAIL;
	}

	CBackGround::BACKGROUND_DESC image{};
	image.fX = 640;
	image.fY = 360;
	image.fSizeX = 1280;
	image.fSizeY = 720;
	image.textureLevel = level;
	image.textureTag = textureTag;

	if (FAILED(game.Add_GameObjectToLayer(
			{g_iStaticLevelIndex, L"Prototype_GameObject_BackGround", level, L"Layer_UI", &image})))
	{
		return E_FAIL;
	}

	CUIWidgetBuilder widgets;
	widgets.Initialize(m_pDevice, m_pContext, level);

	if (FAILED(widgets.Text(L"로비를 준비하지 못했습니다. 다시 시도", {400, 570, 480, 52}, 10, m_Retry)))
	{
		return E_FAIL;
	}

	m_Retry->visible = false;
	m_ImagePath = move(lobbyPath);
	m_Loader = CLoader::Create(m_pDevice, m_pContext, m_Next, m_ImagePath);
	m_Failed = !m_Loader;

	return S_OK;
}

unique_ptr<CLevelLoading> CLevelLoading::Create(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
												LEVEL next)
{
	if (next != LEVEL::LOBBY)
	{
		return nullptr;
	}

	auto loading = unique_ptr<CLevelLoading>(new CLevelLoading(device, context));
	loading->m_Next = next;

	return loading;
}

NS_END
