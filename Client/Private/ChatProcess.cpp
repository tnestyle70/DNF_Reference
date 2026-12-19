#include "ChatWindow.h"
#include "ClientSettings.h"
#include "GameSession.h"
#include "SpriteAsset.h"
#include "UIInputRouter.h"
#include "../../Chat/Public/ChatLink.h"

NS_BEGIN(Client)

static_assert(static_cast<Chat::SCOPE>(Shared::CHAT_SCOPE::ROOM) == Chat::SCOPE::ROOM);
static_assert(static_cast<Chat::SCOPE>(Shared::CHAT_SCOPE::CHANNEL) == Chat::SCOPE::CHANNEL);
static_assert(static_cast<Chat::SCOPE>(Shared::CHAT_SCOPE::RECRUIT) == Chat::SCOPE::RECRUIT);
static_assert(static_cast<Chat::SCOPE>(Shared::CHAT_SCOPE::MEGAPHONE) == Chat::SCOPE::MEGAPHONE);

bool_t CChatWindow::Start_Companion()
{
	// 실행 파일 옆의 Chat.exe만 선택한다. 작업 디렉터리나 PATH에서 검색하지 않는다.
	wstring strModule(32768, L'\0');
	const DWORD iLength = GetModuleFileNameW(nullptr, strModule.data(), static_cast<DWORD>(strModule.size()));

	if (!iLength || iLength >= strModule.size())
	{
		return false;
	}

	strModule.resize(iLength);

	const auto Path = filesystem::path(strModule).parent_path() / L"Chat.exe";
	SECURITY_ATTRIBUTES Security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
	HANDLE hSection = CreateFileMappingW(INVALID_HANDLE_VALUE, &Security, PAGE_READWRITE, 0, sizeof(Chat::LINK), nullptr);

	if (!hSection)
	{
		return false;
	}

	void* pView = MapViewOfFile(hSection, FILE_MAP_WRITE, 0, 0, sizeof(Chat::LINK));

	if (pView)
	{
		m_pLink = new (pView) Chat::LINK{};
		m_pLink->bytes = sizeof(Chat::LINK);
		m_pLink->owner = m_hOwner;
		m_pLink->ownerPid = GetCurrentProcessId();
		m_pLink->maxChars = m_Settings.iMaxCharacters;
		m_pLink->generation = m_iGeneration;

		// 부모의 다른 파일과 소켓을 물려주지 않는다. 실제 인증 정보는 클라이언트만 가진다.
		SIZE_T iBytes{};

		InitializeProcThreadAttributeList(nullptr, 1, 0, &iBytes);

		auto Buffer = make_unique<BYTE[]>(iBytes);
		STARTUPINFOEXW Startup{};
		Startup.StartupInfo.cb = sizeof(Startup);
		Startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(Buffer.get());

		if (InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &iBytes))
		{
			if (UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
										  &hSection, sizeof(hSection), nullptr, nullptr))
			{
				auto strArgs = L"\"" + Path.wstring() + L"\" " + to_wstring(reinterpret_cast<uintptr_t>(hSection));
				PROCESS_INFORMATION Process{};

				if (CreateProcessW(Path.c_str(), strArgs.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT,
								   nullptr, nullptr, &Startup.StartupInfo, &Process))
				{
					CloseHandle(Process.hThread);
					m_hChatProcess = Process.hProcess;
					m_iChatPid = Process.dwProcessId;
				}
			}

			DeleteProcThreadAttributeList(Startup.lpAttributeList);
		}
	}

	CloseHandle(hSection);

	if (!m_hChatProcess)
	{
		Close_Companion();
		return false;
	}

	return true;
}

bool_t CChatWindow::Has_Companion()
{
	if (!m_hChatProcess)
	{
		return false;
	}

	if (WaitForSingleObject(m_hChatProcess, 0) == WAIT_TIMEOUT)
	{
		return true;
	}

	Close_Companion();
	CUIInputRouter::Get().Focus_Chat(false);
	m_bInField = false;

	return false;
}

void CChatWindow::Request_Edit()
{
	AllowSetForegroundWindow(m_iChatPid);
	++m_iOpenId;
}

