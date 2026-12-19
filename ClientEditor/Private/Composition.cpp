#include "Composition.h"

NS_BEGIN(DnfStudio)

int RowIndex(string_view kind)
{
	if (kind == "scene")
	{
		return 0;
	}

	if (kind == "cinematic")
	{
		return 1;
	}

	for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
	{
		if (kind == lanes[i].kind)
		{
			return i;
		}
	}

	return -1;
}

NS_BEGIN(CompositionTimeline)

int Milliseconds(int iTick)
{
	return iTick * Dnf::MillisecondsPerTick;
}

void TIME_SCALE::Draw_Zoom()
{
	ImGui::SetNextItemWidth(min(150.f, max(70.f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("Zoom").x - 8.f)));
	if (ImGui::SliderFloat("Zoom", &fPixelsPerSecond, 1.f, 500.f, "%.1f px/s", ImGuiSliderFlags_AlwaysClamp))
	{
		bFitRequested = false;
	}
	ImGui::SetItemTooltip("1초의 표시 폭 · Ctrl+휠로 확대/축소 · Fit으로 전체 보기");
}

bool TIME_SCALE::Wheel(float fDelta)
{
	if (!ImGui::GetIO().KeyCtrl || fDelta == 0.f || ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		return false;
	}

	const float previous = fPixelsPerSecond;
	fPixelsPerSecond = clamp(previous * (fDelta > 0.f ? 1.25f : .8f), 1.f, 500.f);
	bFitRequested = false;

	// 다음 프레임에 커서 아래의 시각이 같은 자리에 남도록 가로 스크롤도 함께 옮긴다.
	const float width = ImGui::GetWindowWidth();
	const float anchor = max(0.f, ImGui::GetMousePos().x - ImGui::GetWindowPos().x - LabelWidth(width));
	ImGui::SetScrollX(max(0.f, (ImGui::GetScrollX() + anchor) * fPixelsPerSecond / previous - anchor));
	return true;
}

float TIME_SCALE::Resolve(float fTrackWidth, float fSeconds)
{
	// 최초 표시 또는 명시적인 Fit에서만 폭을 읽는다. 도킹 도중 너비가 0인 프레임은 건너뛴다.
	if (bFitRequested && fTrackWidth > 1.f && fSeconds > 0.f)
	{
		fPixelsPerSecond = clamp(fTrackWidth / fSeconds, 1.f, 500.f);
		bFitRequested = false;
	}
	return fPixelsPerSecond;
}

float LabelWidth(float fTotalWidth)
{
	return min(fTotalWidth * .45f, max(180.f, ImGui::CalcTextSize("Scene Profile").x + ImGui::GetFrameHeight() + 12.f));
}

float BoxHeight()
{
	return ceil(max(22.f, ImGui::GetTextLineHeight() + 2.f * max(1.f, ImGui::GetStyle().FramePadding.y)));
}

float RowHeight()
{
	return ceil(max(24.f, BoxHeight() + max(2.f, ImGui::GetStyle().ItemSpacing.y)));
}

float RulerHeight()
{
	return ceil(max(24.f, ImGui::GetTextLineHeight() + 6.f));
}

ImU32 TrackColor(string_view kind, bool label)
{
	switch (Track_Of(kind))
	{
	case COMPOSITION_TRACK::ANIMATION: return label ? AnimationLabel : AnimationColor;
	case COMPOSITION_TRACK::LOGIC: return label ? LogicLabel : LogicColor;
	case COMPOSITION_TRACK::SCENE_PROFILE: return label ? SceneLabel : SceneColor;
	default: break;
	}
	return label ? EffectLabel : EffectColor;
}

void Draw_Label(ImDrawList* pDraw, ImVec2 Corner, float fWidth, float fHeight,
					   const char* pText, ImU32 Color)
{
	pDraw->PushClipRect(Corner, {Corner.x + fWidth, Corner.y + fHeight}, true);

	const float y = Corner.y + (fHeight - ImGui::GetTextLineHeight()) * .5f;
	pDraw->AddText({Corner.x + 4.f, y}, Color, pText);
	pDraw->PopClipRect();
}

void Draw_Lane(ImDrawList* pDraw, size_t iLane, ImVec2 Corner, float fWidth,
					  float fLabels, float fHeight, ImU32 labelColor, const char* pTitle)
{
	const ImU32 Background = iLane % 2 ? IM_COL32(31, 34, 41, 255) : IM_COL32(38, 41, 49, 255);
	pDraw->AddRectFilled(Corner, {Corner.x + fWidth, Corner.y + fHeight}, Background);
	pDraw->AddLine(Corner, {Corner.x + fWidth, Corner.y}, IM_COL32(64, 68, 76, 255));

	pDraw->AddLine({Corner.x + fLabels, Corner.y}, {Corner.x + fLabels, Corner.y + fHeight}, IM_COL32(64, 68, 76, 255));
	const auto& Lane = lanes.at(iLane);

	Draw_Label(pDraw, Corner, fLabels, fHeight, pTitle ? pTitle : Lane.label, labelColor ? labelColor : TrackColor(Lane.kind, true));
}

