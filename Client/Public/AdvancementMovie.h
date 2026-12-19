#pragma once

#include "UIWidgetState.h"

NS_BEGIN(Client)

// 전직 화면 한 곳이 로컬 영상과 원본 링크를 소유한다. 파일이 없을 때에는 사용자가 버튼을 눌러 원본을 연다.
class CAdvancementMovie final
{
public:
	enum class CLIP
	{
		BLACK_SHEEP,
		SIREN,
		NEO_BREAKER,
		CREATION,
		WEAPON_MASTER,
		GHOSTBLADE,
		SOUL_BRINGER,
		BERSERKER,
		ASURA
	};

	~CAdvancementMovie();

	// 재생 중에만 영상 프레임을 위젯의 SRV로 전달한다.
	void Update(UI_WIDGET_STATE& surface);

	void Show(CLIP clip);

	void Hide();
	bool_t Has_LocalSource() const;
	bool_t Is_Finished() const;
	bool_t Open_Original(HWND parent) const;
	static const wchar_t* Get_Filename(CLIP clip);

private:
	CLIP m_Clip{CLIP::BLACK_SHEEP};
	// 로컬 영상이 열리지 않으면 핸들은 0이고 원본 링크를 열 수 있다.
	uint64_t m_Handle{};
	bool_t m_Visible{};
};

NS_END
