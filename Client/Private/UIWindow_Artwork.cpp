#include "UIWindow.h"

NS_BEGIN(Client)

void CUIWindow::Draw_Button(WINDOW_RECT Rect, const wstring& strLabel, WINDOW_ACTION eAction, int iIndex,
							bool_t bHighlight, bool_t bEnabled, const string& image)
{
	const bool_t bHover = bEnabled && Rect.Contains(m_Mouse);
	const bool_t active = bEnabled && (bHighlight || bHover);
	const string skin = image.empty() ? (active ? "shop/npc-button-hover" : "shop/npc-button") : image;

	Sprite(skin, Rect);

	if (!bEnabled)
	{
		Fill(Rect, 0x08080C, .56f);
	}

	// 기본 NPC 버튼은 양피지색이다. 어두운 전용 그림에서 쓰는 금색 글자를 겹치면 읽기 어렵다.
	const uint32_t iText = image.empty() ? (active ? 0x713407 : 0x332515) : (active ? 0xFFDF92 : 0xEFCD83);

	if (active && image.empty())
	{
		Frame(Rect, 0xEDAE51, 2);
	}

	Text(strLabel, Rect, Rect.h >= 54 ? 18 : 16, bEnabled ? iText : 0xEFE7D9, Engine::TEXT_ALIGN::CENTER);

	if (bEnabled)
	{
		m_Buttons.push_back({Rect, eAction, iIndex});
	}
}

void CUIWindow::Draw_Card(WINDOW_RECT Rect)
{
	Fill({Rect.x + 3, Rect.y + 3, Rect.w, Rect.h}, 0x040303, .6f);
	Fill(Rect, 0x100E0D, .98f);
	Frame(Rect, 0x685634, 1.5f);
}

void CUIWindow::Draw_Bar(WINDOW_RECT Rect, f32_t fProgress, uint32_t iColor)
{
	Fill(Rect, 0x05101D);
	Rect.w *= clamp(fProgress, 0.f, 1.f);
	Fill(Rect, iColor);
}

NS_END
