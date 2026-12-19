#include "UIWindow.h"
#include "CharacterStats.h"
#include "SceneAudio.h"
#include "UIWorldMap.h"
#include "UIParty.h"
#include "UIVenus.h"
#include "UICharacterInfo.h"
#include "UIInventory.h"
#include "UIMenu.h"
#include "UIDuel.h"
#include "UISettings.h"
#include "UIShop.h"
#include "UIAuction.h"
#include "UITrade.h"
#include "UISkillTree.h"
#include "GameInstance.h"
#include "LevelLoading.h"
#include <dinput.h>

NS_BEGIN(Client)

CUIWindow::CUIWindow(CLevelWorld& field) : m_Field(field), m_Data(field.m_Assets->Catalog())
{
}

// 이번에 그릴 내용으로 버튼을 다시 채운다. 다음 입력은 보이는 항목과 같은 명령과 인덱스를 사용한다.
void CUIWindow::Compose()
{
	auto& game = Engine::CGameInstance::Get();

	const auto position = game.Get_MouseCanvasPos();

	m_Mouse = game.Is_MouseInCanvas() ? POINT{LONG(position.x), LONG(position.y)} : POINT{-10000, -10000};
	m_Layer = 10000;
	m_Buttons.clear();

	if (Dim_Field())
	{
		Fill({0, 0, 1280, 720}, 0x030305, .74f);
	}

	Draw_Content();
	auto& router = CUIInputRouter::Get();

	for (const auto& b : m_Buttons)
	{
		const auto& r = b.rect;
		const int command = static_cast<int>(b.action) * 1024 + (b.index + 32);
		router.Register({UI_ACTION::WINDOW_BUTTON, command}, {r.x, r.y, r.w, r.h}, ++m_Layer);
	}

	if (GetTickCount64() < m_NoticeUntil)
	{
		Fill({290, 640, 700, 33}, 0x17202b, .95f);
		Text(m_Notice, {290, 640, 700, 33}, 16, 0xffdf92, Engine::TEXT_ALIGN::CENTER);
	}
}

void CUIWindow::Handle_Input()
{
	auto& game = Engine::CGameInstance::Get();

	auto& router = CUIInputRouter::Get();

	const bool_t drag = Pointer();

	if (auto clicked = router.Pop_Click(); !drag && clicked && clicked->action == UI_ACTION::WINDOW_BUTTON)
	{
		for (const auto& button : m_Buttons)
		{
			if (clicked->index == static_cast<int>(button.action) * 1024 + button.index + 32 &&
				button.rect.Contains(m_Mouse))
			{
				CSceneAudio::Get().On_Command(button.action);
				Command(button.action, button.index);
				return;
			}
		}
	}

	const int wheel = game.Get_MouseMove(Engine::MOUSE_AXIS::WHEEL);

	if (wheel)
	{
		Wheel(wheel);
	}

	if (router.Take_Submit())
	{
		Key(VK_RETURN);
		return;
	}

	for (int key = VK_BACK; key < 256; ++key)
	{
		const auto code = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);

		// 일부 키보드 배열은 이동 키의 확장 접두사를 생략한다. 숫자판과 구분한다.
		const uint8_t scan = key == VK_LEFT ? DIK_LEFT : key == VK_RIGHT ? DIK_RIGHT :
			key == VK_UP ? DIK_UP : key == VK_DOWN ? DIK_DOWN :
			key == VK_PRIOR ? DIK_PRIOR : key == VK_NEXT ? DIK_NEXT :
			key == VK_HOME ? DIK_HOME : key == VK_END ? DIK_END :
			static_cast<uint8_t>((code & 255) | ((code >> 8) == 0xe0 ? 0x80 : 0));

		if (scan && game.Is_KeyDown(scan) && Key(key))
		{
			break;
		}
	}
}

bool_t CUIWindow::Allows_Chat() const
{
	return false;
}

const optional<string>& CUIWindow::Next_Window() const
{
	return m_Next;
}

bool_t CUIWindow::Dim_Field() const
{
	return true;
}

