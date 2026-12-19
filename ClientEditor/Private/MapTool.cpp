#include "MapTool.h"

NS_BEGIN(DnfStudio)

static ImVec2 Get_ScreenPoint(const MAP_CANVAS& Canvas, double fColumn, double fRow)
{
	const MAP_POINT Point = Project_Cell({fColumn, fRow}, Canvas.bDiamond);

	return {Canvas.vOrigin.x + Canvas.fScale * static_cast<float>(Point.fX),
			Canvas.vOrigin.y + Canvas.fScale * static_cast<float>(Point.fY)};
}

static bool Can_EditSpawns(const string& strMap)
{
	return strMap == "reef" || strMap == "ruins";
}

static void Draw_Detail(Studio& Document, MAP_VIEW& View)
{
	auto& Maps = Document.game.at("maps");
	ImGui::SeparatorText("Map Detail");
	ImGui::SetNextItemWidth(-1.f);

	const auto& strName = Maps.at(Document.selectedMap).at("name").get_ref<const string&>();

	if (ImGui::BeginCombo("##Stage", strName.c_str()))
	{
		for (const auto& [strID, Map] : Maps.items())
		{
			if (ImGui::Selectable(Map.at("name").get_ref<const string&>().c_str(), strID == Document.selectedMap))
			{
				Document.selectedMap = strID;
				View.iLastFrame = -1;
				View.eBrush = MAP_BRUSH::WALKABILITY;
			}
		}

		ImGui::EndCombo();
	}

	if (ImGui::RadioButton("마름모 격자", View.bDiamond))
	{
		View.bDiamond = true;
	}

	ImGui::SameLine();

	if (ImGui::RadioButton("실제 배치", !View.bDiamond))
	{
		View.bDiamond = false;
	}

	// 두 체크 상자는 같은 bool을 반대로 보여 준다. 둘 다 켜지거나 모두 꺼질 수 없다.
	ImGui::SeparatorText("이동 영역");

	if (ImGui::Checkbox("이동 가능", &View.bWalkable))
	{
		View.eBrush = MAP_BRUSH::WALKABILITY;
	}

	bool bBlocked = !View.bWalkable;

	if (ImGui::Checkbox("이동 불가능", &bBlocked))
	{
		View.bWalkable = !bBlocked;
		View.eBrush = MAP_BRUSH::WALKABILITY;
	}

	if (ImGui::RadioButton("영역 칠하기", View.eBrush == MAP_BRUSH::WALKABILITY))
	{
		View.eBrush = MAP_BRUSH::WALKABILITY;
	}

	if (Can_EditSpawns(Document.selectedMap))
	{
		ImGui::SeparatorText("몬스터 배치");

		if (ImGui::RadioButton("고블린", View.eBrush == MAP_BRUSH::CRAB))
		{
			View.eBrush = MAP_BRUSH::CRAB;
		}

		if (ImGui::RadioButton("고블린 궁수", View.eBrush == MAP_BRUSH::WISP))
		{
			View.eBrush = MAP_BRUSH::WISP;
		}

		if (ImGui::RadioButton("몬스터 제거", View.eBrush == MAP_BRUSH::ERASE))
		{
			View.eBrush = MAP_BRUSH::ERASE;
		}
	}
	else
	{
		View.eBrush = MAP_BRUSH::WALKABILITY;
	}

	ImGui::Separator();

	if (ImGui::Button("통합 리소스에서 맵 열기", {-1.f, 0.f}))
	{
		Document.focusMapResource = true;
		Document.effectsOnly = false;
		Document.page = TOOL_PAGE::RESOURCES;
	}

	if (ImGui::Button("Save · 저작본 저장", {-1.f, 0.f}))
	{
		Document.Save();
	}

	if (ImGui::Button("저장 후 Cook", {-1.f, 0.f}))
	{
		Document.Cook();
	}

	ImGui::TextWrapped(
		"저장은 편집 중인 모든 문서에 적용됩니다. Cook 후 서버와 클라이언트를 다시 시작하면 반영됩니다.");
}

