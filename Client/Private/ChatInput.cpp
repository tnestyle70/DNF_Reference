#include "ChatWindow.h"
#include "ClientSettings.h"
#include "GameSession.h"
#include "UIInputRouter.h"

#include <imm.h>

#pragma comment(lib, "imm32.lib")

NS_BEGIN(Client)

bool_t CChatWindow::Handle_Message(const MSG& Message)
{
	if (!m_hWindow || !m_bInField)
	{
		return false;
	}

	// 판단 1. 게임 창에서는 필드가 허용한 Enter만 가져간다. 도구 창과 이름·가격 입력은 기존 경로로 보낸다.
	if (Message.hwnd == m_hOwner && Message.message == WM_KEYDOWN && Message.wParam == VK_RETURN &&
		!(Message.lParam & (1L << 30)))
	{
		return Begin_Edit();
	}

	if (Message.hwnd != m_hWindow && Message.hwnd != m_hEdit)
	{
		return false;
	}

	// 판단 2. 키를 누른 채 게임으로 돌아가면 DirectInput이 같은 키를 다시 확인·취소로 읽는다.
	// 키를 실제로 놓을 때까지 이 창이 포커스를 유지한다.
	if (Message.message == WM_KEYUP && Message.wParam == m_iReturnKey && m_iReturnKey)
	{
		Return_ToGame();
		return true;
	}

	if (Message.message != WM_KEYDOWN)
	{
		return false;
	}

	if (Message.wParam == VK_PRIOR || Message.wParam == VK_NEXT)
	{
		Scroll(Message.wParam == VK_PRIOR ? 3 : -3);
		return true;
	}

	if (Message.wParam != VK_RETURN && Message.wParam != VK_ESCAPE)
	{
		return false;
	}

	if (Message.lParam & (1L << 30))
	{
		return true;
	}

	// 판단 3. 한글 조합 중의 확인·취소는 입력기가 먼저 처리한다. 조합 중인 자모를 잘라 패킷에 넣지 않는다.
	if (HIMC hIME = ImmGetContext(m_hEdit))
	{
		const bool_t bComposing = ImmGetCompositionStringW(hIME, GCS_COMPSTR, nullptr, 0) > 0;

		ImmReleaseContext(m_hEdit, hIME);

		if (bComposing)
		{
			return false;
		}
	}

	if (Message.wParam == VK_ESCAPE)
	{
		SetWindowTextW(m_hEdit, L"");
		m_iReturnKey = VK_ESCAPE;
	}
	else if (m_View.bEditing)
	{
		Submit();
	}
	else
	{
		Begin_Edit();
	}

	return true;
}

bool_t CChatWindow::Begin_Edit()
{
	// 클릭과 Enter 모두 이 지점에서 허용 여부를 판단한다. 게임 설정의 키 지정 중에는 Enter를 가로채지 않는다.
	if (!CUIInputRouter::Get().Can_OpenChat() || CClientSettings::Get().Get_Binding() >= 0)
	{
		if (GetActiveWindow() == m_hWindow)
		{
			Return_ToGame();
		}

		return false;
	}

	if (m_pLink)
	{
		Request_Edit();
		return true;
	}

	m_View.bEditing = true;
	Set_Visible(true);
	SetActiveWindow(m_hWindow);
	ShowWindow(m_hEdit, SW_SHOW);
	SetFocus(m_hEdit);
	SendMessageW(m_hEdit, EM_SETSEL, static_cast<WPARAM>(-1), -1);
	InvalidateRect(m_hWindow, nullptr, FALSE);

	return true;
}

void CChatWindow::Return_ToGame()
{
	m_iReturnKey = 0;
	m_bOverlayOpen = false;
	m_View.bEditing = false;
	ShowWindow(m_hEdit, SW_HIDE);
	SetActiveWindow(m_hOwner);
	SetFocus(m_hOwner);
	InvalidateRect(m_hWindow, nullptr, FALSE);
}

