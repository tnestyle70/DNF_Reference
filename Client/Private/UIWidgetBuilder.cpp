#include "UIWidgetBuilder.h"

#include "BackGround.h"
#include "UIText.h"

#include "GameInstance.h"
#include "Texture.h"

using namespace Engine;

NS_BEGIN(Client)

// 로더가 미리 등록한 배경은 같은 그림을 다시 읽지 않고 로비의 이미지 키에 연결한다.
void CUIWidgetBuilder::Use_RegisteredImage(const string& strKey, const wstring& strTag)
{
	m_Tags[strKey] = strTag;
}

HRESULT CUIWidgetBuilder::Register_Image(const string& strKey, const filesystem::path& Path)
{
	// 판단 1. 비어 있는 키는 단색 위젯에 사용한다. 중복 키는 기존 위젯과 새 위젯이 다른 그림을 참조할 수 있다.
	if (strKey.empty() || Path.empty() || m_Tags.contains(strKey))
	{
		return E_FAIL;
	}

	auto pTexture = CTexture::Create(m_pDevice, m_pContext, Path.wstring(), 1);

	if (!pTexture)
	{
		return E_FAIL;
	}

	// 엔진이 원형 소유권을 받은 뒤에만 Sprite에서 찾을 수 있도록 태그를 남긴다.
	const wstring strTag = L"Prototype_Texture_UI_" + wstring(strKey.begin(), strKey.end());

	if (FAILED(CGameInstance::Get().Add_Prototype(m_iLevel, strTag, move(pTexture))))
	{
		return E_FAIL;
	}

	m_Tags.emplace(strKey, strTag);

	return S_OK;
}

HRESULT CUIWidgetBuilder::Sprite(const string& strKey, UI_RECT Rect, int32_t iLayer,
								 shared_ptr<UI_WIDGET_STATE>& pOutState)
{
	CBackGround::BACKGROUND_DESC Desc{};

	if (!strKey.empty())
	{
		const auto iter = m_Tags.find(strKey);

		if (iter == m_Tags.end())
		{
			return E_FAIL;
		}

		Desc.textureTag = iter->second;
		Desc.textureLevel = m_iLevel;
	}

	// UI_RECT는 왼쪽 위부터 측정한다. 사각형 정점의 중심을 배치하되 입력 검사는 원래 영역을 유지한다.
	Desc.fX = Rect.x + Rect.w * .5f;
	Desc.fY = Rect.y + Rect.h * .5f;
	Desc.fSizeX = Rect.w;
	Desc.fSizeY = Rect.h;
	Desc.iSortLayer = iLayer;
	Desc.state = make_shared<UI_WIDGET_STATE>();
	Desc.state->rect = Rect;

	if (FAILED(CGameInstance::Get().Add_GameObjectToLayer(
			{g_iStaticLevelIndex, L"Prototype_GameObject_BackGround", m_iLevel, L"Layer_UI", &Desc})))
	{
		return E_FAIL;
	}

	pOutState = move(Desc.state);

	return S_OK;
}

HRESULT CUIWidgetBuilder::Text(const wstring& strText, UI_RECT Rect, int32_t iLayer,
							   shared_ptr<UI_WIDGET_STATE>& pOutState, const wchar_t* pFontTag)
{
	// 가운데 정렬 문구는 상단 중앙을 시작점으로 삼는다. 변경될 문구는 CUIText와 공유하는 상태에도 넣는다.
	CUIText::UITEXT_DESC Desc{};
	Desc.text = strText;
	Desc.font = pFontTag;
	Desc.bText = true;
	Desc.align = TEXT_ALIGN::CENTER;
	Desc.fX = Rect.x + Rect.w * .5f;
	Desc.fY = Rect.y;
	Desc.iSortLayer = iLayer;
	Desc.state = make_shared<UI_WIDGET_STATE>();
	Desc.state->rect = Rect;
	Desc.state->text = strText;

	if (FAILED(CGameInstance::Get().Add_GameObjectToLayer(
			{g_iStaticLevelIndex, L"Prototype_GameObject_Text", m_iLevel, L"Layer_UI", &Desc})))
	{
		return E_FAIL;
	}

	pOutState = move(Desc.state);

	return S_OK;
}

void CUIWidgetBuilder::Initialize(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext, uint32_t iLevel)
{
	m_pDevice = move(pDevice);
	m_pContext = move(pContext);
	m_iLevel = iLevel;
	m_Tags.clear();
}

NS_END
