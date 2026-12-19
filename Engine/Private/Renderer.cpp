#include "Renderer.h"

#include "FontManager.h"
#include "GameObject.h"
#include "GraphicDevice.h"
#include "Transform.h"
#include "UIObject.h"

using namespace DirectX;

NS_BEGIN(Engine)

CRenderer::CRenderer() {}

CRenderer::~CRenderer() {}

// 레벨이 직접 제출하거나 위젯의 Update_Late에서 부른다. 정렬 키는 넣는 순간의 위치·층으로 정한다.
HRESULT CRenderer::Add_RenderObject(RENDERGROUP eRenderGroup, shared_ptr<CGameObject> pRenderObject)
{
	if (!pRenderObject || To_Index(eRenderGroup) >= To_Index(RENDERGROUP::END))
	{
		return E_FAIL;
	}

	RENDER_ENTRY RenderEntry{};
	RenderEntry.bText = pRenderObject->Is_Text();

	switch (eRenderGroup)
	{
	case RENDERGROUP::WORLD:
	{
		// 발밑 Y가 클수록(화면 위쪽) 먼저 그려 뒤에 보이게 한다. 키를 -Y로 두고 오름차순으로 정렬한다.
		const CTransform* transform = pRenderObject->Get_Transform();

		if (!transform)
		{
			return E_INVALIDARG;
		}

		const f32_t fPositionY{XMVectorGetY(transform->Get_State(STATE::POSITION))};

		if (!isfinite(fPositionY))
		{
			return E_INVALIDARG;
		}

		RenderEntry.fSortKey = -fPositionY;
		break;
	}

	case RENDERGROUP::UI:
	{
		// UI 묶음에는 CUIObject만 넣는다. 정렬 층과 글자 여부를 여기서 한 번 읽는다.
		const CUIObject* pUIObject{dynamic_cast<const CUIObject*>(pRenderObject.get())};

		if (!pUIObject)
		{
			return E_FAIL;
		}

		RenderEntry.fSortKey = pUIObject->Get_SortLayer();
		break;
	}

	default:
		// PRIORITY·EFFECT는 넣은 순서대로 그린다.
		break;
	}

	RenderEntry.pRenderObject = move(pRenderObject);
	m_RenderEntries[To_Index(eRenderGroup)].push_back(move(RenderEntry));

	return S_OK;
}

// PRIORITY → WORLD → EFFECT → UI 순서로 그린다. 한 묶음이 실패하면 나머지는 그리지 않는다.
HRESULT CRenderer::Draw(CGraphicDevice* pGraphics, SCREEN_EFFECT eMode)
{
	for (uint32_t iGroup = 0; iGroup < To_Index(RENDERGROUP::END); ++iGroup)
	{
		// WORLD와 EFFECT의 글자 그리기가 닫힌 시점이다. HUD와 메뉴는 원래 색과 선명도로 그린다.
		if (iGroup == To_Index(RENDERGROUP::UI) && eMode != SCREEN_EFFECT::OFF &&
			(!pGraphics || FAILED(pGraphics->Apply_ScreenEffect(eMode))))
		{
			return E_FAIL;
		}

		if (FAILED(Draw_Group(m_RenderEntries[iGroup])))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

// Begin_Frame이 부른다. 최소화로 Draw를 건너뛴 프레임의 요청도 여기서 버린다. clear는 용량을 남긴다.
void CRenderer::Clear()
{
	for (vector<RENDER_ENTRY>& RenderEntries : m_RenderEntries)
	{
		RenderEntries.clear();
	}
}

// 정렬한 뒤 차례로 Render를 부른다. 글자 객체와 그림 객체가 바뀌는 곳에서만 DirectWrite 그리기를 열고 닫는다.
// 열고 닫을 때마다 GPU 명령을 비우므로, 글자는 정렬 층을 모아 두는 편이 빠르다.
HRESULT CRenderer::Draw_Group(vector<RENDER_ENTRY>& RenderEntries)
{
	stable_sort(RenderEntries.begin(), RenderEntries.end(), Compare_RenderEntry);

	bool_t bTextOpen{};
	bool_t bFailed{};

	for (const RENDER_ENTRY& RenderEntry : RenderEntries)
	{
		if (RenderEntry.bText && !bTextOpen)
		{
			if (FAILED(m_pFontManager->Begin_Text()))
			{
				bFailed = true;
				break;
			}

			bTextOpen = true;
		}
		else if (!RenderEntry.bText && bTextOpen)
		{
			// EndDraw는 실패해도 그리기를 닫는다. 먼저 닫힌 것으로 기록한다.
			bTextOpen = false;

			if (FAILED(m_pFontManager->End_Text()))
			{
				bFailed = true;
				break;
			}
		}

		if (FAILED(RenderEntry.pRenderObject->Render()))
		{
			bFailed = true;
			break;
		}
	}

	// 실패해도 열린 글자 그리기는 닫는다. 열어 둔 채로 두면 다음 프레임의 Begin_Text가 실패한다.
	if (bTextOpen && FAILED(m_pFontManager->End_Text()))
	{
		bFailed = true;
	}

	if (bFailed)
	{
		return E_FAIL;
	}

	return S_OK;
}

// 같은 정렬 키의 객체는 stable_sort가 기존 제출 순서를 보존한다.
bool_t CRenderer::Compare_RenderEntry(const RENDER_ENTRY& Left, const RENDER_ENTRY& Right)
{
	return Left.fSortKey < Right.fSortKey;
}

HRESULT CRenderer::Initialize(CFontManager* pFontManager)
{
	if (!pFontManager)
	{
		return E_FAIL;
	}

	m_pFontManager = pFontManager;

	return S_OK;
}

unique_ptr<CRenderer> CRenderer::Create(CFontManager* pFontManager)
{
	auto pInstance = unique_ptr<CRenderer>(new CRenderer());

	if (FAILED(pInstance->Initialize(pFontManager)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
