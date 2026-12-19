#include "FieldPreview.h"
#include "Studio.h"
#include "ClientEditor.h"
#include "EditorSession.h"
#include "GameInstance.h"
#include "Navigation.h"
#include "MapData.h"
#include "imgui.h"

NS_BEGIN(DnfStudio)

static bool Open_Floor(const Shared::S2C_STATE& State, int iPracticeGate)
{
	// GameRoom::Start_Stage와 같은 예외다. 연습 관문은 vault의 복제본을 사용한다.
	return State.practice || State.map == "arena" || State.venus.gate ||
		State.map == "harbor" || (State.paradox && State.paradox->gate) || (State.map == "vault" && iPracticeGate > 0);
}

optional<FIELD_VIEW> Read_FieldView()
{
	const auto* pLevel = dynamic_cast<const Client::CLevelWorld*>(Engine::CGameInstance::Get().Get_CurrentLevel());

	if (!pLevel)
	{
		return nullopt;
	}

	const auto* pState = Client::IGameSession::Get().Get_Replication().Get_State();

	if (!pState)
	{
		return nullopt;
	}

	const auto Feet = pLevel->Get_ActorFeet(pState->me);

	if (!Feet)
	{
		return nullopt;
	}

	const auto* pSession = CClientEditor::Get().Get_Session();

	return FIELD_VIEW{pLevel, pState, *Feet, Open_Floor(*pState, pSession ? pSession->Get_BossIndex() : 0)};
}

// 1280×720 카메라 투영을 마친 발을 받는다. 오른쪽에 배우와 전방 여유가 없으면 왼쪽을 쓴다.
Engine::float2_t Preview_Feet(Engine::float2_t vPlayer, float fZoom)
{
	const float fDistance = min(210.f, 150.f * fZoom);
	const float fAhead = min(340.f, 250.f * fZoom);
	const float x = vPlayer.x + fDistance + fAhead <= 1280.f ? vPlayer.x + fDistance : vPlayer.x - fDistance;
	return {x, vPlayer.y};
}

static Server::CNavigation Read_Grid(const FIELD_VIEW& View)
{
	Server::CNavigation Grid;

	if (View.bOpen)
	{
		Grid.Load(vector<string>(Shared::g_iMapHeight, string(Shared::g_iMapWidth, '.')));
	}
	else
	{
		Grid.Load(View.pLevel->Get_MapRows(View.pState->map));
	}

	return Grid;
}

void Draw_NavigationControls(Studio& Doc)
{
	auto& Layout = Doc.windows;
	ImGui::Checkbox("Show Navigation", &Layout.bNavigation);
	ImGui::SetItemTooltip("현재 필드의 이동 가능 영역과 벽, 보간된 발 위치를 표시합니다.");

	if (!Layout.bNavigation)
	{
		return;
	}

	const auto View = Read_FieldView();

	if (!View)
	{
		ImGui::TextDisabled("마을이나 전투 필드에서 표시됩니다.");
		return;
	}

	const auto Grid = Read_Grid(*View);
	int iWalkable = 0;

	for (int y = 0; y < Grid.Height(); ++y)
	{
		for (int x = 0; x < Grid.Width(); ++x)
		{
			iWalkable += Grid.Walkable({x, y}) ? 1 : 0;
		}
	}

	ImGui::Text("%s   %d × %d   (%.2f, %.2f)", View->pState->map.c_str(), Grid.Width(), Grid.Height(),
		(View->vFeet.x - 65.f) / 50.f, (View->vFeet.y - 265.f) / 30.f);
	ImGui::TextColored({.28f, .98f, .63f, 1}, "통행 %d", iWalkable);
	ImGui::SameLine();
	ImGui::TextColored({1.f, .49f, .21f, 1}, "차단 %d", Grid.Width() * Grid.Height() - iWalkable);
	ImGui::SameLine();
	ImGui::Checkbox("벽만", &Layout.bBlockedOnly);
	ImGui::SetNextItemWidth(-1);
	ImGui::SliderInt("##radius", &Layout.iGridRadius, 1, 24, "표시 범위 %d칸", ImGuiSliderFlags_AlwaysClamp);
}

void Draw_Navigation(const Studio& Doc)
{
	if (!Doc.windows.bNavigation || !Doc.windows.clientConnected)
	{
		return;
	}

	const auto View = Read_FieldView();

	if (!View)
	{
		return;
	}

	const auto Grid = Read_Grid(*View);
	const auto& Camera = View->pLevel->Get_FieldCamera();
	const auto Area = Engine::CGameInstance::Get().Get_Viewport();

	const auto* pViewport = ImGui::GetMainViewport();
	auto* pDraw = ImGui::GetBackgroundDrawList(ImGui::GetMainViewport());
	const ImVec2 Top{pViewport->Pos.x + Area.TopLeftX, pViewport->Pos.y + Area.TopLeftY};
	const auto Project = [&](Engine::float2_t vWorld)
	{
		const auto vPoint = Camera.World_ToCanvas(vWorld);

		return ImVec2{Top.x + vPoint.x * Area.Width / 1280.f, Top.y + vPoint.y * Area.Height / 720.f};
	};

	pDraw->PushClipRect(Top, {Top.x + Area.Width, Top.y + Area.Height}, true);

	for (int y = 0; y < Grid.Height(); ++y)
	{
		for (int x = 0; x < Grid.Width(); ++x)
		{
			const bool bWalkable = Grid.Walkable({x, y});
			const float fLeft = 40.f + 50.f * x, fTop = 250.f + 30.f * y;

			if ((Doc.windows.bBlockedOnly && bWalkable) ||
				abs(int(floor((View->vFeet.x - 40.f) / 50.f)) - x) > Doc.windows.iGridRadius ||
				abs(int(floor((View->vFeet.y - 250.f) / 30.f)) - y) > Doc.windows.iGridRadius)
			{
				continue;
			}

			const auto A = Project({fLeft, fTop}), B = Project({fLeft + 50, fTop + 30});
			pDraw->AddRectFilled(A, B, bWalkable ? IM_COL32(18, 211, 140, 27) : IM_COL32(255, 94, 28, 108));
			pDraw->AddRect(A, B, bWalkable ? IM_COL32(89, 255, 171, 113) : IM_COL32(255, 154, 51, 235));
		}
	}

	pDraw->AddCircleFilled(Project(View->vFeet), 5.f, IM_COL32(255, 242, 121, 255));
	pDraw->PopClipRect();
}

void Check_FieldPreview()
{
	Shared::S2C_STATE State;
	State.map = "vault";

	if (Open_Floor(State, 0) || !Open_Floor(State, 2))
	{
		throw runtime_error("일반 레이드와 관문 바닥 구분 실패");
	}

	State.map = "reef";
	State.practice = true;

	const auto Grid = Read_Grid({nullptr, &State, {}, Open_Floor(State, 0)});

	if (!Grid.Walkable({0, 0}) || !Grid.Walkable({23, 11}) || Grid.Walkable({24, 11}))
	{
		throw runtime_error("수련장 통행 범위 오류");
	}
}

NS_END
