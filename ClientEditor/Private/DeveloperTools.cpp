#include "StudioMain.h"
#include "ItemWorkbench.h"
#include "FieldPreview.h"
#include "EffectShowcase.h"
#include "Resources.h"
#include "ClientEditor.h"
#include "GameSession.h"
#include "RaidActions.h"
#include "Sequence.h"
#include "ToolLayout.h"

NS_BEGIN(DnfStudio)

void DrawOwnerFilter(Studio& doc)
{
	const auto* name = OwnerName(doc.ownerFilter);
	ImGui::SetNextItemWidth(-1.f);

	if (ImGui::BeginCombo("##Target", name ? name : "전체"))
	{
		for (const auto& owner : owners)
		{
			const bool selected = doc.ownerFilter == owner.id;

			if (ImGui::Selectable(owner.name, selected) && !selected)
			{
				StopSequence();
				doc.ownerFilter = owner.id;

				for (int i = 0; i < int(raidBosses.size()); ++i)
				{
					if (doc.ownerFilter == raidBosses[i].owner)
					{
						doc.commands.bossIndex = i;
					}
				}
			}

			if (selected)
			{
				ImGui::SetItemDefaultFocus();
			}
		}

		ImGui::EndCombo();
	}
}

// F1 창은 화면을 나눠 쓰는 도구다. 사용자가 폰트를 키워도 가장 긴 버튼이 잘리지 않도록 열 수를 줄인다.
static int ButtonColumns(const char* longest)
{
	const auto& style = ImGui::GetStyle();
	const float width = ImGui::CalcTextSize(longest).x + 2.f * (style.FramePadding.x + style.CellPadding.x);

	return ImGui::GetContentRegionAvail().x >= 2.f * width ? 2 : 1;
}

static const char* LevelName(Client::LEVEL level)
{
	switch (level)
	{
	case Client::LEVEL::LOADING: return "Loading";
	case Client::LEVEL::LOBBY: return "Lobby";
	case Client::LEVEL::CHARACTER_SELECT: return "Character Select";
	case Client::LEVEL::VILLAGE: return "Town";
	case Client::LEVEL::TRAINING: return "Practice";
	case Client::LEVEL::DUNGEON: return "Dungeon";
	case Client::LEVEL::RAID: return "Raid";
	case Client::LEVEL::DUEL: return "Duel";
	case Client::LEVEL::CREATION_MOVIE: return "Creation Movie";
	default: return "None";
	}
}

static void LevelButton(Studio& s, const char* label, Client::LEVEL level, const char* map = "")
{
	ImGui::TableNextColumn();

	if (!ImGui::Button(label, {-1.f, 0.f}))
	{
		return;
	}

	// 렌더 중에는 목적지만 전달한다. 실행 중이던 레이드의 패턴과 사본이 다음 레벨에 남지 않게
	// 함께 비운 뒤 Update_ChangeLevel에서 실제 Change_Level을 한 번 호출한다.
	StopSequence();

	// 이전에 연 효과나 액션의 전체 화면 미리보기가 새 레벨을 가리지 않게 한다.
	s.windows.clientPreview = false;
	auto& commands = s.commands;
	commands.destination = level;
	commands.mapId = map;
	commands.patternId.clear();
	commands.previewGame = nullptr;
	commands.request = RAID_PLAY::NONE;
}

