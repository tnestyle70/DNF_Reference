#include "ChatPanel.h"
#include "RoomMessages.h"
#include "UIFont.h"

#include "GdiPlus_Defines.h"

NS_BEGIN(Client)

using namespace Gdiplus;

// 일부 실수와 64비트 정수는 int로 바꾸면 범위 안의 다른 값이 된다. 변환 전에 원래 형식과 범위를 검사한다.
static bool_t Read_ChatNumber(const json& Value, int iMin, int iMax, int& iResult)
{
	if (!Value.is_number_integer() || Value < iMin || Value > iMax)
	{
		return false;
	}

	iResult = Value.get<int>();

	return true;
}

bool_t CHAT_SETTINGS::Load()
{
	// 판단 1. 파일을 일부만 읽은 상태로 창을 만들면 그림과 실제 입력 위치가 어긋난다.
	// 도구에서 저장한 값을 모두 확인한 뒤 한 번에 교체한다.
	try
	{
		ifstream File("Data/runtime.json", ios::binary);
		const auto Document = json::parse(File);
		const auto& Chat = Document.at("chat");
		CHAT_SETTINGS Candidate;
		constexpr int iMaxText = static_cast<int>(Shared::MAX_CHAT_TEXT_BYTES / 4);

		if (!Read_ChatNumber(Chat.at("maxCharacters"), 1, iMaxText, Candidate.iMaxCharacters) ||
			!Read_ChatNumber(Chat.at("width"), 280, 500, Candidate.iWidth) ||
			!Read_ChatNumber(Chat.at("fontSize"), 14, 22, Candidate.iFontSize) ||
			!Read_ChatNumber(Chat.at("historyLimit"), 10, 200, Candidate.iHistoryLimit))
		{
			return false;
		}

		Candidate.bShowOnLogin = Chat.at("showOnLogin").get<bool_t>();

		const auto& Theme = Chat.at("theme");

		if (Theme != "temple" && Theme != "forest")
		{
			return false;
		}

		Candidate.bForest = Theme == "forest";
		*this = Candidate;
		return true;
	}
	catch (const json::exception&)
	{
		return false;
	}
}

void CHAT_LAYOUT::Arrange(int iWidth, int iHeight, int iFontSize)
{
	All = {10, 10, 94, 34};
	Mine = {96, 10, 180, 34};
	Close = {iWidth - 38, 6, iWidth - 6, 36};

	const int iBottom = iHeight - 12;
	const int iTop = iBottom - max(28, iFontSize + 10);
	Input = {16, iTop, iWidth - 16, iBottom};
	Edit = {Input.left + 41, iTop + 4, Input.right - 6, iBottom - 3};
	Latest = {2, iTop - 53, iWidth - 2, iTop - 32};
}

CChatPanel::CChatPanel() = default;

CChatPanel::~CChatPanel()
{
	// GDI+가 살아 있는 동안 그리기 자원을 먼저 반납한다.
	m_pBuffer.reset();

	for (auto& pImage : m_Images)
	{
		pImage.reset();
	}

	m_pFamily.reset();
	m_pFonts.reset();

	if (m_iToken)
	{
		GdiplusShutdown(m_iToken);
	}
}

void CChatPanel::Render(HDC hDC, int iWidth, int iHeight, const CHAT_VIEW& View)
{
	Compose(iWidth, iHeight, View);
	Graphics Target(hDC);
	Target.DrawImage(m_pBuffer.get(), 0, 0, iWidth, iHeight);
}

bool_t CChatPanel::Save_Preview(const wchar_t* pPath, int iWidth, int iHeight, const CHAT_VIEW& View)
{
	// 창을 띄우지 않는 검사도 실사용 Compose를 호출한다. PNG 인코더는 Windows GDI+ 기본 제공이다.
	const CLSID PNG{0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};

	Compose(iWidth, iHeight, View);

	return m_pBuffer->Save(pPath, &PNG) == Ok;
}

void CChatPanel::Draw_Image(Graphics& Canvas, IMAGE eImage, const RECT& Area) const
{
	const auto& pImage = m_Images[static_cast<size_t>(eImage)];
	const Rect Target(Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top);
	Canvas.DrawImage(pImage.get(), Target, 0, 0, pImage->GetWidth(), pImage->GetHeight(), UnitPixel);
}

