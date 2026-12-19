#include "LoginSettings.h"
#include "GameInstance.h"

NS_BEGIN(Client)

bool_t CLoginSettings::Update(bool_t allowOpen, optional<UI_COMMAND>& click)
{
	auto& Game = CGameInstance::Get();

	auto& UI = CUIInputRouter::Get();

	if (!Is_Open())
	{
		if (!allowOpen || (!Game.Is_KeyDown(0x01) && (!click || click->action != UI_ACTION::OPEN_SETTINGS)))
		{
			return false;
		}

		m_Panel.Open();
	}
	else if (click)
	{
		m_Panel.Command(*click);
	}
	else if (CClientSettings::Get().Get_Binding() >= 0)
	{
		for (int32_t iKey = VK_BACK; iKey < 256; ++iKey)
		{
			const auto iCode = MapVirtualKeyW(iKey, MAPVK_VK_TO_VSC_EX);
			const auto iScan = static_cast<uint8_t>((iCode & 255) | ((iCode >> 8) == 0xe0 ? 0x80 : 0));

			if (iScan && Game.Is_KeyDown(iScan))
			{
				m_Panel.Key(iKey);
				break;
			}
		}
	}
	else if (Game.Is_KeyDown(0x01))
	{
		m_Panel.Key(VK_ESCAPE);
	}

	click.reset();

	if (Is_Open())
	{
		UI.Register({UI_ACTION::SETTINGS_OPTION, CSettingsPanel::DISMISS}, {0, 0, 1280, 720}, 500);
		optional<UI_COMMAND> Hover;

		for (const auto& Button : m_Panel.Get_Buttons())
		{
			if (m_Panel.Is_Active(Button))
			{
				UI.Register(Button.Command, Button.Rect, 501);

				if (UI.Is_Hovered(Button.Command))
				{
					Hover = Button.Command;
				}
			}
		}

		m_Panel.Update(Hover);
	}

	return true;
}

bool_t CLoginSettings::Is_Open() const
{
	return m_Panel.Is_Open();
}

HRESULT CLoginSettings::Initialize(CUIWidgetBuilder& Widgets)
{
	return m_Panel.Initialize(&Widgets);
}

NS_END
