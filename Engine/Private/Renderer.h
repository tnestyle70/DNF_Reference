#pragma once

#include "Engine_Defines.h"

NS_BEGIN(Engine)

class CFontManager;
class CGameObject;
class CGraphicDevice;

// 프레임마다 그릴 객체를 묶음별로 모아 정해진 순서로 그린다. 깊이 버퍼 대신 정렬 키로 앞뒤를 정한다.
class CRenderer final
{
	NO_COPY(CRenderer)

private:
	// 등록할 때 정렬 기준과 글자 여부를 한 번 읽어 둔다. 이후 객체가 이동해도 이번 순서는 그대로다.
	struct RENDER_ENTRY
	{
		shared_ptr<CGameObject> pRenderObject{};
		f64_t fSortKey{};
		bool_t bText{};
	};

private:
	CRenderer();

public:
	~CRenderer();

public:
	// 프레임 시작에 Clear한 뒤 그릴 객체를 모은다. Draw는 배경 → 월드 → 효과 → UI 순으로 호출한다.
	HRESULT Add_RenderObject(RENDERGROUP eRenderGroup, shared_ptr<CGameObject> pRenderObject);
	HRESULT Draw(CGraphicDevice* pGraphics, SCREEN_EFFECT eMode);
	void Clear();

private:
	HRESULT Draw_Group(vector<RENDER_ENTRY>& RenderEntries);
	static bool_t Compare_RenderEntry(const RENDER_ENTRY& Left, const RENDER_ENTRY& Right);

private:
	// GameInstance가 렌더러보다 오래 보관하는 폰트 관리자를 빌려 쓴다.
	CFontManager* m_pFontManager{};
	// 그룹 번호로 벡터를 찾고 뒤에 추가한다. 다음 프레임의 Clear는 용량을 남긴 채 객체 참조만 해제한다.
	vector<RENDER_ENTRY> m_RenderEntries[To_Index(RENDERGROUP::END)]{};

private:
	HRESULT Initialize(CFontManager* pFontManager);

public:
	static unique_ptr<CRenderer> Create(CFontManager* pFontManager);
};

NS_END
