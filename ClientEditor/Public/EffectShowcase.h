#pragma once

#include "Studio.h"
#include "HarborAreas.h"

struct ImVec2;
struct ImDrawList;
NS_BEGIN(Client)
struct FIELD_VISUAL;
NS_END

NS_BEGIN(DnfStudio)

// 기존 탭 번호를 유지한다. ACTION은 저작본의 효과 박스와 관문 장식을 시간축에서 비교한다.
enum class EFFECT_GROUP { SOURCE, KNIGHT, VENUS, WEAPON_MASTER, GHOST_BLADE, ACTION, PARADOX, HARBOR };
// 미궁은 게시된 전투·교대 표본을 조회한다. 액션 편집 문서로 복사하지 않는다.
struct PARADOX_ACTION
{
	string id, name, boss;
	int floor, ticks;
	bool transition;
};
const vector<PARADOX_ACTION>& Paradox_Actions();
void Open_ParadoxAction(Studio& s, const string& id);
// 표시 순서와 패킷 슬롯은 다르다. 편집할 액션은 기본 슬롯에 묶이고 교체된 효과도 따로 보관한다.
struct SKILL_BINDING
{
	int job{}, slot{}, ticks{};
	string key, name, effect, action;
};
vector<SKILL_BINDING> Read_SkillBindings(const Studio& s);
struct EffectShowcase;
struct RAID_LOOK;

bool Prime_Showcase(Studio& s);
set<string> Opening_Visuals(Studio& s);
bool Play_FieldBoss(Studio& s, int iGate, const string& strID);
optional<float> Field_BossTime(const Studio& s, const RAID_LOOK** ppLook = nullptr);
void Draw_ShowcasePicker(Studio& s);
void Draw_ShowcaseFiles(Studio& s);
using HarborRules = decltype(std::to_array(Shared::HarborPatterns));
HarborRules Harbor_Rules(const Studio& s);
void Draw_HarborFrame(Studio& s, int iPattern, int iFrame, bool bRefresh, bool bVisible);
void Open_HarborSequence(Studio& s, int iPattern);
void Draw_CastPreview(Studio& s, const string& id);
// 필드와 시퀀서가 같은 시전 표본을 쓴다. 화면 고정 컷인은 필드 카메라 확대를 받지 않는다.
bool Draw_SkillEffectFrame(Studio& s, ImDrawList& draw, const string& actionId, int sample,
						   ImVec2 origin, float scale, bool ground, ImVec2 canvasOrigin, float canvasScale);
bool Draw_SkillPose(Studio& s, ImDrawList& draw, const string& actionId, int sample, int ticks, ImVec2 feet, float scale);
void Draw_VenusStage(Studio& s, const Json& row, float tick, ImDrawList& draw, ImVec2 origin, float scale,
					bool onBoss, bool defaultActor, bool onField);
vector<int> Skill_SampleTicks(Studio& s, const SKILL_BINDING& binding);
bool Draw_ShowcaseWindows(Studio& s);
bool Draw_ShowcaseOutput(Studio& s, ImDrawList& draw);
bool Describe_Showcase(const Studio& s, string& action, int& frame, int& layers, string& texture,
					   int* sheet = nullptr, int* source = nullptr);
void Draw_FieldVisual(Studio& s, ImDrawList& draw, const Client::FIELD_VISUAL& visual, ImVec2 origin, float scale);

bool Select_ActionEffect(Studio& s, const string& action, const string& pattern);
void Select_Showcase(Studio& s, EFFECT_GROUP group, int index = 0, int frame = 0);
void Check_Showcase(Studio& s);
void Check_EffectGroups(Studio& s);

NS_END
