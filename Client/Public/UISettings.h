#pragma once

#include "UIWindow.h"
#include "SettingsPanel.h"

NS_BEGIN(Client)

// 게임 중에는 현재 필드의 캔버스에 설정 창을 그린다. 창을 닫으면 저장하지 않은 선택을 버린다.
class CUISettings final : public CUIWindow
{
public:
	explicit CUISettings(CLevelWorld& Field);
	~CUISettings() override;

private:
	void Draw_Content() override;
	void Draw_FieldControls();
	bool_t Key(int key) override;
	void Command(WINDOW_ACTION action, int index) override;
	static bool_t Toggle_FieldOption(int32_t iKey);

private:
	CSettingsPanel m_Panel;
};

NS_END
