#include "Studio.h"
#include "Resources.h"
#include "EffectStyle.h"

NS_BEGIN(DnfStudio)

// 상세 창은 한 합성본의 수치만 바꾼다. 원본의 시트, 프레임 목록, 스킬 연결은 그대로 보존한다.
// 화면을 열기만 해도 기본값이 저장되면 이전 문서가 전부 변경된 것으로 보이므로 실제 편집 시점에만 호출한다.
static Json Style_Row(const DnfTools::EFFECT_STYLE& style)
{
	return {
		{"x", style.x}, {"y", style.y}, {"rotation", style.rotation},
		{"scaleX", style.scaleX}, {"scaleY", style.scaleY},
		{"velocityX", style.velocityX}, {"velocityY", style.velocityY},
		{"delay", style.delay}, {"lifetime", style.lifetime}, {"dissolve", style.dissolve},
		{"color", style.color}, {"visible", style.visible}, {"pass", style.pass}
	};
}

static void Commit_Style(Studio& s, const string& id, const Json& Row)
{
	if (Row.is_null())
	{
		auto Entries = s.game.find("effectStyles");

		if (Entries != s.game.end())
		{
			Entries->erase(id);

			if (Entries->empty())
			{
				s.game.erase(Entries);
			}
		}
	}
	else
	{
		s.game["effectStyles"][id] = Row;
	}

	s.resourceIndex->StyleDrafts.erase(id);
	s.dirtyGame = true;
}

static void StoreStyle(Studio& s, const string& id, const DnfTools::EFFECT_STYLE& style, bool bReset = false)
{
	auto& Index = *s.resourceIndex;
	Index.clips.at(id).Style = style;

	const Json Row = bReset ? Json{} : Style_Row(style);

	if (Index.bDraftMode || Index.StyleDrafts.contains(id))
	{
		Index.StyleDrafts[id] = Row;
	}
	else
	{
		Commit_Style(s, id, Row);
	}
}

Json Preview_Game(const Studio& s)
{
	Json Copy = s.game;

	for (const auto& [ID, Row] : s.resourceIndex->StyleDrafts)
	{
		if (!Row.is_null())
		{
			Copy["effectStyles"][ID] = Row;
		}
		else if (Copy.contains("effectStyles"))
		{
			Copy.at("effectStyles").erase(ID);
		}
	}

	if (Copy.contains("effectStyles") && Copy.at("effectStyles").empty())
	{
		Copy.erase("effectStyles");
	}

	return Copy;
}

static bool EditPair(const char* label, float& x, float& y, float speed, float low, float high)
{
	// 멤버 두 개가 메모리에 연속 배치된다는 가정 없이 ImGui가 요구하는 배열로 전달한다.
	float values[] = {x, y};

	if (!ImGui::DragFloat2(label, values, speed, low, high, "%.2f", ImGuiSliderFlags_AlwaysClamp))
	{
		return false;
	}

	x = values[0];
	y = values[1];

	return true;
}

static bool EditTransform(DnfTools::EFFECT_STYLE& style)
{
	if (!ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen))
	{
		return false;
	}

	bool changed = EditPair("Position", style.x, style.y, .5f, -4096, 4096);
	changed |= ImGui::DragFloat("Rotation", &style.rotation, .5f, -360, 360, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
	changed |= EditPair("Scaling", style.scaleX, style.scaleY, .01f, .01f, 8);
	changed |= EditPair("Velocity", style.velocityX, style.velocityY, .5f, -4096, 4096);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("1280×720 기준 초당 이동 픽셀입니다. 오른쪽과 아래가 양수입니다.");
	}

	return changed;
}

static bool EditTiming(DnfTools::EFFECT_STYLE& style)
{
	if (!ImGui::CollapsingHeader("Timing", ImGuiTreeNodeFlags_DefaultOpen))
	{
		return false;
	}

	bool changed = ImGui::DragFloat("Life Time", &style.lifetime, .01f, 0, 60, "%.3f s", ImGuiSliderFlags_AlwaysClamp);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("0이면 원본 클립 끝까지 표시합니다. 서버 판정 시간은 바뀌지 않습니다.");
	}

	changed |= ImGui::DragFloat("Start Delay", &style.delay, .01f, 0, 60, "%.3f s", ImGuiSliderFlags_AlwaysClamp);
	changed |= ImGui::DragFloat("Dissolve Start", &style.dissolve, .01f, 0, 1, "%.3f", ImGuiSliderFlags_AlwaysClamp);

	return changed;
}

