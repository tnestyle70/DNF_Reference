#include "AdvancementMovie.h"
#include "GameInstance.h"
#include <shellapi.h>
#include <shlwapi.h>

NS_BEGIN(Client)

CAdvancementMovie::~CAdvancementMovie()
{
	Hide();
}

void CAdvancementMovie::Update(UI_WIDGET_STATE& surface)
{
	surface.movieView.Reset();

	if (!m_Handle)
	{
		return;
	}

	auto& game = Engine::CGameInstance::Get();

	if (FAILED(game.Update_Movie(m_Handle)))
	{
		game.Close_Movie(m_Handle);
		m_Handle = 0;
		return;
	}

	surface.movieView = game.Get_MovieView(m_Handle);
}

void CAdvancementMovie::Show(CLIP clip)
{
	if (m_Visible && clip == m_Clip)
	{
		return;
	}

	Hide();
	m_Visible = true;
	m_Clip = clip;
	error_code ec;
	const auto local = filesystem::absolute(filesystem::path(L"Resource/Video/Advancement") / Get_Filename(clip), ec);

	if (ec || !filesystem::is_regular_file(local, ec) || ec)
	{
		return;
	}

	wchar_t url[32768]{};
	DWORD iUrlLength = static_cast<DWORD>(size(url));

	if (FAILED(UrlCreateFromPathW(local.c_str(), url, &iUrlLength, 0)))
	{
		return;
	}

	const bool_t preview = clip != CLIP::CREATION;
	Engine::CGameInstance::Get().Open_Movie(url, preview, preview, m_Handle);
}

void CAdvancementMovie::Hide()
{
	if (m_Handle)
	{
		Engine::CGameInstance::Get().Close_Movie(m_Handle);
	}

	m_Handle = 0;
	m_Visible = false;
}

bool_t CAdvancementMovie::Has_LocalSource() const
{
	return m_Handle != 0;
}

bool_t CAdvancementMovie::Is_Finished() const
{
	return m_Handle && Engine::CGameInstance::Get().Is_MovieFinished(m_Handle);
}

bool_t CAdvancementMovie::Open_Original(HWND parent) const
{
	// 사용자가 원본 보기 단추를 누른 경우에만 전직별 원본 영상의 HTTPS 주소를 브라우저에 전달한다.
	if (!m_Visible || m_Handle)
	{
		return false;
	}

	const wchar_t* url = nullptr;

	switch (m_Clip)
	{
	case CLIP::BLACK_SHEEP:
		url = L"https://www.youtube.com/watch?v=Ya_WSzjMMyI";
		break;
	case CLIP::SIREN:
		url = L"https://www.youtube.com/watch?v=m9Lap-iSZYU";
		break;
	case CLIP::NEO_BREAKER:
		url = L"https://www.youtube.com/watch?v=DsRGWD3nEms";
		break;
	case CLIP::CREATION:
		url = L"https://www.youtube.com/watch?v=5OOlrzzOIf4";
		break;
	default:
		// 귀검사의 전직 영상은 저장된 체험 녹화만 사용한다.
		return false;
	}

	return reinterpret_cast<INT_PTR>(ShellExecuteW(parent, L"open", url, nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

const wchar_t* CAdvancementMovie::Get_Filename(CLIP clip)
{
	switch (clip)
	{
	case CLIP::BLACK_SHEEP:
		return L"BlackSheep.mp4";
	case CLIP::SIREN:
		return L"Siren.mp4";
	case CLIP::NEO_BREAKER:
		return L"NeoBreaker.mp4";
	case CLIP::CREATION:
		return L"Creation.mp4";
	case CLIP::WEAPON_MASTER:
		return L"WeaponMaster.mp4";
	case CLIP::GHOSTBLADE:
		return L"Ghostblade.mp4";
	case CLIP::SOUL_BRINGER:
		return L"SoulBringer.mp4";
	case CLIP::BERSERKER:
		return L"Berserker.mp4";
	case CLIP::ASURA:
		return L"Asura.mp4";
	}

	return L"";
}

NS_END