void DrawRaidDestinations(Studio& s)
{
	auto& commands = s.commands;

	// 탭 선택값은 다음 요청이다. 입장에 실패해도 현재 방의 보스만 강조한다.
	const auto* pSession = CClientEditor::Get().Get_Session();

	if (ImGui::BeginTable("##Gates", ButtonColumns("3 · 베누스"), ImGuiTableFlags_SizingStretchSame))
	{
		for (int i = 0; i < static_cast<int>(raidBosses.size()); ++i)
		{
			ImGui::TableNextColumn();

			const bool active = pSession && pSession->Uses_RaidPreset() && pSession->Get_BossIndex() == i &&
								commands.current == Client::LEVEL::RAID;

			if (active)
			{
				ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive));
			}

			if (ImGui::Button(raidBosses[i].shortcut, {-1.f, 0.f}))
			{
				commands.bossIndex = i;
				s.windows.iSpawnBoss = i;
				s.windows.iSpawnPattern = 0;
				s.windows.bSpawnSelected = false;
				s.ownerFilter = raidBosses[i].owner;
				RequestRaidPlayback(s, RAID_PLAY::DEFAULT);
			}

			ImGui::SetItemTooltip("%s · Default", raidBosses[i].title);

			if (active)
			{
				ImGui::PopStyleColor();
			}
		}

		ImGui::EndTable();
	}

	ImGui::TextWrapped("%s", raidBosses.at(commands.bossIndex).title);

	if (ImGui::BeginTable("##Play", ButtonColumns("Complete Play"), ImGuiTableFlags_SizingStretchSame))
	{
		ImGui::TableNextColumn();

		if (ImGui::Button("Default", {-1.f, 0.f}))
		{
			RequestRaidPlayback(s, RAID_PLAY::DEFAULT);
		}

		ImGui::SetItemTooltip("보스가 대기하는 상태로 입장합니다.");
		ImGui::TableNextColumn();

		if (ImGui::Button("Complete Play", {-1.f, 0.f}))
		{
			RequestRaidPlayback(s, RAID_PLAY::COMPLETE);
		}

		ImGui::SetItemTooltip("현재 보스의 편집 중인 전체 패턴으로 로컬 전투를 시작합니다.");
		ImGui::EndTable();
	}
}