void Draw_Ruler(ImDrawList* pDraw, ImVec2 Origin, float fLabelWidth, float fHeight,
					   float fBottom, int iDuration, float fPixelsPerTick, float fUnitsPerSecond)
{
	if (fPixelsPerTick <= 0.f || iDuration < 1 || fUnitsPerSecond <= 0.f)
	{
		return;
	}

	const float fLeft = Origin.x + fLabelWidth;
	const float fRight = fLeft + fPixelsPerTick * iDuration;
	const float fTop = Origin.y + fHeight;
	pDraw->AddRectFilled(Origin, {fRight, fTop}, IM_COL32(31, 34, 40, 255));
	Draw_Label(pDraw, Origin, fLabelWidth, fHeight, "0  Timeline", ImGui::GetColorU32(ImGuiCol_TextDisabled));

	const float fPixelsPerSecond = fPixelsPerTick * fUnitsPerSecond;
	const float fPixelsPerMs = fPixelsPerSecond * .001f;
	int iStep = fPixelsPerSecond >= 180.f ? 500 : 1000;
	const int iDurationMs = int(round(iDuration * 1000. / fUnitsPerSecond));
	const string widest = to_string(iDurationMs) + " ms";
	const float fMinSpace = max(64.f, ImGui::CalcTextSize(widest.c_str()).x + 5.f);

	while (iStep * fPixelsPerMs < fMinSpace)
	{
		iStep *= 2;
	}

	pDraw->PushClipRect({fLeft, Origin.y}, {fRight, fBottom}, true);

	const float fFrom = clamp((pDraw->GetClipRectMin().x - fLeft) / fPixelsPerMs, 0.f, float(iDurationMs));
	const float fTo = clamp((pDraw->GetClipRectMax().x - fLeft) / fPixelsPerMs, 0.f, float(iDurationMs));

	for (int iMs = int(fFrom) / iStep * iStep; iMs <= int(fTo); iMs += iStep)
	{
		const float x = fLeft + iMs * fPixelsPerMs;
		pDraw->AddLine({x, Origin.y}, {x, fTop}, IM_COL32(91, 96, 108, 255));
		char szTime[24]{};

		snprintf(szTime, sizeof(szTime), "%d ms", iMs);
		pDraw->AddText({x + 3.f, Origin.y + 3.f}, IM_COL32(200, 204, 212, 255), szTime);
	}

	pDraw->PopClipRect();
}

void Draw_Bar(ImDrawList* pDraw, int iLane, ImVec2 Begin, ImVec2 End,
					 const char* pLabel, bool bSelected, bool bEditable, ImU32 boxColor)
{
	if (End.x <= Begin.x || End.y <= Begin.y)
	{
		return;
	}

	pDraw->AddRectFilled(Begin, End, boxColor ? boxColor : lanes.at(iLane).color, 3.f);

	if (bSelected)
	{
		pDraw->AddRect(Begin, End, SelectedColor, 3.f, 0, 2.f);
	}

	// 길이를 바꿀 수 있는 액션 편집 창에만 양 끝 손잡이를 표시한다.
	if (bEditable)
	{
		const float fInset = min(3.f, (End.x - Begin.x) * .25f);

		for (float x : {Begin.x + fInset, End.x - fInset})
		{
			pDraw->AddLine({x, Begin.y + 3.f}, {x, End.y - 3.f}, IM_COL32_WHITE);
		}
	}

	const float fPadding = bEditable ? 7.f : 4.f;

	if (End.x - Begin.x > fPadding * 2 && End.y - Begin.y >= ImGui::GetTextLineHeight())
	{
		const float y = Begin.y + (End.y - Begin.y - ImGui::GetTextLineHeight()) * .5f;
		pDraw->PushClipRect({Begin.x + fPadding, Begin.y}, {End.x - fPadding, End.y}, true);
		pDraw->AddText({Begin.x + fPadding, y}, IM_COL32(247, 247, 249, 255), pLabel);
		pDraw->PopClipRect();
	}
}

void Draw_Cursor(ImDrawList* pDraw, float x, float fTop, float fBottom)
{
	pDraw->AddLine({x, fTop}, {x, fBottom}, CursorColor, 1.5f);
}

NS_END

NS_END