void CUIWindow::Command(WINDOW_ACTION action, int i)
{
	auto& network = IGameSession::Get();

	switch (action)
	{
	case WINDOW_ACTION::CLOSE_PANEL:
		Switch({});
		break;
	case WINDOW_ACTION::CHARACTER_INFO:
		Switch("character");
		break;
	case WINDOW_ACTION::CHANNEL:
		Switch("channel");
		break;
	case WINDOW_ACTION::WORLD_MAP:
		Switch("worldmap");
		break;
	case WINDOW_ACTION::VENUS_PARTY:
		// 마을에서는 N과 같은 지도를 열고, 레이드 대기 지역에서는 같은 방의 파티를 관리한다.
		Switch(State().venus.lobby || State().venus.harborLobby ? "party" : "worldmap");
		break;
	case WINDOW_ACTION::VENUS_PORTAL:
		Switch(State().venus.harborLobby ? "harbor-boarding" : "venus");
		break;
	case WINDOW_ACTION::INVENTORY:
		Switch("inventory");
		break;
	case WINDOW_ACTION::ARMORY:
		Switch("armory");
		break;
	case WINDOW_ACTION::SHOP:
		Switch("shop");
		break;
	case WINDOW_ACTION::AUCTION:
		Switch("auction");
		break;
	case WINDOW_ACTION::TRADE:
		Switch("trade");
		break;
	case WINDOW_ACTION::TREE:
		Switch("tree");
		break;
	case WINDOW_ACTION::SETTINGS:
		Switch("settings");
		break;
	case WINDOW_ACTION::DUEL:
		if (State().phase == "town" && !State().trial)
		{
			Switch("duel");
		}
		break;
	case WINDOW_ACTION::TOWN:
		if (network.Send(Shared::C2S_RETURN_TOWN{}))
		{
			Switch({});
		}
		break;
	case WINDOW_ACTION::TOGGLE:
		CClientSettings::Get().Toggle_BC7();
		break;
	case WINDOW_ACTION::RETURN_SLOTS:
		Switch("return-slots");
		break;
	case WINDOW_ACTION::EXIT_GAME:
		PostMessageW(g_hWnd, WM_CLOSE, 0, 0);
		break;
	case WINDOW_ACTION::EQUIP:
		if (i >= 0 && size_t(i) < m_Field.m_Assets->Items().size())
		{
			Request_Equipment(m_Field.m_Assets->Items()[i].id);
		}
		break;
	case WINDOW_ACTION::ENHANCE:
	case WINDOW_ACTION::BUY:
		if (State().phase == "town" && i >= 0 && size_t(i) < m_Field.m_Assets->Items().size())
		{
			const auto& id = m_Field.m_Assets->Items()[i].id;

			if (action == WINDOW_ACTION::ENHANCE)
			{
				if (!m_Field.m_Purchase.Enhance(id))
				{
					Show_Notice(L"강화 요청을 저장할 수 없습니다.");
				}
			}
			else if (!m_Field.m_Purchase.Buy(id))
			{
				Show_Notice(L"구매 요청을 저장할 수 없습니다.");
			}
		}
		break;
	default:
		break;
	}
}

bool_t CUIWindow::Key(int key)
{
	if (key == VK_ESCAPE)
	{
		Switch({});
		return true;
	}

	return false;
}

bool_t CUIWindow::Pointer()
{
	return false;
}

void CUIWindow::Push_Clip(WINDOW_RECT rect)
{
	m_Clip = rect;
}

void CUIWindow::Pop_Clip()
{
	m_Clip.reset();
}

void CUIWindow::Use_Potion()
{
	if (State().map == "arena" || State().phase != "battle" || !Owned(State().profile, "potion"))
	{
		return;
	}

	GUID guid{};

	if (FAILED(CoCreateGuid(&guid)))
	{
		return;
	}

	Shared::C2S_USE_POTION request;
	static_assert(sizeof(guid) == sizeof(request.requestId.Bytes));
	memcpy(request.requestId.Bytes.data(), &guid, sizeof(guid));
	IGameSession::Get().Send(request);
}

bool_t CUIWindow::Unequip_Weapon()
{
	// 두 창에서 같은 무기를 가리켜도 서버가 교체한 뒤 도착한 이전 요청은 거절할 수 있도록 ID를 함께 보낸다.
	const auto& strWeapon = State().profile.weapon;

	return !strWeapon.empty() && Request_Equipment(Shared::UNEQUIP_WEAPON + strWeapon);
}

bool_t CUIWindow::Request_Equipment(const string& strItem)
{
	if (State().phase != "town" || State().trial)
	{
		Show_Notice(L"장비는 마을에서 교체할 수 있습니다.");
		return false;
	}

	auto& Session = IGameSession::Get();
	const auto& Trade = Session.Get_Replication().Get_Trade();

	if (Trade && Trade->state == Shared::TRADE_STATE::OPEN)
	{
		Show_Notice(L"진행 중인 교환을 먼저 종료하세요.");
		return false;
	}

	if (!Session.Send(Shared::C2S_EQUIP{strItem}))
	{
		Show_Notice(L"장비 변경 요청을 보내지 못했습니다.");
		return false;
	}

	return true;
}

void CUIWindow::Show_Notice(wstring text)
{
	m_Notice = move(text);
	m_NoticeUntil = GetTickCount64() + 2800;
}