static void Draw_LevelNavigation(Studio& s)
{
	auto& commands = s.commands;
	ImGui::SeparatorText("Level Navigation");
	Draw_NavigationControls(s);
	ImGui::TextWrapped("Current  %s   |   Pending  %s", LevelName(commands.current), LevelName(commands.destination));
	if (s.windows.clientConnected)
	{
		const auto* state = Client::IGameSession::Get().Get_Replication().Get_State();
		ImGui::Text("Session  %s   |   Map  %s", Client::IGameSession::Is_Local() ? "Local" : "Network",
			state ? state->map.c_str() : "-");
	}
	ImGui::TextWrapped("이동하면 로컬 실습으로 전환합니다. Lobby에서 다시 접속하세요.");
	ImGui::BeginDisabled(commands.destination != Client::LEVEL::END || commands.current == Client::LEVEL::LOADING);
	ImGui::SetNextItemWidth(-ImGui::CalcTextSize("실습 직업").x - ImGui::GetStyle().ItemInnerSpacing.x);
	ImGui::Combo("실습 직업", &commands.iPracticeJob, PRACTICE_JOB_NAMES.data(), int(PRACTICE_JOB_NAMES.size()));
	ImGui::SetItemTooltip("다음 F1 레벨 이동에 사용할 실습 직업입니다. 현재 캐릭터와 서버 계정은 그대로 유지됩니다.");

	if (ImGui::BeginTable("##Destinations", ButtonColumns("Character Select"), ImGuiTableFlags_SizingStretchSame))
	{
		LevelButton(s, "Lobby", Client::LEVEL::LOBBY);
		LevelButton(s, "Character Select", Client::LEVEL::CHARACTER_SELECT);
		LevelButton(s, "Town", Client::LEVEL::VILLAGE, "dock");
		LevelButton(s, "Practice", Client::LEVEL::TRAINING);
		LevelButton(s, "산호 여울", Client::LEVEL::DUNGEON, "reef");
		LevelButton(s, "침수된 회랑", Client::LEVEL::DUNGEON, "ruins");
		LevelButton(s, "Creation Movie", Client::LEVEL::CREATION_MOVIE);
		LevelButton(s, "베누스 대기 마을", Client::LEVEL::VILLAGE, "venus");
		LevelButton(s, "항구 · 루브라", Client::LEVEL::RAID, "harbor");
		ImGui::SetItemTooltip("항구 전투에 입장합니다. 루브라를 처치하면 지도로 셀게이퍼에게 이동합니다.");
		ImGui::EndTable();
	}

	if (ImGui::CollapsingHeader("역설의 미궁 · 구역 이동"))
	{
		ImGui::SetNextItemWidth(-1.f);
		ImGui::SliderInt("##area", &commands.iPracticePage, 1, Shared::PARADOX_PAGE_COUNT, "제%d구역", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetNextItemWidth(-1.f);
		ImGui::SliderInt("##floor", &commands.iPracticeFloor, 1, Shared::PARADOX_FLOOR_COUNT, "%d층", ImGuiSliderFlags_AlwaysClamp);

		if (ImGui::BeginTable("##paradox", 1))
		{
			LevelButton(s, "선택한 관문으로 이동", Client::LEVEL::DUNGEON, "paradox");
			ImGui::EndTable();
		}
	}

	ImGui::SeparatorText("Raid · 미카엘라 / 베누스");
	DrawRaidDestinations(s);
	ImGui::EndDisabled();
}

// ImGui는 명령 하나만 기록한다. 다음 갱신 때 CEditorLevels가 로컬 마을인지 다시 확인한 뒤 실행한다.
static void Draw_TownPractice(Studio& s)
{
	auto& Town = s.commands.Town;

	if ((!Town.bAvailable && !Town.bDuelAvailable) || s.commands.current != Client::LEVEL::VILLAGE ||
		s.commands.destination != Client::LEVEL::END || s.commands.request != RAID_PLAY::NONE)
	{
		return;
	}

	ImGui::SeparatorText("마을 연습");

	if (Town.bDuelAvailable && ImGui::Button("연습 상대와 1 대 1 결투", {-1.f, 0.f}))
	{
		Town.eRequest = TOWN_ACTION::START_DUEL;
	}

	// P로 이미 매칭을 신청한 동안에는 상대 참가만 허용한다. 재화·교환 버튼을 활성화하지 않는다.
	if (!Town.bAvailable)
	{
		ImGui::TextWrapped("결투 대기 중입니다. 위 버튼으로 연습 상대를 불러올 수 있습니다.");
		return;
	}

	ImGui::Text("골드 %llu    세라 %llu", Town.iGold, Town.iSera);

	const auto& IO = ImGui::GetIO();
	const bool bShortcut = IO.KeyCtrl && !IO.KeyAlt && !IO.KeyShift && !IO.WantTextInput;

	if (ImGui::Button("골드 +10,000    Ctrl+F6", {-1.f, 0.f}) ||
		(bShortcut && ImGui::IsKeyPressed(ImGuiKey_F6, false)))
	{
		Town.eRequest = TOWN_ACTION::GRANT_GOLD;
	}

	if (ImGui::Button("세라 +12,400    Ctrl+F7", {-1.f, 0.f}) ||
		(bShortcut && ImGui::IsKeyPressed(ImGuiKey_F7, false)))
	{
		Town.eRequest = TOWN_ACTION::GRANT_SERA;
	}

	if (Town.bMarketPrepared)
	{
		ImGui::TextWrapped("%s에게 선물하거나 교환을 신청하세요. 내가 확인하면 상대도 확인합니다.", PRACTICE_PARTNER);
		ImGui::TextWrapped("B로 경매장을 열어 거래도우미의 포션을 확인할 수 있습니다.");
	}
	else if (ImGui::Button(Town.bPartner ? "거래 연습 상대 · 포션 매물 등록" : "거래 연습 상대 입장", {-1.f, 0.f}))
	{
		Town.eRequest = TOWN_ACTION::JOIN_PARTNER;
	}

	ImGui::TextWrapped("이 마을에서만 사용합니다. F1으로 레벨을 다시 선택하면 연습 계정과 가방이 초기화됩니다.");
}

static void Open_SpawnSequence(Studio& s, const Json& Action)
{
	s.commands.bossIndex = s.windows.iSpawnBoss;
	SetPage(s, TOOL_PAGE::BOSS);
	s.selectedAction = Action.at("id").get<string>();

	if (!Action.at("tracks").empty())
	{
		OpenSequenceCue(s, Action, Action.at("tracks").front());
	}

	s.windows.reset = true;
	s.windows.hub = false;
	s.windows.bSpawnSelected = false;
}

static void Activate_Tool(Studio& s, TOOL_PAGE page)
{
	auto& layout = s.windows;
	const bool bResume = s.page == page;
	if (layout.tabBar)
	{
		layout.tabs[size_t(page)] = true;
	}

	if (!bResume)
	{
		SetPage(s, page);
	}

	if (page == TOOL_PAGE::EFFECT)
	{
		auto& Index = *s.resourceIndex;
		if (Index.inactiveEffects)
		{
			Index.showcase = move(Index.inactiveEffects);
			s.ownerFilter = move(Index.inactiveEffectOwner);
			s.SelectAsset(Index.inactiveEffectAsset);
		}
		else if (!Index.showcase)
		{
			// 실제 접속 캐릭터를 우선한다. 로비에서는 F1 실습 직업을 사용한다.
			const auto* pState = Client::IGameSession::Get().Get_Replication().Get_State();
			const int iJob = pState ? pState->job : s.commands.iPracticeJob;
			const auto Group = iJob == 1 ? EFFECT_GROUP::WEAPON_MASTER :
							   iJob == 2 ? EFFECT_GROUP::GHOST_BLADE : EFFECT_GROUP::KNIGHT;
			Select_Showcase(s, Group, 1);
		}
	}

	if (page == TOOL_PAGE::ACTION || page == TOOL_PAGE::EFFECT || page == TOOL_PAGE::BOSS)
	{
		// 도구를 여는 동작만으로 게임 화면을 바꾸지 않는다. WARP의 별도 표면은 계속 채운다.
		layout.clientPreview = !layout.clientConnected;
	}

	layout.hub = false;
	if (bResume)
	{
		layout.open.fill(true);
	}
	else
	{
		layout.reset = true;
	}
}

// F1 주 작업을 먼저 배치하고 닫은 뒤에도 같은 순서로 다음 작업을 고른다.
// Profiler는 현재 작업을 관측하는 독립 창이라 페이지 전환 대상에 넣지 않는다.
static constexpr array ToolOrder{
	TOOL_PAGE::ACTION, TOOL_PAGE::MAP, TOOL_PAGE::EFFECT,
	TOOL_PAGE::BOSS, TOOL_PAGE::RESOURCES, TOOL_PAGE::CONTENT};
static_assert(ToolOrder.size() == size_t(TOOL_PAGE::HUB));

void Open_AllTools(Studio& s)
{
	auto& layout = s.windows;
	layout.tabs.fill(true);
	layout.tabBar = true;
	layout.profiler = true;
	layout.focusProfiler = false;
	layout.reset = true;
	Activate_Tool(s, s.page == TOOL_PAGE::HUB ? ToolOrder.front() : s.page);
}

void Close_Tools(Studio& s, bool bAll)
{
	auto& layout = s.windows;
	layout.closeTool = layout.home = false;

	if (s.page != TOOL_PAGE::HUB)
	{
		layout.tabs[size_t(s.page)] = false;
	}

	if (!bAll && layout.tabBar)
	{
		for (const auto page : ToolOrder)
		{
			if (layout.tabs[size_t(page)])
			{
				Activate_Tool(s, page);
				return;
			}
		}
	}

	if (bAll || s.page == TOOL_PAGE::HUB)
	{
		layout.profiler = layout.focusProfiler = layout.profileRequest = false;
	}

	layout.tabs.fill(false);
	layout.tabBar = false;
	layout.open.fill(false);
	layout.hub = layout.focusHub = layout.reset = true;
	s.resourceIndex->inactiveEffects.reset();
	SetPage(s, TOOL_PAGE::HUB);
}

// 작업마다 장면·시퀀서의 입력은 하나만 처리한다. 열린 탭의 X로 그 작업만 닫을 수 있다.
void Draw_ToolTabs(Studio& s)
{
	auto& layout = s.windows;
	if (!layout.tabBar || s.page == TOOL_PAGE::HUB)
	{
		return;
	}

	constexpr array<const char*, size_t(TOOL_PAGE::HUB)> Names{
		"통합 리소스", "Effect Tool", "Action Workbench", "UI · 아이템 · 스킬", "Map Tool", "Boss Tool"};
	layout.tabs[size_t(s.page)] = true;
	const auto& Work = layout.Work;
	const float height = ImGui::GetFrameHeight() + 2.f * ImGui::GetStyle().WindowPadding.y;
	ImGui::SetNextWindowPos({float(Work.left), float(Work.top)});
	ImGui::SetNextWindowSize({float(Work.right - Work.left), height});
	TOOL_PAGE next = s.page;
	if (ImGui::Begin("###DNFWorkspaceTabs", nullptr, ImGuiWindowFlags_NoDecoration |
		ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings))
	{
		if (ImGui::BeginTabBar("##tools", ImGuiTabBarFlags_FittingPolicyScroll))
		{
			for (const auto page : ToolOrder)
			{
				const size_t i = size_t(page);
				if (!layout.tabs[i])
				{
					continue;
				}

				const bool bCurrent = s.page == page;
				const bool bSelect = bCurrent && (layout.page != s.page || layout.reset);
				if (ImGui::BeginTabItem(Names[i], &layout.tabs[i], bSelect ? ImGuiTabItemFlags_SetSelected : 0))
				{
					if (layout.page == s.page && !layout.reset)
					{
						next = page;
					}
					ImGui::EndTabItem();
				}

				if (!layout.tabs[i])
				{
					layout.closeTool |= bCurrent;
					if (page == TOOL_PAGE::EFFECT)
					{
						s.resourceIndex->inactiveEffects.reset();
					}
				}
			}

			ImGui::EndTabBar();
		}
	}
	ImGui::End();
	layout.Work.top += LONG(ceil(height));
	if (s.page != next && !layout.closeTool && layout.tabs[size_t(next)])
	{
		Activate_Tool(s, next);
	}
}

static void OpenButton(Studio& s, const char* label, TOOL_PAGE page)
{
	if (!ImGui::Button(label, {-1.f, 0.f}))
	{
		return;
	}

	// 이번 F1 창에서 직접 고른 경우에만 첫 박스로 이동한다. 단순 재개는 편집 중이던 커서를 유지한다.
	if ((page == TOOL_PAGE::BOSS || page == TOOL_PAGE::ACTION) && s.windows.bSpawnSelected)
	{
		const auto Patterns = RaidPatterns(s, s.windows.iSpawnBoss);

		if (!Patterns.empty())
		{
			Open_SpawnSequence(s, *Patterns.at(clamp(s.windows.iSpawnPattern, 0, int(Patterns.size()) - 1)));
			return;
		}
	}

	// 편집 대상은 열린 작업과 필터로 정한다. 레이드에서도 캐릭터 작업을 그대로 이어갈 수 있다.
	if (page == TOOL_PAGE::ACTION && (s.page == TOOL_PAGE::BOSS || s.ownerFilter.starts_with("boss/")))
	{
		page = TOOL_PAGE::BOSS;
	}

	Activate_Tool(s, page);
}

static void Draw_FieldShortcuts(Studio& s)
{
	auto& Layout = s.windows;
	ImGui::SeparatorText("Boss Spawn · 패턴");
	ImGui::SetNextItemWidth(-1.f);

	if (ImGui::BeginCombo("##spawnBoss", raidBosses.at(Layout.iSpawnBoss).title))
	{
		for (int i = 0; i < int(raidBosses.size()); ++i)
		{
			if (ImGui::Selectable(raidBosses[i].title, Layout.iSpawnBoss == i))
			{
				Layout.iSpawnBoss = i;
				Layout.iSpawnPattern = 0;
				Layout.bSpawnSelected = true;
			}
		}

		ImGui::EndCombo();
	}

	const auto Patterns = RaidPatterns(s, Layout.iSpawnBoss);

	if (Patterns.empty())
	{
		ImGui::TextDisabled("시퀀서에서 패턴을 추가하세요.");
		return;
	}

	Layout.iSpawnPattern = clamp(Layout.iSpawnPattern, 0, int(Patterns.size()) - 1);
	ImGui::SetNextItemWidth(-1.f);

	const auto caption = [&](int i)
	{
		const auto& action = *Patterns[i];
		const string name = action.at("name");
		return action.contains("venus") ? format("{}페이즈 · {}", action.at("venus").at("phase").get<int>(), name) : name;
	};

	if (ImGui::BeginCombo("##spawnPattern", caption(Layout.iSpawnPattern).c_str()))
	{
		for (int i = 0; i < int(Patterns.size()); ++i)
		{
			ImGui::PushID(i);

			if (ImGui::Selectable(caption(i).c_str(), Layout.iSpawnPattern == i))
			{
				Layout.iSpawnPattern = i;
				Layout.bSpawnSelected = true;
			}

			ImGui::PopID();
		}

		ImGui::EndCombo();
	}

	const auto& Action = *Patterns.at(Layout.iSpawnPattern);
	const string ID = Action.at("patternId");

	if (ImGui::Button("내 옆에 소환 · Play", {-1.f, 0.f}))
	{
		SetPage(s, TOOL_PAGE::EFFECT);

		if (Play_FieldBoss(s, Layout.iSpawnBoss, ID))
		{
			s.selectedAction = Action.at("id").get<string>();
			Layout.hub = false;
			Layout.reset = true;
		}
	}

	ImGui::SetItemTooltip("현재 맵에서 피해 없이 반복합니다. 필드가 없으면 독립 Preview에서 확인합니다.");

	if (ImGui::BeginTable("##bossShortcuts", ButtonColumns("Play Pattern"), ImGuiTableFlags_SizingStretchSame))
	{
		ImGui::TableNextColumn();

		if (ImGui::Button("시퀀서", {-1.f, 0.f}))
		{
			Open_SpawnSequence(s, Action);
		}

		ImGui::TableNextColumn();
		ImGui::BeginDisabled(s.commands.destination != Client::LEVEL::END);

		if (ImGui::Button("Play Pattern", {-1.f, 0.f}))
		{
			s.commands.bossIndex = Layout.iSpawnBoss;

			if (RequestRaidPlayback(s, RAID_PLAY::PATTERN, ID))
			{
				s.ownerFilter = Action.at("owner").get<string>();
				s.selectedAction = Action.at("id").get<string>();
				Layout.bSpawnSelected = false;
			}
		}

		ImGui::SetItemTooltip("실서버를 떠나 로컬 레이드에서 선택한 패턴의 실제 판정을 1회 실행합니다.");
		ImGui::EndDisabled();
		ImGui::EndTable();
	}
}

static void Draw_Tools(Studio& s)
{
	ImGui::SeparatorText("Tools");
	ImGui::PushID("##toolButtons");
	OpenButton(s, "Open Action Workbench", TOOL_PAGE::ACTION);
	ImGui::SetItemTooltip("캐릭터, 보스, 몬스터와 연출을 선택하고 시퀀서를 편집합니다.");
	OpenButton(s, "Map Tool", TOOL_PAGE::MAP);
	OpenButton(s, "Effect Tool", TOOL_PAGE::EFFECT);
	if (ImGui::Button("Profiler    F7", {-1.f, 0.f}))
	{
		s.windows.profiler = true;
		s.windows.focusProfiler = true;
	}
	ImGui::SetItemTooltip("현재 작업을 유지하고 Composition Profiler를 엽니다.");
	ImGui::PopID();

	ImGui::Separator();
	if (ImGui::BeginTable("##toolControl", ButtonColumns("Open All Tools"), ImGuiTableFlags_SizingStretchSame))
	{
		ImGui::TableNextColumn();
		if (ImGui::Button("Open All Tools", {-1.f, 0.f}))
		{
			Open_AllTools(s);
		}
		ImGui::SetItemTooltip("전체 작업을 탭으로 열고 현재 작업만 게임에 미리 봅니다.");

		ImGui::TableNextColumn();
		ImGui::BeginDisabled(s.page == TOOL_PAGE::HUB && !s.windows.profiler);
		if (ImGui::Button("Close Tool", {-1.f, 0.f}))
		{
			s.windows.closeTool = true;
		}
		ImGui::SetItemTooltip("현재 작업만 닫습니다. 편집 문서는 유지됩니다.");
		ImGui::EndDisabled();
		ImGui::EndTable();
	}

	if (ImGui::Button("Close All Tools", {-1.f, 0.f}))
	{
		s.windows.home = true;
	}

	if (ImGui::CollapsingHeader("작업 바로가기", ImGuiTreeNodeFlags_DefaultOpen) &&
		ImGui::BeginTable("##toolButtons", ButtonColumns("항구 보스 시퀀서"), ImGuiTableFlags_SizingStretchSame))
	{
		ImGui::TableNextColumn();
		OpenButton(s, "Boss Tool", TOOL_PAGE::BOSS);
		ImGui::TableNextColumn();
		if (ImGui::Button("항구 보스 시퀀서", {-1.f, 0.f}))
		{
			Open_HarborSequence(s, 0);
		}

		ImGui::TableNextColumn();
		OpenButton(s, "통합 리소스", TOOL_PAGE::RESOURCES);
		ImGui::TableNextColumn();
		if (ImGui::Button("All Effects", {-1.f, 0.f}))
		{
			Activate_Tool(s, TOOL_PAGE::EFFECT);
			ShowPanel(s, PANEL::EXTRA);
		}

		ImGui::TableNextColumn();
		OpenButton(s, "UI · 아이템 · 스킬", TOOL_PAGE::CONTENT);
		ImGui::TableNextColumn();

		if (ImGui::Button("Item & Shop", {-1.f, 0.f}))
		{
			SetPage(s, TOOL_PAGE::CONTENT);
			ShowPanel(s, PANEL::PREVIEW);
			Focus_ItemWorkbench(s);
			s.windows.hub = false;
			s.windows.reset = true;
		}

		ImGui::EndTable();
	}

	if (ImGui::Button("Hide Tools", {-1.f, 0.f}))
	{
		s.windows.close = true;
	}

	if (s.page != TOOL_PAGE::HUB && ImGui::Button("Reset Layout", {-1.f, 0.f}))
	{
		s.windows.reset = true;
	}
}

static void Draw_Documents(Studio& s)
{
	if (ImGui::CollapsingHeader("Data Files", ImGuiTreeNodeFlags_DefaultOpen))
	{
		if (ImGui::Button("Save", {-1.f, 0.f}))
		{
			s.Save();
		}
		ImGui::SetItemTooltip("저작 문서만 저장합니다. 실행 중인 클라이언트와 서버에는 적용되지 않습니다.");

		if (ImGui::Button("Save and Cook", {-1.f, 0.f}))
		{
			s.Cook();
		}

		ImGui::SetItemTooltip("저장 후 Data 실행본과 Client·Server용 Cooked 사본을 만듭니다. 관문 실험용 초안은 제외됩니다.");

		if (ImGui::Button("Reload", {-1.f, 0.f}))
		{
			s.windows.reload = true;
		}

		ImGui::Text("Game        %s", s.dirtyGame ? "Modified" : "Saved");
		ImGui::Text("Sequences   %s", s.dirtyActions ? "Modified" : "Saved");
		ImGui::Text("Raid Drafts %s", s.dirtyRaids ? "Modified" : "Saved");
		ImGui::Text("Effect Drafts   %zu", s.resourceIndex->StyleDrafts.size());
		ImGui::SetItemTooltip("상단 Save와 Cook은 미적용 초안을 제외합니다. Effect Detail에서 Apply로 반영하세요.");

		if (ImGui::CollapsingHeader("게시 리비전"))
		{
			ImGui::TextWrapped("Game  %.12s  /  Cook  %.12s", s.gameHash.c_str(), s.runtimeGameHash.c_str());
			ImGui::TextWrapped("Action  %.12s  /  Cook  %.12s", s.actionsHash.c_str(), s.runtimeActionsHash.c_str());
			ImGui::TextWrapped("저장된 문서와 마지막으로 읽은 게시본의 해시 앞 12자리입니다. 관문 초안은 별도 저장합니다.");
		}
	}

	if (ImGui::CollapsingHeader("Composition Resources"))
	{
		ImGui::Text("Assets   %zu", s.assets.size());
		ImGui::Text("Actions  %zu", s.actions.at("actions").size());
		ImGui::Text("Patterns %zu", RaidPatterns(s, s.commands.bossIndex).size());
		ImGui::Text("Maps     %zu", s.game.at("maps").size());
		ImGui::SeparatorText("Character / Boss");
		DrawOwnerFilter(s);
	}

	if (ImGui::CollapsingHeader("Raid Resources"))
	{
		DrawRaidResources(s);
	}
}

// F1과 X는 공용 도구의 표시 여부만 바꾼다. ClientEditor가 소유한 ImGui, 문서, 게임 레벨은 유지한다.
void DrawLauncher(Studio& s)
{
	auto& layout = s.windows;

	// 이전 모니터의 좌표가 남지 않도록 최초 표시와 작업 영역 변경 때만 배치한다.
	// 같은 모니터에서 F1을 다시 열 때는 각 편집 세션에서 직접 조절한 크기와 위치를 유지한다.
	if (layout.placeHub)
	{
		const RECT area = DnfTools::PreviewArea(layout.Work);
		const float width = float(layout.Work.right - layout.Work.left);
		const float column = max(float(area.left - layout.Work.left), 320.f * layout.workDpi);
		ImGui::SetNextWindowPos({float(layout.Work.left + 2), float(layout.Work.top + 2)});
		ImGui::SetNextWindowSize({min(column, width * .5f) - 4.f, float(layout.Work.bottom - layout.Work.top - 4)});
		layout.placeHub = false;
	}

	if (layout.focusHub)
	{
		layout.bSpawnSelected = false;
		ImGui::SetNextWindowFocus();
		ImGui::SetNextWindowCollapsed(false);
		layout.focusHub = false;
	}

	if (ImGui::Begin("DNF Developer Tools###DNFDeveloperTools", &layout.hub, ImGuiWindowFlags_NoDocking))
	{
		Draw_Tools(s);
		ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Font Size").x - ImGui::GetStyle().ItemInnerSpacing.x);
		ImGui::SliderFloat("Font Size", &layout.fontPixels, TOOL_WINDOWS::DefaultFontPixels, 32.f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("기준 %.0f px · 모니터 %.0f%% · 표시 %.0f px", layout.fontPixels,
			ImGui::GetWindowDpiScale() * 100.f, ImGui::GetFontSize());
		Draw_FieldShortcuts(s);
		Draw_LevelNavigation(s);
		Draw_TownPractice(s);
		ImGui::TextWrapped("%s", s.status.c_str());
		Draw_Documents(s);
		ImGui::TextWrapped("F1  공용 도구 열기·닫기    Ctrl+S  저장");
		ImGui::TextWrapped("탭을 끌어 분리하거나 Windows 메뉴에서 닫힌 창을 열 수 있습니다.");
	}

	ImGui::End();
}

NS_END
