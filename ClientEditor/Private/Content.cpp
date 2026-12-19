#include "Studio.h"
#include "ItemWorkbench.h"
#include "ChatPanel.h"
#include "Shared_Defines.h"
#include "imgui.h"

NS_BEGIN(DnfStudio)

static bool Number(const char* name, Json& field, int lo, int hi)
{
	int value = field.get<int>();

	if (!ImGui::DragInt(name, &value, 1.f, lo, hi))
	{
		return false;
	}

	field = clamp(value, lo, hi);

	return true;
}

static void Layout(Studio& s)
{
	static int screen = 0, active = 0;
	static ImVec2 grab{};
	ImGui::RadioButton("마을 HUD", &screen, 0);
	ImGui::SameLine();
	ImGui::RadioButton("레이드 입장 창", &screen, 1);

	const char *hud[] = {"inventory", "armory", "shop"}, *gate[] = {"dungeon", "raid", "match"};
	auto names = screen ? gate : hud;
	auto& ui = s.game.at("ui");

	for (int i = 0; i < 3; ++i)
	{
		if (i)
		{
			ImGui::SameLine();
		}

		ImGui::RadioButton(names[i], &active, i);
	}

	const auto pos = ImGui::GetCursorScreenPos();
	float scale = min(ImGui::GetContentRegionAvail().x / 1280.f, .74f);
	ImVec2 size{scale * 1280, scale * 720};
	auto* dl = ImGui::GetWindowDrawList();
	ImGui::InvisibleButton("UI 배치 캔버스", size);

	if (!screen)
	{
		if (auto view = s.Texture("Map/dock.png"))
		{
			dl->AddImage((ImTextureID)(uintptr_t)view, pos, {pos.x + size.x, pos.y + size.y});
		}
	}
	else
	{
		dl->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, IM_COL32(23, 23, 30, 255));
	}

	auto m = ImGui::GetMousePos();
	float mx = (m.x - pos.x) / scale, my = (m.y - pos.y) / scale;
	static bool dragging = false;

	for (int i = 0; i < 3; ++i)
	{
		auto& widget = ui.at(names[i]);
		float x = widget.at("x"), y = widget.at("y"), w = widget.at("w"), h = widget.at("h");
		ImVec2 p{pos.x + x * scale, pos.y + y * scale}, q{p.x + w * scale, p.y + h * scale};
		const char* images[] = {"UI/HUD/bag.png", "UI/HUD/armory.png", "UI/HUD/sera.png"};
		string image = widget.value("image", string());

		if (image.empty())
		{
			image = screen ? "UI/Shop/npc-button.png" : images[i];
		}

		if (auto tx = s.Texture(image))
		{
			dl->AddImage((ImTextureID)(uintptr_t)tx, p, q);
		}

		dl->AddRect(p, q, i == active ? IM_COL32(250, 200, 80, 255) : IM_COL32_WHITE);

		if (ImGui::IsItemClicked() && mx >= x && mx < x + w && my >= y && my < y + h)
		{
			active = i;
			grab = {mx - x, my - y};
			dragging = true;
		}
	}

	auto& r = ui.at(names[active]);

	if (!ImGui::IsMouseDown(0))
	{
		dragging = false;
	}

	if (dragging && ImGui::IsMouseDragging(0))
	{
		r["x"] = clamp(int(round(mx - grab.x)), 0, 1280 - r.at("w").get<int>());
		r["y"] = clamp(int(round(my - grab.y)), 0, 720 - r.at("h").get<int>());
		s.dirtyGame = true;
	}

	for (auto k : {"x", "y", "w", "h"})
	{
		ImGui::PushItemWidth(115);
		s.dirtyGame |=
			Number(k, r.at(k), k[0] == 'w' || k[0] == 'h' ? 12 : 0, k[0] == 'y' || k[0] == 'h' ? 720 : 1280);
		ImGui::PopItemWidth();
		ImGui::SameLine();
	}

	ImGui::NewLine();

	if (ImGui::BeginCombo("UI 이미지", r.value("image", string("기본 이미지")).c_str()))
	{
		if (ImGui::Selectable("기본 이미지"))
		{
			r.erase("image");
			s.dirtyGame = true;
		}

		for (const auto& a : s.assets)
		{
			if (a.path.starts_with("UI/") && a.path.ends_with(".png") && ImGui::Selectable(a.path.c_str()))
			{
				r["image"] = a.path;
				s.dirtyGame = true;
			}
		}

		ImGui::EndCombo();
	}
}

