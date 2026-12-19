#include "UIInputRouter.h"
#include "SceneAudio.h"
#include "GameInstance.h"
#include <imm.h>

NS_BEGIN(Client)

CUIInputRouter& CUIInputRouter::Get()
{
	static CUIInputRouter router;

	return router;
}

void CUIInputRouter::Begin_Frame()
{
	const auto Previous = m_Hover;
	auto& engine = Engine::CGameInstance::Get();

	Begin_Frame(engine.Get_MouseCanvasPos(), engine.Is_MouseInCanvas(), engine.Is_MouseDown(Engine::MOUSE_BUTTON::LB),
				engine.Is_MouseUp(Engine::MOUSE_BUTTON::LB));

	if (m_Hover && m_Hover != Previous && m_Hover->action != UI_ACTION::TOWN_SURFACE)
	{
		CSceneAudio::Get().On_Hover();
	}
}

void CUIInputRouter::Begin_Frame(Engine::float2_t p, bool_t inside, bool_t down, bool_t up)
{
	m_bAllowChat = false;
	m_Hover.reset();
	m_Click.reset();
	m_Next.clear();
	int best = numeric_limits<int>::min();

	if (inside)
	{
		for (const auto& hit : m_Last)
		{
			// 같은 층은 나중에 그린 위젯이 위에 놓인다. 겹친 버튼 한 곳만 현재 포인터를 받는다.
			if (hit.layer >= best && hit.rect.Contains(p))
			{
				m_Hover = hit.command;
				best = hit.layer;
			}
		}
	}

	if (down)
	{
		m_Pressed = m_Hover;
	}

	if (up)
	{
		if (m_Hover && m_Hover == m_Pressed)
		{
			m_Click = m_Hover;
		}

		m_Pressed.reset();
	}
}

void CUIInputRouter::Register(UI_COMMAND cmd, UI_RECT rect, int layer)
{
	if (cmd.action != UI_ACTION::NONE && rect.w > 0 && rect.h > 0)
	{
		m_Next.push_back({cmd, rect, layer});
	}
}

// 다음 입력은 방금 표시한 화면을 기준으로 한다. 벡터의 저장 공간은 복사하지 않고 서로 바꾼다.
void CUIInputRouter::End_Frame()
{
	m_Last.swap(m_Next);
}

optional<UI_COMMAND> CUIInputRouter::Pop_Click()
{
	const auto click = m_Click;

	m_Click.reset();

	if (click)
	{
		CSceneAudio::Get().On_Click(click->action);
	}

	return click;
}

optional<UI_COMMAND> CUIInputRouter::Peek_Click() const
{
	return m_Click;
}

bool_t CUIInputRouter::Is_Hovered(UI_COMMAND cmd) const
{
	return m_Hover && *m_Hover == cmd;
}

bool_t CUIInputRouter::Has_PointerOwner() const
{
	return m_Hover.has_value() || m_Pressed.has_value();
}

void CUIInputRouter::Cancel_Pointer()
{
	m_Click.reset();
	m_Hover.reset();
	m_Pressed.reset();
}

void CUIInputRouter::Lost_Focus()
{
	Cancel_Pointer();
	m_Composition.clear();
	m_Submit = false;
}

void CUIInputRouter::Allow_Chat(bool_t bAllowed)
{
	m_bAllowChat = bAllowed;
}

bool_t CUIInputRouter::Can_OpenChat() const
{
	return m_bAllowChat && !m_TextEnabled;
}

void CUIInputRouter::Request_Chat()
{
	m_bChatRequested = true;
}

bool_t CUIInputRouter::Take_ChatRequest()
{
	const bool_t bRequested = m_bChatRequested;

	m_bChatRequested = false;

	return bRequested;
}

void CUIInputRouter::Show_ChatPreview(bool_t bShow)
{
	m_bChatPreview = bShow;
}

bool_t CUIInputRouter::Shows_ChatPreview() const
{
	return m_bChatPreview;
}

void CUIInputRouter::Focus_Chat(bool_t bFocused)
{
	m_bChatFocused = bFocused;
}

bool_t CUIInputRouter::Is_ChatFocused() const
{
	return m_bChatFocused;
}

void CUIInputRouter::Edit_Text(const wstring& text)
{
	Enable_Text(true);
	m_TextLimit = 32;
	m_Text = text.substr(0, m_TextLimit);
}

void CUIInputRouter::Enable_Text(bool_t enabled)
{
	m_TextLimit = 10;
	m_TextEnabled = enabled;
	m_Text.clear();
	m_Composition.clear();
	m_Submit = false;
}

bool_t CUIInputRouter::Accepts_Text() const
{
	return m_TextEnabled;
}

bool_t CUIInputRouter::On_Char(wchar_t unit)
{
	if (!m_TextEnabled)
	{
		return false;
	}

	if (unit == L'\r')
	{
		m_Submit = true;
	}
	else if (unit == L'\b' && !m_Text.empty())
	{
		const bool_t pair =
			m_Text.size() >= 2 && IS_LOW_SURROGATE(m_Text.back()) && IS_HIGH_SURROGATE(m_Text[m_Text.size() - 2]);

		m_Text.pop_back();

		if (pair)
		{
			m_Text.pop_back();
		}
	}
	else if (unit >= 32 && unit != 127 && m_Text.size() < m_TextLimit)
	{
		m_Text.push_back(unit);
	}

	return true;
}

// IME가 보낸 확정 문자열을 한 번만 넣는다. 조합 중인 자모는 별도 표시해 Backspace·입력 길이 계산과 나눈다.
bool_t CUIInputRouter::On_Ime(HWND window, UINT message, LPARAM flags)
{
	if (!m_TextEnabled)
	{
		return false;
	}

	if (message == WM_IME_ENDCOMPOSITION)
	{
		m_Composition.clear();
		return false;
	}

	if (message != WM_IME_COMPOSITION)
	{
		return false;
	}

	HIMC imc = ImmGetContext(window);

	if (!imc)
	{
		return false;
	}

	for (DWORD type : {static_cast<DWORD>(GCS_RESULTSTR), static_cast<DWORD>(GCS_COMPSTR)})
	{
		if (!(flags & type))
		{
			continue;
		}

		const LONG bytes = ImmGetCompositionStringW(imc, type, nullptr, 0);

		if (bytes < 0 || bytes > 4096 || bytes % sizeof(wchar_t))
		{
			continue;
		}

		wstring value(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');

		if (bytes && ImmGetCompositionStringW(imc, type, value.data(), static_cast<DWORD>(bytes)) != bytes)
		{
			continue;
		}

		if (type == GCS_RESULTSTR)
		{
			for (wchar_t unit : value)
			{
				On_Char(unit);
			}

			m_Composition.clear();
		}
		else
		{
			m_Composition = move(value);
		}
	}

	ImmReleaseContext(window, imc);

	return true;
}

const wstring& CUIInputRouter::Get_Composition() const
{
	return m_Composition;
}

const wstring& CUIInputRouter::Get_Text() const
{
	return m_Text;
}

bool_t CUIInputRouter::Take_Submit()
{
	const bool_t submitted = m_Submit;

	m_Submit = false;

	return submitted;
}

void CUIInputRouter::Reset()
{
	m_bAllowChat = false;
	m_Last.clear();
	m_Next.clear();
	Lost_Focus();
	Enable_Text(false);
}

bool_t UI_RECT::Contains(Engine::float2_t p) const
{
	return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h;
}

NS_END
