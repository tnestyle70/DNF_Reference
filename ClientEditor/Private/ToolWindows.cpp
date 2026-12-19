#include "ToolWindows.h"
#include "ToolLayout.h"
#include "Studio.h"
#include "Sequence.h"
#include "imgui_internal.h"

NS_BEGIN(DnfStudio)

// 페이지를 바꿔도 선택한 에셋과 편집 사본은 Studio에 남는다. 이 파일은 각 창이 놓일 자리만 정한다.
static bool IsComposition(TOOL_PAGE page)
{
	return page == TOOL_PAGE::ACTION || page == TOOL_PAGE::BOSS;
}

// PANEL은 기존 도크의 자리다. 편집 창의 역할을 바꿔도 저장된 도크 ID를 바꾸지 않는다.
static COMPOSITION_WORKBENCH_PANE Workbench_Pane(PANEL role)
{
	using Pane = COMPOSITION_WORKBENCH_PANE;
	switch (role)
	{
	case PANEL::LIST: return Pane::ACTIONS;
	case PANEL::DETAIL: return Pane::DETAILS;
	case PANEL::WORKBENCH: return Pane::BOSS_PATTERN;
	case PANEL::PREVIEW: return Pane::PREVIEW;
	case PANEL::RESOURCES: return Pane::RESOURCES;
	case PANEL::TIMELINE: return Pane::SEQUENCER;
	default: return Pane::COUNT;
	}
}

static const char* PanelName(TOOL_PAGE page, PANEL role)
{
	if (IsComposition(page))
	{
		using Pane = COMPOSITION_WORKBENCH_PANE;
		switch (Workbench_Pane(role))
		{
		case Pane::ACTIONS: return "Composition Actions";
		case Pane::DETAILS: return "Box Detail";
		case Pane::BOSS_PATTERN: return page == TOOL_PAGE::BOSS ? "Boss Tool" : "Action Detail";
		case Pane::PREVIEW: return "Composition Preview";
		case Pane::RESOURCES: return "Composition Resources";
		case Pane::SEQUENCER: return "Composition Sequencer";
		}
	}

	if (page == TOOL_PAGE::EFFECT)
	{
		switch (role)
		{
		case PANEL::LIST: return "Effect Tool";
		case PANEL::PREVIEW: return "Effect Preview";
		case PANEL::FILES: return "Effect Data Files";
		case PANEL::DETAIL: return "Effect Detail";
		case PANEL::EXTRA: return "All Effects";
		case PANEL::TIMELINE: return "Effect Sequencer";
		case PANEL::RESOURCES: return "Composition Resources";
		}
	}

	if (page == TOOL_PAGE::MAP)
	{
		if (role == PANEL::LIST)
		{
			return "Map Detail";
		}

		if (role == PANEL::PREVIEW)
		{
			return "Map Tool";
		}
	}

	if (page == TOOL_PAGE::CONTENT && role == PANEL::PREVIEW)
	{
		return "UI · 아이템 · 스킬";
	}

	if (page == TOOL_PAGE::RESOURCES && role == PANEL::RESOURCES)
	{
		return "Composition Resources";
	}

	return nullptr;
}

static bool InTabGroup(const TOOL_WINDOWS& layout, PANEL role)
{
	const auto page = layout.page;
	if (page == TOOL_PAGE::EFFECT && layout.effectReturn)
	{
		return role == PANEL::EXTRA || role == PANEL::DETAIL || role == PANEL::PREVIEW;
	}
	if (IsComposition(page))
	{
		return role != PANEL::TIMELINE && role != PANEL::RESOURCES;
	}

	return page == TOOL_PAGE::EFFECT && (role == PANEL::DETAIL || role == PANEL::RESOURCES);
}

static string PanelID(TOOL_PAGE page, PANEL role)
{
	// 제목의 한글·영문 표기가 달라져도 도킹 위치와 탭 선택은 역할에 귀속한다.
	return "###DNF." + to_string(int(page)) + "." + to_string(int(role));
}

