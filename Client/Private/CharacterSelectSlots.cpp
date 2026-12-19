#include "CharacterSelectScreen.h"
#include "ImperialKnight.h"
#include "SpriteAsset.h"
#include "GameInstance.h"

NS_BEGIN(Client)

static UI_RECT Canvas(UI_RECT r)
{
	constexpr f32_t scale = 2.f / 3.f;

	return {r.x * scale, r.y * scale, r.w * scale, r.h * scale};
}
static wstring Name(const string& utf8)
{
	if (utf8.empty())
	{
		return {};
	}

	const int n =
		MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
	wstring text(static_cast<size_t>(n), wchar_t{});

	if (n > 0)
	{
		MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), text.data(), n);
	}

	return text;
}

void CCharacterSelectScreen::Layout_Slots(f32_t elapsed)
{
	using SHOW = CARD_PART::SHOW;

	if (m_Profiles.empty())
	{
		return;
	}

	auto& ui = CUIInputRouter::Get();

	const auto count = static_cast<int>(m_Profiles.size());

	m_Viewport.On_Wheel(Engine::CGameInstance::Get().Get_MouseMove(Engine::MOUSE_AXIS::WHEEL), count);
	m_Viewport.Update(elapsed);

	const auto shelf = m_Viewport.Get_Clip();

	m_Shelf->rect = Canvas(shelf);
	m_Shelf->visible = shelf.h > 0;
	m_Forest->rect = Canvas({0, m_Viewport.Get_ForestOffset(), 1920, 1080});

	const int rows = CSlotViewport::Row_Count(count);

	m_Tips->visible = m_Wheel->visible = m_Viewport.Get_Position() < .55f;
	m_Tips->rect = Canvas({620, shelf.y - 105.f, 680, 35});
	m_Wheel->rect = Canvas({938, shelf.y - 74.f, 44, 39});

	const f32_t tabY = shelf.y - 56.f - 105.f * max(1.f - m_Viewport.Get_Position(), 0.f);
	const int page = clamp(static_cast<int>(ceil(m_Viewport.Get_Position())) - 1, 0, rows - 1);

	for (int row = 0; row < rows; ++row)
	{
		auto b = Canvas({960.f - rows * 20.f + row * 40.f, tabY, 38, 38});

		for (int n = 0; n < 3; ++n)
		{
			auto& v = m_PageTabs[3 * row + n];
			v->rect = b;
			v->visible = n == 2 || (n == 1) == (row == page);
		}

		ui.Register({UI_ACTION::NEXT_PAGE, row}, b, 8);
	}

	const int selected = CCharacterSelection::Get().slot;

	for (auto& card : m_Cards)
	{
		const bool_t current = m_Profiles[card.index].slotIndex == selected;
		const UI_RECT frame = card.focus ? m_Viewport.Get_FocusCard() : m_Viewport.Get_Card(card.index);
		const UI_RECT clip = card.focus ? UI_RECT{0, 0, 1920, shelf.y} : shelf;
		const auto hit = CSlotViewport::Intersect(frame, clip);
		const bool_t shown = hit.w > 0 && hit.h > 0 && (!card.focus || current);
		const UI_COMMAND command{UI_ACTION::SLOT, card.index};

		if (shown && (!card.focus || m_Viewport.Get_Position() < 1.f))
		{
			ui.Register(command, Canvas(hit), 5);
		}

		const bool_t hover = ui.Is_Hovered(command);

		for (auto& part : card.parts)
		{
			const auto& q = part.local;
			const UI_RECT full{frame.x + q.x * frame.w / 130, frame.y + q.y * frame.h / 212, q.w * frame.w / 130,
							   q.h * frame.h / 212};
			const auto r = CSlotViewport::Intersect(full, clip);
			bool_t visible = shown && r.w > 0 && r.h > 0;

			if (card.focus && m_Viewport.Get_Position() >= 1.f)
			{
				visible = visible && part.show == SHOW::NORMAL_PORTAL;
			}
			else
			{
				switch (part.show)
				{
				case SHOW::HOVER:
					visible = visible && hover;
					break;
				case SHOW::SELECTED:
					visible = visible && current;
					break;
				case SHOW::NORMAL_PORTAL:
					visible = visible && !hover && !current;
					break;
				case SHOW::BRIGHT_PORTAL:
					visible = visible && (hover || current);
					break;
				default:
					break;
				}
			}

			part.view->visible = visible;

			if (!visible)
			{
				continue;
			}

			if (part.bText)
			{
				// 부분 노출 때 글자 기준점을 교집합으로 옮기면 문장이 경계에 달라붙는다.
				// 원래 배치를 유지하고 스크롤 영역을 벗어난 획만 Direct2D에서 자른다.
				part.view->rect = Canvas(full);

				const auto area = Canvas(clip);
				part.view->textClip = Engine::TEXT_CLIP{area.x, area.y, area.x + area.w, area.y + area.h};
				continue;
			}

			part.view->rect = Canvas(r);
			part.view->uv = {(r.x - full.x) / full.w, (r.y - full.y) / full.h, r.w / full.w, r.h / full.h};

			if (part.show == SHOW::PLUS)
			{
				part.view->color.w = hover ? 1.f : .35f;
			}
		}
	}
}