void CChatPanel::Draw_History(Graphics& Canvas, const RECT& Area, const CHAT_VIEW& View) const
{
	const Font Text(m_pFamily.get(), f32_t(m_iFontSize), FontStyleRegular, UnitPixel);
	const SolidBrush Other(Color(255, 238, 245, 251)), Mine(Color(255, 255, 218, 128));
	const SolidBrush Shadow(Color(230, 0, 0, 0));
	const f32_t fWidth = f32_t(Area.right - Area.left);
	f32_t fBottom = f32_t(Area.bottom);
	int iSkip = View.iScroll;
	Canvas.SetClip(Rect(Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top));

	// 판단 1. 최신 문장을 입력창 가까이에 둔다. 같은 글자 수라도 한글과 영문의 폭이 달라서
	// 실제 그리기와 같은 글꼴·가로 폭으로 줄바꿈한 높이를 구한 뒤 위로 올라간다.
	for (auto it = View.Lines.rbegin(); it != View.Lines.rend() && fBottom > Area.top; ++it)
	{
		if (View.bOnlyMine && !it->bMine)
		{
			continue;
		}

		if (iSkip > 0)
		{
			--iSkip;
			continue;
		}

		const wchar_t* pLine = it->strText.c_str();
		RectF Bounds;
		Canvas.MeasureString(pLine, -1, &Text, RectF(0.f, 0.f, fWidth, 2048.f), nullptr, &Bounds);

		const f32_t fHeight = ceil(Bounds.Height) + 1.f;
		fBottom -= fHeight;

		const RectF Box(f32_t(Area.left), fBottom, fWidth, fHeight);
		Canvas.DrawString(pLine, -1, &Text, RectF(Box.X + 1, Box.Y + 1, Box.Width, fHeight), nullptr, &Shadow);
		Canvas.DrawString(pLine, -1, &Text, Box, nullptr, it->bMine ? &Mine : &Other);
		fBottom -= 4.f;
	}

	Canvas.ResetClip();
}

void CChatPanel::Compose(int iWidth, int iHeight, const CHAT_VIEW& View)
{
	if (!m_pBuffer || int(m_pBuffer->GetWidth()) != iWidth || int(m_pBuffer->GetHeight()) != iHeight)
	{
		m_pBuffer = make_unique<Bitmap>(iWidth, iHeight, PixelFormat32bppPARGB);
	}

	Graphics Canvas(m_pBuffer.get());
	Canvas.Clear(Color(255, 8, 14, 23));
	Canvas.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
	Canvas.SetInterpolationMode(InterpolationModeNearestNeighbor);
	Canvas.SetPixelOffsetMode(PixelOffsetModeHalf);

	const RECT Full{0, 0, iWidth, iHeight};

	Draw_Image(Canvas, IMAGE::BACKGROUND, Full);
	Draw_Image(Canvas, IMAGE::SHADE, Full);
	Draw_Image(Canvas, IMAGE::TOP, {0, 0, iWidth, 2});
	Draw_Image(Canvas, IMAGE::BOTTOM, {0, iHeight - 2, iWidth, iHeight});

	CHAT_LAYOUT Layout;
	Layout.Arrange(iWidth, iHeight, m_iFontSize);
	Draw_Image(Canvas, View.bOnlyMine ? IMAGE::TAB : IMAGE::SELECTED, Layout.All);
	Draw_Image(Canvas, View.bOnlyMine ? IMAGE::SELECTED : IMAGE::TAB, Layout.Mine);

	const Font Label(m_pFamily.get(), 14.f, FontStyleRegular, UnitPixel);
	const SolidBrush Dark(Color(255, 6, 24, 34)), White(Color(255, 228, 239, 250));
	Canvas.DrawString(L"전체 대화", -1, &Label, PointF(20, 12), &Dark);
	Canvas.DrawString(L"내 발언", -1, &Label, PointF(113, 12), &Dark);
	Canvas.DrawString(L"×", -1, &Label, PointF(f32_t(iWidth - 29), 11), &White);

	const int iTextBottom = int(View.iScroll ? Layout.Latest.top - 4 : Layout.Input.top - 31);

	Draw_History(Canvas, {12, 44, iWidth - 12, iTextBottom}, View);

	const Font Hint(m_pFamily.get(), 13.f, FontStyleRegular, UnitPixel);
	const SolidBrush Shadow(Color(238, 0, 0, 0));
	StringFormat Center;
	Center.SetAlignment(StringAlignmentCenter);
	Center.SetLineAlignment(StringAlignmentCenter);
	Center.SetFormatFlags(StringFormatFlagsNoWrap);
	const auto Caption = [&](const wchar_t* pText, const Font& Face, f32_t x, f32_t y)
	{
		Canvas.DrawString(pText, -1, &Face, PointF(x + 1.f, y + 1.f), &Center, &Shadow);
		Canvas.DrawString(pText, -1, &Face, PointF(x, y), &Center, &White);
	};

	if (View.iScroll)
	{
		// 원본의 반투명 배경과 아래쪽 화살표를 겹치지 않게 붙여야 경계에서 알파가 진해지지 않는다.
		const auto& Area = Layout.Latest;
		auto* pLatest = m_Images[static_cast<size_t>(IMAGE::LATEST)].get();
		const int h = Area.bottom - Area.top;
		const int x = iWidth / 2 + 38;
		Canvas.DrawImage(pLatest, Rect(Area.left, Area.top, x - Area.left, h), 0, 0, 124, 18, UnitPixel);
		Canvas.DrawImage(pLatest, Rect(x, Area.top, 16, h), 195, 0, 16, 18, UnitPixel);
		Canvas.DrawImage(pLatest, Rect(x + 16, Area.top, Area.right - x - 16, h), 211, 0, 120, 18, UnitPixel);
		Caption(L"새로운 메시지", Hint, iWidth * .5f - 9.f, Area.top + h * .5f);
	}

	StringFormat Format;
	Format.SetFormatFlags(StringFormatFlagsNoWrap);
	Format.SetTrimming(StringTrimmingEllipsisCharacter);

	const RectF Status(14.f, f32_t(Layout.Input.top - 25), f32_t(iWidth - 28), 23.f);
	Canvas.DrawString(View.strStatus.c_str(), -1, &Hint, Status, &Format, &White);
	Draw_Image(Canvas, View.bEditing ? IMAGE::FOCUS : IMAGE::INPUT, Layout.Input);

	const LONG y = (Layout.Input.top + Layout.Input.bottom) / 2;

	// 일반 채널 꼬리표는 왼쪽 모서리와 오른쪽 화살촉을 원래 위치에 두고 가운데만 늘린다.
	auto* pGeneral = m_Images[static_cast<size_t>(IMAGE::GENERAL)].get();
	Canvas.DrawImage(pGeneral, Rect(19, y - 8, 2, 16), 0, 0, 2, 16, UnitPixel);
	Canvas.DrawImage(pGeneral, Rect(21, y - 8, 22, 16), 25, 0, 2, 16, UnitPixel);
	Canvas.DrawImage(pGeneral, Rect(43, y - 8, 11, 16), 24, 0, 11, 16, UnitPixel);
	const Font Channel(m_pFamily.get(), 12.f, FontStyleRegular, UnitPixel);
	Caption(L"일반", Channel, 33.f, f32_t(y));

	if (!View.bEditing)
	{
		Canvas.DrawString(L"Enter 키로 대화하기", -1, &Hint, PointF(59.f, f32_t(y - 9)), &White);
	}
}