static bool EditColor(DnfTools::EFFECT_STYLE& style)
{
	if (!ImGui::CollapsingHeader("Color / Shader Pass", ImGuiTreeNodeFlags_DefaultOpen))
	{
		return false;
	}

	bool changed = ImGui::ColorEdit4("RGBA", style.color.data());
	changed |= ImGui::Checkbox("Visible", &style.visible);

	const char* passes[] = {"inherit", "alpha", "additive"};
	int index = style.pass == "additive" ? 2 : (style.pass == "alpha" ? 1 : 0);

	if (ImGui::Combo("Pass", &index, "Inherit\0Alpha\0Additive\0"))
	{
		style.pass = passes[index];
		changed = true;
	}

	return changed;
}

bool Draw_ElementPreview(DnfTools::EFFECT_STYLE& Style)
{
	ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * .63f);
	bool bChanged = EditTransform(Style);
	bChanged |= EditTiming(Style);
	bChanged |= EditColor(Style);
	ImGui::PopItemWidth();
	return bChanged;
}

bool DrawEffectSettings(Studio& s, const string& id)
{
	auto& Index = *s.resourceIndex;
	auto& Drafts = Index.StyleDrafts;
	bool bRefresh = false;
	ImGui::PushID(id.c_str());
	ImGui::SeparatorText("Editing Session");
	ImGui::Checkbox("초안만 미리보기", &Index.bDraftMode);

	if (Drafts.contains(id))
	{
		ImGui::TextWrapped("현재 클립은 초안입니다. Apply하면 편집 문서에 반영됩니다.");

		if (ImGui::Button("Apply"))
		{
			Commit_Style(s, id, Drafts.at(id));
		}

		ImGui::SameLine();

		if (ImGui::Button("Revert Detail"))
		{
			Index.clips.at(id).Style = DnfTools::ReadEffectStyle(s.game, id);
			Drafts.erase(id);
			bRefresh = true;
		}
	}

	if (!Drafts.empty())
	{
		ImGui::TextWrapped("미적용 %d개 · 상단 저장과 게시에서 제외됩니다.", int(Drafts.size()));

		if (!Index.showcase && ImGui::BeginCombo("##drafts", "다른 초안 찾기"))
		{
			for (const auto& [ID, Row] : Drafts)
			{
				if (ImGui::Selectable(ID.c_str(), ID == id))
				{
					s.ownerFilter = AssetOwner(s, ID);
					s.SelectAsset(ID);
				}
			}

			ImGui::EndCombo();
		}
	}

	if (ImGui::Button("Save"))
	{
		if (Drafts.contains(id))
		{
			Commit_Style(s, id, Drafts.at(id));
		}

		s.Save();
	}

	ImGui::SameLine();

	// 합성본의 재시작은 개별 시트의 시계 대신 Effect Sequencer를 사용한다.
	if (!Index.showcase)
	{
		if (ImGui::Button("Restart"))
		{
			auto& preview = Index.EffectPreview;
			preview.iFrame = 0;
			preview.dSeconds = 0.;
			preview.bActionTime = false;
			preview.bPlaying = true;
			preview.strSolo.clear();
		}
		ImGui::SameLine();
	}

	// 판단 1. 현재 ID의 덮어쓰기만 제거한다. 동일한 문서의 다른 클립 수정과 패턴 연결은 보존한다.
	auto entries = s.game.find("effectStyles");
	ImGui::BeginDisabled(!Drafts.contains(id) && (entries == s.game.end() || !entries->contains(id)));

	if (ImGui::Button("Reset Style"))
	{
		StoreStyle(s, id, {}, true);
		bRefresh = true;
	}

	ImGui::EndDisabled();
	ImGui::TextWrapped("%s", id.c_str());
	ImGui::TextWrapped("%s", s.status.c_str());

	auto style = s.resourceIndex->clips.at(id).Style;
	if (Draw_ElementPreview(style))
	{
		StoreStyle(s, id, style);
		bRefresh = true;
	}

	ImGui::PopID();
	return bRefresh;
}

NS_END