void CChatWindow::Update_Companion(bool_t bChanged)
{
	auto& Link = *m_pLink;
	auto& Input = CUIInputRouter::Get();

	const bool_t bEnabled = m_bInField && Input.Can_OpenChat() && CClientSettings::Get().Get_Binding() < 0;

	if (bChanged)
	{
		++m_iGeneration;
		m_bDirty = true;
	}

	Input.Focus_Chat(bEnabled && InterlockedCompareExchange(&Link.focused, 0, 0) != 0);

	const auto& Replication = IGameSession::Get().Get_Replication();

	const auto iNotices = m_bInField ? Replication.Get_NoticeRevision() : 0;
	const bool_t bHistory = m_bDirty || iNotices != m_iPublishedNotices;
	vector<wstring> Notices;

	if (bHistory && m_bInField)
	{
		const auto& History = Replication.Get_NoticeHistory();
		const auto iCount = min(size(Link.notices), History.size());
		Notices.reserve(iCount);

		for (size_t i = History.size() - iCount; i < History.size(); ++i)
		{
			Notices.push_back(CSpriteAsset::To_Wide(History[i]));
		}
	}

	// 렌더링 스레드에서 자식 창을 기다리지 않는다. 다음 프레임에도 같은 요청을 읽을 수 있다.
	if (InterlockedCompareExchange(&Link.lock, 1, 0) != 0)
	{
		return;
	}

	if (m_bDirty || m_iPublishedRevision != m_iRevision || m_strPublishedStatus != m_View.strStatus ||
		m_bPublishedEnabled != bEnabled || iNotices != m_iPublishedNotices)
	{
		if (bHistory)
		{
			Link.noticeCount = static_cast<int>(Notices.size());

			for (int i = 0; i < Link.noticeCount; ++i)
			{
				wcsncpy_s(Link.notices[i], Notices[i].c_str(), _TRUNCATE);
			}

			m_iPublishedNotices = iNotices;
		}

		if (m_bDirty || m_iPublishedRevision != m_iRevision)
		{
			Link.count = static_cast<int>(min(size(Link.lines), m_View.Lines.size()));

			for (int i = 0; i < Link.count; ++i)
			{
				const auto& Line = m_View.Lines[m_View.Lines.size() - Link.count + i];

				wcsncpy_s(Link.lines[i].text, Line.strText.c_str(), _TRUNCATE);
				Link.lines[i].mine = Line.bMine;

				// 목록이 가득 찬 뒤 같은 문장이 와도 탭별 새 대화를 구별한다.
				Link.lines[i].sequence = m_iRevision - (Link.count - 1 - i);
				Link.lines[i].scope = static_cast<Chat::SCOPE>(Line.eScope);
			}
		}

		const auto strName = m_strCharacter.empty() ? wstring{} : CSpriteAsset::To_Wide(m_strCharacter);

		wcsncpy_s(Link.character, strName.c_str(), _TRUNCATE);
		wcsncpy_s(Link.status, m_View.strStatus.c_str(), _TRUNCATE);
		Link.generation = m_iGeneration;
		Link.enabled = bEnabled;
		++Link.revision;
		m_bPublishedEnabled = bEnabled;
		m_iPublishedRevision = m_iRevision;
		m_strPublishedStatus = m_View.strStatus;
		m_bDirty = false;
	}

	Link.openId = m_iOpenId;

	if (m_iPendingReply)
	{
		Link.accepted = m_bAccepted;
		wcsncpy_s(Link.error, m_bAccepted ? L"" : m_strError.c_str(), _TRUNCATE);
		Link.ackId = m_iPendingReply;
		m_iPendingReply = 0;
	}

	const unsigned iSubmit = Link.sendId;
	const unsigned iGeneration = Link.sendGeneration;
	const auto eScope = Link.sendScope;
	const bool_t bPending = iSubmit != Link.ackId;
	wchar_t Draft[256]{};

	if (bPending)
	{
		wmemcpy(Draft, Link.draft, size(Draft) - 1);
	}

	InterlockedExchange(&Link.lock, 0);

	if (bPending)
	{
		m_iPendingReply = iSubmit;
		m_bAccepted = false;

		if (bEnabled && iGeneration == m_iGeneration && Draft[0] && eScope <= Chat::SCOPE::MEGAPHONE)
		{
			m_bAccepted = Send_Text(Draft, static_cast<Shared::CHAT_SCOPE>(eScope));
		}
		else
		{
			m_strError = L"대화할 방과 입력 상태를 다시 확인해 주세요.";
		}
	}
}

void CChatWindow::Close_Companion()
{
	if (m_pLink)
	{
		InterlockedExchange(&m_pLink->closing, 1);
		UnmapViewOfFile(m_pLink);
		m_pLink = nullptr;
	}

	if (m_hChatProcess)
	{
		CloseHandle(m_hChatProcess);
		m_hChatProcess = nullptr;
	}
}

NS_END