static RECT Placement(const TOOL_WINDOWS& layout, PANEL slot)
{
	const RECT work = layout.Work;
	const bool effects = layout.page == TOOL_PAGE::EFFECT && layout.effectReturn;
	const RECT game = DnfTools::PreviewArea(work, IsComposition(layout.page) || effects);

	if (effects)
	{
		// 같은 작업실의 아래쪽 시간축을 유지한다. 왼쪽에는 원본과 요소, 오른쪽에는 문서와 속성을 놓는다.
		const LONG resources = work.top + (game.bottom - work.top) * 38 / 100;
		const LONG files = work.top + (game.bottom - work.top) * 76 / 100;
		switch (slot)
		{
		case PANEL::TIMELINE: return {work.left, game.bottom, work.right, work.bottom};
		case PANEL::RESOURCES: return {work.left, work.top, game.left, resources};
		case PANEL::LIST: return {work.left, resources, game.left, files};
		case PANEL::FILES: return {work.left, files, game.left, game.bottom};
		default: return {game.right, work.top, work.right, game.bottom};
		}
	}

	if (IsComposition(layout.page))
	{
		// 왼쪽과 오른쪽은 개별 도구 창이다. 시간축은 양쪽 패널 아래의 가로 폭을 모두 사용한다.
		if (slot == PANEL::TIMELINE)
		{
			return {work.left, game.bottom, work.right, work.bottom};
		}

		if (slot == PANEL::RESOURCES)
		{
			return {work.left, work.top, game.left, game.bottom};
		}

		return {game.right, work.top, work.right, game.bottom};
	}

	if (layout.page == TOOL_PAGE::CONTENT)
	{
		return work;
	}

	if (layout.page == TOOL_PAGE::MAP)
	{
		if (slot == PANEL::LIST)
		{
			return {work.left, work.top, game.left, work.bottom};
		}

		return {game.left, game.bottom, work.right, work.bottom};
	}

	if (layout.page == TOOL_PAGE::RESOURCES)
	{
		return {max(work.left, work.right - max(600L, (work.right - work.left) * 43 / 100)),
				work.top, work.right, work.bottom};
	}

	const LONG preview = work.top + (work.bottom - work.top) * 43 / 100;
	const LONG files = work.top + (work.bottom - work.top) * 66 / 100;
	const LONG lowerRight = game.right - (game.right - game.left) / 7;

	switch (slot)
	{
	case PANEL::FILES: return {work.left, files, game.left, work.bottom};
	case PANEL::LIST: return {work.left, work.top, game.left, preview};
	case PANEL::PREVIEW: return {work.left, preview, game.left, files};
	case PANEL::TIMELINE: return {game.left, game.bottom, lowerRight, work.bottom};
	case PANEL::EXTRA: return {lowerRight, game.bottom, work.right, work.bottom};
	default: return {game.right, work.top, work.right, game.bottom};
	}
}

static ImVec2 Origin(RECT area)
{
	return {float(area.left + 2), float(area.top + 2)};
}

static ImVec2 Extent(RECT area)
{
	return {float(area.right - area.left - 4), float(area.bottom - area.top - 4)};
}

void ShowPanel(Studio& s, PANEL slot)
{
	s.windows.open.at(size_t(slot)) = true;
	s.windows.focus = slot;
}