// 한 줄의 글자 수와 발신 간격은 서버가 판정한다. 초 단위 값은 표시할 때만 계산하고 정수 틱을 저장한다.
static void Edit_ChatSettings(Studio& s)
{
	auto& chat = s.game.at("chat");
	ImGui::PushItemWidth(110.f);
	ImGui::SeparatorText("서버 · 발신 규칙");
	s.dirtyGame |= Number("최대 글자 수", chat.at("maxCharacters"), 1, 96);
	s.dirtyGame |= Number("발신 간격 (틱)", chat.at("cooldownTicks"), 0, 200);

	const int iTicks = chat.at("cooldownTicks").get<int>();
	constexpr int iTickRate = static_cast<int>(Shared::TICKS_PER_SECOND);
	ImGui::Text("서버 %d Hz  ·  %d틱 = %.2f초", iTickRate, iTicks, double(iTicks) / iTickRate);

	ImGui::SeparatorText("클라이언트 · 외부 채팅창");
	s.dirtyGame |= Number("창 너비 (px)", chat.at("width"), 280, 500);
	s.dirtyGame |= Number("글자 크기 (px)", chat.at("fontSize"), 14, 22);
	s.dirtyGame |= Number("보관할 메시지 수", chat.at("historyLimit"), 10, 200);
	ImGui::PopItemWidth();
	bool bShow = chat.at("showOnLogin").get<bool>();

	if (ImGui::Checkbox("로그인할 때 열기", &bShow))
	{
		chat.at("showOnLogin") = bShow;
		s.dirtyGame = true;
	}

	auto& Theme = chat.at("theme");
	ImGui::TextUnformatted("배경");
	ImGui::SameLine();

	if (ImGui::RadioButton("신전", Theme == "temple") && Theme != "temple")
	{
		Theme = "temple";
		s.dirtyGame = true;
	}

	ImGui::SameLine();

	if (ImGui::RadioButton("숲", Theme == "forest") && Theme != "forest")
	{
		Theme = "forest";
		s.dirtyGame = true;
	}

	ImGui::Separator();

	if (ImGui::Button("저작본 저장"))
	{
		s.Save();
	}

	ImGui::SameLine();

	if (ImGui::Button("저장 후 Cook"))
	{
		s.Cook();
	}

	ImGui::TextWrapped("저장하면 편집 중인 모든 문서에 반영됩니다. Cook 후 서버와 클라이언트를 다시 시작하세요.");
}

// 그리기 목록은 Studio가 보유한 텍스처를 한 프레임 빌린다. 원본 좌표를 보존해 좁은 패널에서만 축소한다.
static void Draw_ChatImage(Studio& s, const string& name, ImVec2 origin, float scale, RECT area)
{
	if (auto* pTexture = s.Texture("UI/Chat/" + name + ".png"))
	{
		const ImVec2 top{origin.x + area.left * scale, origin.y + area.top * scale};
		const ImVec2 bottom{origin.x + area.right * scale, origin.y + area.bottom * scale};
		ImGui::GetWindowDrawList()->AddImage((ImTextureID)(uintptr_t)pTexture, top, bottom);
	}
}

