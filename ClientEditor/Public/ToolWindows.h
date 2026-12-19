#pragma once

#include "CompositionWorkbenchTypes.h"
#include "imgui.h"

NS_BEGIN(DnfStudio)

struct Studio;
// 한 번에 한 작업만 게임에 미리보기를 보낸다. 열어 둔 나머지 작업은 탭으로 전환한다.
enum class TOOL_PAGE : int
{
	RESOURCES,
	EFFECT,
	ACTION,
	CONTENT,
	MAP,
	BOSS,
	HUB,
	COUNT
};

// 창의 역할은 탭을 옮겨도 유지된다. 게임창은 Client가 소유하고 ImGui 도킹 대상으로 등록하지 않는다.
enum class PANEL : unsigned
{
	LIST, FILES, DETAIL, EXTRA, TIMELINE, PREVIEW, RESOURCES, WORKBENCH, COUNT
};

// 한 편집 세션의 창 상태다. 파일을 다시 읽거나 도구를 이동해도 저작 문서와 독립적으로 유지한다.
struct TOOL_WINDOWS
{
	RECT Work{};
	float workDpi = 1.f;
	bool placeHub = true;
	static constexpr float DefaultFontPixels = 16.f;
	float fontPixels = DefaultFontPixels;
	TOOL_PAGE page = static_cast<TOOL_PAGE>(-1);
	array<bool, static_cast<size_t>(PANEL::COUNT)> open{};
	PANEL focus = PANEL::COUNT;
	bool reset = true;
	bool place = false;
	bool anyOpen = false;
	bool panelSubmitted = false;
	bool hub = true;
	bool clientPreview = true;
	bool bNavigation{}, bBlockedOnly{};
	int iGridRadius = 24;
	int iSpawnBoss = 3, iSpawnPattern{};
	// F1을 열고 직접 바꾼 선택만 시퀀서의 현재 커서보다 우선한다.
	bool bSpawnSelected{};
	bool bNearPlayer = true;
	bool bActionNearPlayer = true;
	bool bFieldOutput{};
	// 효과 편집기에서 돌아올 때 원래 문서와 자산 선택을 복원한다. 트랙을 복사하지 않는다.
	struct EFFECT_RETURN
	{
		TOOL_PAGE page{};
		string action, owner, asset;
		bool bMovies{};
	};
	optional<EFFECT_RETURN> effectReturn;
	bool bMovies{};
	// Preview Action에서 읽은 이번 프레임의 한 자세만 실제 화면에도 보낸다.
	string strPreviewMotion;
	double dPreviewSeconds{};
	float fPreviewSize{};
	bool clientConnected = false;
	bool profileRequest = false;
	bool profiler = false;
	bool focusProfiler = false;
	bool focusHub = true;
	bool reload = false;
	bool close = false;
	bool home = false;
	bool closeTool = false;
	array<bool, static_cast<size_t>(TOOL_PAGE::HUB)> tabs{};
	bool tabBar = false;
	ImGuiID previewViewport = 0;
	ImGuiID dock = 0;
};

void DrawOwnerFilter(Studio& s);
void BeginWorkspace(Studio& s);
void ShowPanel(Studio& s, PANEL slot);
bool BeginPanel(Studio& s, PANEL slot);
void EndPanel(Studio& s);
void MarkPreview(Studio& s, ImVec2 topLeft, ImVec2 size);
bool DrawEffectSettings(Studio& s, const string& id);
void DrawWindowMenu(Studio& s);
void DrawLauncher(Studio& s);
void Open_AllTools(Studio& s);
void Close_Tools(Studio& s, bool bAll);
void Draw_ToolTabs(Studio& s);
NS_END