void BeginWorkspace(Studio& s)
{
	auto& layout = s.windows;
	layout.previewViewport = 0;
	layout.anyOpen = false;
	layout.place = layout.page != s.page || layout.reset;

	if (!layout.place)
	{
		return;
	}

	// 한 번 정한 배치를 매 프레임 강요하면 창을 끌거나 탭을 떼어낼 수 없다.
	// 도구를 전환하거나 사용자가 배치 초기화를 선택했을 때만 기본 도킹을 다시 만든다.
	if (layout.dock)
	{
		ImGui::DockBuilderRemoveNode(layout.dock);
		layout.dock = 0;
	}

	layout.reset = false;
	layout.page = s.page;
	layout.hub = s.page == TOOL_PAGE::HUB;
	layout.focusHub = layout.hub;
	layout.focus = PANEL::COUNT;
	layout.open.fill(true);

	if (!IsComposition(s.page) && s.page != TOOL_PAGE::EFFECT)
	{
		return;
	}

	const PANEL first = IsComposition(s.page) ? PANEL::LIST :
		layout.effectReturn ? PANEL::EXTRA : PANEL::DETAIL;
	const RECT area = Placement(layout, first);
	layout.dock = ImGui::DockBuilderAddNode();
	ImGui::DockBuilderSetNodePos(layout.dock, Origin(area));
	ImGui::DockBuilderSetNodeSize(layout.dock, Extent(area));

	// 도킹 순서는 각 도구가 데이터를 처리하는 순서와 독립적이다. 최초 생성 전에는 설정이,
	// 재진입 시에는 이미 생성된 창이 DockOrder를 소유하므로 둘 중 실제 대상에만 순서를 준다.
	short order = 0;

	for (PANEL slot : {PANEL::LIST, PANEL::EXTRA, PANEL::DETAIL, PANEL::WORKBENCH, PANEL::PREVIEW, PANEL::RESOURCES})
	{
		if (!InTabGroup(layout, slot))
		{
			continue;
		}

		const string id = PanelID(s.page, slot);
		ImGui::DockBuilderDockWindow(id.c_str(), layout.dock);

		if (auto* window = ImGui::FindWindowByName(id.c_str()))
		{
			window->DockOrder = order;
		}
		else if (auto* settings = ImGui::FindWindowSettingsByID(ImHashStr(id.c_str())))
		{
			settings->DockOrder = order;
		}

		++order;
	}

	ImGui::DockBuilderFinish(layout.dock);
	layout.focus = s.showBox && IsComposition(s.page) ? PANEL::DETAIL : first;
}

void DrawWindowMenu(Studio& s)
{
	auto& layout = s.windows;

	if (ImGui::BeginMenu("Windows"))
	{
		if (ImGui::MenuItem("Developer Tools", "F1", layout.hub))
		{
			layout.hub = true;
			layout.focusHub = true;
		}

		if (ImGui::MenuItem("Composition Profiler", "F7", layout.profiler))
		{
			layout.profiler = true;
			layout.focusProfiler = true;
		}

		if (IsComposition(s.page) || s.page == TOOL_PAGE::EFFECT)
		{
			ImGui::Separator();
			ImGui::BeginDisabled(!layout.clientConnected);
			ImGui::MenuItem("Client Preview", nullptr, &layout.clientPreview);

			if (ImGui::MenuItem("Profile 300 Frames", nullptr, false, layout.clientPreview))
			{
				layout.profileRequest = true;
				layout.profiler = true;
				layout.focusProfiler = true;
			}

			ImGui::EndDisabled();

			if (!layout.clientConnected)
			{
				ImGui::TextDisabled("Client의 F1으로 연결하세요.");
			}
		}

		ImGui::Separator();

		for (size_t i = 0; i < layout.open.size(); ++i)
		{
			const auto slot = static_cast<PANEL>(i);
			const char* label = PanelName(layout.page, slot);

			if (label && ImGui::MenuItem(label, nullptr, layout.open[i]))
			{
				ShowPanel(s, slot);
			}
		}

		ImGui::Separator();

		if (ImGui::MenuItem("Reset Layout · 배치 초기화"))
		{
			layout.reset = true;
		}

		if (ImGui::MenuItem("Open All Panels"))
		{
			layout.open.fill(true);
		}

		if (ImGui::MenuItem("Open All Tools"))
		{
			Open_AllTools(s);
		}

		if (ImGui::MenuItem("Close Tool"))
		{
			layout.closeTool = true;
		}

		if (ImGui::MenuItem("Close All Tools"))
		{
			layout.home = true;
		}

		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("Save · 저작본 저장", "Ctrl+S"))
		{
			s.Save();
		}

		if (ImGui::MenuItem("Save and Cook"))
		{
			s.Cook();
		}

		if (ImGui::MenuItem("디스크에서 다시 열기"))
		{
			layout.reload = true;
		}

		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Screen FX"))
	{
		const char* screens[] = {"끄기", "Gray", "Sepia", "Retro", "Blur", "Wave", "Radial Blur",
								 "Dark", "Glitch", "Dissolve", "Transition", "HSBC", "Color Correction"};

		for (int i = 0; i < int(size(screens)); ++i)
		{
			if (ImGui::MenuItem(screens[i], nullptr, s.screenMode == i))
			{
				s.screenMode = i;
			}
		}

		ImGui::EndMenu();
	}

	if (s.dirtyActions || s.dirtyGame || s.dirtyRaids)
	{
		ImGui::TextColored({1, .8f, .36f, 1}, "*");
	}
}