static void Edit_Canvas(Studio& Document, MAP_VIEW& View, MAP_POINT Cell)
{
	// ImGui가 캔버스에서 시작한 왼쪽 버튼 입력만 추적한다. 드래그 도중 창을 벗어나도
	// 마지막 구간은 격자 가장자리까지 칠하고, 다시 들어올 때 바깥 구간을 연결하지 않는다.
	if (!ImGui::IsItemActive() && !ImGui::IsItemDeactivated())
	{
		View.iLastFrame = -1;
		return;
	}

	auto& Map = Document.game.at("maps").at(Document.selectedMap);

	if (View.eBrush != MAP_BRUSH::WALKABILITY)
	{
		if (ImGui::IsItemActivated() && Can_EditSpawns(Document.selectedMap))
		{
			Document.dirtyGame |= Edit_Spawn(Map, Cell, View.eBrush);
		}

		return;
	}

	const int32_t iFrame = ImGui::GetFrameCount();
	const bool bContinue = !ImGui::IsItemActivated() && View.iLastFrame == iFrame - 1;
	Document.dirtyGame |= Paint_Path(Map, bContinue ? View.Previous : Cell, Cell, View.bWalkable);
	View.Previous = Cell;
	View.iLastFrame = Is_InsideGrid(Cell) && ImGui::IsItemActive() ? iFrame : -1;
}

static void Draw_Background(Studio& Document, const MAP_CANVAS& Canvas, ImVec2 vEnd)
{
	auto* pDraw = ImGui::GetWindowDrawList();
	pDraw->AddRectFilled(Canvas.vOrigin, vEnd, IM_COL32(19, 26, 35, 255));
	auto* pTexture = Document.Texture("Map/" + Document.selectedMap + ".png");

	if (!pTexture)
	{
		return;
	}

	const auto iTexture = static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(pTexture));

	if (!Canvas.bDiamond)
	{
		pDraw->AddImage(iTexture, Canvas.vOrigin, vEnd);
		return;
	}

	// 실제 게임에서 밟는 사각형만 격자와 같은 네 꼭짓점으로 투영한다.
	// 두 보기에서 같은 칸을 선택하면 같은 배경 픽셀에 대응한다.
	constexpr int32_t iWidth = Shared::g_iMapWidth;
	constexpr int32_t iHeight = Shared::g_iMapHeight;
	const MAP_POINT Start = Project_Cell({0, 0}, false);
	const MAP_POINT End = Project_Cell({iWidth, iHeight}, false);
	const ImVec2 vMin{float(Start.fX / 1280.), float(Start.fY / 720.)};
	const ImVec2 vMax{float(End.fX / 1280.), float(End.fY / 720.)};
	pDraw->AddImageQuad(iTexture, Get_ScreenPoint(Canvas, 0, 0), Get_ScreenPoint(Canvas, iWidth, 0),
						Get_ScreenPoint(Canvas, iWidth, iHeight), Get_ScreenPoint(Canvas, 0, iHeight), vMin,
						{vMax.x, vMin.y}, vMax, {vMin.x, vMax.y});
}

static void Draw_Grid(const Json& Map, const MAP_CANVAS& Canvas, MAP_POINT Hover)
{
	auto* pDraw = ImGui::GetWindowDrawList();

	for (int32_t iY = 0; iY < Shared::g_iMapHeight; ++iY)
	{
		const auto& strRow = Map.at("rows").at(iY).get_ref<const string&>();

		for (int32_t iX = 0; iX < Shared::g_iMapWidth; ++iX)
		{
			const auto A = Get_ScreenPoint(Canvas, iX, iY);
			const auto B = Get_ScreenPoint(Canvas, iX + 1, iY);
			const auto C = Get_ScreenPoint(Canvas, iX + 1, iY + 1);
			const auto D = Get_ScreenPoint(Canvas, iX, iY + 1);
			const bool bSelected = Hover.fX >= iX && Hover.fX < iX + 1 && Hover.fY >= iY && Hover.fY < iY + 1;
			pDraw->AddQuadFilled(A, B, C, D,
								 strRow.at(iX) == '#' ? IM_COL32(228, 56, 54, 184) : IM_COL32(29, 172, 138, 54));
			pDraw->AddQuad(A, B, C, D, bSelected ? IM_COL32_WHITE : IM_COL32(200, 241, 244, 109),
						   bSelected ? 2.5f : 1.f);
		}
	}

	pDraw->AddCircleFilled(Get_ScreenPoint(Canvas, 3.5, 6.5), 5.f, IM_COL32(65, 180, 255, 255));

	for (const auto& Spawn : Map.at("spawns"))
	{
		const auto vCenter =
			Get_ScreenPoint(Canvas, Spawn.at("x").get<int32_t>() + .5, Spawn.at("y").get<int32_t>() + .5);

		pDraw->AddCircleFilled(vCenter, 5.f, IM_COL32(255, 205, 61, 255));
	}
}