static void Draw_ChatPreview(Studio& s)
{
	const auto& chat = s.game.at("chat");
	const int width = chat.at("width").get<int>();
	const int fontSize = chat.at("fontSize").get<int>();
	const int height = chat.at("theme") == "forest" ? 531 : 480;
	ImGui::SeparatorText("외부 채팅창 미리보기");
	ImGui::TextWrapped("입력란에 마우스를 올리면 입력 중 표시를 확인할 수 있습니다.");

	const float scale = min(1.f, ImGui::GetContentRegionAvail().x / width);

	if (scale <= 0.f)
	{
		return;
	}

	// 판단 1. 실제 외부 창과 같은 배치 함수로 탭과 입력란을 구한다. 입력 상태는 저작 문서에 저장하지 않는다.
	Client::CHAT_LAYOUT layout;
	layout.Arrange(width, height, fontSize);

	const auto origin = ImGui::GetCursorScreenPos();
	ImGui::Dummy({width * scale, height * scale});

	const RECT full{0, 0, width, height};

	Draw_ChatImage(s, chat.at("theme").get_ref<const string&>(), origin, scale, full);
	Draw_ChatImage(s, "shade", origin, scale, full);
	Draw_ChatImage(s, "frame-top", origin, scale, {0, 0, width, 2});
	Draw_ChatImage(s, "frame-bottom", origin, scale, {0, height - 2, width, height});
	Draw_ChatImage(s, "tab-on", origin, scale, layout.All);
	Draw_ChatImage(s, "tab", origin, scale, layout.Mine);
	Draw_ChatImage(s, "new-message", origin, scale, layout.Latest);

	const auto& input = layout.Input;
	const bool focused = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(
		{origin.x + input.left * scale, origin.y + input.top * scale},
		{origin.x + input.right * scale, origin.y + input.bottom * scale});

	Draw_ChatImage(s, focused ? "input-focus" : "input", origin, scale, input);

	const LONG center = (input.top + input.bottom) / 2;

	Draw_ChatImage(s, "general", origin, scale, {19, center - 8, 54, center + 8});

	// 실제 채팅을 보내지 않고 글자 크기와 가독성을 확인할 수 있도록 샘플 한 줄만 그린다.
	auto* draw = ImGui::GetWindowDrawList();
	auto* font = ImGui::GetFont();
	constexpr ImU32 dark = IM_COL32(6, 24, 34, 255);
	draw->AddText(font, 14 * scale, {origin.x + 20 * scale, origin.y + 15 * scale}, dark, "전체 대화");
	draw->AddText(font, 14 * scale, {origin.x + 113 * scale, origin.y + 15 * scale}, dark, "내 발언");
	draw->AddText(font, fontSize * scale, {origin.x + 12 * scale, origin.y + (layout.Latest.top - fontSize - 8) * scale},
		IM_COL32(255, 218, 128, 255), "[브레이커] 안녕하세요!");
	draw->AddText(font, 13 * scale, {origin.x + 59 * scale, origin.y + (center - 7) * scale},
		IM_COL32_WHITE, focused ? "입력 중" : "Enter 키로 대화하기");
}

