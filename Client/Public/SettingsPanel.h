#pragma once

#include "UIWidgetBuilder.h"
#include "ClientSettings.h"

NS_BEGIN(Client)

// 로비와 필드의 그리기 경로가 같은 위치와 입력을 쓴다. 저장 전의 선택은 이 창만 소유한다.
class CSettingsPanel final
{
public:
	enum class KIND { IMAGE, FILL, TEXT };
	enum class PAGE { COMMON, DISPLAY, KEYS, LIST };
	enum OPTION { CANCEL, SHORTCUTS, RESET, BACKGROUND, EXPAND, SAVE, DISMISS, RESTORE };
	struct PART
	{
		KIND eKind;
		PAGE ePage;
		shared_ptr<UI_WIDGET_STATE> pView;
	};
	struct BUTTON
	{
		UI_RECT Rect;
		UI_COMMAND Command;
		PAGE ePage;
	};

public:
	void Open();
	void Close();
	void Update(optional<UI_COMMAND> Hover);
	bool_t Command(UI_COMMAND Input);
	bool_t Key(int32_t iKey);
	bool_t Is_Active(const BUTTON& Button) const;
	bool_t Is_Open() const;
	const vector<PART>& Get_Parts() const;
	const vector<BUTTON>& Get_Buttons() const;
	void Set_SkillLabel(size_t iSlot, const wstring& strName);

private:
	void Refresh_List();
	void Refresh_Keys();
	void Show_Status(const wstring& strText);

private:
	using VIEW = shared_ptr<UI_WIDGET_STATE>;
	struct CHOICE
	{
		int32_t iPreset;
		VIEW pBackground, pLabel;
		size_t iButton;
		bool_t bAvailable{};
	};
	vector<PART> m_Parts;
	vector<BUTTON> m_Buttons;
	vector<CHOICE> m_Choices;
	vector<VIEW> m_Labels, m_Keys;
	VIEW m_pCurrent, m_pValue, m_pSave, m_pSaveFace, m_pSaveLabel, m_pHighlight, m_pStatus, m_pStatusBar, m_pBackground;
	CUIWidgetBuilder* m_pBuilder{};
	HRESULT m_hrReady{S_OK};
	wstring m_strStatus;
	int32_t m_iPreset{-1}, m_iOriginal{-1};
	bool_t m_bOpen{}, m_bList{}, m_bKeys{};

public:
	// 로비 위젯은 레벨에 등록하고, 필드는 같은 상태를 읽어 매 프레임 캔버스에 제출한다.
	HRESULT Initialize(CUIWidgetBuilder* pBuilder = nullptr);

private:
	VIEW Add(KIND eKind, PAGE ePage, UI_RECT Rect, uint32_t iColor = 0xFFFFFF, const wstring& strText = {});
	VIEW Image(PAGE ePage, UI_RECT Rect, UI_RECT Source);
	void Button(PAGE ePage, UI_RECT Rect, int32_t iIndex, UI_ACTION eAction = UI_ACTION::SETTINGS_OPTION);
	void Ready_Display();
	void Ready_Keys();
};

NS_END
