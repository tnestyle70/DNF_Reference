#pragma once

#include "SettingsPanel.h"

NS_BEGIN(Client)

// 로비·캐릭터 선택에서 설정이 열려 있는 동안 아래 화면의 클릭과 단축키를 소비한다.
class CLoginSettings final
{
public:
	bool_t Update(bool_t allowOpen, optional<UI_COMMAND>& click);
	bool_t Is_Open() const;

private:
	CSettingsPanel m_Panel;

public:
	HRESULT Initialize(CUIWidgetBuilder& Widgets);
};

NS_END