wstring CUIWindow::Get_ItemName(const string& id) const
{
	for (const auto& item : m_Field.m_Assets->Items())
	{
		if (item.id == id)
		{
			return item.name;
		}
	}

	return To_Wide(id);
}

// 원본의 등급과 요구 레벨은 대조용 표시다. 서버 구매가·장착 조건·저장 ID에는 적용하지 않는다.
wstring CUIWindow::Get_ItemOrigin(const string& strID) const
{
	for (const auto& Item : m_Data.at("items"))
	{
		if (Item.at("id") != strID || !Item.contains("sourceItem"))
		{
			continue;
		}

		const auto& Source = Item.at("sourceItem");

		if (Source.is_object() && Source.contains("requiredLevel") && Source.at("requiredLevel").is_number_integer() &&
			Source.contains("rarity") && Source.at("rarity").is_string() &&
			Source.contains("subtype") && Source.at("subtype").is_string())
		{
			return L"원본 Lv." + to_wstring(Source.at("requiredLevel").get<int>()) + L" " +
				   To_Wide(Source.at("rarity").get<string>()) + L" " + To_Wide(Source.at("subtype").get<string>());
		}
	}

	return {};
}

wstring CUIWindow::To_Wide(const string& text)
{
	return CSpriteAsset::To_Wide(text);
}

json CUIWindow::Read_Json(const filesystem::path& path)
{
	ifstream input(path, ios::binary);

	return json::parse(input, nullptr, false);
}

const Shared::S2C_STATE& CUIWindow::State() const
{
	return *IGameSession::Get().Get_Replication().Get_State();
}

// 화면에는 서버의 마지막 가방 상태만 사용한다. 버튼을 누르거나 응답이 늦어도 단계를 미리 올리지 않는다.
uint8_t CUIWindow::Enhancement(const Shared::PLAYER_PROFILE& profile, const string& item)
{
	for (const auto& entry : profile.items)
	{
		if (entry.item == item)
		{
			return entry.enhancement;
		}
	}

	return 0;
}

uint64_t CUIWindow::Owned(const Shared::PLAYER_PROFILE& profile, const string& id)
{
	for (const auto& entry : profile.items)
	{
		if (entry.item == id)
		{
			return entry.quantity;
		}
	}

	return 0;
}

CPurchase& CUIWindow::Orders()
{
	return m_Field.m_Purchase;
}

bool_t CUIWindow::Pending_Buy() const
{
	return m_Field.m_Purchase.Pending();
}

bool_t CUIWindow::Uses_BC7() const
{
	return m_Field.Use_BC7();
}

void CUIWindow::Switch(string key)
{
	m_Next = move(key);
}

unique_ptr<CUIWindow> CUIWindow::Create(CLevelWorld& field, const string& key)
{
	if (key == "worldmap" || key == "channel" || key == "paradox-channel" || key == "harbor-boarding")
	{
		return make_unique<CUIWorldMap>(field, key);
	}

	if (key == "party")
	{
		return make_unique<CUIParty>(field);
	}

	if (key == "venus")
	{
		return make_unique<CUIVenus>(field);
	}

	if (key == "character")
	{
		return make_unique<CUICharacterInfo>(field);
	}

	if (key == "duel" || key == "duel-queue" || key == "duel-forfeit")
	{
		return make_unique<CUIDuel>(field);
	}

	if (key == "inventory" || key == "avatar")
	{
		auto window = make_unique<CUIInventory>(field);
		window->avatar = key == "avatar";
		return window;
	}

	if (key == "shop" || key == "shop-magic" || key == "shop-optics" || key == "shop-machine" || key == "shop-arms" ||
		key == "armory")
	{
		auto window = make_unique<CUIShop>(field);
		window->tab = key == "armory" ? -1 : key == "shop" ? 3 : key == "shop-arms" ? 2 : key == "shop-machine" ? 1 : 0;
		return window;
	}

	if (key == "auction")
	{
		return make_unique<CUIAuction>(field);
	}

	if (key == "trade")
	{
		return make_unique<CUITrade>(field);
	}

	if (key == "tree")
	{
		const auto* state = IGameSession::Get().Get_Replication().Get_State();

		if (!state || state->skills.empty())
		{
			return {};
		}

		auto window = make_unique<CUISkillTree>(field);
		window->node = state->profile.tree == "focus" ? 1 : state->profile.tree == "surge" ? 2 : 0;
		return window;
	}

	if (key == "menu")
	{
		return make_unique<CUIMenu>(field);
	}

	if (key == "settings")
	{
		return make_unique<CUISettings>(field);
	}

	return {};
}

bool_t WINDOW_RECT::Contains(POINT p) const
{
	return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h;
}

NS_END