// 최상위 창만 이 한 쌍을 사용한다. 닫힌 창은 ImGui에 제출하지 않고, 접힌 창은 End까지 호출한다.
bool BeginPanel(Studio& s, PANEL slot)
{
	auto& layout = s.windows;
	bool& open = layout.open.at(size_t(slot));
	const char* title = layout.page == TOOL_PAGE::EFFECT && layout.effectReturn && slot == PANEL::EXTRA ?
		"Composition Actions" : layout.page == TOOL_PAGE::EFFECT && layout.effectReturn && slot == PANEL::TIMELINE ?
		"Composition Sequencer" : PanelName(layout.page, slot);
	layout.panelSubmitted = false;

	if (!title || !open || layout.page != s.page)
	{
		return false;
	}

	if (layout.place && !InTabGroup(layout, slot))
	{
		const auto area = Placement(layout, slot);
		ImGui::SetNextWindowDockID(0);
		ImGui::SetNextWindowPos(Origin(area));
		ImGui::SetNextWindowSize(Extent(area));
	}

	if (layout.place)
	{
		ImGui::SetNextWindowCollapsed(false);
	}

	const bool focus = layout.focus == slot;

	if (focus)
	{
		ImGui::SetNextWindowFocus();
		ImGui::SetNextWindowCollapsed(false);
	}

	const string name = string(title) + PanelID(s.page, slot);
	const bool menu = slot == PANEL::RESOURCES || slot == PANEL::TIMELINE ||
		slot == PANEL::LIST || (slot == PANEL::PREVIEW && !IsComposition(s.page) && s.page != TOOL_PAGE::EFFECT);

	layout.panelSubmitted = true;

	const bool visible = ImGui::Begin(name.c_str(), &open, menu ? ImGuiWindowFlags_MenuBar : 0);
	layout.anyOpen |= open;

	if (focus)
	{
		// 첫 프레임에는 나머지 탭이 아직 생성 중이라 ImGui가 마지막 탭을 선택한다.
		// 다음 프레임에 한 번 더 요청하고, 이후에는 사용자가 선택한 탭을 그대로 둔다.
		auto* window = ImGui::GetCurrentWindow();

		if (window->DockNode && window->DockNode->TabBar)
		{
			window->DockNode->TabBar->NextSelectedTabId = window->TabId;
		}

		if (!layout.place || !InTabGroup(layout, slot))
		{
			layout.focus = PANEL::COUNT;
		}
	}

	if (!visible)
	{
		return false;
	}

	if (menu && ImGui::BeginMenuBar())
	{
		DrawWindowMenu(s);

		if (slot == PANEL::TIMELINE && layout.clientConnected)
		{
			ImGui::Checkbox("Client Preview", &layout.clientPreview);
		}

		ImGui::EndMenuBar();
	}

	return true;
}

void EndPanel(Studio& s)
{
	if (s.windows.panelSubmitted)
	{
		ImGui::End();
		s.windows.panelSubmitted = false;
	}
}

void MarkPreview(Studio& s, ImVec2 topLeft, ImVec2 size)
{
	// 다중 뷰포트의 ImGui 좌표는 바탕화면 절대 좌표다. 해당 스왑 체인 안의 픽셀만 후처리한다.
	const auto* viewport = ImGui::GetWindowViewport();
	const ImVec2 lo = ImGui::GetWindowDrawList()->GetClipRectMin();
	const ImVec2 hi = ImGui::GetWindowDrawList()->GetClipRectMax();
	const float left = max(topLeft.x, lo.x), top = max(topLeft.y, lo.y);
	const float width = min(topLeft.x + size.x, hi.x) - left;
	const float height = min(topLeft.y + size.y, hi.y) - top;

	if (width > 0 && height > 0)
	{
		s.windows.previewViewport = viewport->ID;
		s.preview = {left - viewport->Pos.x, top - viewport->Pos.y, width, height, 0, 1};
	}
}

NS_END