void CChatWindow::Submit()
{
	// 표준 EDIT는 UTF-16을 보관하고 Shared는 UTF-8 바이트를 전송한다.
	// UTF-16의 하위 서로게이트를 중복해서 세지 않는다. 깨진 짝은 아래의 엄격한 변환에서 거절한다.
	wstring Text(GetWindowTextLengthW(m_hEdit) + 1, L'\0');
	const int iLength = GetWindowTextW(m_hEdit, Text.data(), static_cast<int>(Text.size()));
	Text.resize(iLength);

	if (Text.empty())
	{
		m_iReturnKey = VK_RETURN;
		return;
	}

	if (Send_Text(Text))
	{
		m_iReturnKey = VK_RETURN;
		SetWindowTextW(m_hEdit, L"");
		Scroll(-m_View.iScroll);
	}
}

bool_t CChatWindow::Send_Text(const wstring& Text, Shared::CHAT_SCOPE eScope)
{
	const auto iLength = static_cast<int>(Text.size());
	int iCount{};

	for (wchar_t ch : Text)
	{
		if (!IS_LOW_SURROGATE(ch))
		{
			++iCount;
		}
	}

	// 판단 1. 글자 수를 넘기거나 변환에 실패하면 수정할 수 있도록 초안을 남긴다.
	array<char, Shared::MAX_CHAT_TEXT_BYTES> Bytes{};
	const int iBytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, Text.data(), iLength, Bytes.data(),
										   static_cast<int>(Bytes.size()), nullptr, nullptr);

	if (iBytes == 0 || iCount > m_Settings.iMaxCharacters)
	{
		m_strError = L"최대 " + to_wstring(m_Settings.iMaxCharacters) + L"자까지 입력해 주세요.";
		m_iErrorUntil = GetTickCount64() + 3000;
		return false;
	}

	// 판단 2. 교환 명령은 공개 채팅에 노출하지 않는다. 같은 마을에 있는지는 서버가 다시 확인한다.
	const string strText(Bytes.data(), iBytes);
	auto& network = IGameSession::Get();

	bool_t bSent{};
	const auto iSpace = strText.find_first_of(" \t");
	const auto strCommand = strText.substr(0, iSpace);

	if (strCommand == "/tr" || strCommand == "/트레이드")
	{
		const auto iFirst = strText.find_first_not_of(" \t", iSpace);
		const auto strName = iFirst == string::npos ? string{} :
							 strText.substr(iFirst, strText.find_last_not_of(" \t") - iFirst + 1);

		if (strName.empty() || strName.size() > Shared::MAX_MARKET_FIELD_BYTES)
		{
			m_strError = L"/tr 캐릭터명 형식으로 입력해 주세요.";
			m_iErrorUntil = GetTickCount64() + 3000;
			return false;
		}

		bSent = network.Send(Shared::C2S_TRADE{Shared::TRADE_ACTION::INVITE, 0, strName});
	}
	else
	{
		// 송신 대기열에 들어간 문장도 서버가 S2C_CHAT으로 돌려준 뒤에 표시한다.
		const auto Prefix = Shared::Chat_Prefix(eScope);
		const auto Command = Shared::Read_ChatCommand(strText);

		if ((Command.eScope != Shared::CHAT_SCOPE::ROOM && eScope != Shared::CHAT_SCOPE::ROOM) ||
			Command.strBody.empty() || strText.size() + Prefix.size() > Shared::MAX_CHAT_TEXT_BYTES)
		{
			m_strError = L"채팅 탭과 명령을 중복하지 말고 본문 길이를 확인해 주세요.";
			m_iErrorUntil = GetTickCount64() + 3000;
			return false;
		}

		bSent = network.Send(Shared::C2S_CHAT{string(Prefix) + strText});
	}

	if (!bSent)
	{
		m_strError = L"전송 실패 · 연결을 확인해 주세요.";
		m_iErrorUntil = GetTickCount64() + 3000;
		return false;
	}

	m_iErrorUntil = 0;

	return true;
}

NS_END
