#pragma once

#include "Client_Defines.h"
#include "ChatCommand.h"

NS_BEGIN(Gdiplus)
class Bitmap;
class FontFamily;
class Graphics;
class PrivateFontCollection;
NS_END

NS_BEGIN(Client)

// 게임 문서에서 한 번 읽는다. cooldownTicks는 서버가 틱으로 판정하므로 이곳에 복제하지 않는다.
struct CHAT_SETTINGS final
{
	int iMaxCharacters{80};
	int iWidth{332};
	int iFontSize{16};
	int iHistoryLimit{100};
	bool_t bShowOnLogin{true};
	bool_t bForest{};

	bool_t Load();
};

// 서버가 확정한 한 건이다. 본문이 여러 줄로 접혀도 휠은 메시지 단위로 이동한다.
struct CHAT_LINE final
{
	wstring strText;
	bool_t bMine{};
	Shared::CHAT_SCOPE eScope{};
};

// 프레임 갱신과 WM_PAINT 사이에 빌려 둔 패킷이 사라질 수 있어 표시용 문자열을 따로 보관한다.
struct CHAT_VIEW final
{
	vector<CHAT_LINE> Lines;
	wstring strStatus;
	int iScroll{};
	bool_t bOnlyMine{};
	bool_t bEditing{};
};

// 마우스로 누르는 영역, 그림을 그리는 영역, 한글 입력창의 위치는 같은 픽셀 좌표를 쓴다.
struct CHAT_LAYOUT final
{
	RECT All{}, Mine{}, Close{}, Latest{}, Input{}, Edit{};
	void Arrange(int iWidth, int iHeight, int iFontSize);
};

// 채팅은 게임 백 버퍼 바깥에 있다. 창을 다시 그릴 때만 메모리 비트맵을 완성해서 한 번에 복사한다.
class CChatPanel final
{
public:
	CChatPanel();
	~CChatPanel();
	CChatPanel(const CChatPanel&) = delete;
	CChatPanel& operator=(const CChatPanel&) = delete;

public:
	void Render(HDC hDC, int iWidth, int iHeight, const CHAT_VIEW& View);
	bool_t Save_Preview(const wchar_t* pPath, int iWidth, int iHeight, const CHAT_VIEW& View);

private:
	enum class IMAGE
	{
		BACKGROUND,
		SHADE,
		TOP,
		BOTTOM,
		TAB,
		SELECTED,
		INPUT,
		FOCUS,
		GENERAL,
		LATEST,
		END
	};

	void Draw_Image(Gdiplus::Graphics& Canvas, IMAGE eImage, const RECT& Area) const;
	void Draw_History(Gdiplus::Graphics& Canvas, const RECT& Area, const CHAT_VIEW& View) const;
	void Compose(int iWidth, int iHeight, const CHAT_VIEW& View);

private:
	ULONG_PTR m_iToken{};
	int m_iFontSize{};
	unique_ptr<Gdiplus::PrivateFontCollection> m_pFonts;
	unique_ptr<Gdiplus::FontFamily> m_pFamily;
	// 고정 그림은 IMAGE 번호로 찾고 채팅 내용은 창 크기에 맞춘 버퍼 한 장에 합성한다.
	array<unique_ptr<Gdiplus::Bitmap>, static_cast<size_t>(IMAGE::END)> m_Images;
	unique_ptr<Gdiplus::Bitmap> m_pBuffer;

public:
	HRESULT Initialize(const CHAT_SETTINGS& Settings);

private:
	bool_t Load_Image(IMAGE eImage, const wchar_t* pName);
};

NS_END