void DrawMapTool(Studio& Document)
{
	static MAP_VIEW View;

	if (!Document.game.at("maps").contains(Document.selectedMap))
	{
		Document.selectedMap = "dock";
	}

	if (BeginPanel(Document, PANEL::LIST))
	{
		Draw_Detail(Document, View);
	}

	EndPanel(Document);

	if (!BeginPanel(Document, PANEL::PREVIEW))
	{
		EndPanel(Document);
		return;
	}

	const auto& Map = Document.game.at("maps").at(Document.selectedMap);
	ImGui::Text("Map Tool    %s    %d × %d", Map.at("name").get_ref<const string&>().c_str(), Shared::g_iMapWidth,
				Shared::g_iMapHeight);
	ImGui::TextWrapped(View.eBrush == MAP_BRUSH::WALKABILITY
						   ? "왼쪽 버튼으로 드래그합니다. 시작점과 몬스터가 있는 칸은 막을 수 없습니다."
						   : "몬스터를 배치하거나 제거할 칸을 클릭합니다.");

	const ImVec2 vAvailable = ImGui::GetContentRegionAvail();
	const float fHeight = vAvailable.y - 3.f * ImGui::GetTextLineHeightWithSpacing();
	const float fWidth = max(1.f, min(vAvailable.x, max(300.f, fHeight * 16.f / 9.f)));
	const MAP_CANVAS Canvas{ImGui::GetCursorScreenPos(), fWidth / 1280.f, View.bDiamond};
	ImGui::InvisibleButton("##MapCanvas", {fWidth, 720.f * Canvas.fScale});

	const auto vMouse = ImGui::GetMousePos();
	const MAP_POINT Cell = Unproject_Point(
		{(vMouse.x - Canvas.vOrigin.x) / Canvas.fScale, (vMouse.y - Canvas.vOrigin.y) / Canvas.fScale},
		Canvas.bDiamond);
	const bool bHover = ImGui::IsItemHovered() && Is_InsideGrid(Cell);

	if (ImGui::IsMousePosValid(&vMouse))
	{
		Edit_Canvas(Document, View, Cell);
	}

	Draw_Background(Document, Canvas, ImGui::GetItemRectMax());
	Draw_Grid(Map, Canvas, bHover ? Cell : MAP_POINT{-1, -1});
	ImGui::TextColored({.37f, .95f, .78f, 1}, "이동 가능");
	ImGui::SameLine();
	ImGui::TextColored({1, .4f, .38f, 1}, "이동 불가능");
	ImGui::SameLine();
	ImGui::TextColored({.32f, .76f, 1, 1}, "시작점");
	ImGui::SameLine();
	ImGui::TextColored({1, .83f, .31f, 1}, "몬스터 %d", int(Map.at("spawns").size()));

	if (bHover)
	{
		const auto iColumn = static_cast<int32_t>(Cell.fX);
		const auto iRow = static_cast<int32_t>(Cell.fY);
		const auto& strRow = Map.at("rows").at(iRow).get_ref<const string&>();
		ImGui::Text("열 %d · 행 %d    %s", iColumn, iRow, strRow.at(iColumn) == '#' ? "이동 불가능" : "이동 가능");
	}

	EndPanel(Document);
}

NS_END
