#pragma once

#include "UIWidgetBuilder.h"
#include "LoginSettings.h"
#include "AdvancementMovie.h"
#include "CharacterSelection.h"
#include "SlotViewport.h"
#include "PacketMessages.h"

NS_BEGIN(Client)

// 슬롯 목록이 바뀔 때 카드를 만들고 프레임마다 스크롤 위치와 선택 표시를 갱신한다.
class CCharacterSelectScreen final
{
	friend struct CHeadlessClientFixture;

public:
	void Update(f32_t elapsed);
	void Show_Authenticated(const Shared::S2C_STATE& state);

private:
	enum class PAGE
	{
		SLOTS,
		CLASSES,
		ADVANCEMENT,
		PREVIEW,
		TRIAL,
		TOWN
	};

	void Change_Page(PAGE page);
	void Layout_Slots(f32_t elapsed);
	void Begin_Advancement();
	void Update_Advancement(f32_t fElapsed);
	void Update_Preview();
	void Set_PreviewZoom(bool_t bZoom);

	// 페이지에서 받은 명령을 이름 제출, 체험 접속, 뒤로 가기로 분기한다.
	void Apply_Command(UI_COMMAND command);
	void Submit_Name();
	void Connect(bool_t trial, bool_t create);
	void Back();

	// runtime.json의 classes 배열 순서가 서버의 직업 번호다. 그림 키는 UTF-8로,
	// 화면에 반복 표시할 직업명과 전직명은 로딩 때 변환해 이 화면이 닫힐 때까지 보관한다.
	struct CLASS_DESC
	{
		string strId{};
		wstring strName{};
		wstring strAdvancement{};
	};

	using STATE = shared_ptr<UI_WIDGET_STATE>;
	struct ITEM
	{
		PAGE page{};
		STATE view;
		UI_COMMAND command{};
		int layer{}, job{-1}, tier{-1};
	};
	// 원본 좌표와 가림 영역을 따로 보존해 매 프레임 같은 기준점에서 옮긴다.
	struct SLIDE_PART
	{
		STATE pView;
		PAGE ePage{};
		bool_t bPortrait{};
		f32_t fX{}, fAlpha{};
		optional<Engine::TEXT_CLIP> Clip;
	};
	struct CARD_PART
	{
		STATE view;
		UI_RECT local;
		enum class SHOW
		{
			ALWAYS,
			HOVER,
			SELECTED,
			NORMAL_PORTAL,
			BRIGHT_PORTAL,
			PLUS
		} show{};
		bool_t bText{};
	};
	struct CARD
	{
		int index{};
		bool_t focus{};
		vector<CARD_PART> parts;
	};

private:
	CUIWidgetBuilder m_Builder;
	CLoginSettings m_Settings;
	CAdvancementMovie m_Movie;
	STATE m_Preview;
	STATE m_ZoomMovie, m_PreviewNotice, m_ZoomFrame, m_ZoomBacking, m_ZoomIcon;
	bool_t m_bPreviewZoom{};
	// 다섯 전직을 둘러볼 때 서버에 보내는 직업 번호는 플레이 가능한 탭에서만 바뀐다.
	int32_t m_iPreviewJob{};
	array<STATE, 5> m_AdvanceHover{};
	// 두 직업의 선택 윤곽은 타일과 같은 좌표를 쓰고 전직 두 개는 귀검사 타일을 공유한다.
	array<STATE, 2> m_ClassHover{};
	CSlotViewport m_Viewport;
	ComPtr<ID3D11Device> m_Device;
	ComPtr<ID3D11DeviceContext> m_Context;
	// 페이지별 위젯은 m_Items에서 순회하고 슬롯 카드는 부품별 상대 좌표를 유지한다.
	vector<ITEM> m_Items;
	vector<SLIDE_PART> m_Slide;
	f32_t m_fSlideSeconds{};
	vector<CARD> m_Cards;
	vector<STATE> m_PageTabs;
	STATE m_Forest, m_Members, m_TrialName, m_Notice, m_Shelf, m_Tips, m_Wheel;
	vector<Shared::PLAYER_PROFILE> m_Profiles;
	array<CLASS_DESC, 3> m_Classes{};
	PAGE m_Page{PAGE::SLOTS};
	HRESULT m_BuildResult{S_OK};
	int m_Tier{2};
	uint64_t m_RefreshAfter{};
	bool_t m_Refreshing{}, m_Requested{}, m_Waiting{}, m_Replacing{};

	// 직업 표를 읽고 각 페이지의 그림과 카드 부품을 만든다.
public:
	HRESULT Initialize(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context);

private:
	HRESULT Load_Classes();
	HRESULT Ready_Art();
	STATE Sprite(PAGE page, const string& key, UI_RECT rect, int layer, int job = -1, int tier = -1);
	STATE Text(PAGE page, const wstring& value, UI_RECT rect, int layer, int job = -1, int tier = -1,
			   const wchar_t* pFont = L"Font_Default");
	void Button(PAGE page, const wstring& value, UI_RECT rect, UI_COMMAND cmd, int job = -1);

	HRESULT Ready_Pages();
	void Ready_Classes();
	void Ready_Advancement();
	HRESULT Ready_Slots(const Shared::S2C_SLOT_LIST& slots);
	HRESULT Ready_Card(CARD& card, const Shared::PLAYER_PROFILE& profile);
};

NS_END