HRESULT CCharacterSelectScreen::Ready_Slots(const Shared::S2C_SLOT_LIST& slots)
{
	if (slots.slots.empty() || slots.slots.size() > 255)
	{
		return E_FAIL;
	}

	set<uint8_t> seen;
	int created = 0;

	for (const auto& p : slots.slots)
	{
		if (!seen.insert(p.slotIndex).second || (p.created && (!p.job || *p.job >= m_Classes.size())))
		{
			return E_FAIL;
		}

		if (p.created)
		{
			++created;
		}
	}

	m_Profiles = slots.slots;
	m_Members->text = to_wstring(created) + L"/" + to_wstring(m_Profiles.size());

	const int rows = CSlotViewport::Row_Count(static_cast<int>(m_Profiles.size()));

	for (int i = 0; i < rows; ++i)
	{
		m_PageTabs.push_back(Sprite(PAGE::SLOTS, "row-idle", {0, 0, 25, 25}, 7));
		m_PageTabs.push_back(Sprite(PAGE::SLOTS, "row-active", {0, 0, 25, 25}, 7));
		m_PageTabs.push_back(Text(PAGE::SLOTS, to_wstring(i + 1), {0, 0, 25, 25}, 8));
	}

	for (size_t i = 0; i < m_Profiles.size(); ++i)
	{
		for (bool_t focus : {false, true})
		{
			CARD card{static_cast<int>(i), focus, {}};

			if (FAILED(Ready_Card(card, m_Profiles[i])))
			{
				return E_FAIL;
			}

			m_Cards.push_back(move(card));
		}
	}

	return m_BuildResult;
}

HRESULT CCharacterSelectScreen::Ready_Card(CARD& card, const Shared::PLAYER_PROFILE& profile)
{
	using SHOW = CARD_PART::SHOW;
	vector<tuple<string, UI_RECT, SHOW, int>> art;

	// 두 테두리 그림은 안쪽도 불투명하다. 숲 위의 중앙 미리보기에는 목록용 배경을 붙이지 않는다.
	if (!card.focus)
	{
		art.push_back({"card-hover", {0, 0, 130, 212}, SHOW::HOVER, 2});

		if (profile.created)
		{
			art.push_back({"card-selected", {0, 0, 130, 212}, SHOW::SELECTED, 2});
		}
	}

	art.push_back({"portal", {6, 130, 118, 49}, SHOW::NORMAL_PORTAL, 3});
	art.push_back({"portal-bright", {6, 130, 118, 49}, SHOW::BRIGHT_PORTAL, 3});

	const UI_RECT actor{-2, 23, 134, 142};

	if (profile.created)
	{
		const auto job = *profile.job;

		if (job == 0)
		{
			const set<string> approved{"pony_a",  "pony_b",  "pony_c",  "pony_d",
									   "layer_a", "layer_b", "layer_c", "layer_d"};
			const UI_RECT Breaker{-6, 23, 142, 142};
			const auto strAnchor = CImperialKnight::Get_AnchorPart(profile.weapon);
			art.push_back({"appearance.base", Breaker, SHOW::ALWAYS, 4});
			art.push_back({"appearance." + (approved.contains(profile.hair) ? profile.hair : string("default")), Breaker,
						   SHOW::ALWAYS, 5});
			if (!strAnchor.empty())
			{
				art.push_back({"appearance." + strAnchor, CImperialKnight::Get_AnchorRect(Breaker, strAnchor), SHOW::ALWAYS, 6});
			}
		}
		else
		{
			const auto strIdle = CSpriteAsset::Equipped_IdleID(m_Classes[job].strId, profile.weapon);
			art.push_back({strIdle, actor, SHOW::ALWAYS, 4});
		}
	}
	else
	{
		art.push_back({"plus", {27, 47, 76, 76}, SHOW::PLUS, 3});
		art.push_back({"create-strip", {1, 186, 127, 24}, SHOW::HOVER, 4});
	}

	for (const auto& [key, r, show, layer] : art)
	{
		STATE view;

		if (FAILED(m_Builder.Sprite(key, r, layer, view)))
		{
			return E_FAIL;
		}

		view->visible = false;
		card.parts.push_back({view, r, show});
	}

	const wstring line = profile.created ? L"Lv.115  " + Name(profile.name) : L"+ 캐릭터 생성";

	for (int i = 0; i < (profile.created ? 2 : 1); ++i)
	{
		// 이름은 마법진 아래에 배치한다. 양쪽 여백을 빼고 레벨과 이름 전체를 한 줄에 맞춘다.
		const UI_RECT rect = profile.created ? UI_RECT{5, i ? 187.f : 168.f, 120, 20} : UI_RECT{1, 186, 127, 24};
		const auto text = i ? m_Classes[*profile.job].strName : line;
		STATE v;

		if (FAILED(m_Builder.Text(text, rect, 7, v)))
		{
			return E_FAIL;
		}

		v->bFitTextToWidth = profile.created;
		v->visible = false;
		card.parts.push_back({v, rect, profile.created ? SHOW::ALWAYS : SHOW::HOVER, true});
	}

	return S_OK;
}

NS_END