// 패널을 줄이면 설정 아래로 미리보기를 옮긴다. 두 경우 모두 방금 편집한 같은 문서를 읽는다.
static void Draw_Chat(Studio& s)
{
	if (ImGui::GetContentRegionAvail().x >= 680.f && ImGui::BeginTable("##Chat", 2))
	{
		ImGui::TableSetupColumn("설정", ImGuiTableColumnFlags_WidthFixed, 320.f);
		ImGui::TableSetupColumn("미리보기", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableNextColumn();
		Edit_ChatSettings(s);
		ImGui::TableNextColumn();
		Draw_ChatPreview(s);
		ImGui::EndTable();
		return;
	}

	Edit_ChatSettings(s);
	Draw_ChatPreview(s);
}

// 서버의 Read_Pilot과 같은 슬롯 순서로 저작 필드를 찾는다. 브레이커 Q만 K 트리에서 가져오고
// 공통 키에 들어가는 두 귀검사의 기술은 각 직업 배열을 그대로 사용한다.
static Json& Skill_Row(Json& Game, int iJob, int iSlot, const char* pBranch)
{
	auto& Job = Game.at("classes").at(iJob);

	if (iJob != 0)
	{
		return Job.at("skills").at(iSlot);
	}

	if (iSlot == 1)
	{
		return Game.at("tree").at(pBranch).at("skill");
	}

	if (iSlot < 3)
	{
		return Job.at("skills").at(iSlot);
	}

	if (iSlot <= 10)
	{
		return Game.at("extraSkills").at(iSlot - 3);
	}

	if (iSlot == 11)
	{
		return Game.at("neoAwakening");
	}

	return Job.at("additionalSkills").at(iSlot - 12);
}

static void Draw_Skills(Studio& Doc)
{
	auto* pState = ImGui::GetStateStorage();
	const auto JobKey = ImGui::GetID("##SkillJob");
	const auto BranchKey = ImGui::GetID("##Branch");
	int iJob = pState->GetInt(JobKey), iBranch = pState->GetInt(BranchKey);
	const char* Keys[] = {"Space", "Q", "Ctrl", "W", "E", "R", "A", "S", "D", "F", "G", "Alt", "T", "Y", "H"};
	const char* Branches[] = {"base", "focus", "surge"};

	for (int i = 0; i < 3; ++i)
	{
		if (i)
		{
			ImGui::SameLine();
		}

		const auto& Job = Doc.game.at("classes").at(i);
		ImGui::RadioButton(Job.at("name").get_ref<const string&>().c_str(), &iJob, i);
	}

	pState->SetInt(JobKey, iJob);

	if (iJob == 0)
	{
		ImGui::TextUnformatted("Q 분기");

		for (int i = 0; i < 3; ++i)
		{
			ImGui::SameLine();

			const auto& Node = Doc.game.at("tree").at(Branches[i]);
			ImGui::RadioButton(Node.at("name").get_ref<const string&>().c_str(), &iBranch, i);
		}

		pState->SetInt(BranchKey, iBranch);
	}

	if (ImGui::Button("저작본 저장"))
	{
		Doc.Save();
	}

	ImGui::SameLine();

	if (ImGui::Button("저장 후 Cook"))
	{
		Doc.Cook();
	}

	ImGui::SameLine();
	ImGui::TextWrapped("일반 전투 %lld Hz · 기본 키 기준 · 게시 후 새 서버와 클라이언트에서 확인", static_cast<long long>(Shared::TICKS_PER_SECOND));

	const auto Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable |
		ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX;

	if (!ImGui::BeginTable("##CombatSlots", 7, Flags, {0.f, max(120.f, ImGui::GetContentRegionAvail().y)}))
	{
		return;
	}

	ImGui::TableSetupScrollFreeze(1, 1);
	ImGui::TableSetupColumn("기본 키", ImGuiTableColumnFlags_WidthFixed, 85.f);
	ImGui::TableSetupColumn("기술", ImGuiTableColumnFlags_WidthFixed, 240.f);

	for (const char* pHeader : {"위력", "사거리 (칸)", "쿨타임 (틱)", "초"})
	{
		ImGui::TableSetupColumn(pHeader, ImGuiTableColumnFlags_WidthFixed, 115.f);
	}

	ImGui::TableSetupColumn("시전 효과 ID", ImGuiTableColumnFlags_WidthFixed, 190.f);
	ImGui::TableHeadersRow();

	for (int i = 0; i < IM_ARRAYSIZE(Keys); ++i)
	{
		auto& Row = Skill_Row(Doc.game, iJob, i, Branches[iBranch]);
		ImGui::PushID(i);
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(Keys[i]);
		ImGui::TableNextColumn();

		if (auto* pIcon = Doc.Texture("Skill/" + Row.at("iconId").get<string>() + ".png"))
		{
			ImGui::Image((ImTextureID)(uintptr_t)pIcon, {30.f, 30.f});
			ImGui::SameLine();
		}

		ImGui::TextUnformatted(Row.at("name").get_ref<const string&>().c_str());
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-1.f);
		bool bChanged = Number("##Damage", Row.at("damage"), 1, 1000000);
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-1.f);
		float fRange = Row.at("range").get<float>();

		if (ImGui::DragFloat("##Range", &fRange, .1f, .01f, 32.f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		{
			Row.at("range") = round(double(fRange) * 100.) / 100.;
			bChanged = true;
		}

		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-1.f);
		bChanged |= Number("##Cooldown", Row.at("cooldown"), 1, 1000000);

		if (bChanged)
		{
			if (iJob == 0 && i == 1 && iBranch == 0)
			{
				Doc.game.at("classes").at(0).at("skills").at(1) = Row;
			}

			Doc.dirtyGame = true;
		}

		ImGui::TableNextColumn();
		ImGui::Text("%.2f", Row.at("cooldown").get<double>() / Shared::TICKS_PER_SECOND);
		ImGui::TableNextColumn();

		const auto& Asset = iJob == 0 && i >= 3 && i <= 10 && Doc.game.contains("skillEffects") ?
			Doc.game.at("skillEffects").at(Row.at("id").get<string>()).at("asset") : Row.at("effectId");

		ImGui::TextUnformatted(Asset.get_ref<const string&>().c_str());
		ImGui::PopID();
	}

	ImGui::EndTable();
}