HRESULT CChatPanel::Initialize(const CHAT_SETTINGS& Settings)
{
	GdiplusStartupInput Startup;

	if (GdiplusStartup(&m_iToken, &Startup, nullptr) != Ok)
	{
		return E_FAIL;
	}

	// TTC 안의 네 글꼴은 GDI+에서 원본 순서대로 열거되지 않는다. EDIT와 같은 바탕체를 이름으로 찾는다.
	m_pFonts = make_unique<PrivateFontCollection>();
	error_code Error;
	const auto Path = filesystem::absolute(DnfUI::DefaultPath, Error);

	if (Error || m_pFonts->AddFontFile(Path.c_str()) != Ok)
	{
		return E_FAIL;
	}

	m_pFamily = make_unique<FontFamily>(DnfUI::DefaultFamily, m_pFonts.get());

	if (m_pFamily->GetLastStatus() != Ok || !m_pFamily->IsStyleAvailable(FontStyleRegular))
	{
		return E_FAIL;
	}

	m_iFontSize = Settings.iFontSize;

	if (!Load_Image(IMAGE::BACKGROUND, Settings.bForest ? L"forest" : L"temple") ||
		!Load_Image(IMAGE::SHADE, L"shade") || !Load_Image(IMAGE::TOP, L"frame-top") ||
		!Load_Image(IMAGE::BOTTOM, L"frame-bottom") || !Load_Image(IMAGE::TAB, L"tab") ||
		!Load_Image(IMAGE::SELECTED, L"tab-on") || !Load_Image(IMAGE::INPUT, L"input") ||
		!Load_Image(IMAGE::FOCUS, L"input-focus") || !Load_Image(IMAGE::GENERAL, L"general") ||
		!Load_Image(IMAGE::LATEST, L"new-message"))
	{
		return E_FAIL;
	}

	return S_OK;
}

bool_t CChatPanel::Load_Image(IMAGE eImage, const wchar_t* pName)
{
	const wstring Path = wstring(L"Resource/UI/Chat/") + pName + L".png";
	auto pImage = make_unique<Bitmap>(Path.c_str());

	if (pImage->GetLastStatus() != Ok)
	{
		OutputDebugStringW(Path.c_str());
		return false;
	}

	m_Images[static_cast<size_t>(eImage)] = move(pImage);

	return true;
}

NS_END