// 편집 값과 서버의 Read_Market은 같은 단위를 쓴다. 수수료는 판매 완료 금액에만 적용하고
// 교환 대기 시간은 서버가 진행하는 정수 틱으로 저장한다.
static void Edit_MarketSettings(Studio& s)
{
	auto& Market = s.game.at("market");
	ImGui::SeparatorText("경매장 · 개인 교환");
	ImGui::PushItemWidth(160.f);
	s.dirtyGame |= Number("최대 가격 · 교환 골드", Market.at("maxPrice"), 1, 100000000);
	s.dirtyGame |= Number("판매 수수료 (%)", Market.at("feePercent"), 0, 20);
	s.dirtyGame |= Number("캐릭터당 등록 한도", Market.at("listingLimit"), 1, 100);
	s.dirtyGame |= Number("교환 대기 시간 (틱)", Market.at("tradeTimeoutTicks"), 100, 12000);
	ImGui::PopItemWidth();

	const int iTicks = Market.at("tradeTimeoutTicks").get<int>();
	const int iPrice = min(137, Market.at("maxPrice").get<int>());
	const int iFee = iPrice * Market.at("feePercent").get<int>() / 100;
	ImGui::Text("판매가 %d G   수수료 %d G   정산 %d G", iPrice, iFee, iPrice - iFee);
	ImGui::Text("교환 대기 %.1f초", double(iTicks) / Shared::TICKS_PER_SECOND);
	ImGui::TextWrapped("물품은 등록할 때 가방에서 한 개 빠집니다. 등록 취소 시 강화 단계와 함께 돌려받습니다.");
	ImGui::TextWrapped("교환 내용이 바뀌면 두 사람의 확인을 초기화하고 대기 시간을 다시 셉니다.");
	ImGui::Separator();

	if (ImGui::Button("저작본 저장"))
	{
		s.Save();
	}

	ImGui::SameLine();

	if (ImGui::Button("저장 후 Cook"))
	{
		s.Cook();
	}

	ImGui::TextWrapped("Cook 후 F1에서 Town을 다시 선택하면 새 거래 규칙으로 연습할 수 있습니다.");
}

void DrawContent(Studio& s)
{
	if (!ImGui::BeginTabBar("콘텐츠 도메인"))
	{
		return;
	}

	if (ImGui::BeginTabItem("UI 배치"))
	{
		Layout(s);
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem("채팅"))
	{
		Draw_Chat(s);
		ImGui::EndTabItem();
	}

	Draw_ItemWorkbench(s);

	if (ImGui::BeginTabItem("경매 · 교환"))
	{
		Edit_MarketSettings(s);
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem("스킬 · 트리"))
	{
		Draw_Skills(s);
		ImGui::EndTabItem();
	}

	ImGui::EndTabBar();
}

NS_END
