#include "EffectShowcase.h"
#include "Composition.h"
#include "FieldPreview.h"
#include "ClientEditor.h"
#include "EditorSession.h"
#include "Resources.h"
#include "Effect_Venus.h"
#include "Monster.h"
#include "VenusAreas.h"
#include "Effect_Vanitas.h"
#include "Effect_Paradox.h"
#include "Effect_Harbor.h"
#include "HarborAreas.h"
#include "../../Shared/Public/ParadoxAreas.h"
#include "../../Shared/Public/RoomMessages.h"
#include "Effect_Breaker.h"
#include "RaidActions.h"
#include "RaidResources.h"
#include "Sequence.h"
#include "SequenceAudio.h"
#include "Sprite.h"
#include "StudioMain.h"
#include "ToolLayout.h"
#include "imgui.h"

NS_BEGIN(DnfStudio)

using Visual = Client::FIELD_VISUAL;
using Venus = Client::CEffect_Venus;
using Pass = Engine::VTXTEX_PASS;

static constexpr const char* GroupNames[] = {
	"원본 · 전체", "제국기사 · 브레이커", "베누스 · 게임 패턴 12", "웨펀마스터", "검귀", "보스 · 저작본 비교",
	"역설의 미궁 · 메인 보스", "항구 · 루브라와 셀게이퍼"
};

// 액션을 편집하거나 삭제해도 기존 재생 목록의 포인터가 무효화되지 않도록 필요한 값만 복사한다.
struct EFFECT_BOX
{
	string asset;
	int start{}, end{};
	Engine::float2_t vCenter;
	float size{};
};
struct BOSS_SAMPLE
{
	EFFECT_BOX warning, impact, signature;
	float radius{};
	int hitStart{}, hitEnd{};
	Engine::float2_t vHitCenter;
	string arrangement;

	int First_Tick() const
	{
		return signature.asset.empty() ? warning.start : min(warning.start, signature.start);
	}

	int End_Tick() const
	{
		return max({impact.end, signature.end, hitEnd});
	}
};

// 키 순서와 네트워크 슬롯 순서는 다르다. -1은 W 12틱 뒤 E를 배치한 편집기용 연계 예제다.
struct Take
{
	string name;
	int slot;
	uint8_t gate{};
	string pattern;
	optional<BOSS_SAMPLE> sample;
	string node;
	string action;
	uint8_t phase{1};
	int ticks{};
	string documentName;
	string effect;
	string formation, background, actor;
	int windup{};
	vector<Shared::STATE_BOSS_CUE> cues;
	int activeTicks{};
	int logicTicks{};
	float radius{};
};
static constexpr const char* Keys[] = {
	"Space", "Q", "Ctrl", "W", "E", "R", "A", "S", "D", "F", "G", "Alt", "T", "Y", "H"
};
// 시연 순서는 HUD 두 줄을 따르되 패킷에 들어가는 슬롯 번호는 바꾸지 않는다.
static const Json& SkillRow(const Json& Game, int iJob, int iSlot, const string& Node)
{
	const auto& Job = Game.at("classes").at(iJob);

	if (iJob == 0)
	{
		if (iSlot == 1)
		{
			return Game.at("tree").at(Node).at("skill");
		}

		if (iSlot == 11)
		{
			return Game.at("neoAwakening");
		}

		if (iSlot >= 12)
		{
			return Job.at("additionalSkills").at(iSlot - 12);
		}

		if (iSlot >= 3)
		{
			return Game.at("extraSkills").at(iSlot - 3);
		}
	}

	return Job.at("skills").at(iSlot);
}

static string SkillEffect(const Json& game, int iJob, int slot, const string& Node)
{
	const auto& Skill = SkillRow(game, iJob, slot, Node);
	const auto effect = Skill.at("effectId").get<string>();

	if (iJob || slot < 3 || slot > 10 || !game.contains("skillEffects"))
	{
		return effect;
	}

	const auto id = Skill.at("id").get<string>();
	const auto& styles = game.at("skillEffects");

	return styles.contains(id) ? styles.at(id).value("asset", effect) : effect;
}

// 문서의 효과를 교체한 경우에는 서버와 똑같이 슬롯 기본 길이로 돌아간다.
static int Skill_Ticks(uint8_t iJob, int iSlot, const string& Effect)
{
	if (iSlot == 2)
	{
		if (!iJob && Effect == "awakening")
		{
			return Shared::BREAKER_CTRL_TICKS;
		}

		if (iJob == 1 && Effect == "weaponmaster.ctrl")
		{
			return Shared::WEAPON_MASTER_CTRL_TICKS;
		}

		return iJob == 2 && Effect == "ghostblade.ctrl" ? Shared::GHOST_BLADE_CTRL_TICKS : 30;
	}

	if (iSlot == 11)
	{
		return !iJob && Effect == "neo" ? Shared::BREAKER_ALT_TICKS : 64;
	}

	if (const auto* pSkill = Shared::Find_BreakerPractice(iJob, iSlot, Effect))
	{
		return pSkill->iDuration;
	}

	const auto* pSword = Shared::Find_SwordPlayback(iJob, iSlot, Effect);
	return pSword ? pSword->iDuration : 8;
}

static vector<Take> Read_Skills(const Json& Game, int iJob)
{
	vector<Take> Entries;
	const auto Append = [&](int iSlot, const string& Node = "base")
	{
		const auto& Skill = SkillRow(Game, iJob, iSlot, Node);
		Take Entry{};
		Entry.slot = iSlot;
		Entry.node = Node;
		Entry.documentName = Skill.at("name").get<string>();
		Entry.effect = SkillEffect(Game, iJob, iSlot, Node);
		Entry.ticks = Skill_Ticks(uint8_t(iJob), iSlot, Entry.effect);
		// 시트를 다른 키의 것으로 바꾸어도 편집 대상과 입력 슬롯의 연결은 유지한다.
		Entry.action = (iJob ? "" : "breaker.") + Skill.at("effectId").get<string>();

		// 수련장 이름을 먼저 보여 주고 원래 문서 이름과 효과 ID도 검색할 수 있게 남긴다.
		const auto* pSkill = Shared::Find_BreakerPractice(uint8_t(iJob), iSlot, Entry.effect);
		Entry.name = string(Keys[iSlot]) + "   " + (pSkill && Node == "base" ? pSkill->pName : Entry.documentName);

		if (!iJob && iSlot == 1 && Node != "base")
		{
			Entry.name += " · " + Game.at("tree").at(Node).at("name").get<string>();
		}

		Entries.push_back(move(Entry));
	};

	for (int iSlot : {0, 1, 3, 4, 5, 12, 13, 2, 6, 7, 8, 9, 10, 14, 11})
	{
		Append(iSlot);

		if (!iJob && iSlot == 3)
		{
			Entries.push_back({"W → E   통 폭발 · 연계", -1});
			Entries.back().ticks = 20;
		}
	}

	if (!iJob)
	{
		Append(1, "focus");
		Append(1, "surge");
	}
	else if (iJob == 1 && Entries.back().effect == "weaponmaster.alt" && SkillEffect(Game, 1, 7, "base") == "weaponmaster.s")
	{
		Entries.push_back({"Alt → S   이기어검술 · 검 발사", -2});
		Entries.back().ticks = Skill_Ticks(1, 11, "weaponmaster.alt") + Skill_Ticks(1, 7, "weaponmaster.s");
	}

	return Entries;
}

vector<SKILL_BINDING> Read_SkillBindings(const Studio& s)
{
	vector<SKILL_BINDING> result;
	if (!s.game.contains("classes") || s.game.at("classes").size() < 3)
	{
		return result;
	}
	result.reserve(47);
	for (int job = 0; job < 3; ++job)
	{
		const auto entries = Read_Skills(s.game, job);
		const auto append = [&](const Take& entry)
		{
			const auto split = entry.name.find("   ");
			result.push_back({job, entry.slot, entry.ticks, Keys[entry.slot],
				split == string::npos ? entry.documentName : entry.name.substr(split + 3), entry.effect, entry.action});
		};
		// 발동 순서로 찾기 쉬운 키 두 줄, 기본 공격, Q 분기 순이다. 연계 시연에는 독립 슬롯이 없다.
		for (const auto& entry : entries)
		{
			if (entry.slot > 0 && entry.node == "base")
			{
				append(entry);
			}
		}
		for (const auto& entry : entries)
		{
			if (entry.slot == 0 || (entry.slot > 0 && entry.node != "base"))
			{
				append(entry);
			}
		}
	}
	return result;
}

// 편집 직후에는 목록의 이전 값 대신 방금 바꾼 행에서 경고와 충격이 끝날 틱을 구한다.
static int Venus_Ticks(const Json& Row)
{
	return Row.at("windup").get<int>() + max(8, Row.value("logicDuration", 1));
}

// 같은 외형의 다음 시전까지가 한 무대다. 공격이 끝난 뒤 남는 시간에는 몸만 대기한다.
// 주기가 다른 편집 중인 행은 다음 발생을 확정할 수 없으므로 현재 패턴 길이를 유지한다.
static int Venus_StageTicks(const Json& Row, const Json& Patterns)
{
	const int iPeriod = Row.at("period");
	const int iStart = Row.at("at");
	const int iActive = Venus_Ticks(Row);
	int iNext = iPeriod;
	bool bFound{};
	for (const auto& Other : Patterns)
	{
		if (Other.at("gate") != Row.at("gate") || Other.at("phase") != Row.at("phase") ||
			Other.at("id") == Row.at("id") || Other.at("period") != iPeriod)
		{
			continue;
		}
		const int iOffset = Other.at("at").get<int>() - iStart;
		iNext = min(iNext, iOffset < 0 ? iOffset + iPeriod : iOffset);
		bFound = true;
	}
	return bFound ? max(iActive, iNext) : iActive;
}

// 같은 tide와 sink도 관문과 페이즈에 따라 서로 다른 저작 행이다. 이름을 바꿔도 선택은 유지한다.
static Take Read_VenusBranch(const Json& Row, const Json& Patterns)
{
	Take Entry{};
	Entry.gate = Row.at("gate").get<uint8_t>();
	Entry.phase = Row.at("phase").get<uint8_t>();
	Entry.pattern = Row.at("id").get<string>();
	Entry.documentName = Row.value("targetName", "");
	Entry.action = format("venus.{}.{}.{}", Entry.gate, Entry.phase, Entry.pattern);
	Entry.formation = Row.at("formation").get<string>();
	Entry.windup = Row.at("windup");
	Entry.logicTicks = Row.value("logicDuration", 1);
	Entry.radius = Row.at("radius").get<float>();
	Entry.name = to_string(Entry.gate) + "관문 · ";

	if (Entry.gate == 3)
	{
		Entry.name += to_string(Entry.phase) + "페이즈 · ";
	}

	Entry.name += Row.at("name").get<string>();
	Entry.activeTicks = Venus_Ticks(Row);
	Entry.ticks = Venus_StageTicks(Row, Patterns);

	return Entry;
}

// 1층은 기존 방이 읽는 두 패턴 원고, 2~5층은 방과 같은 착탄·지연 표를 사용한다.
// 표적을 8열에 두어 피우의 세 번째 착탄도 화면 안에서 확인할 수 있게 한다.
HarborRules Harbor_Rules(const Studio& s)
{
	auto rules = std::to_array(Shared::HarborPatterns);
	if (s.game.contains("harborPatterns"))
	{
		for (const auto& row : s.game.at("harborPatterns"))
		{
			for (auto& rule : rules)
			{
				if (row.at("id") == rule.id)
				{
					rule.start = row.at("start");
					rule.windup = row.at("windup");
					rule.tail = row.at("tail");
					rule.radius = row.at("radius");
					rule.damage = row.at("damage");
				}
			}
		}
	}
	return rules;
}

static vector<Take> Read_Harbor(const Studio& s)
{
	vector<Take> entries;
	for (const auto& rule : Harbor_Rules(s))
	{
		auto& entry = entries.emplace_back();
		entry.slot = -3;
		entry.gate = rule.gate;
		entry.actor = rule.actor;
		entry.documentName = rule.gate == 1 ? "왜곡된 욕신, 루브라" : "비정의 셀게이퍼";
		entry.name = string(rule.gate == 1 ? "루브라 · " : "셀게이퍼 · ") + rule.name;
		entry.action = entry.pattern = rule.id;
		entry.windup = rule.windup;
		entry.ticks = rule.windup + rule.tail + Shared::Harbor_Delay(rule);
		entry.background = "Harbor/" + entry.actor + "/map.png";
		entry.cues = Shared::Harbor_Cues(rule, 15, 6, -1, 8, 6, 0, "sample");
	}
	return entries;
}

static vector<Take> Read_Paradox()
{
	ifstream file("Resource/Paradox/stages.json");
	const auto stages = Json::parse(file);
	vector<Take> entries;
	vector<Take> transitions;
	for (const auto& floor : stages.at("stages"))
	{
		const int number = floor.at("floor");
		for (const auto& boss : floor.at("bosses"))
		{
			const string actor = boss.value("actor", "vanitas");
			const auto append = [&](const string& id, const string& name, vector<Shared::STATE_BOSS_CUE> cues)
			{
				Take entry{};
				entry.actor = actor;
				entry.gate = Shared::Paradox_Id(2, uint8_t(number));
				entry.pattern = entry.action = id;
				entry.documentName = boss.at("displayName").get<string>();
				entry.name = format("{}층 · {} · {}", number, entry.documentName, name);
				entry.background = "Map/paradox-" + floor.at("environment").get<string>() + ".png";
				entry.cues = move(cues);
				entry.windup = int(entry.cues.at(0).hitTick);
				for (const auto& cue : entry.cues)
				{
					entry.ticks = max(entry.ticks, int(cue.endTick));
				}

				entries.push_back(move(entry));
			};

			if (number == 1)
			{
				for (const string key : {"scatter", "front"})
				{
					ifstream source("Resource/Paradox/Vanitas/" + key + ".json");
					const auto row = Json::parse(source);
					vector<Shared::STATE_BOSS_CUE> cues;
					const auto add = [&](int dx, int dy, int delay)
					{
						auto& cue = cues.emplace_back();
						cue.patternId = cue.sequenceId = row.at("id").get<string>();
						cue.occurrenceId = "sample";
						cue.x = 15 - dx;
						cue.y = 6 + dy;
						cue.radius = row.at(key == "front" ? "halfWidthCells" : "radiusCells").get<double>();
						cue.circleIndex = uint32_t(cues.size() - 1);
						cue.hitTick = row.at("windupTicks").get<int>() + delay;
						cue.endTick = cue.hitTick + row.at("afterglowTicks").get<int>();
					};

					if (row.contains("landings"))
					{
						for (const auto& point : row.at("landings"))
						{
							add(point.at("dx"), point.at("dy"), point.at("delayTicks"));
						}
					}
					else
					{
						add(0, 0, 0);
					}

					append(row.at("id"), row.at("name"), move(cues));
				}

				continue;
			}

			for (const auto& pattern : Shared::ParadoxPatterns)
			{
				if (pattern.floor == number && pattern.actor == actor)
				{
					append(pattern.id, pattern.name, Shared::Paradox_Cues(pattern, 15, 6, -1, 8, 6, 0, "sample"));
				}
			}

			if (number == 3)
			{
				// 등장은 남은 방 시간으로, 교대는 실제 피해가 없는 전환 신호로 재생한다.
				auto& take = transitions.emplace_back(entries.back());
				const bool incoming = actor == "disso_nantia";
				take.pattern = take.action = incoming ? "paradox.disso_nantia.incoming" : "paradox.nantia.change";
				take.name = "3층 · " + take.documentName + (incoming ? " · 쌍둥이 등장" : " · 교대");
				take.windup = incoming ? 30 : 20;
				take.ticks = incoming ? 30 : 36;
				take.cues.clear();
				if (!incoming)
				{
					auto& cue = take.cues.emplace_back();
					cue.x = 15;
					cue.y = 6;
					cue.patternId = cue.sequenceId = take.pattern;
					cue.occurrenceId = "sample";
					cue.hitTick = take.windup;
					cue.endTick = take.ticks;
				}
			}
		}
	}

	entries.insert(entries.end(), transitions.begin(), transitions.end());
	return entries;
}

const vector<PARADOX_ACTION>& Paradox_Actions()
{
	// 액션 목록에서 매 프레임 시트와 전투 데이터를 다시 읽지 않는다. 선택은 원본 ID로 재확인한다.
	static const auto actions = []
	{
		vector<PARADOX_ACTION> result;
		for (const auto& take : Read_Paradox())
		{
			result.push_back({take.pattern, take.name, take.documentName, Shared::Paradox_Floor(take.gate), take.ticks,
				take.pattern.ends_with(".incoming") || take.pattern.ends_with(".change")});
		}
		return result;
	}();
	return actions;
}

// 저작 예제의 두 전조·타격 쌍과 비교할 장식이다. 이 이름은 서버 패턴이나 저장 문서에 넣지 않는다.
struct GATE_EXAMPLE
{
	uint8_t gate;
	const char* id;
	const char* arrangement;
};
static constexpr GATE_EXAMPLE Examples[] = {
	{0, "tide", ""}, {0, "sink", ""},
	{1, "sereina_swing", "tide"}, {1, "sereina_echo", "sink"},
	{2, "ludis_slash", "tide"}, {2, "ludis_pulse", "sink"},
	{3, "venus_bloom", "tide"}, {3, "venus_fall", "sink"}
};

static optional<BOSS_SAMPLE> Read_BossSample(const Json& Action, const GATE_EXAMPLE& Example)
{
	BOSS_SAMPLE Sample{};
	Sample.arrangement = Example.arrangement;

	for (const auto& Track : Action.at("tracks"))
	{
		const auto& Role = Track.at("role");
		const int iStart = Track.at("start"), iEnd = Track.at("end");
		const Engine::float2_t vCenter{2.f * Track.at("x").get<float>(), 2.f * Track.at("y").get<float>()};

		if (Track.at("kind") == "collider" && Role == "hitbox")
		{
			Sample.radius = Track.at("radius");
			Sample.hitStart = iStart;
			Sample.hitEnd = iEnd;
			Sample.vHitCenter = vCenter;
		}

		if (Track.at("kind") != "effect")
		{
			continue;
		}

		EFFECT_BOX Box{Track.at("asset").get<string>(), iStart, iEnd, vCenter, 2.f * Track.at("size").get<float>()};

		if (Role == "warning")
		{
			Sample.warning = move(Box);
		}
		else if (Role == "impact")
		{
			Sample.impact = move(Box);
		}
		else if (Track.at("id") == "signature")
		{
			Sample.signature = move(Box);
		}
	}

	// 편집 도중 끊긴 박스를 임의로 접합하지 않는다. 원래 시퀀서에서는 계속 수정할 수 있다.
	const auto& Warning = Sample.warning;
	const auto& Impact = Sample.impact;
	const int iDuration = Action.at("duration");

	if (Warning.start < 0 || Warning.end <= Warning.start || Warning.end != Impact.start ||
		Impact.end <= Impact.start || Impact.end > iDuration || Sample.radius <= 0 ||
		Sample.hitStart != Impact.start || Sample.hitEnd <= Sample.hitStart || Sample.hitEnd > iDuration ||
		Sample.signature.start < 0 || Sample.signature.end > iDuration)
	{
		return nullopt;
	}

	return Sample;
}

static vector<Take> Read_BossExamples(const Studio& s)
{
	vector<Take> Entries;

	for (const auto& Example : Examples)
	{
		const auto& Document = Example.gate ? s.raidActions : s.actions;

		if (!Document.contains("actions"))
		{
			continue;
		}

		for (const auto& Action : Document.at("actions"))
		{
			if (Action.at("owner") != raidBosses[Example.gate].owner || Action.at("patternId") != Example.id)
			{
				continue;
			}

			if (auto Sample = Read_BossSample(Action, Example))
			{
				const string Prefix = Example.gate ? "" : "미카엘라 · ";
				Entries.push_back({Prefix + Action.at("name").get<string>(), 0, Example.gate, Example.id, move(Sample)});
			}
		}
	}

	// 시퀀서에서 새로 만든 패턴도 ID로 찾는다. 장식 연결이 없는 초안은 작성한 박스만 재생한다.
	for (const auto* pDocument : {&s.actions, &s.raidActions})
	{
		if (!pDocument->contains("actions"))
		{
			continue;
		}

		for (const auto& Action : pDocument->at("actions"))
		{
			const auto Owner = Action.value("owner", "");
			const auto ID = Action.value("patternId", "");

			if (ID.empty())
			{
				continue;
			}

			for (uint8_t iGate = 0; iGate < raidBosses.size(); ++iGate)
			{
				if (Owner != raidBosses[iGate].owner || any_of(Entries.begin(), Entries.end(), [&](const Take& Item)
					{ return Item.gate == iGate && Item.pattern == ID; }))
				{
					continue;
				}

				if (auto Sample = Read_BossSample(Action, {iGate, ID.c_str(), ""}))
				{
					Entries.push_back({Action.at("name").get<string>(), 0, iGate, ID, move(Sample)});
				}
			}
		}
	}

	for (auto& Entry : Entries)
	{
		Entry.ticks = Entry.sample->End_Tick() - Entry.sample->First_Tick();
	}

	return Entries;
}
static_assert(EFFECT_PREVIEW_FPS % Shared::TICKS_PER_SECOND == 0);
static constexpr int Steps = EFFECT_PREVIEW_FPS / Shared::TICKS_PER_SECOND;
static constexpr float Rate = float(EFFECT_PREVIEW_FPS);

struct Lane
{
	string name, source;
	vector<pair<int, int>> ranges;
	bool bBossAnchor{};
	// 원본 IMG는 여러 시트 페이지에 걸쳐 있다. 페이지 번호 대신 시전과 IMG로 조정값을 구별한다.
	string strElement;
	optional<DnfTools::EFFECT_STYLE> Preview;

	// 시트의 원래 길이는 그대로 둔다. 회색 구간 위에 실제로 표시되는 범위만 덧그린다.
	pair<int, int> Visible_Range() const
	{
		const int iFirst = ranges.front().first, iEnd = ranges.back().second;
		if (!Preview)
		{
			return {iFirst, iEnd};
		}
		if (!Preview->visible || Preview->color[3] <= 0.f)
		{
			return {iEnd, iEnd};
		}

		const int iBegin = min(iEnd, iFirst + int(ceil(Preview->delay * Rate)));
		const int iLast = Preview->lifetime > 0.f ?
			min(iEnd, iFirst + int(ceil((Preview->delay + Preview->lifetime) * Rate))) : iEnd;
		return {iBegin, iLast};
	}

	void Include(int frame)
	{
		if (ranges.empty() || ranges.back().second < frame)
			ranges.emplace_back(frame, frame + 1);
		else
			ranges.back().second = frame + 1;
	}
};
struct Layer
{
	int lane;
	Visual visual;
	bool bWorld{}; // 플레이어를 따라가지 않고 전장의 좌표를 끝까지 유지하는 그림
	int sourceFrame = -1;
};
using Frame = vector<Layer>;

// 시전·조준 기준점은 아래 SampleSkill과 SampleGate에서 사용하는 원본 월드 픽셀이다.
static const Engine::float2_t SkillFeet{565.f, 475.f}, SkillTarget{715.f, 475.f};
static const Engine::float2_t GateFeet{370.f, 460.f}, GateTarget{690.f, 480.f};

// 서버에서 확정한 가위질 왕복과 거울문 이동을 현재 틱에서 직접 계산한다. 뒤로 탐색할 때도 같다.
struct GATE_POSE
{
	Engine::float2_t feet = GateFeet;
	float scale{1.f}, alpha{1.f};
	bool flip{}, idle{};
	int iHitTick{};
};

static GATE_POSE GatePose(const Take& entry, float tick)
{
	GATE_POSE pose;
	const float elapsed = tick - entry.windup;
	pose.iHitTick = entry.windup;
	pose.idle = tick >= entry.activeTicks;
	if (entry.formation == "spotlight")
	{
		pose.feet = {665, 385};
	}
	else if (entry.formation == "mirror" && !pose.idle)
	{
		const float t = clamp(tick / 16.f, 0.f, 1.f);
		const float u = t * t * (3.f - 2.f * t);
		pose.feet = {lerp(GateFeet.x, 265.f, u), lerp(GateFeet.y, 445.f - 74.f, u)};
		pose.scale = 1.f - .94f * u;
		pose.alpha = clamp((1.f - u) / .32f, 0.f, 1.f);
		pose.idle = true;
	}
	else if (entry.formation == "prison" && elapsed >= 0 && !pose.idle)
	{
		pose.alpha = 0;
	}
	else if (entry.formation == "constellation" && !pose.idle)
	{
		pose.feet.y -= Client::Venus_FlightHeight(tick, float(entry.activeTicks));
	}
	else if (entry.formation == "threads")
	{
		pose.flip = elapsed >= 16.f;
		const float t = clamp((elapsed - (pose.flip ? 16.f : 0.f)) / 15.f, 0.f, 1.f);
		pose.feet = {pose.flip ? 1115.f - 950.f * t : 165.f + 950.f * t, pose.flip ? 505.f : 355.f};
	}
	else if (entry.formation == "corridor" || entry.formation == "vortex" || entry.formation == "stomp")
	{
		pose.feet = {665, 445};
	}
	return pose;
}

struct FIELD_PLACEMENT
{
	Engine::float2_t vTarget{};
	Engine::float2_t vScreen{};
	float fScale{};
	bool bFaceLeft{};

	Visual Place(const Visual& Source) const
	{
		if (Source.canvas)
		{
			return Source;
		}

		auto Item = Source;
		auto& Rect = Item.rect;
		const float fOffset = Rect.x - vTarget.x;
		Rect.x = vScreen.x + (bFaceLeft ? -fOffset - Rect.w : fOffset) * fScale;
		Rect.y = vScreen.y + (Rect.y - vTarget.y) * fScale;
		Rect.w *= fScale;
		Rect.h *= fScale;
		Item.stroke *= fScale;

		if (bFaceLeft)
		{
			Item.uv.x += Item.uv.z;
			Item.uv.z = -Item.uv.z;
			Item.rotation = -Item.rotation;
		}

		return Item;
	}
};

// 서버는 각 Cue의 hitTick에만 판정한다. 잔광이나 그룹의 재배치와 별개로 원래 칸을 사용한다.
// 원은 외접 사각형으로, 교차 검선과 벽은 각각 두 영역으로 보인다. 교대 연출에는 판정이 없다.
template <typename Submit>
static void Encounter_Contacts(const Take& entry, int frame, Submit submit)
{
	constexpr float left = -.5f, right = Shared::g_iMapWidth - .5f;
	constexpr float top = -.5f, bottom = Shared::g_iMapHeight - .5f;
	for (const auto& cue : entry.cues)
	{
		if (frame < 0 || uint64_t(frame / Steps) != cue.hitTick)
		{
			continue;
		}
		const float x = float(cue.x), y = float(cue.y), r = float(cue.radius);
		const auto box = [&](float a, float b, float c, float d)
		{
			submit(ImVec2{a, b}, ImVec2{c, b}, ImVec2{c, d}, ImVec2{a, d});
		};
		using Harbor = Shared::HARBOR_SHAPE;
		using Maze = Shared::PARADOX_SHAPE;
		const auto* harbor = Shared::Find_HarborPattern(cue.patternId);
		const auto* maze = Shared::Find_ParadoxPattern(cue.patternId);
		if (!harbor && !maze && cue.patternId != "vanitas.front" && cue.patternId != "vanitas.scatter")
		{
			continue;
		}
		const auto area = harbor ? Shared::Harbor_Shape(*harbor, cue.circleIndex) :
			maze && maze->shape == Maze::CROSS ? Harbor::CROSS : Harbor::CIRCLE;
		if (cue.patternId == "vanitas.front" || (maze && (maze->shape == Maze::FRONT || maze->shape == Maze::DASH)))
		{
			// SampleEncounter의 보스는 왼쪽을 바라본다.
			box(left, y - r, x, y + r);
		}
		else if (area == Harbor::LANE)
		{
			box(left, y - r, right, y + r);
		}
		else if (area == Harbor::CROSS)
		{
			for (float slope : {-1.f, 1.f})
			{
				const float a = max(left - x, slope > 0 ? top - y : y - bottom);
				const float b = min(right - x, slope > 0 ? bottom - y : y - top);
				submit(ImVec2{x + a, y + slope * a - r}, ImVec2{x + b, y + slope * b - r},
					ImVec2{x + b, y + slope * b + r}, ImVec2{x + a, y + slope * a + r});
			}
		}
		else if (area == Harbor::WALL)
		{
			box(left, top, x, bottom);
			box(x, top, right, y);
		}
		else
		{
			if (area == Harbor::OUTSIDE)
			{
				box(left, top, right, bottom);
			}
			box(x - r, y - r, x + r, y + r);
		}
	}
}

static void Draw_Contacts(ImDrawList& draw, const Take& entry, int frame, const FIELD_PLACEMENT& where)
{
	const auto project = [&](ImVec2 cell)
	{
		const float x = 65.f + 50.f * cell.x - where.vTarget.x;
		const float y = 265.f + 30.f * cell.y - where.vTarget.y;
		return ImVec2{where.vScreen.x + (where.bFaceLeft ? -x : x) * where.fScale, where.vScreen.y + y * where.fScale};
	};
	Encounter_Contacts(entry, frame, [&](ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d)
	{
		draw.AddQuad(project(a), project(b), project(c), project(d), IM_COL32(255, 228, 56, 255), 2.f);
	});
}

// 서버의 Apply_Impact는 개별 영역의 지연과 실제 판정 길이를 사용한다.
// 그림이 최소 8틱 남는 경우에도 이 테두리는 판정이 끝나는 틱부터 그리지 않는다.
template <typename Submit>
static void Venus_Contacts(const Take& entry, int tick, Engine::float2_t target, Submit submit)
{
	const int age = tick - entry.windup;
	if (age < 0 || age >= entry.logicTicks)
	{
		return;
	}
	const auto& form = entry.formation;
	const auto active = [&](int delay, int duration)
	{
		const int local = age - min(delay, entry.logicTicks - 1);
		return local >= 0 && (!duration || local < duration);
	};
	const auto circle = [&](Engine::float2_t p, float r, bool world = false)
	{
		submit(Engine::SPRITE_RECT{p.x - 50.f * r, p.y - 30.f * r, 100.f * r, 60.f * r}, world);
	};
	if (form == "constellation")
	{
		// 서버의 실제 이동 기록이 없는 경우 CEffect_Venus::Draw_Preview의 네 위치를 쓴다.
		constexpr Engine::float2_t trail[]{{0, 0}, {-195, 90}, {125, 60}, {280, -30}};
		static_assert(size(trail) == Shared::VENUS_STAR_COUNT);
		for (int i = 0; i < Shared::VENUS_STAR_COUNT; ++i)
		{
			const int elapsed = age - i * Shared::VENUS_STAR_STEP;
			if (elapsed >= 0 && elapsed < 4)
			{
				circle({target.x + trail[i].x, target.y + trail[i].y}, entry.radius);
			}
		}
		if (tick >= Shared::VENUS_STAR_LINE_HIT && tick <= Shared::VENUS_STAR_LINE_END)
		{
			const float x = 65.f + 50.f * float(Shared::Venus_StarLineX(tick));
			for (int y : Shared::VENUS_STAR_LINE_Y)
			{
				circle({x, 265.f + 30.f * y}, entry.radius * float(Shared::VENUS_STAR_LINE_RADIUS_SCALE), true);
			}
		}
		return;
	}
	if (form == "hearts")
	{
		if (active(0, 8))
		{
			circle(target, entry.radius);
		}
		if (active(12, 8))
		{
			circle({target.x - 150.f, target.y}, entry.radius);
			circle({target.x + 150.f, target.y}, entry.radius);
		}
		return;
	}

	const auto areas = Shared::Venus_Areas(form);
	const auto center = [](const Shared::VENUS_AREA& a)
	{
		return Engine::float2_t{65.f + 50.f * a.x, 265.f + 30.f * a.y};
	};
	if (form == "spotlight")
	{
		// 네 링 중 두 번째가 안전하다. 구속된 표적만 종료 14틱 전에 실제 피해를 받는다.
		if (!age)
		{
			circle(center(Shared::VenusSpotlight[1]), 2.f);
		}
		const auto safe = center(Shared::VenusSpotlight[1]);
		if (age == entry.logicTicks - 14 && hypot((target.x - safe.x) / 50.f, (target.y - safe.y) / 30.f) > 2. + 1e-10)
		{
			circle(target, entry.radius);
		}
		return;
	}
	if (form == "prison")
	{
		if (!age)
		{
			circle(center(Shared::VenusPrison[0]), entry.radius);
		}
		// 실패 예시는 서버가 감금 전의 발 위치로 되돌린 다음 피해를 적용하는 순서를 따른다.
		else if (age == entry.logicTicks - 18)
		{
			circle(target, entry.radius);
		}
		return;
	}
	for (size_t i = 0; i < areas.size(); ++i)
	{
		const auto& a = areas[i];
		if (!active(a.delay, a.duration) || (form == "mirror" && i != 1))
		{
			continue;
		}
		const auto p = center(a);
		if (form == "threads" || form == "corridor")
		{
			const float h = form == "threads" ? 30.f : 60.f;
			submit(Engine::SPRITE_RECT{40.f, p.y - h, 50.f * Shared::g_iMapWidth, 2.f * h}, false);
		}
		else
		{
			circle(p, entry.radius);
		}
	}
}

static void Draw_VenusContacts(ImDrawList& draw, const Take& entry, int tick, Engine::float2_t target,
	const FIELD_PLACEMENT& placement, const FIELD_PLACEMENT& world)
{
	Venus_Contacts(entry, tick, target, [&](Engine::SPRITE_RECT rect, bool fixed)
	{
		Visual box{};
		box.rect = rect;
		const auto r = (fixed ? world : placement).Place(box).rect;
		draw.AddRect({r.x, r.y}, {r.x + r.w, r.y + r.h}, IM_COL32(255, 228, 56, 255), 0.f, 0, 2.f);
	});
}

// 한 그룹은 여러 원본 요소가 공유하는 시간 변환이다. 사본도 원본 이미지와 요소 지연을 공유한다.
struct EFFECT_PLACEMENT
{
	string id, name;
	vector<string> members;
	set<int> tracks;
	int start{}, duration{}, first{}, last{};
	int End() const { return start + duration; }
	bool Ready() const { return !tracks.empty() && tracks.size() == members.size(); }
};

struct EFFECT_SEQUENCE
{
	string key;
	vector<EFFECT_PLACEMENT> boxes;
	int active = -1, solo = -1;
	// 왼쪽의 요소 선택과 시간표의 배치 선택은 별도다. 같은 요소가 여러 배치에 들어갈 수 있다.
	set<int> selection;
	enum class DRAG { NONE, MOVE, LEFT, RIGHT, SCRUB, MARQUEE } drag{};
	int mouseFrame{}, oldActive = -1, oldDuration{};
	ImVec2 origin{};
	set<int> oldSelection;
	map<int, int> oldStarts;
	bool additive{}, changed{};
	char title[256]{};
	bool stale{};
};

struct EffectShowcase
{
	EFFECT_GROUP group{};
	uint8_t job{};
	vector<Take> entries;
	shared_ptr<Client::CEffect> effects;
	unique_ptr<Client::CSpriteAsset> assets;
	vector<Frame> frames;
	// 캐릭터 사본과 레벨의 GPU 자원을 보관하지 않는다. 각 시각의 부위 배치만 다시 쓴다.
	vector<vector<Visual>> poses;
	vector<optional<Shared::STATE_CAST>> casts;
	// 편집 배치가 없는 액션만 현재 커서까지 계산한다. -1은 전체 요소를 이미 분류한 경우다.
	int nextSample = -1;
	// 필드 배우를 복제할 수 없는 독립 표본용이다. 문서를 편집해도 이전 JSON 주소를 잡지 않는다.
	struct MOTION_SAMPLE
	{
		string asset;
		int offset{}, ticks{};
	} motion;
	optional<bool> bFaceLeft;
	vector<Lane> lanes;
	set<int> marked;
	int index{}, frame{}, solo = -1, selected{};
	bool playing{}, all{}, repeat{}, reveal{}, compare{};
	bool bRevealTimeline{}, bRevealDetail{}, bStartRequested{};
	bool bFinished{}, bSeekRequested{}, bAudioActive{};
	// 연계 예제는 각 시전의 시작 프레임부터 해당 스킬의 원음을 읽는다.
	struct AUDIO_CAST
	{
		string action;
		int start{};
	};
	vector<AUDIO_CAST> audioCasts;
	vector<SEQUENCE_SOUND> sounds;
	string filterActor;
	int iLastFrame = -1;
	float speed = 1.f;
	double fraction{};
	char search[96]{};
	char fileSearch[96]{};
	bool bRevealFile{}, bShowBackground{}, bShowPose = true;
	bool bRefreshStyle{};
	CompositionTimeline::TIME_SCALE Scale{80.f, false};
	int iRangeAnchor = -1;
	optional<DnfTools::EFFECT_STYLE> Clipboard;

	void Select(Studio& s, int which);
	void Select_Picture(Studio& s, bool bVisible);
	void SampleSkill(Studio& s, int slot, bool cursorOnly = false);
	void Sample_Through(int sample);
	void SampleAction(Studio& s, const BOSS_SAMPLE& Sample);
	void SampleGate(const Json& Row);
	void SampleEncounter();
	string Background() const;
	void Edit_VenusBranch(Studio& s, Json Row, bool bResample);
	void Draw_VenusEditor(Studio& s);
	void Advance(Studio& s, float dt);
	void Draw(Studio& s, ImDrawList& list, ImVec2 origin, float scale, bool bPreview = false) const;
	FIELD_PLACEMENT Player_Placement(Engine::float2_t vPlayer, float fZoom);
	void Draw_Field(Studio& s, ImDrawList& Draw, const FIELD_VIEW& View);
	void Build_Poses(const Client::CLevelWorld& Level, int sample);
	EFFECT_SEQUENCE sequence;
	mutable Frame mixed;
	string Sequence_Key() const;
	void Load_Groups(const Studio& s);
	void Store_Groups(Studio& s);
	void Select_Box(int i);
	void Select_Boxes(set<int> boxes, int active);
	void Create_Box(Studio& s, bool duplicate);
	const Frame& Composed(int sample) const;
	int Playback_End() const;
	void DrawTimeline(Studio& s);
	void DrawDetail(Studio& s);
	void Draw_Elements(Studio& s);
	void Draw_Preview(Studio& s);
	void Draw_Controls(Studio& s);
	void Select_Element(int iLane, bool bSolo);
	void Mark_Element(int iLane, bool bCtrl, bool bShift, const vector<int>& Order);
	void Set_ElementPreview(Studio& s, optional<DnfTools::EFFECT_STYLE> Style);
	void Draw_ElementCommands(Studio& s, bool bButtons);
	void Seek(int iFrame);
	void Finish();
	void Load_Audio(const Studio& s);
	void Update_Audio(Studio& s, bool bRestart);
	void Load_ElementPreviews(const Studio& s);
	Visual Apply_Preview(const Layer& Item) const;
	void Play(int layer);
	int Next_Entry(int iFrom) const;
	void Play_All(Studio& s);
	bool Includes(int iLane) const;
	void PlayGroup();
	int First() const
	{
		if (sequence.solo >= 0 && solo == -1)
		{
			return sequence.boxes[sequence.solo].start;
		}
		if (solo >= 0)
		{
			return lanes.at(solo).ranges.front().first;
		}

		if (solo == -2)
		{
			int iFirst = int(frames.size());

			for (int i : marked)
			{
				iFirst = min(iFirst, lanes.at(i).ranges.front().first);
			}

			return iFirst;
		}

		const auto& Sample = entries[index].sample;

		if (!Sample || !sequence.boxes.empty())
		{
			return 0;
		}

		// 시퀀서의 절대 틱은 남기고 Play All의 시작점만 첫 그림으로 옮긴다.
		return Steps * Sample->First_Tick();
	}
	int End() const
	{
		if (sequence.solo >= 0 && solo == -1)
		{
			return sequence.boxes[sequence.solo].End();
		}
		if (solo == -2)
		{
			int iEnd = 0;

			for (int i : marked)
			{
				iEnd = max(iEnd, lanes.at(i).ranges.back().second);
			}

			return iEnd;
		}

		return solo < 0 ? Playback_End() : lanes.at(solo).ranges.back().second;
	}
	bool Encounter() const { return group == EFFECT_GROUP::PARADOX || group == EFFECT_GROUP::HARBOR; }
	bool Boss() const { return group == EFFECT_GROUP::VENUS || group == EFFECT_GROUP::ACTION || Encounter(); }
};

// UV 반전과 관계없이 좌상단의 텍셀을 찾는다. 같은 IMG는 페이지를 옮겨도 한 트랙이다.
static const ResourceIndex::REPLAY_CELL* Find_ReplayCell(const Studio& s, const Visual& V)
{
	if (!V.key.starts_with("effect/rep/"))
	{
		return nullptr;
	}

	const auto ID = V.key.substr(7);
	const auto& Index = *s.resourceIndex;
	const auto Page = Index.ReplayCells.find(ID);
	const auto Clip = Index.clips.find(ID);

	if (Page == Index.ReplayCells.end() || Clip == Index.clips.end())
	{
		return nullptr;
	}

	const auto [w, h] = Clip->second.vPageSize;
	const int x = int(round((V.uv.x + min(0.f, V.uv.z)) * w));
	const int y = int(round((V.uv.y + min(0.f, V.uv.w)) * h));
	const auto Cell = Page->second.find({x, y});

	if (Cell == Page->second.end() || Cell->second.iFrame < 0 ||
		size_t(Cell->second.iFrame) >= Clip->second.frames.size())
	{
		return nullptr;
	}

	return &Cell->second;
}

// 연속 재생과 액션 박스의 단일 틱 평가에서 같은 월드 좌표와 직업 장비를 쓴다.
static const Shared::STATE_ACTOR& Add_SkillActor(Shared::S2C_STATE& state, uint8_t job, bool bPractice)
{
	state.me = "preview";
	state.practice = bPractice;
	state.phase = "battle";
	state.players.clear();
	auto& actor = state.players.emplace_back();
	actor.id = state.me;
	actor.slot = job;
	if (!job)
	{
		actor.weapon = "odyssey";
	}
	actor.hp = 1;
	actor.x = 10;
	actor.y = 7;
	actor.facing = 1;
	return actor;
}

static Shared::STATE_CAST& Add_SkillCast(Shared::S2C_STATE& State, uint8_t iSlot, int iTargetX,
										 int iDuration, int iElapsed)
{
	const auto& Actor = State.players.front();
	auto& Cast = State.casts.emplace_back();
	Cast.id = Actor.id;
	Cast.job = *Actor.slot;
	Cast.skill = iSlot;
	Cast.originX = Actor.x;
	Cast.originY = Actor.y;
	Cast.facing = Actor.facing;
	Cast.x = iTargetX;
	Cast.y = Actor.y;
	Cast.total = iDuration;
	Cast.left = iDuration - iElapsed;
	return Cast;
}

static void Evaluate_Skill(Client::CEffect& effects, Shared::S2C_STATE& state, int frame,
	bool swords, vector<Visual>& draws)
{
	state.tick = 100 + frame / Steps;
	const float extra = float(frame % Steps) / Steps;
	draws.clear();
	effects.Evaluate(state, extra, draws);
	if (swords)
	{
		effects.Draw_HandlingSwords(draws, state, state.players.front(), SkillFeet, extra);
	}
}

// 편집기에 선택한 스킬 하나만 보관한다. 앞으로 건너뛴 프레임은 시간 순으로 평가해 잔상 이력을 맞추고
// 뒤로 탐색할 때는 이미 만든 표본을 쓴다. 지면, 전경, 두 창은 같은 표본을 공유한다.
void EffectShowcase::Sample_Through(int sample)
{
	if (nextSample < 0 || sample < nextSample)
	{
		return;
	}
	Shared::S2C_STATE state{};
	Add_SkillActor(state, job, true);
	vector<Visual> draws;
	const bool swords = job == 1 && entries[index].slot == 11;
	for (; nextSample <= sample && nextSample < int(frames.size()); ++nextSample)
	{
		state.casts.clear();
		state.casts.push_back(*casts[nextSample]);
		Evaluate_Skill(*effects, state, nextSample, swords, draws);
		auto& output = frames[nextSample];
		output.reserve(draws.size());
		for (auto& visual : draws)
		{
			output.push_back({0, move(visual)});
		}
	}
}

void EffectShowcase::SampleSkill(Studio& s, int slot, bool cursorOnly)
{
	const auto& Entry = entries[index];
	const int ticks = Entry.ticks;
	// 통 폭발은 이전 8틱 시전을 두 번 연결한 편집 예제다. 수련장 W·E 단독 시연과 분리한다.
	const bool bBarrel = slot == -1;
	const bool bVolley = slot == -2;
	const int iNext = bBarrel ? 12 : bVolley ? Skill_Ticks(1, 11, "weaponmaster.alt") : ticks;
	const int iFirstSlot = bBarrel ? 3 : bVolley ? 11 : slot;
	const int iNextSlot = bBarrel ? 4 : 7;
	frames.resize(ticks * Steps);
	Shared::S2C_STATE state{};
	Add_SkillActor(state, job, !bBarrel);
	casts.resize(frames.size());
	effects->Stop();
	nextSample = cursorOnly && slot >= 0 ? 0 : -1;
	if (nextSample == 0)
	{
		auto& cast = Add_SkillCast(state, uint8_t(slot), 13, ticks, 0);
		cast.node = Entry.node.empty() ? "base" : Entry.node;
		cast.effectId = Entry.effect;
		for (int i = 0; i < int(casts.size()); ++i)
		{
			cast.left = ticks - i / Steps;
			casts[i] = cast;
		}
		return;
	}

	map<string, int> ids;
	vector<Visual> draws;

	for (int i = 0; i < int(frames.size()); ++i)
	{
		const int tick = i / Steps;
		const bool next = tick >= iNext;
		const int skill = next ? iNextSlot : iFirstSlot;
		const int age = tick - (next ? iNext : 0);
		const int duration = bBarrel ? 8 : next ? ticks - iNext : iNext;
		state.casts.clear();

		if (age < duration)
		{
			auto& cast = Add_SkillCast(state, uint8_t(skill), 13, duration, age);
			cast.node = Entry.node.empty() ? "base" : Entry.node;
			cast.effectId = slot < 0 ? SkillEffect(s.game, job, skill, cast.node) : Entry.effect;
			casts[i] = cast;
		}

		Evaluate_Skill(*effects, state, i, job == 1 && (skill == 11 || bVolley), draws);
		frames[i].reserve(draws.size());

		map<string, int> Occurrences;

		for (auto& v : draws)
		{
			const string label = v.key.empty() ? (v.pass == Pass::ELLIPSE ? "고리 · 타원" : "선 · 파편") :
								 v.key.starts_with("effect/") ? v.key.substr(7) : v.key;

			// 같은 시트의 동시 표본을 두 장짜리 지연 잔상으로 오인하지 않는다.
			const bool echo = job && (v.pass == Pass::SPRITE_TRAIL || v.pass == Pass::SPRITE_GHOST);
			const int iLayer = job && !echo ? Occurrences[label]++ : 0;
			const auto* Cell = Find_ReplayCell(s, v);
			const auto Key = Cell ? Cell->strImage : echo ? label + "/echo" :
							 iLayer ? label + "/layer" + to_string(iLayer) : label;
			const auto [it, added] = ids.try_emplace(Key, int(lanes.size()));

			if (added)
			{
				const auto found = s.resourceIndex->positions.find(label);
				const bool sheet = v.key.starts_with("effect/") && found != s.resourceIndex->positions.end();
				const bool bGlow = !job && skill == 1 && entries[index].node == "base" && label == "focus";
				const auto Name = Cell ? Cell->strImage.substr(Cell->strImage.find_last_of('/') + 1) :
								  bGlow ? "기본 Q · 보조광" :
								  echo ? "지연 잔상" : sheet ? s.assets.at(found->second).name : label;

				lanes.push_back({iLayer ? Name + " · 동시 그림 " + to_string(iLayer + 1) : Name, v.key});
				lanes.back().strElement = Key;
			}

			lanes[it->second].Include(i);
			frames[i].push_back({it->second, move(v)});
		}
	}
}

// 시전 중 임의의 틱으로 이동해도 All Effects와 같은 60Hz 표본과 그룹 배치를 읽는다.
// 시트, 항목 선택, 재생 커서는 현재 열어 둔 Effect Tool과 독립적이다.
struct SKILL_FRAME_CACHE
{
	EffectShowcase preview;
	string action;
	shared_ptr<Client::CEffect> evaluator;
	Json game, actions;
	map<string, Json> drafts;
};

// 새 스킬마다 원본 클립, 세 직업의 재생 표와 사운드 파일을 다시 파싱하지 않는다.
// UI 스레드에서 한 번에 한 동작만 표본화하며, 그 뒤 각 창은 자신의 프레임만 읽는다.
static shared_ptr<Client::CEffect> Preview_Evaluator(Studio& s)
{
	auto& cache = s.resourceIndex->skillFrames;
	if (!cache)
	{
		cache = make_shared<SKILL_FRAME_CACHE>();
	}

	if (!cache->evaluator || s.game != cache->game || s.resourceIndex->StyleDrafts != cache->drafts ||
		!s.actions.contains("version") || !s.actions.contains("actions") ||
		s.actions.at("version") != cache->actions.at("version") ||
		s.actions.at("actions") != cache->actions.at("actions"))
	{
		auto next = make_shared<Client::CEffect>();
		const auto& drafts = s.resourceIndex->StyleDrafts;
		const Json game = drafts.empty() ? Json{} : Preview_Game(s);
		if (FAILED(next->Load(fs::current_path(), false, drafts.empty() ? s.game : game, s.actions)))
		{
			return {};
		}
		cache->game = s.game;
		cache->drafts = drafts;
		cache->actions = {{"version", s.actions.at("version")}, {"actions", s.actions.at("actions")}};
		cache->evaluator = move(next);
		cache->action.clear();
	}
	cache->evaluator->Stop();
	return cache->evaluator;
}

bool Prime_Showcase(Studio& s)
{
	return s.resourceIndex && Preview_Evaluator(s) != nullptr;
}

// 게임과 같은 슬롯·분기·교체 효과를 평가한다. 전체 모션이나 모든 페이지를 로비에 올리지 않는다.
set<string> Opening_Visuals(Studio& s)
{
	set<string> keys;
	auto effects = Preview_Evaluator(s);
	if (!effects)
	{
		return keys;
	}

	for (int job = 0; job < 3; ++job)
	{
		const auto entries = Read_Skills(s.game, job);
		for (const auto& entry : entries)
		{
			if (entry.slot < 0)
			{
				continue;
			}
			effects->Stop();
			Shared::S2C_STATE state{};
			Add_SkillActor(state, job, true);
			auto& cast = Add_SkillCast(state, uint8_t(entry.slot), 13, entry.ticks, 0);
			cast.node = entry.node.empty() ? "base" : entry.node;
			cast.effectId = entry.effect;
			vector<Visual> draws;
			Evaluate_Skill(*effects, state, 0, job == 1 && entry.slot == 11, draws);
			for (const auto& visual : draws)
			{
				if (visual.rect.w > 0 && visual.rect.h > 0 && visual.color.w > 0 && !visual.key.empty())
				{
					keys.insert(visual.key);
				}
			}
		}
	}
	effects->Stop();
	return keys;
}

static EffectShowcase* Skill_Sample(Studio& s, const string& actionId, bool cursorOnly = false)
{
	if (!s.resourceIndex || actionId.empty())
	{
		return nullptr;
	}
	auto& cache = s.resourceIndex->skillFrames;
	if (!cache || cache->action != actionId || (!cursorOnly && cache->preview.nextSample >= 0))
	{
		EffectShowcase p;
		p.job = actionId.starts_with("ghostblade.") ? 2 : actionId.starts_with("weaponmaster.") ? 1 : 0;
		p.group = p.job == 2 ? EFFECT_GROUP::GHOST_BLADE : p.job == 1 ? EFFECT_GROUP::WEAPON_MASTER : EFFECT_GROUP::KNIGHT;
		p.entries = Read_Skills(s.game, p.job);
		const auto found = find_if(p.entries.begin(), p.entries.end(), [&](const auto& entry)
		{
			return entry.slot >= 0 && entry.action == actionId;
		});
		if (found == p.entries.end())
		{
			return nullptr;
		}
		p.effects = Preview_Evaluator(s);
		if (!p.effects)
		{
			return nullptr;
		}
		p.index = int(found - p.entries.begin());
		const bool grouped = s.actions.contains("effectSequences") && s.actions.at("effectSequences").contains(p.Sequence_Key());
		p.SampleSkill(s, found->slot, cursorOnly && !grouped && s.resourceIndex->ElementPreviews.empty());
		if (p.nextSample < 0)
		{
			p.Load_ElementPreviews(s);
			p.Load_Groups(s);
		}
		cache->preview = move(p);
		cache->action = actionId;
	}
	return &cache->preview;
}

bool Draw_SkillPose(Studio& s, ImDrawList& draw, const string& actionId, int frame, int ticks, ImVec2 feet, float scale)
{
	if (!s.windows.clientConnected || ticks <= 0)
	{
		return false;
	}
	const auto view = Read_FieldView();
	auto* p = view ? Skill_Sample(s, actionId, true) : nullptr;
	if (!p)
	{
		return false;
	}
	if (p->frames.empty() || frame < 0)
	{
		return false;
	}
	// 애니메이션 박스를 늘렸을 때도 첫 자세부터 마지막 자세까지 한 번만 통과한다.
	const size_t sample = min(p->frames.size() - 1, size_t(frame) * p->frames.size() / (ticks * Steps));
	p->Build_Poses(*view->pLevel, int(sample));
	if (p->poses.empty() || p->poses[sample].empty())
	{
		return false;
	}
	const FIELD_PLACEMENT where{SkillFeet, {feet.x, feet.y}, scale, false};
	for (const auto& part : p->poses.at(sample))
	{
		Draw_FieldVisual(s, draw, where.Place(part), {}, 1.f);
	}
	return true;
}

bool Draw_SkillEffectFrame(Studio& s, ImDrawList& draw, const string& actionId, int sample,
						   ImVec2 origin, float scale, bool ground, ImVec2 canvasOrigin, float canvasScale)
{
	if (!Ready_SkillPages(s, actionId))
	{
		return true;
	}
	auto* p = Skill_Sample(s, actionId, true);
	if (!p || sample < 0)
	{
		return false;
	}
	if (sample >= p->Playback_End())
	{
		return true;
	}
	p->frame = sample;
	p->Sample_Through(sample);
	const auto& items = p->Composed(sample);
	for (int pass = ground ? 0 : 1; pass <= (ground ? 0 : 2); ++pass)
	{
		for (const auto& item : items)
		{
			const auto& raw = item.visual;
			if (pass != (raw.ground ? 0 : raw.canvas ? 2 : 1))
			{
				continue;
			}
			auto v = p->nextSample < 0 && p->lanes[item.lane].Preview ? p->Apply_Preview(item) : raw;
			if (!v.canvas)
			{
				v.rect.x += 640.f - SkillFeet.x;
				v.rect.y += 480.f - SkillFeet.y;
			}
			Draw_FieldVisual(s, draw, v, v.canvas ? canvasOrigin : origin, v.canvas ? canvasScale : scale);
		}
	}
	return true;
}

// 표본은 임의의 고정 시각 대신 실제로 그릴 요소가 있는 틱에서 고른다.
// 시전 중간에 효과가 끊어지거나, 다른 슬롯의 시전으로 바뀌는 오류를 기록한다.
vector<int> Skill_SampleTicks(Studio& s, const SKILL_BINDING& binding)
{
	auto* p = Skill_Sample(s, binding.action);
	if (!p || int(p->casts.size()) != binding.ticks * Steps || p->frames.size() != p->casts.size())
	{
		throw runtime_error("시전 표본 길이 오류 " + binding.action);
	}
	// --check에서만 액션의 분할 계산과 이펙트 도구의 전체 계산을 원본 레이어 순서로 비교한다.
	EffectShowcase cursor;
	cursor.job = p->job;
	cursor.effects = p->effects;
	cursor.entries.push_back(p->entries[p->index]);
	cursor.SampleSkill(s, binding.slot, true);
	const auto sameLayer = [](const Layer& a, const Layer& b)
	{
		const auto& x = a.visual;
		const auto& y = b.visual;
		return x.key == y.key && x.pass == y.pass && x.ground == y.ground && x.canvas == y.canvas &&
			x.rect.x == y.rect.x && x.rect.y == y.rect.y && x.rect.w == y.rect.w && x.rect.h == y.rect.h &&
			x.uv.x == y.uv.x && x.uv.y == y.uv.y && x.uv.z == y.uv.z && x.uv.w == y.uv.w &&
			x.rotation == y.rotation && x.stroke == y.stroke && x.color.w == y.color.w;
	};
	vector<pair<int, int>> visible;
	for (int i = 0; i < int(p->casts.size()); ++i)
	{
		cursor.Sample_Through(i);
		if (!ranges::equal(cursor.frames[i], p->frames[i], sameLayer))
		{
			throw runtime_error("액션과 이펙트 도구의 원본 시전 표본 불일치 " + binding.action + " " + to_string(i));
		}
		const auto& cast = p->casts[i];
		if (!cast || cast->job != binding.job || cast->skill != binding.slot || cast->effectId != binding.effect ||
			cast->total != binding.ticks || cast->left != binding.ticks - i / Steps)
		{
			throw runtime_error("다른 스킬이 재생됩니다 " + binding.action);
		}
		if (i % Steps != 0 || i >= p->Playback_End())
		{
			continue;
		}
		p->frame = i;
		int count = 0;
		for (const auto& item : p->Composed(i))
		{
			const auto v = p->lanes[item.lane].Preview ? p->Apply_Preview(item) : item.visual;
			if (v.color.w > .02f && v.rect.w != 0.f && v.rect.h != 0.f)
			{
				++count;
			}
		}
		if (count)
		{
			visible.emplace_back(count, i / Steps);
		}
	}
	vector<int> result;
	const int n = int(visible.size());
	const int sections = min(3, n);
	for (int k = 0; k < sections; ++k)
	{
		const auto first = visible.begin() + k * n / sections;
		const auto last = visible.begin() + (k + 1) * n / sections;
		result.push_back(max_element(first, last)->second);
	}
	return result;
}

// 각 박스는 640×360의 입력을 두 배로 옮겼다. 보스의 고유 시트는 clips.json의 프레임별 잘림을 유지한다.
static void Append_Box(const Studio& s,
					   const Client::CEffect& Effects,
					   const EFFECT_BOX& Box,
					   float fTick,
					   bool bGround,
					   vector<Visual>& Out)
{
	if (fTick < Box.start || fTick >= Box.end || Box.asset.empty())
	{
		return;
	}

	const float fLocal = fTick - Box.start;
	const float fHalf = Box.size * .5f;
	const auto v = Box.vCenter;

	if (!Box.asset.starts_with("Raid/"))
	{
		Effects.Clip(Out, Box.asset, {v.x - fHalf, v.y - fHalf, Box.size, Box.size}, 1.f, fLocal, false, bGround);
		return;
	}

	if (!s.raids)
	{
		return;
	}

	const auto FindSheet = [&](span<const RAID_LOOK> Looks) -> const RAID_CLIP*
	{
		for (const auto& Look : Looks)
		{
			if (Look.effect.sheet.strTexture == Box.asset)
			{
				return &Look.effect;
			}
		}

		return nullptr;
	};
	const auto* pClip = FindSheet(s.raids->bosses);

	if (!pClip)
	{
		pClip = FindSheet(s.raids->phases);
	}

	if (!pClip)
	{
		return;
	}

	const auto& Sheet = pClip->sheet;
	const auto& Frame = pClip->Sample(fLocal / Shared::TICKS_PER_SECOND);

	// 베누스의 첫 장은 폭 32픽셀뿐이다. 모든 장의 공통 경계를 기준으로 잡아 파편이 퍼지는 크기를 유지한다.
	const auto& First = Sheet.Frames.front();
	float fLeft = First.fLeft, fTop = First.fTop;
	float fRight = fLeft + First.Source.w, fBottom = fTop + First.Source.h;

	for (const auto& Part : Sheet.Frames)
	{
		fLeft = min(fLeft, Part.fLeft);
		fTop = min(fTop, Part.fTop);
		fRight = max(fRight, Part.fLeft + Part.Source.w);
		fBottom = max(fBottom, Part.fTop + Part.Source.h);
	}

	const float fSize = Box.size / max(fRight - fLeft, fBottom - fTop);
	const Engine::float2_t vAnchor{v.x - .5f * (fLeft + fRight) * fSize, v.y - .5f * (fTop + fBottom) * fSize};
	Out.push_back({Box.asset, Engine::CSprite::Frame_Rect(Frame, vAnchor, fSize, false),
				   Engine::CSprite::Atlas_UV(Frame.Source, Sheet.vSheetSize, false),
				   {1, 1, 1, 1}, Pass::ALPHA_BLEND});
}

// 전조와 원본 패턴의 원형 이펙트는 유지한다. 편집기에서 덧그리는 판정만 노란 테두리로 표시한다.
static void Append_HitBox(Frame& output, int lane, Engine::float2_t center, float radius)
{
	const float w = 100.f * radius, h = 60.f * radius;
	const float x = center.x - w * .5f, y = center.y - h * .5f;
	const float edge = min(2.f, min(w, h) * .5f);
	for (const Engine::SPRITE_RECT& rect : array<Engine::SPRITE_RECT, 4>{{
		{x, y, w, edge}, {x, y + h - edge, w, edge}, {x, y, edge, h}, {x + w - edge, y, edge, h}}})
	{
		Visual line{};
		line.rect = rect;
		line.pass = Pass::COLOR;
		line.color = {1.f, .87f, .05f, 1.f};
		output.push_back({lane, move(line)});
	}
}

void EffectShowcase::SampleAction(Studio& s, const BOSS_SAMPLE& Sample)
{
	const auto& Take = entries[index];
	const auto& Warning = Sample.warning;
	const auto& Impact = Sample.impact;
	const auto& Signature = Sample.signature;
	const int iEnd = Sample.End_Tick();
	frames.resize(iEnd * Steps);

	const auto AddLane = [&](const string& strName, const string& strSource, int iStart, int iStop)
	{
		lanes.push_back({strName, strSource, {{iStart * Steps, iStop * Steps}}});
		return int(lanes.size()) - 1;
	};
	const int iWarning = AddLane("전조", "effect/" + Warning.asset, Warning.start, Warning.end);
	const int iImpact = AddLane("타격", "effect/" + Impact.asset, Impact.start, Impact.end);
	const int iHit = AddLane("판정 범위", "hitbox", Sample.hitStart, Sample.hitEnd);
	const int iSignature = Signature.asset.empty() ? -1 :
		AddLane("고유 효과", Signature.asset, Signature.start, Signature.end);
	const int iGate = !Sample.arrangement.empty() ? AddLane("관문 장식 비교", Sample.arrangement, Warning.start, Impact.end) : -1;

	// 비교용 한 표본은 전조·적중·종료를 초안에서 읽는다. 서버와 문서에는 원래 patternId가 남는다.
	Shared::S2C_STATE State{};
	State.phase = "battle";
	State.venus.gate = Take.gate;
	auto& Boss = State.enemies.emplace_back();
	Boss.kind = "warden";
	Boss.hp = 1;
	auto& Cue = State.bossCues.emplace_back();
	Cue.patternId = Sample.arrangement;
	Cue.startTick = Warning.start;
	Cue.hitTick = Impact.start;
	Cue.endTick = Impact.end;
	Cue.radius = Sample.radius;
	vector<Visual> Draws;

	for (int i = 0; i < int(frames.size()); ++i)
	{
		const float fTick = float(i) / Steps;
		auto& Out = frames[i];
		const auto Append = [&](const EFFECT_BOX& Box, int iLane)
		{
			Draws.clear();
			Append_Box(s, *effects, Box, fTick, iLane == iWarning, Draws);

			for (auto& V : Draws)
			{
				Out.push_back({iLane, move(V)});
			}
		};

		Append(Warning, iWarning);

		if (iSignature >= 0)
		{
			Append(Signature, iSignature);
		}

		if (iGate >= 0 && fTick >= Warning.start && fTick < Impact.end)
		{
			State.tick = i / Steps;
			Cue.stage = fTick < Impact.start ? "telegraph" : "impact";
			Draws.clear();
			Venus::Evaluate(State, float(i % Steps) / Steps, *assets, *effects, Draws);

			for (auto& V : Draws)
			{
				// 월드 셀 (0,0)의 중심에서 편집자가 옮긴 콜라이더의 중심으로 평행 이동한다.
				V.rect.x += Sample.vHitCenter.x - 65.f;
				V.rect.y += Sample.vHitCenter.y - 265.f;
				Out.push_back({iGate, move(V)});
			}
		}

		Append(Impact, iImpact);

		if (fTick >= Sample.hitStart && fTick < Sample.hitEnd)
		{
			Append_HitBox(Out, iHit, Sample.vHitCenter, Sample.radius);
		}
	}
}

// 시간축의 0은 전조의 시작이다. 다음 패턴까지의 대기는 합성 화면에서만 재생하고 판정과 이펙트를 늘리지 않는다.
void EffectShowcase::SampleGate(const Json& Row)
{
	const int iHit = Row.at("windup");
	const int iLogic = Row.value("logicDuration", 1);
	const int iEnd = Venus_Ticks(Row);
	const float fRadius = Row.at("radius");
	frames.assign(entries[index].ticks * Steps, {});
	lanes = {
		{"경고 원", "State.warnings", {{0, iHit * Steps}}},
		{"고유 전조", "ready", {{0, iHit * Steps}}, Row.at("ready").at("anchor") == "boss"},
		{"고유 타격", "impact", {{iHit * Steps, iEnd * Steps}}, Row.at("impact").at("anchor") == "boss"},
		{"피해 판정", "logicDuration", {{iHit * Steps, (iHit + iLogic) * Steps}}}
	};

	Shared::S2C_STATE State{};
	State.phase = "battle";
	State.venus.gate = entries[index].gate;
	auto& Cue = State.bossCues.emplace_back();
	Cue.patternId = entries[index].pattern;
	Cue.sequenceId = entries[index].action;
	Cue.radius = fRadius;
	Cue.hitTick = iHit;
	Cue.endTick = iEnd;
	vector<Visual> Draws;
	map<string, int> StarSheets;

	for (int i = 0; i < iEnd * Steps; ++i)
	{
		const float fTick = float(i) / Steps;
		const bool bReady = fTick < iHit;
		auto& Output = frames[i];

		Draws.clear();
		size_t iLineStart = SIZE_MAX;
		if (Venus::Draw_Preview(Row, fTick, GateTarget, GatePose(entries[index], fTick).feet, *assets, Draws, &iLineStart))
		{
			for (size_t j = 0; j < Draws.size(); ++j)
			{
				auto& Item = Draws[j];
				const bool sheet = Item.key.find("/fx-") != string::npos;
				int lane = sheet ? (bReady ? 1 : 2) : bReady ? 0 : fTick < iHit + iLogic ? 3 : 2;
				// 원본 한 장을 여러 위치에 재생해도 시트별 Solo와 실제로 화면에 등장한 구간을 유지한다.
				if (Item.key.starts_with("Raid/venus3/stars/"))
				{
					const auto [it, added] = StarSheets.emplace(Item.key, int(lanes.size()));
					if (added)
					{
						lanes.push_back({Item.key.substr(Item.key.rfind('/') + 1), Item.key});
					}
					lane = it->second;
					lanes.at(lane).Include(i);
				}
				Output.push_back({lane, move(Item), j >= iLineStart});
			}

			continue;
		}

		if (bReady)
		{
			for (const float fFill : {1.f, fTick / iHit})
			{
				if (fFill <= 0.f)
				{
					continue;
				}

				const float w = 50 * fRadius * fFill, h = 30 * fRadius * fFill;
				Visual Circle{};
				Circle.rect = {GateTarget.x - w, GateTarget.y - h, 2 * w, 2 * h};
				Circle.pass = Pass::ELLIPSE;
				Circle.ground = true;
				Circle.color = {.92f, .01f, .15f, fFill == 1.f ? .28f : .51f};
				Output.push_back({0, Circle});
				Circle.stroke = 2;
				Circle.color = {1, .87f, 1, 1};
				Output.push_back({0, Circle});
			}
		}

		// 편집 화면은 주표적 한 곳만 표시한다. 여러 대상의 선택과 배치는 서버가 결정한다.
		// 긴 피해 판정은 실전의 Sample과 같이 전체 충격 구간을 시트의 8틱으로 환산한다.
		const float fBranchTick = bReady ? fTick : iHit + 8.f * (fTick - iHit) / (iEnd - iHit);
		Draws.clear();
		Venus::Draw_Branch(Row, fBranchTick, GateTarget, GateFeet, 0, Draws);

		for (auto& Item : Draws)
		{
			Output.push_back({bReady ? 1 : 2, move(Item)});
		}

		// 서버가 지정하는 공통 경고·타격 그림은 고유 시트와 별도 트랙에서 실전과 같은 방식으로 평가한다.
		State.tick = i / Steps;
		Cue.stage = bReady ? "telegraph" : "impact";
		Cue.effectId = Row.at(bReady ? "telegraphEffect" : "impactEffect").get<string>();
		Draws.clear();
		effects->Evaluate(State, float(i % Steps) / Steps, Draws);

		for (auto& Item : Draws)
		{
			if (Item.color.w <= 0.f)
			{
				continue;
			}

			if (lanes.size() == 4)
			{
				lanes.push_back({"공통 시트", "bossCues.effectId"});
			}

			lanes.back().Include(i);
			Item.rect.x += GateTarget.x - 65.f;
			Item.rect.y += GateTarget.y - 265.f;
			Output.push_back({4, move(Item)});
		}

		if (!bReady && fTick < iHit + iLogic)
		{
			Append_HitBox(Output, 3, GateTarget, fRadius);
		}
	}
}

void EffectShowcase::SampleEncounter()
{
	const auto& entry = entries.at(index);
	const bool first = entry.actor == "vanitas";
	const bool harbor = group == EFFECT_GROUP::HARBOR;
	if (!first && !harbor && FAILED(assets->Load_ParadoxActors(entry.gate)))
	{
		throw runtime_error("미궁 외형을 읽을 수 없습니다. " + entry.actor);
	}

	Shared::S2C_STATE state{};
	state.map = harbor ? "harbor" : "ruins";
	state.phase = "battle";
	if (!harbor)
	{
		state.paradox.emplace().gate = entry.gate;
	}
	auto& boss = state.enemies.emplace_back();
	boss.kind = "warden";
	boss.id = harbor ? entry.actor : "warden";
	boss.maxHp = 1000;
	boss.hp = entry.actor == "nantia" ? 800 : 1000;
	boss.x = 15;
	boss.y = 6;
	boss.facing = -1;
	auto& player = state.players.emplace_back();
	state.me = player.id = "sample";
	player.x = 8;
	player.y = 6;
	player.maxHp = player.hp = 100;
	const auto* look = first || harbor ? nullptr : assets->Paradox_Actor(entry.gate, boss.hp, boss.maxHp);
	if (!first && !harbor && !look)
	{
		throw runtime_error("미궁 기본 동작이 없습니다. " + entry.actor);
	}

	frames.assign(entry.ticks * Steps, {});
	map<string, int> tracks;
	vector<Visual> draws;
	for (int i = 0; i < int(frames.size()); ++i)
	{
		state.tick = i / Steps;
		if (state.paradox)
		{
			state.paradox->ticksLeft = uint16_t(Shared::PARADOX_TICKS - state.tick);
		}
		const float extra = float(i % Steps) / Steps;
		state.bossCues.clear();
		for (const auto& original : entry.cues)
		{
			if (state.tick < original.startTick || state.tick >= original.endTick)
			{
				continue;
			}

			auto& cue = state.bossCues.emplace_back(original);
			cue.stage = state.tick < cue.hitTick ? "telegraph" : "impact";
			cue.effectId = cue.patternId + "." + cue.stage;
		}

		const auto submit = [&](const string& label, const string& key, Visual item)
		{
			const auto [it, added] = tracks.emplace(label + "/" + key, int(lanes.size()));
			if (added)
			{
				lanes.push_back({label, key});
			}

			lanes.at(it->second).Include(i);
			frames[i].push_back({it->second, move(item)});
		};

		const bool ready = state.tick < uint64_t(entry.windup);
		state.bossAction = ready ? "idle" : "strike";
		const bool dash = entry.pattern == "paradox.disso_nantia.dash" && !ready;
		const bool dive = entry.pattern == "harbor.rubra.dive" && !ready;
		boss.x = dive ? 8 : dash ? 9 : 15;
		boss.stepTicks = dash ? 4 : 0;
		const float travel = dash ? clamp((float(i) / Steps - entry.windup) / 4.f, 0.f, 1.f) : 0.f;
		const Engine::float2_t feet{dive ? 465.f : 815.f - 300.f * travel, 445.f};
		auto body = Client::CEffect_Paradox::Body(state, extra, feet, true, *assets);
		if (harbor)
		{
			body = Client::CEffect_Harbor::Body(state, extra, feet, true, *assets);
		}
		if (!body && first)
		{
			body = Client::CEffect_Vanitas::Body(state, extra, feet, true, false);
		}

		if (!body)
		{
			const auto& idle = look->idle;
			const auto& sheet = idle.sheet;
			const auto& pose = sheet.Frames.at(size_t(double(i) * idle.fps / Rate) % sheet.Frames.size());
			body.emplace();
			body->strTexture = sheet.strTexture;
			body->Rect = Engine::CSprite::Frame_Rect(pose, feet, look->scale, true);
			body->vUV = Engine::CSprite::Atlas_UV(pose.Source, sheet.vSheetSize, true);
		}

		submit(body->strTexture.ends_with("/idle.png") ? "대기 자세" : "시전 자세", body->strTexture,
			{body->strTexture, body->Rect, body->vUV, body->vColor, body->ePass, false, false, body->fRotation, body->fStroke});

		draws.clear();
		if (first)
		{
			Client::CEffect_Vanitas::Evaluate(state, extra, draws);
		}
		if (harbor)
		{
			Client::CEffect_Harbor::Evaluate(state, extra, draws);
		}
		else
		{
			Client::CEffect_Paradox::Evaluate(state, extra, draws);
		}
		for (auto& item : draws)
		{
			if (item.color.w <= 0.f || item.rect.w <= 0.f || item.rect.h <= 0.f)
			{
				continue;
			}

			string label = ready ? "전조" : "타격";
			const string key = item.key;
			if (key.empty())
			{
				label += item.ground ? " · 바닥" : " · 입자";
			}
			else
			{
				label += " · " + key.substr(key.rfind('/') + 1);
			}

			submit(label, key, move(item));
		}
	}
}

// 60Hz의 원본 표본을 유지한다. 편집 중에는 배치 시각을 바꿔도 시트와 원본 프레임을 다시 만들지 않는다.
int EffectShowcase::Playback_End() const
{
	int end = static_cast<int>(frames.size());
	for (const auto& box : sequence.boxes)
	{
		if (box.Ready())
		{
			end = max(end, box.End());
		}
	}
	return end;
}

string EffectShowcase::Sequence_Key() const
{
	const auto& entry = entries.at(index);
	return format("{}/{}/{}/{}/{}/{}/{}", int(group), entry.gate, entry.slot, entry.node,
		entry.action, entry.pattern, entry.phase);
}

void EffectShowcase::Load_Groups(const Studio& s)
{
	sequence = {};
	sequence.key = Sequence_Key();
	if (!s.actions.contains("effectSequences") || !s.actions.at("effectSequences").contains(sequence.key))
	{
		return;
	}

	map<string, int> ids;
	for (int i = 0; i < int(lanes.size()); ++i)
	{
		ids.emplace(lanes[i].strElement, i);
	}
	for (const auto& row : s.actions.at("effectSequences").at(sequence.key))
	{
		EFFECT_PLACEMENT box;
		box.id = row.at("id");
		box.name = row.at("name");
		box.members = row.at("members").get<vector<string>>();
		box.start = row.at("start");
		box.duration = row.at("duration");
		box.first = int(frames.size());
		for (const auto& key : box.members)
		{
			const auto it = ids.find(key);
			if (it == ids.end())
			{
				continue;
			}
			const auto& ranges = lanes[it->second].ranges;
			box.tracks.insert(it->second);
			box.first = min(box.first, ranges.front().first);
			box.last = max(box.last, ranges.back().second);
		}
		if (box.start < 0 || box.duration < 1 || box.duration > 36000 || box.start > 36000 - box.duration)
		{
			throw runtime_error("잘못된 이펙트 그룹 시간 · " + box.id);
		}
		sequence.stale |= !box.Ready();
		sequence.boxes.push_back(move(box));
	}
}

void EffectShowcase::Store_Groups(Studio& s)
{
	auto& doc = s.actions["effectSequences"];
	if (sequence.boxes.empty())
	{
		doc.erase(sequence.key);
		if (doc.empty())
		{
			s.actions.erase("effectSequences");
		}
	}
	else
	{
		auto& rows = doc[sequence.key] = Json::array();
		for (const auto& box : sequence.boxes)
		{
			rows.push_back({{"id",box.id}, {"name",box.name}, {"start",box.start},
				{"duration",box.duration}, {"members",box.members}});
		}
	}
	sequence.stale = any_of(sequence.boxes.begin(), sequence.boxes.end(), [](const auto& box){ return !box.Ready(); });
	s.dirtyActions = true;
	if (s.resourceIndex->skillFrames)
	{
		s.resourceIndex->skillFrames->action.clear();
	}
}

void EffectShowcase::Select_Box(int i)
{
	Select_Boxes(i < 0 ? set<int>{} : set<int>{i}, i);
	Seek(i < 0 ? frame : sequence.boxes.at(i).start);
}

void EffectShowcase::Select_Boxes(set<int> boxes, int active)
{
	sequence.selection = move(boxes);
	sequence.active = sequence.selection.empty() ? -1 :
		sequence.selection.contains(active) ? active : *sequence.selection.begin();
	sequence.solo = -1;
	solo = -1;
	marked.clear();
	if (sequence.active < 0)
	{
		return;
	}
	const auto& box = sequence.boxes.at(sequence.active);
	snprintf(sequence.title, sizeof(sequence.title), "%s", box.name.c_str());
	for (int iBox : sequence.selection)
	{
		const auto& tracks = sequence.boxes.at(iBox).tracks;
		marked.insert(tracks.begin(), tracks.end());
	}
	if (!marked.empty())
	{
		selected = *marked.begin();
		bRevealDetail = true;
	}
}

void EffectShowcase::Create_Box(Studio& s, bool duplicate)
{
	if (sequence.boxes.size() >= 64 || (duplicate ? sequence.active < 0 : marked.empty()))
	{
		return;
	}
	EFFECT_PLACEMENT box;
	int id = 0;
	do
	{
		box.id = "group-" + to_string(++id);
	}
	while (any_of(sequence.boxes.begin(), sequence.boxes.end(), [&](const auto& existing){ return existing.id == box.id; }));
	box.name = "Group " + to_string(id);
	if (duplicate)
	{
		const auto& current = sequence.boxes[sequence.active];
		box.tracks = current.tracks;
		box.start = min(current.End(), 36000 - current.duration);
		box.duration = current.duration;
	}
	else
	{
		box.tracks = marked;
	}
	box.first = int(frames.size());
	for (const int i : box.tracks)
	{
		const auto& lane = lanes.at(i);
		box.members.push_back(lane.strElement);
		box.first = min(box.first, lane.ranges.front().first);
		box.last = max(box.last, lane.ranges.back().second);
	}
	if (!duplicate)
	{
		box.start = box.first;
		box.duration = box.last - box.first;
	}
	if (!box.Ready() || box.duration <= 0 || box.members.size() > 512)
	{
		s.status = "한 그룹의 요소를 1~512개 선택하세요.";
		return;
	}
	sequence.boxes.push_back(move(box));
	Select_Box(int(sequence.boxes.size()) - 1);
	Store_Groups(s);
	s.status = "그룹을 배치했습니다. 선택한 박스의 양끝과 본문을 끌어 조정하세요.";
}

// 원본 Solo와 좌측 요소 선택은 원래 시간으로, 전체 합성과 배치 재생은 그룹 시각으로 평가한다.
// 같은 요소가 복수 박스에 연결돼도 원래 위치에서 한 번 더 재생하지 않는다.
const Frame& EffectShowcase::Composed(int sample) const
{
	if (sequence.boxes.empty() || solo != -1)
	{
		if (sample < 0 || size_t(sample) >= frames.size())
		{
			mixed.clear();
			return mixed;
		}
		return frames.at(sample);
	}

	mixed.clear();
	vector<int> owner(lanes.size(), -1);
	for (int i = 0; i < int(sequence.boxes.size()); ++i)
	{
		const auto& box = sequence.boxes[i];
		if (!box.Ready())
		{
			continue;
		}
		for (int lane : box.tracks)
		{
			owner[lane] = i;
		}
	}
	// 같은 원본 프레임에 있는 레이어는 원래 제출 순서를 보존한다.
	map<int, vector<int>> samples;
	if (sequence.solo < 0 && sample < int(frames.size()))
	{
		samples[sample].push_back(-1);
	}
	for (int i = 0; i < int(sequence.boxes.size()); ++i)
	{
		const auto& box = sequence.boxes[i];
		if (!box.Ready() || (sequence.solo >= 0 && sequence.solo != i) || sample < box.start || sample >= box.End())
		{
			continue;
		}
		const int source = box.first + int(int64_t(sample - box.start) * (box.last - box.first) / box.duration);
		samples[source].push_back(i);
	}
	for (const auto& [source, active] : samples)
	{
		for (const auto& item : frames.at(source))
		{
			for (int i : active)
			{
				if (i < 0 ? owner[item.lane] < 0 : sequence.boxes[i].tracks.contains(item.lane))
				{
					mixed.push_back(item);
					mixed.back().sourceFrame = source;
				}
			}
		}
	}
	return mixed;
}

void EffectShowcase::Select(Studio& s, int which)
{
	// 전체 시연이 공용 평가기를 점유하면 액션의 진행 중이던 계산은 복귀 시 다시 시작한다.
	if (auto& cache = s.resourceIndex->skillFrames; cache && cache->preview.nextSample >= 0)
	{
		cache->action.clear();
	}
	bFinished = bSeekRequested = bStartRequested = false;
	sequence = {};
	Scale.bFitRequested = true;
	index = which;
	solo = -1;
	marked.clear();
	iRangeAnchor = -1;
	selected = 0;
	playing = all = false;
	reveal = bRevealFile = true;
	bRevealTimeline = bRevealDetail = true;
	fraction = 0;
	frame = 0;
	frames.clear();
	poses.clear();
	casts.clear();
	motion = {};
	bFaceLeft.reset();
	lanes.clear();

	const auto& Entry = entries[index];

	if (Encounter())
	{
		s.ownerFilter = "boss/" + Entry.actor;
		SampleEncounter();
	}
	else if (Entry.sample)
	{
		s.ownerFilter = raidBosses[Entry.gate].owner;
		SampleAction(s, *Entry.sample);
		frame = First();
	}
	else if (!Boss())
	{
		s.ownerFilter = job == 1 ? "character/diver" : job == 2 ? "character/keeper" : "character/breaker";
		SampleSkill(s, Entry.slot);
		if (!s.windows.clientConnected && Entry.slot >= 0 && s.actions.contains("actions"))
		{
			for (const auto& action : s.actions.at("actions"))
			{
				if (action.at("id") != Entry.action)
				{
					continue;
				}

				// 효과의 0프레임은 액션 문서에서 skill 박스의 시작 틱이다.
				int actorStart{}, skillStart{};
				for (const auto& cue : action.at("tracks"))
				{
					if (cue.at("id") == "actor" && cue.at("kind") == "actor")
					{
						motion.asset = cue.at("asset").get<string>();
						actorStart = cue.at("start");
						motion.ticks = cue.at("end").get<int>() - actorStart;
					}
					if (cue.at("id") == "skill")
					{
						skillStart = cue.at("start");
					}
				}
				motion.offset = skillStart - actorStart;
				break;
			}
		}

		// Q 첫 레이어는 보조광이다. 이름과 함께 실제로 교체·편집할 본체를 먼저 가리킨다.
		if (!job && Entry.slot == 1 && Entry.node == "base")
		{
			for (int i = 0; i < int(lanes.size()); ++i)
			{
				if (lanes[i].source == "effect/breaker.hookshot" || lanes[i].source == "effect/q")
				{
					selected = i;
					break;
				}
			}
		}
	}
	else
	{
		s.ownerFilter = raidBosses.at(Entry.gate).owner;
		SampleGate(s.game.at("venusPatterns").at(index));
		selected = 1;
	}

	Load_ElementPreviews(s);
	Load_Groups(s);
	Load_Audio(s);
	Select_Picture(s, false);
}

// 바니타스의 네 동작은 같은 파일 안의 서로 다른 영역을 쓴다.
static string PictureID(const Take& entry, const string& key)
{
	if (key == "Paradox/Vanitas/body.png" && entry.pattern.starts_with("vanitas."))
	{
		return "motion/paradox/vanitas/" + entry.pattern.substr(8);
	}
	return key.starts_with("effect/") ? key.substr(7) : key;
}

// 이미 진행한 장면으로 진입하면 끝난 컷인보다 현재 보이는 그림을 먼저 고른다.
// 사용자가 트랙을 고른 뒤에는 빈 구간을 탐색해도 선택을 유지한다.
void EffectShowcase::Select_Picture(Studio& s, bool bVisible)
{
	if (lanes.empty() || frames.empty())
	{
		return;
	}

	const Layer* pPicture = nullptr;

	for (const auto& Item : Composed(frame))
	{
		if (!Includes(Item.lane) || Item.visual.key.empty() || Item.visual.color.w <= 0.f)
		{
			continue;
		}

		if (Item.lane == selected)
		{
			pPicture = &Item;
			break;
		}

		if (bVisible && !pPicture)
		{
			pPicture = &Item;
		}
	}

	if (pPicture)
	{
		selected = pPicture->lane;
	}

	const string& Key = pPicture ? pPicture->visual.key : lanes.at(selected).source;
	const string ID = PictureID(entries[index], Key);

	if (s.resourceIndex->clips.contains(ID) && AssetOwner(s, ID) == s.ownerFilter)
	{
		s.SelectAsset(ID);
	}
}

void EffectShowcase::Play(int layer)
{
	sequence.solo = -1;
	bFaceLeft.reset();
	bFinished = bSeekRequested = false;
	bStartRequested = true;
	solo = layer;
	all = false;
	playing = true;
	frame = First();
	fraction = 0;
}

// 검색어는 한 항목을 찾는 용도다. 미궁·항구의 보스 선택은 연속 재생의 범위도 정한다.
int EffectShowcase::Next_Entry(int iFrom) const
{
	for (int i = iFrom; i < int(entries.size()); ++i)
	{
		if (filterActor.empty() || entries[i].actor == filterActor)
		{
			return i;
		}
	}
	return -1;
}

void EffectShowcase::Play_All(Studio& s)
{
	const int iFirst = Next_Entry(0);
	if (iFirst < 0)
	{
		return;
	}

	search[0] = 0;
	Select(s, iFirst);
	s.windows.clientPreview = true;
	bStartRequested = true;
	playing = all = true;
}

void EffectShowcase::PlayGroup()
{
	if (!marked.empty())
	{
		Play(-2);
	}
}

bool EffectShowcase::Includes(int iLane) const
{
	if (solo == -2)
	{
		return marked.contains(iLane);
	}

	if (solo >= 0)
	{
		if (group == EFFECT_GROUP::VENUS && (solo == 1 || solo == 2))
		{
			// 스포트라이트처럼 고유 시트를 생략하는 패턴도 전조·타격 별도 재생에서 기믹이 보인다.
			return solo == iLane || iLane == (solo == 1 ? 0 : 3) ||
				lanes.at(iLane).source.starts_with("Raid/venus3/stars/");
		}

		return solo == iLane;
	}

	const auto& Entry = entries[index];

	return compare || !Entry.sample || Entry.sample->arrangement.empty() || iLane != int(lanes.size()) - 1;
}

void EffectShowcase::Advance(Studio& s, float dt)
{
	if (!playing || !(dt > 0.f) || !isfinite(dt))
	{
		return;
	}

	fraction += double(dt) * Rate * speed;
	const int iFrames = int(fraction);
	frame += iFrames;
	fraction -= iFrames;

	// 60Hz로 나누어떨어지지 않는 모니터에서도 항목 경계를 지날 때 남은 재생 시간을 보존한다.
	while (frame >= End())
	{
		const int iCarry = frame - End();
		if (all)
		{
			int iNext = Next_Entry(index + 1);
			if (iNext < 0 && repeat)
			{
				iNext = Next_Entry(0);
			}
			if (iNext >= 0)
			{
				const double fCarry = fraction;
				Select(s, iNext);
				all = playing = true;
				frame += iCarry;
				fraction = fCarry;
				continue;
			}
		}
		else if (repeat)
		{
			frame = First() + iCarry % (End() - First());
			return;
		}
		frame = End() - 1;
		Finish();
		return;
	}
}

static const RAID_LOOK& PreviewLook(const Studio& s, const Take& Entry)
{
	if (Entry.formation == "spotlight")
	{
		return s.raids->phases.at(0);
	}

	if (Entry.gate == 3 && Entry.phase > 1)
	{
		return s.raids->phases.at(Entry.phase - 2);
	}

	return s.raids->bosses.at(Entry.gate);
}

static Visual PreviewBody(const RAID_LOOK& Look, double dSeconds, GATE_POSE Pose)
{
	// 시퀀서 초안은 박스의 첫 그림부터, 게임 패턴은 공격 접촉 그림이 첫 적중에 오도록 한 번만 읽는다.
	const double dHit = double(Pose.iHitTick) / Shared::TICKS_PER_SECOND;
	const auto* pAttack = Pose.idle ? nullptr :
		Look.attack.Sample_Once(dSeconds - dHit, Pose.iHitTick ? Look.iAttackContactFrame : 0);
	const auto& Clip = pAttack ? Look.attack : Look.idle;
	const auto& Frame = pAttack ? *pAttack : Look.idle.Sample(dSeconds);
	Visual Body;
	Body.key = Clip.sheet.strTexture;
	Body.rect = Engine::CSprite::Frame_Rect(Frame, Pose.feet, Look.scale * Pose.scale, Pose.flip);
	Body.uv = Engine::CSprite::Atlas_UV(Frame.Source, Clip.sheet.vSheetSize, Pose.flip);
	Body.color.w = Pose.alpha;
	return Body;
}

// 패턴을 편집할 때에는 재생 목록을 다시 열지 않고 현재 행의 시각과 위치를 바로 평가한다.
// 게임 레벨이 없는 경우에만 배경과 배우를 합성한다. 시선과 발 위치는 Effect Tool의 표본과 같다.
void Draw_VenusStage(Studio& s, const Json& row, float tick, ImDrawList& draw, ImVec2 origin, float scale,
					bool onBoss, bool defaultActor, bool onField)
{
	if (!s.device || !s.resourceIndex || !s.raids)
	{
		return;
	}
	auto& assets = s.resourceIndex->venusAssets;
	if (!assets)
	{
		ComPtr<ID3D11DeviceContext> context;
		s.device->GetImmediateContext(&context);
		auto next = make_shared<Client::CSpriteAsset>(ComPtr<ID3D11Device>(s.device), context);
		if (FAILED(next->Load_Venus()) || FAILED(Venus::Ready_CutIns(*next)))
		{
			s.status = "관문 미리보기 시트를 준비하지 못했습니다.";
			return;
		}
		assets = move(next);
	}

	const auto entry = Read_VenusBranch(row, Json::array());
	const bool active = tick >= 0 && tick < entry.activeTicks;
	const bool prison = active && entry.formation == "prison" && tick >= entry.windup;
	auto pose = active ? GatePose(entry, tick) : GATE_POSE{};
	if (!active)
	{
		pose.idle = true;
	}
	if (!onBoss && !onField)
	{
		const auto path = "Map/" + assets->Venus_Background(entry.gate, entry.phase, prison) + ".png";
		if (auto* bg = s.Texture(path))
		{
			draw.AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(bg)), origin,
				{origin.x + 1280.f * scale, origin.y + 720.f * scale});
		}
	}
	const auto boss = onBoss ? Engine::float2_t{s.commands.bossX, s.commands.bossY} : pose.feet;
	const auto target = onBoss ? Engine::float2_t{boss.x + (boss.x < 700.f ? 340.f : -340.f), boss.y - 90.f} : GateTarget;
	vector<Visual> items;
	if (active && !Venus::Draw_Preview(row, tick, target, boss, *assets, items))
	{
		const float frame = tick < entry.windup ? tick :
			entry.windup + 8.f * (tick - entry.windup) / (entry.activeTicks - entry.windup);
		Venus::Draw_Branch(row, frame, target, boss, 0, items);
	}

	for (int pass = 0; pass < 3; ++pass)
	{
		if (!onBoss && pass == 1)
		{
			if (defaultActor)
			{
				const double time = double(active ? tick : tick + row.at("at").get<int>()) / Shared::TICKS_PER_SECOND;
				Draw_FieldVisual(s, draw, PreviewBody(PreviewLook(s, entry), time, pose), origin, scale);
			}
			if (prison && !onField)
			{
				// 감금 중에는 보스가 사라지고 실제 표적의 역할을 하는 배우가 가죽·자물쇠 위에 남는다.
				Draw_SkillMotion(s, draw, "", "motion/field/pilot/idle", tick, entry.activeTicks,
					{origin.x + GateTarget.x * scale, origin.y + GateTarget.y * scale}, scale);
			}
		}
		for (const auto& item : items)
		{
			if (pass == (item.ground ? 0 : item.canvas ? 2 : 1))
			{
				const bool screen = onField && item.canvas;
				Draw_FieldVisual(s, draw, item, screen ? ImVec2{} : origin, screen ? 1.f : scale);
			}
		}
	}
	if (active)
	{
		const FIELD_PLACEMENT placement{{}, {origin.x, origin.y}, scale, false};
		Draw_VenusContacts(draw, entry, int(tick), target, placement, placement);
	}
}

string EffectShowcase::Background() const
{
	const auto& entry = entries.at(index);
	if (Encounter())
	{
		return entry.background;
	}

	const uint8_t gate = Boss() ? entry.gate : 3;
	const bool prison = entry.formation == "prison" && frame >= entry.windup * Steps &&
		frame < entry.activeTicks * Steps;
	return gate ? "Map/" + assets->Venus_Background(gate, entry.phase, prison) + ".png" : "Map/vault.png";
}

void EffectShowcase::Load_ElementPreviews(const Studio& s)
{
	if (!s.resourceIndex || (group == EFFECT_GROUP::HARBOR && (s.page == TOOL_PAGE::BOSS || s.page == TOOL_PAGE::ACTION)))
	{
		return;
	}

	const auto& Entry = entries[index];
	const auto& Edits = s.resourceIndex->ElementPreviews;
	const string Prefix = format("{}/{}/{}/{}/{}/{}/", int(group), Entry.gate, Entry.slot, Entry.node, Entry.action, Entry.pattern);

	map<string,int> occurrences;
	for (auto& Track : lanes)
	{
		if (Track.strElement.empty())
		{
			Track.strElement = Track.source + "/" + Track.name;
		}

		Track.strElement = Prefix + Track.strElement;
		const int copy = occurrences[Track.strElement]++;
		if (copy)
		{
			Track.strElement += "/copy-" + to_string(copy);
		}
		if (const auto It = Edits.find(Track.strElement); It != Edits.end())
		{
			Track.Preview = It->second;
		}
	}
}

// 시전 표본은 원형으로 유지한다. 조정하는 요소가 처음 나타난 시각을 기준으로 표시 구간만 제한한다.
Visual EffectShowcase::Apply_Preview(const Layer& Item) const
{
	const auto& Track = lanes.at(Item.lane);
	const auto& Style = *Track.Preview;
	const int iStart = Track.ranges.front().first;
	const auto Sample = DnfTools::SampleEffectStyle(Style, ((Item.sourceFrame >= 0 ? Item.sourceFrame : frame) - iStart) / Rate,
		(Track.ranges.back().second - iStart) / Rate);
	auto V = Item.visual;
	auto& Rect = V.rect;
	Rect.x += Sample.x + .5f * Rect.w * (1.f - Sample.scaleX);
	Rect.y += Sample.y + .5f * Rect.h * (1.f - Sample.scaleY);
	Rect.w *= Sample.scaleX;
	Rect.h *= Sample.scaleY;
	V.rotation += Sample.rotation;
	V.color.x *= Style.color[0];
	V.color.y *= Style.color[1];
	V.color.z *= Style.color[2];
	V.color.w *= Sample.visible ? Sample.opacity : 0.f;

	if (Style.pass != "inherit")
	{
		const bool bLight = Style.pass == "additive";
		if (V.pass == Pass::REPLAY_ALPHA || V.pass == Pass::REPLAY_LIGHT)
		{
			V.pass = bLight ? Pass::REPLAY_LIGHT : Pass::REPLAY_ALPHA;
		}
		else if (V.pass == Pass::ALPHA_BLEND || V.pass == Pass::ADDITIVE)
		{
			V.pass = bLight ? Pass::ADDITIVE : Pass::ALPHA_BLEND;
		}
	}

	return V;
}

void EffectShowcase::Draw(Studio& s, ImDrawList& list, ImVec2 origin, float scale, bool bPreview) const
{
	if (bFinished || (!Boss() && !Ready_SkillPages(s, entries[index].action)))
	{
		return;
	}

	for (int pass = 0; pass < 3; ++pass)
	{
		if (pass == 1 && bShowPose && !Boss() && solo == -1 &&
			(bPreview || (!s.windows.clientConnected && s.windows.effectReturn)))
		{
			if (!poses.empty())
			{
				for (const auto& Part : poses.at(min(size_t(frame), poses.size() - 1)))
				{
					Draw_FieldVisual(s, list, Part, origin, scale);
				}
			}
			else if (!s.windows.clientConnected && !motion.asset.empty())
			{
				const float ticks = float(frame) / Steps + motion.offset;
				if (ticks >= 0 && ticks < motion.ticks)
				{
					const ImVec2 feet{origin.x + SkillFeet.x * scale, origin.y + SkillFeet.y * scale};
					Draw_SkillMotion(s, list, entries[index].action, motion.asset, ticks, motion.ticks, feet, scale);
				}
			}
		}

		if (pass == 1 && group == EFFECT_GROUP::VENUS && solo == -1 && (!bPreview || bShowPose))
		{
			const auto& Look = PreviewLook(s, entries[index]);
			const auto pose = GatePose(entries[index], float(frame) / Steps);
			Draw_FieldVisual(s, list, PreviewBody(Look, double(frame) / Rate, pose), origin, scale);
		}
		else if (pass == 1 && group == EFFECT_GROUP::ACTION && solo == -1 && bShowPose && s.raids)
		{
			const auto& entry = entries[index];
			const auto hit = entry.sample->vHitCenter;
			const Engine::float2_t feet{hit.x - (GateTarget.x - GateFeet.x), hit.y - 20.f};
			const auto body = PreviewBody(PreviewLook(s, entry), double(max(0, frame - First())) / Rate, GATE_POSE{feet});
			Draw_FieldVisual(s, list, body, origin, scale);
		}

		for (const auto& layer : Composed(frame))
		{
			const auto& v = layer.visual;

			if (!Includes(layer.lane) || pass != (v.ground ? 0 : v.canvas ? 2 : 1))
			{
				continue;
			}
			if (lanes[layer.lane].Preview)
			{
				Draw_FieldVisual(s, list, Apply_Preview(layer), origin, scale);
			}
			else
			{
				Draw_FieldVisual(s, list, v, origin, scale);
			}
		}
	}
	if (Encounter() && solo == -1 && sequence.solo == -1)
	{
		Draw_Contacts(list, entries[index], frame, {{}, {origin.x, origin.y}, scale, false});
	}
	else if (group == EFFECT_GROUP::VENUS && (solo == -1 || solo == 3) && sequence.solo == -1)
	{
		const FIELD_PLACEMENT placement{{}, {origin.x, origin.y}, scale, false};
		Draw_VenusContacts(list, entries[index], frame / Steps, GateTarget, placement, placement);
	}
}

void EffectShowcase::Build_Poses(const Client::CLevelWorld& Level, int sample)
{
	if (casts.empty())
	{
		return;
	}
	const size_t first = size_t(clamp(sample, 0, int(casts.size()) - 1));
	if (!poses.empty() && !poses[first].empty())
	{
		return;
	}

	Shared::S2C_STATE State{};
	State.phase = "battle";
	Shared::STATE_ACTOR Actor{};
	Actor.id = "showcase";
	State.me = Actor.id;
	State.practice = entries[index].slot != -1;
	Actor.slot = job;
	Actor.x = 10;
	Actor.y = 7;
	Actor.facing = 1;
	Actor.hp = Actor.maxHp = 1;
	if (!job)
	{
		Actor.weapon = "odyssey";
	}

	const auto pActor = Level.Clone_Character(Actor);

	if (!pActor)
	{
		return;
	}

	// 배우는 임시 복제만 허용한다. 무기와 이동을 절대 시각으로 계산하므로 8장 단위로 나눠도
	// 뒤로 탐색한 자세가 같다. 1회 재생 전에 전체 캐릭터를 수백 번 합성하지 않는다.
	poses.resize(casts.size());
	pActor->Accept(Actor, 0, 0., "showcase");

	const size_t begin = first - first % 8, end = min(poses.size(), begin + 8);
	for (size_t i = begin; i < end; ++i)
	{
		if (!poses[i].empty())
		{
			continue;
		}
		State.tick = 100 + i / Steps;
		State.casts.clear();

		if (casts.at(i))
		{
			auto& Cast = State.casts.emplace_back(*casts[i]);
			Cast.id = Actor.id;
		}

		pActor->Compose(State, double(i) * 1000. / Rate, float(i % Steps) / Steps);

		poses[i].reserve(pActor->Get_Layers().size());
		for (const auto& Part : pActor->Get_Layers())
		{
			poses[i].push_back({Part.strTexture, Part.Rect, Part.vUV, Part.vColor, Part.ePass,
				false, false, Part.fRotation, Part.fStroke});
		}
	}
}

static bool Uses_FieldBoss(const Studio& s, const EffectShowcase& Show)
{
	const auto* pSession = CClientEditor::Get().Get_Session();

	return pSession && pSession->Uses_RaidPreset() && Show.Boss() && !Show.Encounter() && s.commands.current == Client::LEVEL::RAID &&
		s.commands.mode == RAID_PLAY::DEFAULT && pSession->Get_BossIndex() == Show.entries[Show.index].gate;
}

optional<float> Field_BossTime(const Studio& s, const RAID_LOOK** ppLook)
{
	if (!s.windows.bFieldOutput || !s.windows.bNearPlayer || !s.windows.clientPreview ||
		s.page != TOOL_PAGE::EFFECT || !s.resourceIndex || !s.resourceIndex->showcase)
	{
		return nullopt;
	}

	const auto& Show = *s.resourceIndex->showcase;

	if (Show.bFinished || !Uses_FieldBoss(s, Show))
	{
		return nullopt;
	}

	if (ppLook)
	{
		*ppLook = Show.group == EFFECT_GROUP::VENUS ? nullptr : &PreviewLook(s, Show.entries[Show.index]);
	}

	return float(Show.frame - Show.First()) / Rate;
}

FIELD_PLACEMENT EffectShowcase::Player_Placement(Engine::float2_t vPlayer, float fZoom)
{
	const auto& Entry = entries[index];
	const auto vTarget = Encounter() ? Engine::float2_t{465, 445} :
		Entry.sample ? Entry.sample->vHitCenter : Boss() ? GateTarget : SkillTarget;

	// 화면 중앙을 지나는 동안 좌우를 계속 바꾸지 않는다. 가려질 쪽으로 이동했을 때만 반전한다.
	const float fMargin = min(550.f, (Boss() ? 420.f : 280.f) * fZoom);

	if (!bFaceLeft || vPlayer.x < fMargin || vPlayer.x > 1280.f - fMargin)
	{
		bFaceLeft = vPlayer.x < 640.f;
	}

	return {vTarget, vPlayer, fZoom, Encounter() ? !*bFaceLeft : *bFaceLeft};
}

void EffectShowcase::Draw_Field(Studio& s, ImDrawList& Draw, const FIELD_VIEW& View)
{
	const auto& Entry = entries[index];
	if (!Boss() && !Ready_SkillPages(s, Entry.action))
	{
		return;
	}
	const auto& Camera = View.pLevel->Get_FieldCamera();
	const auto vPlayer = Camera.World_ToCanvas(View.vFeet);
	const float fZoom = Camera.Get_Zoom();
	const bool bExisting = Uses_FieldBoss(s, *this);
	// 작업실의 같은 기술은 Action과 Effect 사이를 오가도 배우의 발과 앞쪽 타격 위치가 같다.
	// 보스 패턴은 플레이어를 표적으로 삼는 방향 전환을 유지한다.
	const auto Target = !Boss() ?
		FIELD_PLACEMENT{SkillFeet, Preview_Feet(vPlayer, fZoom), fZoom, false} : Player_Placement(vPlayer, fZoom);
	// 세로줄은 전장 왼쪽에서 오른쪽으로 지난다. 관전자가 방향을 바꾸거나 이동해도 반전하지 않는다.
	const FIELD_PLACEMENT World{{}, Camera.World_ToCanvas({}), fZoom, false};
	const FIELD_PLACEMENT Actor{GateFeet, {s.commands.bossX, s.commands.bossY}, fZoom,
		s.commands.bossX > vPlayer.x};

	if (!Boss())
	{
		Build_Poses(*View.pLevel, frame);
	}

	const auto Submit = [&](const Visual& Item, const FIELD_PLACEMENT& Where)
	{
		Draw_FieldVisual(s, Draw, Where.Place(Item), {}, 1.f);
	};

	// 바닥 → 배우 → 전경 → 화면 고정 컷인. 실습 관문의 같은 보스는 기존 한 명만 움직인다.
	for (int iPass = 0; iPass < 3; ++iPass)
	{
		if (iPass == 1 && !Boss() && !poses.empty())
		{
			for (const auto& Part : poses.at(min(size_t(frame), poses.size() - 1)))
			{
				Submit(Part, Target);
			}
		}

		if (iPass == 1 && group == EFFECT_GROUP::VENUS && solo == -1)
		{
			const auto pose = GatePose(Entry, float(frame) / Steps);
			Submit(PreviewBody(PreviewLook(s, Entry), double(frame) / Rate, pose), Target);
		}
		else if (iPass == 1 && group == EFFECT_GROUP::ACTION && !bExisting)
		{
			const auto& Look = PreviewLook(s, Entry);
			const Engine::float2_t vFeet{Target.vTarget.x - (GateTarget.x - GateFeet.x), Target.vTarget.y - 20.f};
			Submit(PreviewBody(Look, double(max(0, frame - First())) / Rate, GATE_POSE{vFeet}), Target);
		}

		for (const auto& Item : Composed(frame))
		{
			const auto& V = Item.visual;

			if (!Includes(Item.lane) || iPass != (V.ground ? 0 : V.canvas ? 2 : 1))
			{
				continue;
			}

			const bool bBossAnchor = bExisting && group == EFFECT_GROUP::ACTION && lanes.at(Item.lane).bBossAnchor;

			const auto& Where = Item.bWorld ? World : bBossAnchor ? Actor : Target;
			if (lanes[Item.lane].Preview)
			{
				Submit(Apply_Preview(Item), Where);
			}
			else
			{
				Submit(V, Where);
			}
		}
	}
	if (Encounter() && solo == -1 && sequence.solo == -1)
	{
		Draw_Contacts(Draw, Entry, frame, Target);
	}
	else if (group == EFFECT_GROUP::VENUS && (solo == -1 || solo == 3) && sequence.solo == -1)
	{
		Draw_VenusContacts(Draw, Entry, frame / Steps, GateTarget, Target, World);
	}
}

static int Find_PictureFrame(const Studio& s, const Visual& V, const string& ID)
{
	if (const auto* Cell = Find_ReplayCell(s, V))
	{
		return Cell->iFrame;
	}

	const auto It = s.resourceIndex->clips.find(ID);

	if (It == s.resourceIndex->clips.end())
	{
		return -1;
	}

	const auto& Clip = It->second;
	const auto [w, h] = Clip.vPageSize;

	if (!w || !h)
	{
		return -1;
	}

	const int x = int(round((V.uv.x + min(0.f, V.uv.z)) * w));
	const int y = int(round((V.uv.y + min(0.f, V.uv.w)) * h));

	for (int i = 0; i < int(Clip.frames.size()); ++i)
	{
		const auto& Cell = Clip.frames[i];
		const auto* pRect = Cell.regions.empty() ? Cell.rect.data() : Cell.regions.front().data();

		if (x == pRect[0] && y == pRect[1])
		{
			return i;
		}
	}

	return -1;
}

bool Describe_Showcase(const Studio& s, string& action, int& frame, int& layers, string& texture, int* sheet, int* source)
{
	const bool harbor = (s.page == TOOL_PAGE::BOSS || s.page == TOOL_PAGE::ACTION) &&
		Shared::Find_HarborPattern(s.selectedAction);
	if (!s.resourceIndex || !s.resourceIndex->showcase || (!harbor && s.page != TOOL_PAGE::EFFECT))
	{
		return false;
	}

	const auto& Show = *s.resourceIndex->showcase;

	if (Show.index < 0 || size_t(Show.index) >= Show.entries.size() ||
		Show.frame < 0 || Show.frame >= Show.Playback_End())
	{
		return false;
	}

	const auto& Entry = Show.entries.at(Show.index);
	action = Entry.name;
	frame = Show.frame;
	layers = 0;
	texture.clear();

	const Visual* pPicture = nullptr;
	bool bSelected = false;

	for (const auto& Item : Show.Composed(frame))
	{
		if (!Show.Includes(Item.lane) || Item.visual.color.w <= 0.f ||
			(Show.lanes[Item.lane].Preview && Show.Apply_Preview(Item).color.w <= 0.f))
		{
			continue;
		}

		++layers;

		// 한 트랙이 같은 시각에 여러 페이지를 쓸 수 있다. Detail과 같이 선택 행의 첫 그림을 유지한다.
		if (!bSelected && !Item.visual.key.empty() && (texture.empty() || Item.lane == Show.selected))
		{
			texture = Item.visual.key;
			pPicture = &Item.visual;
			bSelected = Item.lane == Show.selected;
		}
	}

	// 도형이나 카탈로그 밖의 시트도 표본으로 남긴다. 두 프레임 번호만 미확인으로 둔다.
	const auto ID = PictureID(Entry, texture);
	const auto& Clips = s.resourceIndex->clips;
	const auto Clip = Clips.find(ID);
	const int iCell = pPicture && Clip != Clips.end() ? Find_PictureFrame(s, *pPicture, ID) : -1;
	const bool bValid = iCell >= 0 && Clip != Clips.end() && size_t(iCell) < Clip->second.frames.size();

	if (sheet)
	{
		*sheet = bValid ? iCell : -1;
	}

	if (source)
	{
		*source = bValid ? Clip->second.frames[iCell].source : -1;
	}

	return true;
}

void Select_Showcase(Studio& s, EFFECT_GROUP group, int index, int frame)
{
	auto& p = s.resourceIndex->showcase;

	if (group == EFFECT_GROUP::SOURCE)
	{
		if (p && p->bAudioActive)
		{
			Stop_SequenceAudio();
		}
		p.reset();
		return;
	}

	auto next = make_shared<EffectShowcase>();
	next->group = group;

	if (group == EFFECT_GROUP::HARBOR)
	{
		next->entries = Read_Harbor(s);
	}
	else if (group == EFFECT_GROUP::PARADOX)
	{
		next->entries = Read_Paradox();
	}
	else if (group == EFFECT_GROUP::ACTION)
	{
		next->entries = Read_BossExamples(s);
	}
	else if (group == EFFECT_GROUP::VENUS)
	{
		if (s.game.contains("venusPatterns"))
		{
			for (const auto& Row : s.game.at("venusPatterns"))
			{
				next->entries.push_back(Read_VenusBranch(Row, s.game.at("venusPatterns")));
			}
		}
	}
	else
	{
		next->job = group == EFFECT_GROUP::KNIGHT ? 0 : group == EFFECT_GROUP::WEAPON_MASTER ? 1 : 2;
		next->entries = Read_Skills(s.game, next->job);
	}

	if (group == EFFECT_GROUP::VENUS && (next->entries.size() != 12 || !s.raids || s.raids->phases.size() != 3))
	{
		s.status = "게임 문서의 베누스 패턴 12개와 3관문 외형 4종을 확인하세요.";
		return;
	}

	if (index < 0 || size_t(index) >= next->entries.size())
	{
		s.status = "재생할 항목이 없습니다. 보스의 전조, 타격과 판정 구간을 확인하세요.";
		return;
	}

	next->effects = Preview_Evaluator(s);
	if (!next->effects)
	{
		s.status = "현재 편집한 액션과 이펙트 설정을 확인하세요. 이전 미리보기를 유지합니다.";
		return;
	}

	if (!s.device)
	{
		return;
	}

	// 제국기사의 무창 미리보기도 3관문 배경을 쓴다. 보스 시트는 베누스를 재생할 때만 준비한다.
	ComPtr<ID3D11DeviceContext> context;
	s.device->GetImmediateContext(&context);
	next->assets = make_unique<Client::CSpriteAsset>(ComPtr<ID3D11Device>(s.device), context);

	if (group == EFFECT_GROUP::HARBOR)
	{
		if (FAILED(Client::CEffect_Harbor::Ready(*next->assets, "harbor")))
		{
			s.status = "항구 전투 시트를 확인하세요.";
			return;
		}
	}
	else if (group == EFFECT_GROUP::PARADOX)
	{
		if (FAILED(next->assets->Load_Paradox()) || FAILED(Client::CEffect_Vanitas::Ready(*next->assets)) ||
			FAILED(Client::CEffect_Paradox::Ready(*next->assets)))
		{
			s.status = "미궁 메인 보스의 동작과 효과 시트를 확인하세요.";
			return;
		}
	}
	else if (FAILED(next->assets->Load_VenusStages()) ||
		(next->Boss() && FAILED(next->assets->Load_Venus())) ||
		(group == EFFECT_GROUP::VENUS && FAILED(Venus::Ready_CutIns(*next->assets))))
	{
		s.status = "베누스 관문 표 또는 시트를 읽을 수 없습니다.";
		return;
	}

	next->Select(s, index);
	next->frame = frame == 0 ? next->First() : clamp(frame, 0, next->End() - 1);

	if (frame > 0)
	{
		next->Select_Picture(s, true);
	}

	s.resourceIndex->EffectPreview.bPlaying = false;
	if (p && p->bAudioActive)
	{
		Stop_SequenceAudio();
	}
	p = move(next);
}

void Open_ParadoxAction(Studio& s, const string& id)
{
	const auto entries = Read_Paradox();
	const auto row = ranges::find(entries, id, &Take::pattern);
	if (row == entries.end())
	{
		s.status = "미궁 시연 목록에서 패턴을 찾을 수 없습니다. " + id;
		return;
	}

	SetPage(s, TOOL_PAGE::EFFECT);
	Select_Showcase(s, EFFECT_GROUP::PARADOX, int(row - entries.begin()));
	auto& show = s.resourceIndex->showcase;
	if (show && show->group == EFFECT_GROUP::PARADOX)
	{
		show->Play(-1);
		s.windows.clientPreview = true;
		s.windows.reset = true;
	}
}

// 입력 슬롯과 전체 액션 ID로 찾는다. 분기·연계 예제 때문에 목록 순번과 스킬 번호는 다르다.
bool Select_ActionEffect(Studio& s, const string& action, const string& pattern)
{
	const auto Select = [&](EFFECT_GROUP group, const vector<Take>& entries)
	{
		const auto it = find_if(entries.begin(), entries.end(), [&](const Take& entry)
		{
			return (!action.empty() && entry.action == action) ||
				(group == EFFECT_GROUP::ACTION && !pattern.empty() && entry.pattern == pattern);
		});
		if (it == entries.end())
		{
			return false;
		}
		const auto before = s.resourceIndex->showcase;
		Select_Showcase(s, group, int(it - entries.begin()));
		return s.resourceIndex->showcase && s.resourceIndex->showcase != before;
	};

	if (Shared::Find_HarborPattern(action))
	{
		return Select(EFFECT_GROUP::HARBOR, Read_Harbor(s));
	}
	if (action.starts_with("venus.") && s.game.contains("venusPatterns"))
	{
		vector<Take> entries;
		const auto& rows = s.game.at("venusPatterns");
		for (const auto& row : rows)
		{
			entries.push_back(Read_VenusBranch(row, rows));
		}
		return Select(EFFECT_GROUP::VENUS, entries);
	}
	if (!pattern.empty())
	{
		return Select(EFFECT_GROUP::ACTION, Read_BossExamples(s));
	}

	constexpr array jobs{EFFECT_GROUP::KNIGHT, EFFECT_GROUP::WEAPON_MASTER, EFFECT_GROUP::GHOST_BLADE};
	for (int i = 0; i < int(jobs.size()); ++i)
	{
		if (Select(jobs[i], Read_Skills(s.game, i)))
		{
			return true;
		}
	}
	return false;
}

// 시퀀서에서 한 칸 움직일 때마다 시트 전체를 다시 읽지 않는다. 판정 수정 시에만 표본을 교체한다.
void Draw_HarborFrame(Studio& s, int iPattern, int iFrame, bool bRefresh, bool bVisible)
{
	auto& p = s.resourceIndex->showcase;
	if (!p || p->group != EFFECT_GROUP::HARBOR)
	{
		Select_Showcase(s, EFFECT_GROUP::HARBOR, iPattern);
		if (!p || p->group != EFFECT_GROUP::HARBOR)
		{
			if (bVisible)
			{
				ImGui::TextWrapped("%s", s.status.c_str());
			}
			return;
		}
	}
	if (bRefresh || p->index != iPattern || p->solo != -1)
	{
		p->entries = Read_Harbor(s);
		p->Select(s, iPattern);
	}
	p->playing = false;
	p->bFinished = false;
	p->frame = clamp(iFrame, 0, p->End() - 1);
	if (!bVisible)
	{
		return;
	}
	const auto space = ImGui::GetContentRegionAvail();
	const float scale = max(.01f, min(space.x / 1280.f, space.y / 720.f));
	const auto origin = ImGui::GetCursorScreenPos();
	auto& draw = *ImGui::GetWindowDrawList();
	const ImVec2 end{origin.x + 1280 * scale, origin.y + 720 * scale};
	draw.PushClipRect(origin, end, true);
	if (auto* bg = s.Texture(p->Background()))
	{
		draw.AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(bg)), origin, end);
	}
	p->Draw(s, draw, origin, scale);
	draw.PopClipRect();
	ImGui::Dummy({1280 * scale, 720 * scale});
}

bool Play_FieldBoss(Studio& s, int iGate, const string& strID)
{
	const bool venus = strID.starts_with("venus.");
	vector<Take> Entries;
	if (venus)
	{
		for (const auto& row : s.game.at("venusPatterns"))
		{
			Entries.push_back(Read_VenusBranch(row, s.game.at("venusPatterns")));
		}
	}
	else
	{
		Entries = Read_BossExamples(s);
	}

	const auto It = find_if(Entries.begin(), Entries.end(), [&](const Take& Entry)
	{
		const string key = venus ? format("venus.{}.{}.{}", Entry.gate, Entry.phase, Entry.pattern) : Entry.pattern;
		return Entry.gate == iGate && key == strID;
	});

	if (It == Entries.end())
	{
		s.status = "전조·적중·판정 구간을 확인하세요. Play Pattern으로 저작 판정을 검사할 수 있습니다.";
		return false;
	}

	const auto group = venus ? EFFECT_GROUP::VENUS : EFFECT_GROUP::ACTION;
	Select_Showcase(s, group, int(It - Entries.begin()));

	const auto& p = s.resourceIndex->showcase;

	if (!p || p->group != group || p->entries[p->index].pattern != It->pattern || p->entries[p->index].phase != It->phase)
	{
		return false;
	}

	s.commands.bossIndex = iGate;
	s.windows.bNearPlayer = true;
	s.windows.clientPreview = true;
	p->repeat = false;
	p->Play(-1);

	return true;
}

// 수련장의 키 이름과 저작 문서의 effectId가 다르면 둘 다 표시한다.
// 실제로 등록된 시연 페이지만 연결한다. 연계 예제에는 독립된 저장 ID가 없다.
static string Playback_ID(const Studio& s, const EffectShowcase& Show, const Take& Entry)
{
	if (Show.Boss())
	{
		return Entry.action.empty() ? Entry.pattern : Entry.action;
	}

	string ID = Entry.effect;
	if (Entry.slot >= 0 && !Show.job)
	{
		if (const auto* pSkill = Shared::Find_BreakerPractice(Show.job, Entry.slot, Entry.effect))
		{
			ID = string("breaker.practice.") + pSkill->pKey;
		}
		else if (Entry.slot == 2 && ID == "awakening")
		{
			ID = "breaker.practice.ctrl";
		}
	}

	if (s.resourceIndex->clips.contains("rep/" + ID + ".0"))
	{
		return ID;
	}

	return Entry.effect;
}

static string Take_Label(const EffectShowcase& Show, const Take& Entry, bool bShort)
{
	if (Show.Boss())
	{
		return bShort ? Entry.name : "Pattern | " + Entry.name;
	}

	const auto Split = Entry.name.find("   ");
	const auto Key = Entry.name.substr(0, Split);
	const auto Name = Split == string::npos ? Entry.documentName : Entry.name.substr(Split + 3);
	return bShort ? format("[{}] {}", Key, Name) : format("Skill | Input {} | {}", Key, Name);
}

static bool Match_Take(const Studio& s, const EffectShowcase& Show, int iEntry, string_view Search)
{
	const auto& Entry = Show.entries[iEntry];
	if (!Show.filterActor.empty() && Show.filterActor != Entry.actor)
	{
		return false;
	}

	if (Search.empty())
	{
		return true;
	}

	const auto Matches = [&](string_view Text)
	{
		return search(Text.begin(), Text.end(), Search.begin(), Search.end(),
			[](unsigned char a, unsigned char b) { return toupper(a) == toupper(b); }) != Text.end();
	};

	if (!Show.Boss() && Search.size() == 1 && isalpha(static_cast<unsigned char>(Search.front())))
	{
		const auto Key = string_view(Entry.name).substr(0, Entry.name.find("   "));
		return Entry.slot < 0 ? Matches(Key) : Key.size() == 1 && Matches(Key);
	}

	if (Show.group == EFFECT_GROUP::VENUS &&
		Matches(s.game.at("venusPatterns").at(iEntry).at("boss").get_ref<const string&>()))
	{
		return true;
	}

	return Matches(Entry.name) || Matches(Entry.documentName) || Matches(Entry.pattern) ||
		Matches(Entry.effect) || Matches(Entry.action) || Matches(Playback_ID(s, Show, Entry)) ||
		(Entry.sample && (Matches(Entry.sample->warning.asset) || Matches(Entry.sample->impact.asset) ||
						  Matches(Entry.sample->signature.asset)));
}

static bool Draw_Category(Studio& s)
{
	const auto p = s.resourceIndex->showcase;
	int iChoice = p ? int(p->group) : 0;
	ImGui::SetNextItemWidth(-1);
	if (!ImGui::Combo("##effect-category", &iChoice, GroupNames, IM_ARRAYSIZE(GroupNames)) ||
		(p && iChoice == int(p->group)))
	{
		return false;
	}

	Select_Showcase(s, EFFECT_GROUP(iChoice));
	const auto& Next = s.resourceIndex->showcase;
	if (Next && p != Next)
	{
		Next->repeat = p && p->repeat;
		Next->speed = p ? p->speed : 1.f;
		Next->bShowBackground = p && p->bShowBackground;
		Next->bShowPose = !p || p->bShowPose;
		if (p)
		{
			Next->Scale = p->Scale;
			Next->Clipboard = p->Clipboard;
		}
	}
	return p != Next;
}

static void Open_Take(Studio& s, EffectShowcase& Show, int iEntry, bool bPlay)
{
	Show.Select(s, iEntry);
	s.windows.clientPreview = bPlay || !s.windows.clientConnected;

	if (bPlay)
	{
		Show.Play(-1);
		ShowPanel(s, PANEL::PREVIEW);
		return;
	}

	// 열기만 하면 재생을 시작하지 않는다. 첫 표본이 비어 있으면 선택한 요소의 첫 그림에 커서를 둔다.
	if (!Show.lanes.empty())
	{
		Show.frame = Show.lanes[Show.selected].ranges.front().first;
		Show.Select_Picture(s, false);
	}
	ShowPanel(s, PANEL::PREVIEW);
	ShowPanel(s, PANEL::TIMELINE);
	ShowPanel(s, PANEL::LIST);
	ShowPanel(s, PANEL::DETAIL);
}

static int Take_Section(const EffectShowcase& show, const Take& entry)
{
	if (show.Boss())
	{
		return 0;
	}
	return entry.slot < 0 || entry.node != "base" ? 2 : entry.slot == 0 ? 1 : 0;
}

void Draw_ShowcaseFiles(Studio& s)
{
	if (Draw_Category(s))
	{
		return;
	}

	const auto p = s.resourceIndex->showcase;
	if (!p)
	{
		return;
	}

	ImGui::SetNextItemWidth(-1);
	ImGui::InputTextWithHint("##file-filter", "키 · 이름 · ID 검색", p->fileSearch, sizeof(p->fileSearch));
	ImGui::SeparatorText(p->Boss() ? "Boss Patterns" : "Saved Skill Effects");

	if (ImGui::BeginChild("##saved-takes", {0, 0}, ImGuiChildFlags_Borders))
	{
		for (int section = 0; section < (p->Boss() ? 1 : 3); ++section)
		{
			for (int i = 0; i < int(p->entries.size()); ++i)
			{
				const auto& entry = p->entries[i];
				if (Take_Section(*p, entry) != section || !Match_Take(s, *p, i, p->fileSearch))
				{
					continue;
				}
				ImGui::PushID(i);
				const auto label = Take_Label(*p, entry, true);
				if (ImGui::Selectable(label.c_str(), p->index == i))
				{
					Open_Take(s, *p, i, false);
				}
				ImGui::SetItemTooltip("%s\n%s   ·   %d ms", label.c_str(), Playback_ID(s, *p, entry).c_str(), entry.ticks * 50);
				if (p->index == i && p->bRevealFile)
				{
					ImGui::SetScrollHereY(.5f);
					p->bRevealFile = false;
				}
				ImGui::PopID();
			}
		}
	}
	ImGui::EndChild();
}

static void Refresh_Showcase(Studio& s, const EffectShowcase& Previous)
{
	Select_Showcase(s, Previous.group, Previous.index, Previous.frame);
	const auto& Next = s.resourceIndex->showcase;
	if (Next.get() == &Previous)
	{
		return;
	}

	// 시트 변경으로 레이어 순서가 달라질 수 있으므로 같은 원본 ID만 다시 선택한다.
	Next->repeat = Previous.repeat;
	Next->speed = Previous.speed;
	Next->compare = Previous.compare;
	Next->bShowBackground = Previous.bShowBackground;
	Next->bShowPose = Previous.bShowPose;
	Next->Scale = Previous.Scale;
	Next->Clipboard = Previous.Clipboard;
	Next->filterActor = Previous.filterActor;
	copy(begin(Previous.search), end(Previous.search), begin(Next->search));
	copy(begin(Previous.fileSearch), end(Previous.fileSearch), begin(Next->fileSearch));

	if (!Previous.lanes.empty())
	{
		const auto& Target = Previous.lanes.at(Previous.selected).strElement;
		for (int i = 0; i < int(Next->lanes.size()); ++i)
		{
			if (Next->lanes[i].strElement == Target)
			{
				Next->selected = i;
				Next->Select_Picture(s, false);
				break;
			}
		}
	}
}

static void Draw_SavedTake(Studio& s, EffectShowcase& Show, int iEntry)
{
	const auto& Entry = Show.entries[iEntry];
	const auto ID = Playback_ID(s, Show, Entry);
	const auto Label = Take_Label(Show, Entry, false);
	const auto Flags = ImGuiTreeNodeFlags_SpanAvailWidth |
		(Show.index == iEntry ? ImGuiTreeNodeFlags_Selected : 0);
	const bool bOpen = ImGui::TreeNodeEx("##take", Flags, "%s", Label.c_str());
	ImGui::SetItemTooltip("%s\n%s   ·   %d ms", Label.c_str(), ID.c_str(), Entry.ticks * 50);
	if (Show.index == iEntry && Show.reveal)
	{
		ImGui::SetScrollHereY(.5f);
		Show.reveal = false;
	}

	if (!bOpen)
	{
		return;
	}

	if (ID.empty())
	{
		ImGui::TextDisabled("연계 예제 · %d ms", Entry.ticks * 50);
	}
	else
	{
		ImGui::TextWrapped("%s  ·  %d ms", ID.c_str(), Entry.ticks * 50);
		if (!Entry.effect.empty() && ID != Entry.effect)
		{
			ImGui::TextDisabled("effectId · %s", Entry.effect.c_str());
		}
	}

	if (Entry.sample)
	{
		ImGui::TextWrapped("%s → %s", Entry.sample->warning.asset.c_str(), Entry.sample->impact.asset.c_str());
	}

	if (ImGui::SmallButton("Open Editor"))
	{
		Open_Take(s, Show, iEntry, false);
	}
	ImGui::SameLine();
	const bool bDraft = s.dirtyGame || s.dirtyActions || s.dirtyRaids || !s.resourceIndex->StyleDrafts.empty();
	if (ImGui::SmallButton(ID.empty() ? "Play Combo" : bDraft ? "Play Current Effect" : "Play Saved Effect"))
	{
		Open_Take(s, Show, iEntry, true);
	}
	ImGui::SetItemTooltip("현재 불러온 효과와 미리보기 조정값을 함께 재생합니다.");

	if (Show.index == iEntry)
	{
		ImGui::TextDisabled("%zu Elements  ·  %zu F", Show.lanes.size(), Show.frames.size());
	}
	ImGui::TreePop();
}

void Draw_ShowcasePicker(Studio& s)
{
	Draw_Category(s);
	const auto p = s.resourceIndex->showcase;

	if (!p)
	{
		auto& Index = *s.resourceIndex;
		if (!Index.strReturnName.empty())
		{
			if (ImGui::Button("편집한 시트로 전투 다시 보기"))
			{
				Select_Showcase(s, EFFECT_GROUP(Index.iReturnGroup), Index.iReturnEntry, Index.iReturnFrame);
			}
			ImGui::TextWrapped("%s · %d F", Index.strReturnName.c_str(), Index.iReturnFrame);
		}
		return;
	}

	if (p->Encounter())
	{
		ImGui::SetNextItemWidth(-1);
		if (ImGui::BeginCombo("##boss", p->filterActor.empty() ? "전체 보스" : p->entries[p->index].documentName.c_str()))
		{
			if (ImGui::Selectable("전체 보스", p->filterActor.empty()))
			{
				p->filterActor.clear();
			}

			set<string> Shown;
			for (int i = 0; i < int(p->entries.size()); ++i)
			{
				const auto& Entry = p->entries[i];
				if (Shown.insert(Entry.actor).second && ImGui::Selectable(Entry.documentName.c_str(), p->filterActor == Entry.actor))
				{
					p->filterActor = Entry.actor;
					p->search[0] = p->fileSearch[0] = 0;
					p->Select(s, i);
				}
			}
			ImGui::EndCombo();
		}
	}

	const float fTools = ImGui::CalcTextSize("Refresh").x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetStyle().ItemSpacing.x;
	ImGui::SetNextItemWidth(-fTools);
	ImGui::InputTextWithHint("##filter", "스킬 · 키 · 효과 ID 검색", p->search, sizeof(p->search));
	ImGui::SameLine();
	if (ImGui::Button("Refresh"))
	{
		Refresh_Showcase(s, *p);
		return;
	}
	ImGui::SetItemTooltip("현재 편집 문서와 초안으로 목록과 재생 표본을 갱신합니다.");

	if (ImGui::SmallButton("Play All"))
	{
		p->Play_All(s);
		ShowPanel(s, PANEL::PREVIEW);
	}
	ImGui::SetItemTooltip("검색을 해제하고 선택한 직업 또는 보스의 모든 항목을 순서대로 재생합니다.");
	ImGui::SameLine();
	auto& bPreview = s.windows.open.at(size_t(PANEL::PREVIEW));
	if (ImGui::SmallButton(bPreview ? "Hide Preview" : "Show Preview"))
	{
		if (bPreview)
		{
			bPreview = false;
		}
		else
		{
			ShowPanel(s, PANEL::PREVIEW);
		}
	}

	ImGui::PushID(int(p->group));
	const bool embedded = s.windows.effectReturn.has_value();
	if (embedded)
	{
		// 독립 Effect Tool에서 펼쳐 둔 다른 사용처를 현재 문서의 선택으로 오인하지 않게 한다.
		ImGui::PushID(s.windows.effectReturn->action.c_str());
	}
	if (ImGui::BeginChild("##takes", {0, 0}, ImGuiChildFlags_Borders))
	{
		// HUD 순서로 모든 키를 먼저 표시하고 연계와 분기는 따로 모은다. 패킷의 슬롯 ID는 건드리지 않는다.
		bool bFound = false;
		for (int iSection = 0; iSection < (p->Boss() ? 1 : 3); ++iSection)
		{
			bool bTitle = false;
			for (int i = 0; i < int(p->entries.size()); ++i)
			{
				const auto& Entry = p->entries[i];
				const int section = Take_Section(*p, Entry);
				const bool bVariant = section == 2;
				if (section != iSection || !Match_Take(s, *p, i, p->search))
				{
					continue;
				}

				if (!bTitle)
				{
					if (iSection != 1)
					{
						ImGui::SeparatorText(p->Boss() ? "BOSS PATTERNS" : bVariant ? "COMBO / BRANCH" : "SAVED / PLAYABLE SKILL EFFECTS");
					}
					bFound = bTitle = true;
				}
				ImGui::PushID(i);
				Draw_SavedTake(s, *p, i);
				ImGui::PopID();
			}
		}

		if (!bFound)
		{
			ImGui::TextDisabled("일치하는 항목이 없습니다.");
		}
	}
	ImGui::EndChild();
	if (embedded)
	{
		ImGui::PopID();
	}
	ImGui::PopID();
}

// 기본 시트와 시연 합성본에서 모두 같은 기술로 이동한다. 교체 가능한 슬롯은 현재 편집값이 우선이다.
void Draw_CastPreview(Studio& s, const string& id)
{
	const auto Owner = AssetOwner(s, id);
	const int iJob = Owner == "character/breaker" ? 0 : Owner == "character/diver" ? 1 :
					 Owner == "character/keeper" ? 2 : -1;

	if (iJob < 0)
	{
		return;
	}

	const auto ID = Client::CEffect::Default_CastID(id);
	const auto Group = iJob == 0 ? EFFECT_GROUP::KNIGHT :
					   iJob == 1 ? EFFECT_GROUP::WEAPON_MASTER : EFFECT_GROUP::GHOST_BLADE;
	const auto Entries = Read_Skills(s.game, iJob);

	for (int i = 0; i < int(Entries.size()); ++i)
	{
		const auto& Entry = Entries[i];

		if (Entry.slot < 0)
		{
			continue;
		}

		const auto& Active = Entry.effect;
		const bool bGlow = !iJob && Active == "q" && ID == "focus";

		if (Active != id && Active != ID && !bGlow)
		{
			continue;
		}

		ImGui::PushID(i);

		if (ImGui::SmallButton("전투 재생") && Open_EffectSource(s, id))
		{
			Select_Showcase(s, Group, i);

			if (const auto& Show = s.resourceIndex->showcase)
			{
				Show->repeat = false;
				Show->Play(-1);
				ShowPanel(s, PANEL::EXTRA);
			}
		}

		ImGui::SameLine();
		ImGui::TextWrapped("%s%s", Entry.name.c_str(), bGlow ? " · 보조광" : "");
		ImGui::PopID();
	}
}

void EffectShowcase::Seek(int iFrame)
{
	playing = all = false;
	bFinished = bStartRequested = false;
	bSeekRequested = true;
	fraction = 0.;
	frame = clamp(iFrame, First(), End() - 1);
}

// 커서와 역방향 탐색용 표본은 보존하고, 두 출력의 배우와 효과만 함께 거둔다.
void EffectShowcase::Finish()
{
	playing = all = bStartRequested = bSeekRequested = false;
	bFinished = true;
	fraction = 0.;
}

void EffectShowcase::Load_Audio(const Studio& s)
{
	const auto& Entry = entries[index];
	audioCasts.clear();
	sounds.clear();
	if (Entry.slot == -1)
	{
		audioCasts = {{"legacy.breaker.w", 0}, {"legacy.breaker.e", 12 * Steps}};
	}
	else if (Entry.slot == -2)
	{
		audioCasts = {{"weaponmaster.alt", 0}, {"weaponmaster.s", Skill_Ticks(1, 11, "weaponmaster.alt") * Steps}};
	}
	else if (!Entry.action.empty())
	{
		audioCasts.push_back({Entry.action, 0});
	}
	else if (!Entry.pattern.empty())
	{
		// 저작 예제는 원본 절대 틱을 유지하고 Effect_Sounds는 전조 시작을 0으로 돌려준다.
		const int offset = Entry.sample ? Entry.sample->warning.start * Steps : 0;
		audioCasts.push_back({Entry.sample && !Entry.gate ? "michaela." + Entry.pattern : Entry.pattern, offset});
	}

	for (const auto& cast : audioCasts)
	{
		const double offsetMs = cast.start * 1000. / Rate;
		for (auto& cue : Effect_Sounds(s, cast.action))
		{
			cue.startMs += offsetMs;
			cue.endMs += offsetMs;
			sounds.push_back(move(cue));
		}
	}
	stable_sort(sounds.begin(), sounds.end(), [](const auto& a, const auto& b) { return a.startMs < b.startMs; });
}

void EffectShowcase::Update_Audio(Studio& s, bool bRestart)
{
	const bool bPlay = s.windows.clientConnected && playing && !sounds.empty();
	if (bAudioActive && (bRestart || !bPlay))
	{
		Stop_SequenceAudio();
	}
	bAudioActive = bPlay;
	if (bPlay)
	{
		Play_EffectAudio(entries[index].name, sounds, frame);
	}
}

void EffectShowcase::Select_Element(int iLane, bool bSolo)
{
	sequence.selection.clear();
	sequence.active = sequence.solo = -1;
	selected = iLane;
	iRangeAnchor = iLane;
	bRevealTimeline = true;
	if (bSolo)
	{
		Play(iLane);
		return;
	}

	solo = -1;
	Seek(lanes[iLane].ranges.front().first);
}

void EffectShowcase::Mark_Element(int iLane, bool bCtrl, bool bShift, const vector<int>& Order)
{
	// 그룹별 목록과 시간표의 정렬 순서는 다르다. 범위 선택은 클릭한 창의 순서를 따른다.
	const int iAnchor = iRangeAnchor >= 0 && iRangeAnchor < int(lanes.size()) ? iRangeAnchor : selected;
	Select_Element(iLane, false);
	if (bShift)
	{
		iRangeAnchor = iAnchor;
		const auto a = find(Order.begin(), Order.end(), iAnchor);
		const auto b = find(Order.begin(), Order.end(), iLane);
		if (a != Order.end() && b != Order.end())
		{
			if (!bCtrl)
			{
				marked.clear();
			}
			marked.insert(min(a, b), max(a, b) + 1);
		}
	}
	else if (bCtrl)
	{
		if (!marked.erase(iLane))
		{
			marked.insert(iLane);
		}
	}
}

void EffectShowcase::Set_ElementPreview(Studio& s, optional<DnfTools::EFFECT_STYLE> Style)
{
	auto& Track = lanes.at(selected);
	if (bFinished && !Track.ranges.empty())
	{
		Seek(Track.ranges.front().first);
	}
	if (s.resourceIndex->skillFrames)
	{
		s.resourceIndex->skillFrames->action.clear();
	}
	auto& Edits = s.resourceIndex->ElementPreviews;
	Track.Preview = move(Style);
	if (Track.Preview)
	{
		Edits[Track.strElement] = *Track.Preview;
	}
	else
	{
		Edits.erase(Track.strElement);
	}
}

void EffectShowcase::Draw_ElementCommands(Studio& s, bool bButtons)
{
	if (lanes.empty())
	{
		return;
	}

	const auto& Track = lanes[selected];
	const auto& Clips = s.resourceIndex->clips;
	const auto It = Clips.find(PictureID(entries[index], Track.source));
	const bool bCatalog = It != Clips.end() && It->second.bCatalogEffect;
	const bool bLocal = !bCatalog && (group != EFFECT_GROUP::VENUS || Track.source.starts_with("Raid/venus3/stars/"));
	const auto& IO = ImGui::GetIO();
	const bool bKey = bLocal && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
		!IO.WantTextInput && !ImGui::IsAnyItemActive();
	if (!bKey && !bButtons)
	{
		return;
	}

	const bool bHidden = Track.Preview && !Track.Preview->visible;
	bool bCopy = bKey && IO.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false);
	bool bPaste = bKey && IO.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false);
	bool bToggle = bKey && !bHidden && ImGui::IsKeyPressed(ImGuiKey_Delete, false);
	if (bButtons)
	{
		const float fLeft = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x - ImGui::GetItemRectMax().x;
		if (fLeft > ImGui::GetFontSize() * 12.f)
		{
			ImGui::SameLine();
		}
		ImGui::BeginDisabled(!bLocal);
		bCopy |= ImGui::SmallButton("Copy");
		ImGui::SetItemTooltip("Ctrl+C · 선택한 요소의 미리보기 설정을 복사합니다.");
		ImGui::SameLine();
		ImGui::BeginDisabled(!Clipboard);
		bPaste |= ImGui::SmallButton("Paste");
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Ctrl+V · 선택한 요소에 붙여넣습니다.");
		ImGui::SameLine();
		bToggle |= ImGui::SmallButton(bHidden ? "Show" : "Hide");
		ImGui::SetItemTooltip("Delete · 원본을 유지하고 선택한 요소만 미리보기에서 숨깁니다.");
		ImGui::EndDisabled();
	}
	if (bCopy)
	{
		Clipboard = Track.Preview.value_or(DnfTools::EFFECT_STYLE{});
	}
	if (bPaste && Clipboard)
	{
		Set_ElementPreview(s, Clipboard);
	}
	if (bToggle)
	{
		auto Style = Track.Preview.value_or(DnfTools::EFFECT_STYLE{});
		Style.visible = bHidden;
		Set_ElementPreview(s, move(Style));
	}
}

// 탭을 떼어 크기를 바꾸더라도 미리보기와 도구가 같은 커서를 읽는다.
void EffectShowcase::Draw_Preview(Studio& s)
{
	ImGui::Checkbox("배경", &bShowBackground);
	if (group == EFFECT_GROUP::VENUS || group == EFFECT_GROUP::ACTION || (s.windows.clientConnected && !Boss()))
	{
		ImGui::SameLine();
		ImGui::Checkbox("배우", &bShowPose);
		ImGui::SetItemTooltip("캐릭터의 자세는 필드에 입장한 뒤 확인할 수 있습니다.");
	}
	ImGui::SameLine();
	ImGui::TextDisabled("%d ms", int(round(frame * 1000.f / Rate)));

	const auto Area = ImGui::GetContentRegionAvail();
	const float fScale = min(Area.x / 1280.f, Area.y / 720.f);
	if (fScale <= 0.f)
	{
		return;
	}

	if (!bFinished && s.windows.clientConnected && bShowPose && !Boss())
	{
		if (const auto View = Read_FieldView())
		{
			Build_Poses(*View->pLevel, frame);
		}
	}

	const ImVec2 Size{1280.f * fScale, 720.f * fScale};
	const auto Pos = ImGui::GetCursorScreenPos();
	const ImVec2 Start{Pos.x + (Area.x - Size.x) * .5f, Pos.y + (Area.y - Size.y) * .5f};
	const ImVec2 End{Start.x + Size.x, Start.y + Size.y};
	auto& DrawList = *ImGui::GetWindowDrawList();
	DrawList.AddRectFilled(Start, End, IM_COL32(15, 20, 34, 255));
	DrawList.PushClipRect(Start, End, true);
	if (bShowBackground)
	{
		if (auto* pImage = s.Texture(Background()))
		{
			DrawList.AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(pImage)), Start, End);
		}
	}

	Draw(s, DrawList, Start, fScale, true);
	DrawList.PopClipRect();
	MarkPreview(s, Start, Size);
	ImGui::Dummy(Area);
}

void EffectShowcase::Draw_Elements(Studio& s)
{
	ImGui::TextColored({.49f, .85f, 1, 1}, "%s", entries[index].name.c_str());
	if (ImGui::SmallButton("Play All"))
	{
		Play(-1);
	}
	ImGui::SetItemTooltip("현재 효과를 모든 요소와 함께 처음부터 재생합니다.");
	ImGui::SameLine();
	ImGui::BeginDisabled(marked.empty());
	if (ImGui::SmallButton("Play Group"))
	{
		PlayGroup();
	}
	ImGui::SameLine();
	if (ImGui::SmallButton("Clear"))
	{
		marked.clear();
		if (solo == -2)
		{
			Play(-1);
		}
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::TextDisabled("%zu / %zu", marked.size(), lanes.size());
	ImGui::BeginDisabled(marked.empty() || sequence.boxes.size() >= 64);
	if (ImGui::SmallButton("Create Group from Marked"))
	{
		Create_Box(s, false);
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Ctrl / Shift로 선택한 요소의 시작 차이를 유지한 채 Effect 박스 한 개로 배치합니다.");

	if (s.windows.clientConnected)
	{
		ImGui::Checkbox("플레이어 옆에 배치", &s.windows.bNearPlayer);
		ImGui::SameLine();
		if (ImGui::SmallButton(s.windows.clientPreview ? "소환 해제" : "소환"))
		{
			s.windows.clientPreview = !s.windows.clientPreview;
			if (s.windows.clientPreview)
			{
				Play(-1);
			}
			else
			{
				Finish();
			}
		}
	}

	if (lanes.empty())
	{
		ImGui::TextWrapped("표시할 그림이 없습니다. 원본의 표시 여부와 시작 지연을 확인하세요.");
		return;
	}

	Draw_ElementCommands(s, false);
	// 화면에 섞어 그리는 순서는 바꾸지 않고 첫 표본의 종류에 따라 목록만 묶는다.
	static constexpr const char* Families[] = {"Animation", "Sprite", "Ground", "Screen", "Shape"};
	array<vector<int>, size(Families)> Groups;
	vector<int> Order;
	for (int i = 0; i < int(lanes.size()); ++i)
	{
		const auto& Track = lanes[i];
		const auto& Layers = frames.at(Track.ranges.front().first);
		const auto It = find_if(Layers.begin(), Layers.end(), [i](const Layer& Item) { return Item.lane == i; });
		const bool bAnimation = Encounter() && (Track.name == "대기 자세" || Track.name == "시전 자세");
		const int iFamily = bAnimation ? 0 : It == Layers.end() ? 4 : It->visual.canvas ? 3 :
			It->visual.ground ? 2 : It->visual.key.empty() ? 4 : 1;
		if (Groups[iFamily].empty())
		{
			Order.push_back(iFamily);
		}
		Groups[iFamily].push_back(i);
	}

	if (ImGui::BeginChild("##elements"))
	{
		ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, ImGui::GetFontSize() * .6f);
		for (int iFamily : Order)
		{
			const auto& Group = Groups[iFamily];
			ImGui::PushID(iFamily);
			if (bRevealDetail && find(Group.begin(), Group.end(), selected) != Group.end())
			{
				ImGui::SetNextItemOpen(true);
			}
			const bool bOpen = ImGui::TreeNodeEx("##family", ImGuiTreeNodeFlags_DefaultOpen, "%s (%zu)", Families[iFamily], Group.size());
			ImGui::SameLine();
			if (ImGui::SmallButton("Play Family"))
			{
				marked.clear();
				marked.insert(Group.begin(), Group.end());
				selected = Group.front();
				bRevealTimeline = true;
				PlayGroup();
			}

			if (bOpen)
			{
				for (int i : Group)
				{
					ImGui::PushID(i);
					const auto& Track = lanes[i];
					bool bMarked = marked.contains(i);
					if (ImGui::Checkbox("##mark", &bMarked))
					{
						if (bMarked)
						{
							marked.insert(i);
						}
						else
						{
							marked.erase(i);
						}
						if (solo == -2)
						{
							Play(marked.empty() ? -1 : -2);
						}
					}
					ImGui::SameLine();
					const float fSolo = ImGui::CalcTextSize("Solo").x + ImGui::GetStyle().FramePadding.x * 2.f;
					const float fLabel = max(1.f, ImGui::GetContentRegionAvail().x - fSolo - ImGui::GetStyle().ItemSpacing.x);
					const int iStart = int(round(Track.ranges.front().first * 1000.f / Rate));
					const auto Label = format("{}{:02}  {}  |  +{} ms", Track.Preview ? "* " : "", i + 1, Track.name, iStart);
					const auto Pos = ImGui::GetCursorScreenPos();
					const float h = ImGui::GetFrameHeight();
					if (ImGui::Selectable("##element", selected == i, 0, {fLabel, h}))
					{
						vector<int> Rows;
						const auto& IO = ImGui::GetIO();
						if (IO.KeyShift)
						{
							for (int iGroup : Order)
							{
								Rows.insert(Rows.end(), Groups[iGroup].begin(), Groups[iGroup].end());
							}
						}
						Mark_Element(i, IO.KeyCtrl, IO.KeyShift, Rows);
						if ((!IO.KeyCtrl && !IO.KeyShift) || !s.windows.open[size_t(PANEL::DETAIL)])
						{
							ShowPanel(s, PANEL::DETAIL);
						}
					}

					auto& DrawList = *ImGui::GetWindowDrawList();
					DrawList.PushClipRect(Pos, {Pos.x + fLabel, Pos.y + h}, true);
					DrawList.AddText({Pos.x, Pos.y + ImGui::GetStyle().FramePadding.y}, ImGui::GetColorU32(ImGuiCol_Text), Label.c_str());
					DrawList.PopClipRect();
					ImGui::SetItemTooltip("%s\n%s\nCtrl · 개별 체크   Shift · 범위 체크", Label.c_str(), Track.source.c_str());
					if (selected == i && bRevealDetail)
					{
						ImGui::SetScrollHereY(.5f);
						bRevealDetail = false;
					}

					ImGui::SameLine();
					if (ImGui::SmallButton(solo == i ? "Mix " : "Solo"))
					{
						if (solo == i)
						{
							Play(-1);
						}
						else
						{
							Select_Element(i, true);
						}
					}
					ImGui::PopID();
				}
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		ImGui::PopStyleVar();
	}
	ImGui::EndChild();
}

static int Effect_Ms(int sample)
{
	return int(lround(1000.0 * sample / Rate));
}

void EffectShowcase::Draw_Controls(Studio& s)
{
	if (ImGui::Button("Save"))
	{
		s.Save();
	}
	ImGui::SetItemTooltip("그룹의 이름, 구성과 시간 배치를 저작 문서에 저장합니다.");
	ImGui::SameLine();
	if (ImGui::Button(playing ? "Pause" : "Play"))
	{
		if (!playing && (bFinished || frame >= End() - 1))
		{
			Seek(First());
		}
		playing = !playing;
		bStartRequested = playing;
		s.windows.clientPreview = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Stop"))
	{
		frame = First();
		Finish();
	}
	ImGui::SameLine();
	if (ImGui::Button("Reset"))
	{
		sequence.solo = solo = -1;
		Seek(First());
	}
	ImGui::SetItemTooltip("전체 합성의 시작 시각으로 이동합니다.");
	ImGui::SameLine();
	if (ImGui::Button("Play All"))
	{
		s.windows.clientPreview = true;
		Play(-1);
	}
	ImGui::SameLine();
	ImGui::Checkbox("Loop", &repeat);
	ImGui::SameLine();
	if (ImGui::Button("Cook"))
	{
		s.Cook();
	}
	ImGui::SetItemTooltip("그룹은 Client 액션 문서로, 스킬 Logic과 Collider는 서버 판정으로 게시합니다.");
	ImGui::SameLine();
	ImGui::TextDisabled("%s | %d / %d ms %s", s.dirtyActions || s.dirtyGame ? "Unsaved changes" : "Saved",
		Effect_Ms(frame), Effect_Ms(End()), playing ? "" : "(paused)");

	Scale.Draw_Zoom();
	ImGui::SameLine();
	if (ImGui::Button("Fit"))
	{
		Scale.bFitRequested = true;
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(90.f);
	ImGui::SliderFloat("Speed", &speed, .1f, 8.f, "%.2f x", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SameLine();
	if (ImGui::Button("1x"))
	{
		speed = 1.f;
	}
	ImGui::SameLine();
	if (ImGui::Button("<"))
	{
		Seek(frame - 1);
	}
	ImGui::SameLine();
	if (ImGui::Button(">"))
	{
		Seek(frame + 1);
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-1.f);
	int sample = frame;
	if (ImGui::SliderInt("##frame", &sample, First(), End() - 1, "%d F", ImGuiSliderFlags_AlwaysClamp))
	{
		Seek(sample);
	}

	auto& boxes = sequence.boxes;
	ImGui::TextUnformatted("Selected Box");
	ImGui::SameLine();
	ImGui::BeginDisabled(marked.empty() || boxes.size() >= 64);
	if (ImGui::Button("Set Group"))
	{
		Create_Box(s, false);
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	const bool valid = sequence.active >= 0;
	ImGui::BeginDisabled(!valid || !boxes[sequence.active].Ready());
	if (ImGui::Button("Play Box") && valid)
	{
		Play(-1);
		sequence.solo = sequence.active;
		frame = First();
		s.windows.clientPreview = true;
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(boxes.size() >= 64);
	if (ImGui::Button("Duplicate"))
	{
		Create_Box(s, true);
	}
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!valid);
	if (ImGui::Button("Ungroup") && valid)
	{
		for (auto it = sequence.selection.rbegin(); it != sequence.selection.rend(); ++it)
		{
			boxes.erase(boxes.begin() + *it);
		}
		Select_Box(-1);
		Store_Groups(s);
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("선택한 배치만 제거합니다. 다른 배치에 없는 요소는 원래 시각으로 돌아갑니다.");
	ImGui::SameLine();
	ImGui::TextDisabled("%zu / %zu groups  ·  %zu elements", sequence.selection.size(), boxes.size(), lanes.size());
	ImGui::SetItemTooltip("빈 트랙을 끌어 영역 선택 · Shift로 추가 선택 · 눈금자를 끌어 시간 이동");
	if (sequence.stale)
	{
		ImGui::TextColored({1.f,.6f,.3f,1.f}, "원본 요소를 찾을 수 없는 그룹이 있습니다. 해당 배치를 해제하고 다시 선택하세요.");
	}
	if (sequence.active < 0)
	{
		ImGui::TextDisabled("왼쪽에서 요소를 선택하고 Set Group을 누르거나 아래 박스를 선택하세요.");
		return;
	}

	auto& box = boxes.at(sequence.active);
	ImGui::SetNextItemWidth(158.f);
	if (ImGui::InputText("Selected Group", sequence.title, sizeof(sequence.title)) &&
		string_view(sequence.title).find_first_not_of(" \t\r\n") != string_view::npos &&
		string_view(sequence.title).size() <= 128)
	{
		box.name = sequence.title;
		Store_Groups(s);
	}
	int start = Effect_Ms(box.start), duration = Effect_Ms(box.duration);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(115.f);
	const bool moved = ImGui::DragInt("Start ms", &start, 8.f, 0, Effect_Ms(36000 - box.duration),
		"%d", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(115.f);
	const bool resized = ImGui::DragInt("Lifetime ms", &duration, 8.f, Effect_Ms(1), Effect_Ms(36000 - box.start),
		"%d", ImGuiSliderFlags_AlwaysClamp);
	if (moved || resized)
	{
		box.start = clamp(int(round(start * Rate / 1000)), 0, 36000 - box.duration);
		box.duration = clamp(int(round(duration * Rate / 1000)), 1, 36000 - box.start);
		sequence.solo = solo = -1;
		Seek(box.start);
		Store_Groups(s);
	}
	ImGui::SameLine();
	ImGui::TextDisabled("%zu elements  ·  %.2fx", box.members.size(), float(box.last - box.first) / box.duration);
}

// 시간은 60 Hz 정수 표본이다. 공통 이동량을 한 번 제한해야 양 끝에서도 배치 간격이 보존된다.
static bool Move_Selection(EFFECT_SEQUENCE& timeline, int delta)
{
	int low = -36000, high = 36000;
	for (const auto& [id, start] : timeline.oldStarts)
	{
		low = max(low, -start);
		high = min(high, 36000 - start - timeline.boxes.at(id).duration);
	}
	delta = clamp(delta, low, high);
	bool changed = false;
	for (const auto& [id, start] : timeline.oldStarts)
	{
		auto& box = timeline.boxes.at(id);
		changed |= box.start != start + delta;
		box.start = start + delta;
	}
	return changed;
}

// 실제로 칠한 최소 폭까지 포함한다. 겹치는 그룹의 행 번호와 현재 줌을 그대로 쓴다.
static set<int> Select_Area(const EFFECT_SEQUENCE& timeline, const vector<int>& rows,
	ImVec2 start, ImVec2 end, float step, float row, float boxHeight)
{
	set<int> result = timeline.additive ? timeline.oldSelection : set<int>{};
	const auto [left, right] = minmax(start.x, end.x);
	const auto [top, bottom] = minmax(start.y, end.y);
	for (int i = 0; i < int(rows.size()); ++i)
	{
		const auto& box = timeline.boxes[i];
		const float x = box.start * step, y = (rows[i] + 2) * row + 1;
		if (x <= right && max(x + 8.f, box.End() * step) >= left && y <= bottom && y + boxHeight >= top)
		{
			result.insert(i);
		}
	}
	return result;
}

void EffectShowcase::DrawTimeline(Studio& s)
{
	using namespace CompositionTimeline;
	using DRAG = EFFECT_SEQUENCE::DRAG;
	const auto area = ImGui::GetContentRegionAvail();
	const float row = RowHeight(), ruler = RulerHeight(), boxHeight = BoxHeight();
	const float labels = LabelWidth(max(1.f, area.x));
	const int length = Playback_End();
	const float available = max(1.f, area.x - labels - ImGui::GetStyle().ScrollbarSize - 2.f);
	const float step = Scale.Resolve(available, length / Rate) / Rate;
	const float width = labels + max(available, float(length) * step + 8.f);

	// 선택하지 않은 요소는 원본 한 줄에 합성한다. 겹친 배치만 시간순으로 다음 행에 내려 놓는다.
	auto& boxes = sequence.boxes;
	set<int> placed;
	vector<int> order;
	for (int i = 0; i < int(boxes.size()); ++i)
	{
		order.push_back(i);
		if (boxes[i].Ready())
		{
			placed.insert(boxes[i].tracks.begin(), boxes[i].tracks.end());
		}
	}
	stable_sort(order.begin(), order.end(), [&](int a, int b){ return boxes[a].start < boxes[b].start; });
	const bool base = placed.size() < lanes.size();
	vector<int> ends, rows(boxes.size());
	if (base)
	{
		ends.push_back(int(frames.size()));
	}
	for (int i : order)
	{
		const auto& box = boxes[i];
		int lane = 0;
		while (lane < int(ends.size()) && ends[lane] > box.start)
		{
			++lane;
		}
		if (lane == int(ends.size()))
		{
			ends.push_back(0);
		}
		rows[i] = lane;
		ends[lane] = box.start + max(box.duration, int(ceil(8.f / step)));
	}
	// 음원은 원본 시전 시각 기준으로 읽기만 한다. 함께 울리는 음원은 겹치지 않게 행을 나눈다.
	const int soundLane = 2 + max(1, int(ends.size()));
	vector<int> soundEnds;
	struct SOUND_BOX
	{
		int lane, first, last;
		const SEQUENCE_SOUND* cue;
	};
	vector<SOUND_BOX> soundBoxes;
	for (const auto& cue : sounds)
	{
		const int first = max(0, int(floor(cue.startMs * Rate / 1000.)));
		const int last = min(length, max(first + 1, int(ceil(cue.endMs * Rate / 1000.))));
		if (first >= last)
		{
			continue;
		}
		int lane = 0;
		while (lane < int(soundEnds.size()) && soundEnds[lane] > first)
		{
			++lane;
		}
		if (lane == int(soundEnds.size()))
		{
			soundEnds.push_back(0);
		}
		soundEnds[lane] = max(last, first + int(ceil(8.f / step)));
		soundBoxes.push_back({soundLane + lane, first, last, &cue});
	}
	const int laneCount = soundLane + max(1, int(soundEnds.size()));
	const float height = max(ruler + laneCount * row, area.y - ImGui::GetStyle().ScrollbarSize);
	ImGui::SetNextWindowContentSize({width, height});
	if (!ImGui::BeginChild("##timing", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar))
	{
		ImGui::EndChild();
		return;
	}

	const auto& io = ImGui::GetIO();
	const auto origin = ImGui::GetCursorScreenPos();
	const float top = origin.y + ImGui::GetScrollY(), labelX = origin.x + ImGui::GetScrollX();
	const float left = origin.x + labels, visible = labelX + labels, right = origin.x + width;
	const float bottom = origin.y + height;
	auto* draw = ImGui::GetWindowDrawList();
	ImGui::InvisibleButton("##cursor", {width, height});
	const bool hover = ImGui::IsItemHovered();
	if (ImGui::IsWindowHovered() && sequence.drag == DRAG::NONE)
	{
		Scale.Wheel(io.MouseWheel);
	}
	if (playing && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && (left + frame * step < visible ||
		left + frame * step > labelX + area.x - 12.f))
	{
		ImGui::SetScrollX(max(0.f, frame * step - .35f * available));
	}
	const auto y = [&](int i) { return origin.y + ruler + row * i; };
	for (int i = 0; i < laneCount; ++i)
	{
		Draw_Lane(draw, i % 2, {labelX, y(i)}, right - labelX, labels, row,
			i == 0 ? IM_COL32(220,221,228,255) : i == 1 ? AnimationLabel : EffectLabel,
			i == 0 ? "Stages" : i == 1 ? "Animation" : i == 2 ? "Effect" :
			i < soundLane ? "    Group" : i == soundLane ? "Sound" : "    Sound");
	}
	Draw_Label(draw, {labelX, top}, labels, ruler, "0  Timeline", IM_COL32(164,166,173,255));
	draw->PushClipRect({visible, top}, {right, bottom}, true);
	Draw_Ruler(draw, {origin.x,top}, labels, ruler, bottom, int(ceil((width - labels) / step)), step, Rate);
	draw->PushClipRect({visible,top + ruler}, {right,bottom}, true);
	const auto paint = [&](int lane, int start, int end, const string& label, ImU32 color, int id)
	{
		const float x = left + start * step, last = max(x + 8.f, left + end * step);
		Draw_Bar(draw, lane == 1 ? 0 : 1, {x, y(lane) + 1}, {last, y(lane) + 1 + boxHeight},
			label.c_str(), id >= 0 && sequence.selection.contains(id), id >= 0, color);
	};
	paint(0, 0, length, "STAGE_1", StageColor, -1);
	paint(1, 0, int(frames.size()), entries[index].name, AnimationColor, -1);
	if (base)
	{
		paint(2, 0, int(frames.size()), format("전체 합성 · {} elements", lanes.size() - placed.size()), EffectColor, -1);
	}
	const auto mouse = io.MousePos;
	const int tick = int(lround((mouse.x - left) / step));
	for (const auto& box : soundBoxes)
	{
		const auto& cue = *box.cue;
		paint(box.lane, box.first, box.last, cue.label.empty() ? cue.asset : cue.label, EffectColor, -1);
		if (hover && mouse.x >= visible && tick >= box.first && tick < box.last &&
			mouse.y >= max(top + ruler, y(box.lane)) && mouse.y < y(box.lane + 1))
		{
			ImGui::SetTooltip("%s  ·  [%.1f, %.1f) ms\n%s", cue.label.c_str(), cue.startMs, cue.endMs, cue.asset.c_str());
		}
	}
	int over = -1;
	auto mode = DRAG::NONE;
	for (int i : order)
	{
		const auto& box = boxes[i];
		const int lane = rows[i] + 2;
		paint(lane, box.start, box.End(), format("{}  ·  {}", box.name, box.members.size()),
			box.Ready() ? EffectColor : IM_COL32(153,69,58,255), i);
		const float x = left + box.start * step, last = max(x + 8.f, left + box.End() * step);
		if (hover && mouse.x >= max(visible, x) && mouse.x < last && mouse.y >= max(top + ruler, y(lane)) && mouse.y < y(lane + 1))
		{
			over = i;
			const float grip = min(7.f, (last - x) * .28f);
			mode = mouse.x <= x + grip ? DRAG::LEFT : mouse.x >= last - grip ? DRAG::RIGHT : DRAG::MOVE;
			ImGui::SetTooltip("%s  ·  [%d, %d) ms  ·  %zu elements", box.name.c_str(),
				Effect_Ms(box.start), Effect_Ms(box.End()), box.members.size());
		}
	}
	draw->PopClipRect();
	Draw_Cursor(draw, left + frame * step, top, bottom);
	draw->PopClipRect();
	const auto operation = sequence.drag == DRAG::NONE ? mode : sequence.drag;
	if (operation == DRAG::MOVE || operation == DRAG::LEFT || operation == DRAG::RIGHT)
	{
		ImGui::SetMouseCursor(operation == DRAG::MOVE ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_ResizeEW);
	}
	const ImVec2 local{mouse.x - left, mouse.y - origin.y - ruler};
	if (hover && mouse.x >= visible && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		sequence.mouseFrame = tick;
		sequence.changed = false;
		sequence.origin = local;
		sequence.additive = io.KeyShift;
		sequence.oldSelection = sequence.selection;
		sequence.oldActive = sequence.active;
		sequence.oldStarts.clear();
		if (mouse.y < top + ruler)
		{
			sequence.drag = DRAG::SCRUB;
		}
		else if (over < 0)
		{
			sequence.drag = DRAG::MARQUEE;
		}
		else
		{
			auto chosen = sequence.selection;
			if (!chosen.contains(over) && !io.KeyShift)
			{
				chosen.clear();
			}
			chosen.insert(over);
			Select_Boxes(move(chosen), over);
			sequence.drag = mode;
			sequence.oldDuration = boxes[over].duration;
			for (int i : sequence.selection)
			{
				sequence.oldStarts.emplace(i, boxes[i].start);
			}
		}
	}
	const bool cancel = sequence.drag != DRAG::NONE && ImGui::IsKeyPressed(ImGuiKey_Escape);
	if (sequence.drag == DRAG::SCRUB)
	{
		Seek(tick);
	}
	else if (sequence.drag == DRAG::MARQUEE)
	{
		const auto a = sequence.origin;
		const ImVec2 lo{left + min(a.x, local.x), origin.y + ruler + min(a.y, local.y)};
		const ImVec2 hi{left + max(a.x, local.x), origin.y + ruler + max(a.y, local.y)};
		draw->PushClipRect({visible, top + ruler}, {right, bottom}, true);
		draw->AddRectFilled(lo, hi, IM_COL32(60, 147, 245, 45));
		draw->AddRect(lo, hi, IM_COL32(112, 181, 255, 240));
		draw->PopClipRect();
		auto chosen = Select_Area(sequence, rows, a, local, step, row, boxHeight);
		if (chosen != sequence.selection)
		{
			Select_Boxes(move(chosen), sequence.oldActive);
		}
	}
	else if (sequence.drag != DRAG::NONE && sequence.active >= 0 && sequence.oldStarts.contains(sequence.active))
	{
		const int shift = cancel ? 0 : tick - sequence.mouseFrame;
		if (sequence.drag == DRAG::MOVE)
		{
			sequence.changed |= Move_Selection(sequence, shift);
		}
		else
		{
			auto& box = boxes[sequence.active];
			const int a = sequence.oldStarts.at(sequence.active), b = a + sequence.oldDuration;
			const int first = sequence.drag == DRAG::LEFT ? clamp(a + shift, 0, b - 1) : a;
			const int last = sequence.drag == DRAG::RIGHT ? clamp(b + shift, a + 1, 36000) : b;
			sequence.changed |= first != box.start || last != box.End();
			box.start = first;
			box.duration = last - first;
		}
	}
	if (sequence.drag != DRAG::NONE && (cancel || !ImGui::IsMouseDown(ImGuiMouseButton_Left)))
	{
		if (cancel)
		{
			Select_Boxes(sequence.oldSelection, sequence.oldActive);
		}
		else if (sequence.changed)
		{
			Store_Groups(s);
		}
		sequence.drag = DRAG::NONE;
		sequence.oldStarts.clear();
		sequence.oldSelection.clear();
	}
	ImGui::EndChild();
}

void EffectShowcase::Edit_VenusBranch(Studio& s, Json Row, bool bResample)
{
	auto& Patterns = s.game.at("venusPatterns");
	entries.at(index) = Read_VenusBranch(Row, Patterns);
	if (bResample)
	{
		SampleGate(Row);
		Load_ElementPreviews(s);
		Load_Groups(s);
		marked.erase(marked.lower_bound(int(lanes.size())), marked.end());
	}

	Patterns.at(index).swap(Row);
	if (bResample)
	{
		Load_Audio(s);
		// 한 행의 시작 틱을 옮기면 그 직전 패턴의 대기 길이도 달라진다.
		for (size_t i = 0; i < entries.size(); ++i)
		{
			entries[i].ticks = Venus_StageTicks(Patterns.at(i), Patterns);
		}
	}
	s.dirtyGame = true;
}

// 입력하는 동안 편집기의 게임 문서만 바뀐다. 상단 Save와 Cook은 다른 게임 설정과 같은 검증을 거친다.
void EffectShowcase::Draw_VenusEditor(Studio& s)
{
	Json Row = s.game.at("venusPatterns").at(index);
	bool bChanged = false;
	ImGui::PushID(index);
	ImGui::TextWrapped("%s · %s · %s", Row.at("boss").get_ref<const string&>().c_str(),
					   entries[index].pattern.c_str(), Row.at("source") == "recorded" ? "녹화 시전명" : "설명용 이름");
	if (Row.contains("targetName"))
	{
		ImGui::TextWrapped("녹화의 보조 표적 · %s", Row.at("targetName").get_ref<const string&>().c_str());
	}

	if (ImGui::Button("Save"))
	{
		s.Save();
	}

	ImGui::SameLine();
	if (ImGui::Button("Save and Cook"))
	{
		s.Cook();
	}

	ImGui::TextWrapped("%s · Save는 저작본 저장, Cook은 게시까지 합니다. 서버와 클라이언트를 다시 시작하면 적용됩니다.",
					   s.dirtyGame ? "저장 전 임시값" : "저장된 저작본");

	const auto Integer = [](const char* pLabel, Json& Field, int iMin, int iMax)
	{
		int iValue = Field;

		if (!ImGui::DragInt(pLabel, &iValue, 1.f, iMin, iMax, "%d", ImGuiSliderFlags_AlwaysClamp))
		{
			return false;
		}

		Field = clamp(iValue, iMin, iMax);
		return true;
	};
	const auto Decimal = [](const char* pLabel, Json& Field, float fStep, float fMin, float fMax)
	{
		float fValue = Field;

		if (!ImGui::DragFloat(pLabel, &fValue, fStep, fMin, fMax, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		{
			return false;
		}

		Field = clamp(fValue, fMin, fMax);
		return true;
	};
	const auto Choice = [](const char* pLabel, Json& Field, const auto& Values, const auto& Labels)
	{
		int iValue = int(find(begin(Values), end(Values), Field.get_ref<const string&>()) - begin(Values));

		if (!ImGui::Combo(pLabel, &iValue, Labels, int(size(Values))))
		{
			return false;
		}

		Field = Values[iValue];
		return true;
	};

	char Name[129]{};
	Row.at("name").get_ref<const string&>().copy(Name, sizeof(Name) - 1);
	ImGui::PushItemWidth(-88.f);
	if (ImGui::InputText("패턴 이름", Name, sizeof(Name)) &&
		string_view(Name).find_first_not_of(" \t\r\n") != string_view::npos)
	{
		Row["name"] = Name;
		// 직접 고친 이름이 녹화에서 읽은 이름으로 남지 않게 한다.
		Row["source"] = "description";
		bChanged = true;
	}

	static constexpr const char* Sources[]{"description", "recorded"};
	static constexpr const char* SourceLabels[]{"설명용 이름", "녹화 시전명"};
	bChanged |= Choice("명칭 출처", Row.at("source"), Sources, SourceLabels);
	ImGui::TextWrapped("전조·타격 %d틱  ·  다음 시전까지 대기 %d틱  ·  1틱은 50ms",
					   entries[index].activeTicks, entries[index].ticks - entries[index].activeTicks);
	const auto SelectTrack = [&](int iTrack)
	{
		selected = iTrack;
		bRevealTimeline = bRevealDetail = true;
		solo = -1;
		const auto [iStart, iEnd] = lanes.at(selected).ranges.front();
		Seek((iStart + iEnd) / 2);
	};

	if (ImGui::RadioButton("판정", selected != 1 && selected != 2))
	{
		SelectTrack(0);
	}

	ImGui::SameLine();
	if (ImGui::RadioButton("전조", selected == 1))
	{
		SelectTrack(1);
	}

	ImGui::SameLine();
	if (ImGui::RadioButton("타격", selected == 2))
	{
		SelectTrack(2);
	}

	bool bResample = false;

	if (selected == 1 || selected == 2)
	{
		const char* pStage = selected == 1 ? "ready" : "impact";
		auto& Layer = Row.at(pStage);
		ImGui::PushID(pStage);
		static constexpr const char* Anchors[]{"target", "boss"};
		static constexpr const char* AnchorNames[]{"주표적", "보스"};
		bResample |= Choice("기준점", Layer.at("anchor"), Anchors, AnchorNames);
		bResample |= Decimal("X (px)", Layer.at("x"), 1.f, -1280.f, 1280.f);
		bResample |= Decimal("Y (px)", Layer.at("y"), 1.f, -1280.f, 1280.f);
		bResample |= Decimal("크기 (px)", Layer.at("size"), 1.f, 8.f, 1024.f);
		bResample |= Decimal("불투명도", Layer.at("alpha"), .01f, 0.f, 1.f);
		bool bOnce = Layer.at("once");

		if (ImGui::Checkbox("첫 번째 원에만 표시", &bOnce))
		{
			Layer["once"] = bOnce;
			bChanged = true;
		}

		ImGui::PopID();
	}
	else
	{
		// 기간을 줄여도 판정 끝이 다음 주기로 넘어가지 않게 앞선 입력의 결과로 다음 한계를 계산한다.
		auto& Period = Row.at("period");
		auto& At = Row.at("at");
		auto& Windup = Row.at("windup");
		Json Logic = Row.value("logicDuration", 1);
		bResample |= Integer("주기 (틱)", Period, max(10, At.get<int>() + Windup.get<int>() + Logic.get<int>()), 1200);
		bResample |= Integer("시작 (틱)", At, 0, Period.get<int>() - Windup.get<int>() - Logic.get<int>());
		const int iLeft = Period.get<int>() - At.get<int>();
		bResample |= Integer("전조 (틱)", Windup, 1, iLeft - Logic.get<int>());
		const auto& form = Row.at("formation");
		if (form == "constellation")
		{
			ImGui::TextWrapped("별자리 기본 전조 %d틱 · 전체 %d틱 · 세로줄은 %d~%d틱 왼쪽에서 오른쪽으로 이동합니다.",
				Shared::VENUS_STAR_WINDUP, Shared::VENUS_STAR_TICKS, Shared::VENUS_STAR_LINE_HIT, Shared::VENUS_STAR_LINE_END);
		}
		const int minimum = form == "prison" ? 19 : form == "spotlight" ? 15 : 1;
		if (Integer("판정 (틱)", Logic, minimum, iLeft - Windup.get<int>()))
		{
			Row["logicDuration"] = Logic;
			bResample = true;
		}
		bResample |= Decimal("반경 (칸)", Row.at("radius"), .1f, .1f, 32.f);
		bChanged |= Integer("피해량", Row.at("damage"), 1, 1000000);
		static constexpr const char* Targets[]{"all", "first"};
		static constexpr const char* TargetNames[]{"생존자 전원", "첫 생존자"};
		bChanged |= Choice("대상", Row.at("target"), Targets, TargetNames);
		ImGui::TextWrapped("고정 배치 · %s", form.get_ref<const string&>().c_str());
		if (minimum > 1)
		{
			ImGui::TextWrapped("해제 연출을 포함한 최소 판정 길이는 %d틱입니다.", minimum);
		}
		const int iHit = At.get<int>() + Windup.get<int>();
		ImGui::TextWrapped("주기 내 판정 구간 [%d, %d)틱", iHit, iHit + Logic.get<int>());
	}

	ImGui::PopItemWidth();
	ImGui::PopID();

	if (bChanged || bResample)
	{
		Edit_VenusBranch(s, move(Row), bResample);

		if (bResample)
		{
			SelectTrack(selected < int(lanes.size()) ? selected : 0);
		}
	}
}

void EffectShowcase::DrawDetail(Studio& s)
{
	const auto& Take = entries[index];
	ImGui::TextWrapped("%s", Take.name.c_str());

	if (Encounter())
	{
		if (group == EFFECT_GROUP::HARBOR && ImGui::Button("보스 시퀀서에서 편집"))
		{
			Open_HarborSequence(s, index);
			return;
		}
		if (Take.cues.empty() || Take.pattern == "paradox.nantia.change")
		{
			ImGui::TextWrapped("%s  ·  피해 없는 연출 %d ms", Take.pattern.c_str(), Take.ticks * 50);
		}
		else
		{
			ImGui::TextWrapped("%s  ·  %d개 판정", Take.pattern.c_str(), int(Take.cues.size()));
			ImGui::TextWrapped("전조 %d틱  ·  첫 적중 %d ms  ·  종료 %d ms", Take.windup,
				Take.windup * 50, Take.ticks * 50);
		}
	}
	else if (!Boss() && Take.slot >= 0)
	{
		const auto& Skill = SkillRow(s.game, job, Take.slot, Take.node);
		ImGui::TextWrapped("슬롯 %d  ·  위력 %d  ·  사거리 %.1f칸  ·  재사용 %.2f초", Take.slot,
						   Skill.at("damage").get<int>(), Skill.at("range").get<double>(),
						   Skill.at("cooldown").get<double>() / Shared::TICKS_PER_SECOND);
		ImGui::TextWrapped("%s  ·  %d틱  ·  %.2f초", Take.action.c_str(), Take.ticks, double(Take.ticks) / Shared::TICKS_PER_SECOND);
		if (Take.name.find(Take.documentName) == string::npos)
		{
			ImGui::TextWrapped("편집 문서  ·  %s", Take.documentName.c_str());
		}
	}
	else if (Take.slot == -2)
	{
		ImGui::TextWrapped("이기어검술 시전 후 S로 검 발사 · %d틱", Take.ticks);
	}
	else if (Take.slot == -1)
	{
		ImGui::TextWrapped("W 시작 후 12틱에 E 시전 · 파편은 연출 전용");
	}

	if (Take.sample)
	{
		if (!Take.sample->arrangement.empty())
		{
			ImGui::Checkbox("관문 장식 겹쳐 보기", &compare);
			ImGui::TextWrapped("초안 %s · 비교용 %s", Take.pattern.c_str(), Take.sample->arrangement.c_str());
		}
		if (s.windows.clientConnected && ImGui::Button("관문 이동 · Play Pattern"))
		{
			s.commands.bossIndex = Take.gate;
			if (RequestRaidPlayback(s, RAID_PLAY::PATTERN, Take.pattern))
			{
				Finish();
			}
		}
		if (s.windows.clientConnected)
		{
			ImGui::SetItemTooltip("실서버를 떠나 로컬 실습에서 전조와 피해 판정을 한 번 실행합니다.");
		}
	}

	if (lanes.empty())
	{
		ImGui::TextWrapped("표시할 그림이 없습니다. 시트 표시 여부와 시작 지연을 확인하세요.");
		return;
	}

	ImGui::SeparatorText("Selected Element Resources");

	Draw_ElementCommands(s, false);
	auto& lane = lanes.at(selected);
	ImGui::TextWrapped("%s", lane.name.c_str());

	if (Take.sample)
	{
		const auto& Document = Take.gate ? s.raidActions : s.actions;

		for (const auto& Action : Document.at("actions"))
		{
			if (Action.at("patternId") != Take.pattern || Action.at("owner") != raidBosses[Take.gate].owner)
			{
				continue;
			}

			for (const auto& Cue : Action.at("tracks"))
			{
				const auto& Role = Cue.at("role");

				if ((selected == 0 && Role == "warning") || (selected == 1 && Role == "impact") ||
					(selected == 2 && Role == "hitbox") || (selected == 3 && Cue.at("id") == "signature"))
				{
					if (ImGui::Button("이 배치의 Box Detail 열기"))
					{
						OpenSequenceCue(s, Action, Cue);
					}

					break;
				}
			}
		}
	}

	ImGui::TextDisabled("%.0f - %.0f ms   /   %zu 구간", lane.ranges.front().first * 1000 / Rate,
		lane.ranges.back().second * 1000 / Rate, lane.ranges.size());
	if (lane.ranges.size() > 1 && ImGui::TreeNode("개별 구간"))
	{
		for (const auto& [a, b] : lane.ranges)
		{
			ImGui::TextDisabled("%.0f - %.0f ms", a * 1000 / Rate, b * 1000 / Rate);
		}
		ImGui::TreePop();
	}

	if (group == EFFECT_GROUP::VENUS && !lane.source.starts_with("Raid/venus3/stars/"))
	{
		// 위치·시간 변경은 이 자리에서 트랙을 다시 만든다. 이전 lane 참조를 더 사용하지 않는다.
		Draw_VenusEditor(s);
		return;
	}

	// 같은 IMG가 다른 페이지로 넘어가는 장면도 현재 시각에 제출한 실제 셀에서 연다.
	const auto FindLayer = [&](int iFrame) -> const Visual*
	{
		for (const auto& Item : Composed(iFrame))
		{
			if (Item.lane == selected && !Item.visual.key.empty())
			{
				return &Item.visual;
			}
		}

		return nullptr;
	};
	const auto* Picture = FindLayer(frame);

	if (!Picture)
	{
		if (ImGui::SmallButton("첫 그림으로 이동"))
		{
			Select_Element(selected, false);
		}

		Picture = FindLayer(lane.ranges.front().first);
	}

	const string Key = Picture ? Picture->key : lane.source;
	const string id = PictureID(Take, Key);
	auto& Index = *s.resourceIndex;

	if (Index.clips.contains(id) && Index.positions.contains(id))
	{
		const auto& Clip = Index.clips.at(id);
		const auto& Row = s.assets.at(Index.positions.at(id));
		ImGui::TextWrapped("%s  ·  %d F", id.c_str(), int(Clip.frames.size()));
		ImGui::TextWrapped("%s", Row.path.c_str());

		const auto* Cell = Picture ? Find_ReplayCell(s, *Picture) : nullptr;

		if (Cell)
		{
			ImGui::TextWrapped("%s.img · #%d", Cell->strImage.c_str(), Clip.frames.at(Cell->iFrame).source);
		}

		if (ImGui::Button(Clip.bCatalogEffect ? "원본 시트 편집" : "원본 시트 열기"))
		{
			Index.iReturnGroup = int(group);
			Index.iReturnEntry = index;
			Index.iReturnFrame = frame;
			Index.strReturnName = Take.name;

			const int iPicture = Picture ? max(0, Find_PictureFrame(s, *Picture, id)) : 0;
			if (Row.group.starts_with("애니메이션/"))
			{
				auto& Preview = Index.ResourcePreview;
				Preview = {};
				Preview.strAsset = id;
				Preview.iFrame = iPicture;
				Preview.dSeconds = nextafter(Preview.iFrame / Clip.fps, INFINITY);
				Index.Composition.Search.front() = 0;
				Index.Composition.strRevealed.clear();
				s.resourceCategory = RESOURCE_GROUP::ANIMATION;
				s.SelectAsset(id);
				SetPage(s, TOOL_PAGE::RESOURCES);
				return;
			}

			if (Open_EffectSource(s, id))
			{
				auto& Preview = Index.EffectPreview;
				Preview.iFrame = iPicture;
				Preview.dSeconds = nextafter(Preview.iFrame / Clip.fps, INFINITY);
				return;
			}
		}

		if (Clip.bCatalogEffect)
		{
			bRefreshStyle |= DrawEffectSettings(s, id);
			Draw_ActionUses(s, Find_ActionUses(s, id));
			return;
		}
		Draw_ActionUses(s, Find_ActionUses(s, id));
	}
	else
	{
		ImGui::TextWrapped("%s", Key.empty() ? "도형 · COLOR / ELLIPSE" : Key.c_str());
	}

	ImGui::PushID(lane.strElement.c_str());
	ImGui::SeparatorText("Preview Only");
	ImGui::TextWrapped("이 요소의 조정값은 현재 편집 세션에서만 유지됩니다. 저장과 게시에서는 제외됩니다.");
	ImGui::BeginDisabled(!lane.Preview);
	if (ImGui::Button("Reset Element"))
	{
		Set_ElementPreview(s, nullopt);
	}
	ImGui::EndDisabled();
	auto Style = lane.Preview.value_or(DnfTools::EFFECT_STYLE{});
	if (Draw_ElementPreview(Style))
	{
		Set_ElementPreview(s, move(Style));
	}
	ImGui::PopID();
}

bool Draw_ShowcaseWindows(Studio& s)
{
	const auto p = s.resourceIndex->showcase;

	if (!p)
		return false;

	// 목록 버튼은 이 함수보다 먼저 처리된다. 누르기 전의 시간은 새 항목에 더하지 않는다.
	const float fDelta = Preview_Delta(p->iLastFrame);
	const int iLastIndex = p->index, iLastSample = p->frame;
	const auto ready = [&]() { return p->Boss() || Ready_SkillPages(s, p->entries[p->index].action); };
	if (!p->bStartRequested && ready())
	{
		// 첫 시트 업로드가 길어져도 다음 프레임에서 동작 전체를 건너뛰지 않는다.
		p->Advance(s, min(fDelta, 1.f / 15.f));
	}

	const auto iPrevious = p->selected;

	if (BeginPanel(s, PANEL::LIST))
	{
		p->Draw_Elements(s);
	}

	EndPanel(s);

	if (BeginPanel(s, PANEL::TIMELINE))
	{
		p->Draw_Controls(s);
		p->DrawTimeline(s);
	}

	EndPanel(s);

	if (BeginPanel(s, PANEL::DETAIL))
	{
		p->DrawDetail(s);
	}

	EndPanel(s);

	if (p != s.resourceIndex->showcase || s.page != TOOL_PAGE::EFFECT)
	{
		if (p->bAudioActive)
		{
			Stop_SequenceAudio();
			p->bAudioActive = false;
		}
		return true;
	}

	if (!ready())
	{
		if (p->bAudioActive)
		{
			Stop_SequenceAudio();
			p->bAudioActive = false;
		}
		return true;
	}
	const bool bStart = exchange(p->bStartRequested, false) && p->playing;
	if (exchange(p->bSeekRequested, false) || bStart)
	{
		s.windows.clientPreview = true;
		if (bStart && s.windows.clientConnected)
		{
			ShowPanel(s, PANEL::PREVIEW);
		}
	}
	if (p->bFinished && s.windows.clientConnected)
	{
		s.windows.clientPreview = false;
	}
	p->Update_Audio(s, bStart || p->index != iLastIndex || p->frame < iLastSample);

	if (BeginPanel(s, PANEL::PREVIEW))
	{
		p->Draw_Preview(s);
	}

	EndPanel(s);

	// 드래그 중 매 프레임 시트를 다시 읽지 않는다. 입력이 끝나면 원본과 초안을 한 번만 재평가한다.
	if (p->bRefreshStyle && !ImGui::IsAnyItemActive())
	{
		p->bRefreshStyle = false;
		Refresh_Showcase(s, *p);
		return true;
	}
	if (iPrevious != p->selected && p == s.resourceIndex->showcase)
	{
		p->Select_Picture(s, false);
	}

	// 무창 검사는 게임 창이 놓일 영역까지 같은 표본으로 채워 도구 배치와 실제 크기를 함께 남긴다.
	if (!s.windows.clientConnected && s.windows.clientPreview && !s.windows.effectReturn)
	{
		const auto area = DnfTools::PreviewArea(s.windows.Work, false);
		const ImVec2 origin{float(area.left), float(area.top)}, end{float(area.right), float(area.bottom)};
		auto& draw = *ImGui::GetBackgroundDrawList();
		draw.PushClipRect(origin, end, true);

		const auto path = p->Background();

		if (auto* srv = s.Texture(path))
			draw.AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(srv)), origin, end);

		p->Draw(s, draw, origin, (end.x - origin.x) / 1280.f);
		draw.PopClipRect();
	}

	return true;
}

bool Draw_ShowcaseOutput(Studio& s, ImDrawList& draw)
{
	const auto& p = s.resourceIndex->showcase;

	if (!p)
		return false;

	if (p->bFinished)
	{
		return true;
	}

	// 작업실 검사는 완성된 표면을 레이아웃에 한 번 더 붙인다. 가산광을 투명 바탕에 그린 뒤
	// 알파로 다시 섞으면 시트의 검은 여백이 남으므로 실제 필드처럼 같은 표면에 배경부터 그린다.
	if (!s.windows.clientConnected && (s.windows.effectReturn ||
		(p->group == EFFECT_GROUP::HARBOR && s.page != TOOL_PAGE::EFFECT)))
	{
		if (auto* bg = s.Texture(p->Background()))
		{
			draw.AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(bg)), {0, 0}, {1280, 720});
		}
		p->Draw(s, draw, {0, 0}, 1);
		return true;
	}
	if (s.windows.clientConnected)
	{
		if (s.windows.bNearPlayer)
		{
			if (const auto view = Read_FieldView())
			{
				s.windows.bFieldOutput = true;
				p->Draw_Field(s, draw, *view);
			}
		}
		return true;
	}

	p->Draw(s, draw, {0, 0}, 1);

	return true;
}

// --check에서 사용자 문서를 저장하지 않고 재생 목록 끝과 각 트랙의 유효 구간을 검사한다.
// 파일과 원래 문서에 쓰지 않고, 초안의 위치·크기·지연만 실제 클라이언트 그리기 요청에 반영되는지 확인한다.
static void Check_Draft(const Studio& s)
{
	Studio Trial;
	Trial.game = s.game;
	Trial.game["effectStyles"]["q"] = {{"x", 20}};
	Trial.resourceIndex = make_shared<ResourceIndex>();
	auto& Row = Trial.resourceIndex->StyleDrafts["q"];
	Row = {{"x", 37}, {"scaleX", 2}, {"delay", .05f}};
	Client::CEffect Effects;

	if (FAILED(Effects.Load(fs::current_path(), false, Preview_Game(Trial), s.actions)))
	{
		throw runtime_error("미적용 이펙트 초안 로드 오류");
	}

	vector<Visual> Draws;
	Effects.Clip(Draws, "q", {100, 100, 50, 50}, 1.f, 0.f);
	Effects.Clip(Draws, "q", {100, 100, 50, 50}, 1.f, 2.f);

	if (Draws.size() != 1 || Draws[0].rect.x != 112.f || Draws[0].rect.w != 100.f ||
		Trial.game.at("effectStyles").at("q").at("x") != 20)
	{
		throw runtime_error("이펙트 초안과 편집 문서 분리 오류");
	}

	Row = nullptr;

	// 마지막 덮어쓰기를 해제하면 Commit_Style과 마찬가지로 빈 표도 제거한다.
	const Json reset = Preview_Game(Trial);

	if (reset.contains("effectStyles") && reset.at("effectStyles").contains("q"))
	{
		throw runtime_error("이펙트 초안 초기화 오류");
	}
}

static void Check_ParadoxPlayback(const Studio& s, const EffectShowcase& show)
{
	const auto& entry = show.entries.at(show.index);
	const bool first = entry.actor == "vanitas";
	const string sheet = first ? "Paradox/Vanitas/body.png" : "Paradox/Pattern/" + entry.pattern.substr(8) + ".png";
	const string id = PictureID(entry, sheet);
	const int hit = entry.windup * Steps;
	if (show.entries.size() != 14 || !s.resourceIndex->positions.contains(show.Background()) ||
		AssetOwner(s, id) != "boss/" + entry.actor || hit <= 0 || hit > show.End())
	{
		throw runtime_error("미궁 관문·배우·재생 구간 오류 · " + entry.name);
	}

	const auto body = [&](int frame)
	{
		const auto& pose = show.frames.at(frame).at(0).visual;
		if (pose.key != sheet || pose.rect.w <= 0 || pose.rect.h <= 0)
		{
			throw runtime_error("미궁 원본 본체 시트 누락 · " + entry.name);
		}
		return Find_PictureFrame(s, pose, id);
	};

	if (body(0) != 0 || (!first && body(show.End() - 1) != 15))
	{
		throw runtime_error("미궁 본체 시작·종료 셀 불일치 · " + entry.name);
	}

	if (entry.cues.empty())
	{
		if (entry.pattern != "paradox.disso_nantia.incoming" || show.End() != 30 * Steps || body(15 * Steps) != 8)
		{
			throw runtime_error("쌍둥이 등장 연출 누락");
		}
		return;
	}

	if ((!first && (body(hit - 1) != 7 || body(hit) != 8)) || show.frames.at(hit - 1).size() < 2 ||
		show.frames.at(hit + 1).size() < 2)
	{
		throw runtime_error("미궁 전조·적중 경계 불일치 · " + entry.name);
	}

	const auto& Tracks = show.lanes;
	if (none_of(Tracks.begin(), Tracks.end(), [](const Lane& lane)
		{ return lane.source.starts_with("Paradox/Pattern/fx-"); }))
	{
		throw runtime_error("미궁 효과 시트 트랙 누락 · " + entry.name);
	}
}

static void Check_VenusStars(const Studio& s, const EffectShowcase& Show)
{
	const auto& Entry = Show.entries.at(Show.index);
	const auto& Stars = Show.assets->Get_VenusStars();
	const auto Air = GatePose(Entry, Shared::VENUS_STAR_TICKS * .5f);
	const auto Land = GatePose(Entry, float(Entry.activeTicks));
	if (Air.feet.y > GateFeet.y - 170.f || Land.feet.y != GateFeet.y || !Land.idle)
	{
		throw runtime_error("수선화 별자리 부양·착지 위치 오류");
	}

	// 지면을 가로지르는 세로줄은 첫 적중 전에 나타나며, 개인 표적을 향한 낙하와 동시에 재생된다.
	set<string> Drawn;
	for (int i = 0; i < Entry.activeTicks * Steps; ++i)
	{
		const float tick = float(i) / Steps;
		bool bLine{};
		int iRays{};
		for (const auto& Part : Show.frames.at(i))
		{
			bLine |= Part.bWorld;
			const auto& V = Part.visual;
			if (!V.key.starts_with("Raid/venus3/stars/"))
			{
				continue;
			}
			if (Drawn.insert(V.key).second)
			{
				const auto& Clip = s.resourceIndex->clips.at(V.key);
				if (Show.lanes.at(Part.lane).source != V.key || !s.resourceIndex->positions.contains(V.key) ||
					Find_PictureFrame(s, V, V.key) < 0 ||
					V.pass != (Clip.blend == "additive" ? Pass::REPLAY_LIGHT : Pass::ALPHA_BLEND))
				{
					throw runtime_error("수선화 별자리 시트·트랙·합성 불일치 · " + V.key);
				}
			}
			if (Part.bWorld && V.key == Stars.Ray.sheet.strTexture && tick >= Shared::VENUS_STAR_LINE_HIT)
			{
				// 기울어진 광선의 시작점을 역산한다. 모든 열은 서버와 같은 실수 X를 지나야 한다.
				const float x = V.rect.x + .5f * V.rect.w * (1.f - cosf(V.rotation));
				if (abs(x - 65.f - 50.f * Shared::Venus_StarLineX(tick)) > 1.)
				{
					throw runtime_error("수선화 별자리 세로줄 위치 오류");
				}
				++iRays;
			}
		}
		if (bLine != (tick >= Shared::VENUS_STAR_LINE_READY) ||
			(tick >= Shared::VENUS_STAR_LINE_HIT && tick < Shared::VENUS_STAR_LINE_END &&
			 iRays != int(size(Shared::VENUS_STAR_LINE_Y))))
		{
			throw runtime_error("수선화 별자리 세로줄의 등장 시각·개수 오류");
		}
	}
	if (!Drawn.contains(Stars.Ray.sheet.strTexture) || Drawn.size() != Stars.Burst.size() + 1)
	{
		throw runtime_error("수선화 별자리 원본 시트 누락");
	}
}

static void Check_VenusPlayback(const Studio& s, const EffectShowcase& Show)
{
	const auto& Row = s.game.at("venusPatterns").at(Show.index);
	const auto& Entry = Show.entries.at(Show.index);
	const int iHit = Row.at("windup").get<int>() * Steps;
	const int iLogicEnd = iHit + Row.value("logicDuration", 1) * Steps;
	const int iVisualEnd = max(iHit + 8 * Steps, iLogicEnd);
	const auto start = GatePose(Entry, 0);
	const auto middle = GatePose(Entry, float(Entry.windup + 16));
	if ((Entry.formation == "spotlight" &&
			(start.feet.x != 665 || start.feet.y != 385 || &PreviewLook(s, Entry) != &s.raids->phases.at(0))) ||
		(Entry.formation == "mirror" && (middle.feet.x != 265 || middle.scale >= 1.f || middle.alpha != 0.f)) ||
		(Entry.formation == "prison" && (start.alpha != 1.f || middle.alpha != 0.f)) ||
		(Entry.formation == "threads" && (start.feet.x != 165 || middle.feet.x != 1115 || !middle.flip)))
	{
		throw runtime_error("베누스 기믹별 보스 자세 불일치 · " + Entry.name);
	}
	if (Entry.gate != Row.at("gate").get<int>() || Entry.phase != Row.at("phase").get<int>() ||
		Entry.pattern != Row.at("id").get_ref<const string&>() ||
		!Entry.name.ends_with(Row.at("name").get_ref<const string&>()) ||
		Show.End() != Venus_StageTicks(Row, s.game.at("venusPatterns")) * Steps ||
		Show.lanes.at(0).ranges.front() != pair{0, iHit} ||
		Show.lanes.at(2).ranges.front() != pair{iHit, iVisualEnd} ||
		Show.lanes.at(3).ranges.front() != pair{iHit, iLogicEnd})
	{
		throw runtime_error("관문 이름·판정 구간 불일치 · " + Entry.name);
	}

	// 접촉 그림은 한 패턴에 한 번만 지나간다. 거울문에 숨은 동안에는 대기만 허용한다.
	const auto& Look = PreviewLook(s, Entry);
	int iStarts{};
	bool bAttacking{};
	for (int i = 0; i < Show.End(); ++i)
	{
		const auto pose = GatePose(Entry, float(i) / Steps);
		const auto body = PreviewBody(Look, double(i) / Rate, pose);
		const bool bAttack = body.key == Look.attack.sheet.strTexture;
		if (bAttack && !bAttacking)
		{
			++iStarts;
		}
		bAttacking = bAttack;
		if (i == iHit && Entry.formation != "mirror")
		{
			const auto& contact = Look.attack.sheet.Frames.at(Look.iAttackContactFrame);
			const auto uv = Engine::CSprite::Atlas_UV(contact.Source, Look.attack.sheet.vSheetSize, pose.flip);
			if (!bAttack || body.uv.x != uv.x || body.uv.y != uv.y)
			{
				throw runtime_error("관문 적중 그림 불일치 · " + Entry.name);
			}
		}
		if (i >= iVisualEnd && (body.key != Look.idle.sheet.strTexture || !Show.frames[i].empty() || !pose.alpha))
		{
			throw runtime_error("다음 관문 패턴 대기 중 타격 잔류 · " + Entry.name);
		}
	}
	if (iStarts != (Entry.formation == "mirror" ? 0 : 1))
	{
		throw runtime_error("관문 공격 자세 반복 횟수 불일치 · " + Entry.name);
	}
	if (Entry.formation == "constellation" && Entry.activeTicks == Shared::VENUS_STAR_TICKS &&
		Entry.windup == Shared::VENUS_STAR_WINDUP)
	{
		Check_VenusStars(s, Show);
	}

	// 기믹은 바닥·조명·전경의 여러 그림이 같은 시각에 나올 수 있다. 게임의 동일 표본과 순서까지 비교한다.
	vector<Visual> expected;
	if (Venus::Draw_Preview(Row, 0.f, GateTarget, GateFeet, *Show.assets, expected))
	{
		for (int sample : {0, iHit / 2, iHit - 1, iHit, (iHit + iLogicEnd) / 2, iLogicEnd - 1})
		{
			expected.clear();
			const auto& actual = Show.frames.at(sample);
			const auto pose = GatePose(Entry, float(sample) / Steps);
			if (!Venus::Draw_Preview(Row, float(sample) / Steps, GateTarget, pose.feet, *Show.assets, expected) ||
				actual.size() != expected.size())
			{
				throw runtime_error("관문 기믹 표본 개수 오류 · " + Entry.name);
			}

			for (size_t i = 0; i < actual.size(); ++i)
			{
				const auto& a = actual[i].visual;
				const auto& b = expected[i];
				if (a.key != b.key || a.pass != b.pass || a.ground != b.ground || a.canvas != b.canvas ||
					a.rect.x != b.rect.x || a.rect.y != b.rect.y || a.rect.w != b.rect.w || a.rect.h != b.rect.h ||
					a.rotation != b.rotation || a.color.w != b.color.w || a.uv.x != b.uv.x || a.uv.y != b.uv.y)
				{
					throw runtime_error("관문 기믹 위치·재생 순서 오류 · " + Entry.name);
				}
			}
		}

		return;
	}

	const auto strPath = PreviewLook(s, Entry).folder + "fx-" + Entry.pattern;
	for (int iLane : {1, 2})
	{
		const bool bReady = iLane == 1;
		const auto& Layer = Row.at(bReady ? "ready" : "impact");
		const auto strFile = strPath + (bReady ? "-ready.png" : ".png");
		const auto& Track = Show.lanes.at(iLane);
		const auto [iFirst, iEnd] = Track.ranges.front();
		if (Track.bBossAnchor != (Layer.at("anchor") == "boss") ||
			iFirst != (bReady ? 0 : iHit) || iEnd != (bReady ? iHit : iVisualEnd))
		{
			throw runtime_error("관문 시트의 기준점·시각 오류 · " + strFile);
		}

		bool bVisible = false;
		for (int i = iFirst; i < iEnd; ++i)
		{
			for (const auto& Item : Show.frames.at(i))
			{
				if (Item.lane == iLane && Item.visual.key == strFile && Item.visual.color.w > 0.f)
				{
					const auto& V = Item.visual;
					const auto vBase = Track.bBossAnchor ? GateFeet : GateTarget;
					const float fSize = Layer.at("size");
					const float x = vBase.x + Layer.at("x").get<float>() - fSize * .5f;
					const float y = vBase.y + Layer.at("y").get<float>() - fSize * .5f;
					if (V.rect.x != x || V.rect.y != y || V.rect.w != fSize || V.rect.h != fSize ||
						V.color.w != Layer.at("alpha").get<float>())
					{
						throw runtime_error("베누스 시트 위치·크기·불투명도 오류 · " + strFile);
					}

					bVisible = true;
				}
			}
		}

		if (bVisible != (Layer.at("alpha").get<float>() > 0.f))
		{
			throw runtime_error("페이즈별 베누스 시트 불일치 · " + strFile);
		}
	}
}

// 실제 저장은 하지 않는다. 이름과 판정을 바꿔도 같은 ID를 쓰는 다른 관문 및 실험용 초안을 유지한다.
static void Check_VenusEdit(const Studio& s, EffectShowcase& Show)
{
	Studio Trial;
	Trial.game = s.game;
	Trial.raids = s.raids;
	Trial.raidActions = s.raidActions;
	Json Edited = Trial.game.at("venusPatterns").at(Show.index);
	Edited["name"] = "검사 패턴";
	Edited["period"] = 100;
	Edited["at"] = 5;
	Edited["windup"] = 12;
	Edited["logicDuration"] = 24;
	Edited["damage"] = 33;
	Edited["radius"] = 2.5;
	Edited["ready"]["anchor"] = "boss";
	Edited["ready"]["x"] = 21;
	Edited["ready"]["alpha"] = 0;
	Edited["impact"]["alpha"] = .6;
	Edited["impact"]["anchor"] = "boss";
	Edited["impact"]["x"] = 37;
	Edited["impact"]["size"] = 242;
	Show.Edit_VenusBranch(Trial, Edited, true);
	Check_VenusPlayback(Trial, Show);

	if (!Trial.dirtyGame || Trial.dirtyActions || Trial.dirtyRaids || Trial.raidActions != s.raidActions ||
		Trial.game.at("venusPatterns").at(Show.index) != Edited ||
		Show.End() != 36 * Steps ||
		none_of(Show.frames.begin(), Show.frames.end(), [](const auto& layers) { return !layers.empty(); }))
	{
		throw runtime_error("베누스 편집값과 재생 사본 불일치");
	}

	Trial.game.at("venusPatterns").at(Show.index) = s.game.at("venusPatterns").at(Show.index);
	if (Trial.game != s.game)
	{
		throw runtime_error("선택한 베누스 패턴 밖의 게임 설정이 바뀌었습니다.");
	}
}

// 원본 IMG의 이름을 기준으로 편집 세션에서만 조정한다. 같은 효과를 다시 선택해도 원본은 그대로다.
static void Check_ElementPreview(Studio& s, EffectShowcase& Show)
{
	const auto& Entry = Show.entries.at(1);
	const string ID = Playback_ID(s, Show, Entry);
	if (!Match_Take(s, Show, 1, "q") || Match_Take(s, Show, 2, "q") || !Match_Take(s, Show, 1, ID) ||
		!Take_Label(Show, Entry, true).starts_with("[Q]") || !Take_Label(Show, Entry, false).starts_with("Skill | Input Q"))
	{
		throw runtime_error("All Effects 또는 Data Files의 스킬 키·ID 검색 오류");
	}

	Show.Select(s, 1);
	const auto It = find_if(Show.lanes.begin(), Show.lanes.end(), [](const Lane& Track)
	{
		return Track.source.starts_with("effect/rep/");
	});
	if (It == Show.lanes.end())
	{
		throw runtime_error("브레이커 Q 원본 IMG 트랙 누락");
	}

	const string Key = It->strElement;
	const int iLane = int(It - Show.lanes.begin());
	auto& Edits = s.resourceIndex->ElementPreviews;
	const auto Before = Edits;
	DnfTools::EFFECT_STYLE Style;
	Style.x = 37.f;
	Style.scaleY = .5f;
	Show.Select_Element(iLane, false);
	Show.Set_ElementPreview(s, Style);
	Show.Select(s, 1);

	Show.Select_Element(iLane, true);
	const auto& Layers = Show.frames.at(Show.frame);
	const auto Part = find_if(Layers.begin(), Layers.end(), [iLane](const Layer& Item) { return Item.lane == iLane; });
	if (Part == Layers.end() || !Show.lanes.at(iLane).Preview || Show.solo != iLane || !Show.playing)
	{
		throw runtime_error("원본 IMG 다시 열기와 Solo 시작 시각 오류");
	}

	const auto Rect = Part->visual.rect;
	const auto Adjusted = Show.Apply_Preview(*Part);
	Show.fraction = .5;
	Show.Seek(Show.End());
	if (Adjusted.rect.x != Rect.x + 37.f || Adjusted.rect.h != Rect.h * .5f || Part->visual.rect.x != Rect.x ||
		Show.frame != Show.End() - 1 || Show.playing || Show.fraction != 0.)
	{
		throw runtime_error("요소 위치·배율 미리보기 또는 마지막 프레임 탐색 오류");
	}

	const auto& Track = Show.lanes.at(iLane);
	Style.delay = 2.f / Rate;
	Style.lifetime = 3.f / Rate;
	Show.Set_ElementPreview(s, Style);
	const auto [a, b] = Track.Visible_Range();
	const int iFirst = Track.ranges.front().first;
	const int iEnd = Track.ranges.back().second;
	if (a != min(iEnd, iFirst + 2) || b != min(iEnd, iFirst + 5))
	{
		throw runtime_error("요소 표시 지연 또는 수명과 시간축의 구간 불일치");
	}
	Show.Clipboard = Track.Preview;
	Style.visible = false;
	Show.Set_ElementPreview(s, Style);
	Show.Seek(iFirst);
	if (Track.Visible_Range() != pair{iEnd, iEnd} || Show.Apply_Preview(*Part).color.w != 0.f)
	{
		throw runtime_error("선택한 요소 숨김 오류");
	}
	Show.Set_ElementPreview(s, Show.Clipboard);
	if (!Track.Preview->visible || Track.Preview->lifetime != 3.f / Rate)
	{
		throw runtime_error("요소 설정 복사 오류");
	}
	Show.Set_ElementPreview(s, nullopt);
	if (Track.Preview || Edits.contains(Key))
	{
		throw runtime_error("요소 설정 초기화 오류");
	}
	Edits = Before;
	Show.Clipboard.reset();

	if (Show.lanes.size() >= 3)
	{
		const vector<int> Rows{0, 2, 1};
		Show.Mark_Element(0, true, false, Rows);
		Show.Mark_Element(2, false, true, Rows);
		if (Show.marked != set<int>{0, 2})
		{
			throw runtime_error("표시 순서에 따른 요소 범위 선택 오류");
		}
		Show.Mark_Element(0, true, false, Rows);
		if (Show.marked != set<int>{2})
		{
			throw runtime_error("개별 요소 선택 해제 오류");
		}
	}
}

// 1초 동안 그린 화면 수가 달라도 같은 전투 표본을 선택한다. 한 바퀴보다 긴 입력도 검사한다.
static void Check_ShowcaseTiming(Studio& s, EffectShowcase& Show)
{
	const auto Check = [&](int iFrames, double dFraction)
	{
		const int iLength = Show.End() - Show.First();
		if (iLength <= 0 || Show.frame != Show.First() + iFrames % iLength || abs(Show.fraction - dFraction) > .0001)
		{
			throw runtime_error("전투 미리보기 배속·경과 시간 오류 · " + Show.entries.at(Show.index).name);
		}
	};

	Show.repeat = true;
	for (const int iHz : {30, 60, 144})
	{
		Show.Play(-1);
		for (int i = 0; i < iHz; ++i)
		{
			Show.Advance(s, 1.f / iHz);
		}
		Check(60, 0.);
	}

	Show.Play(-1);
	Show.speed = .5f;
	Show.Advance(s, 1.f / Rate);
	Show.playing = false;
	Show.Advance(s, .25f);
	Check(0, .5);
	Show.playing = true;
	Show.speed = 8.f;
	Show.Advance(s, .25f);
	Check(120, .5);
	Show.speed = 1.f;
	Show.repeat = false;
}

// 실제 Play All 버튼과 같은 진입점에서 분류 전체를 재생한다. 서버·레벨 변경 없이
// 60Hz 표본을 하나씩 통과하며 직업·보스 교체 직후에도 양쪽 필드 배치가 유효한지 확인한다.
static void Check_PlayQueue(Studio& s, EffectShowcase& Show)
{
	Show.repeat = false;
	Show.Play_All(s);
	for (int i = 0; i < int(Show.entries.size()); ++i)
	{
		const auto& Entry = Show.entries[i];
		if (Show.index != i || !Show.playing || !Show.all || !s.windows.clientPreview ||
			Show.solo != -1 || Show.frame != Show.First() || Show.bFaceLeft.has_value() ||
			!Show.poses.empty() || int(Show.frames.size()) != Show.End() ||
			int(Show.casts.size()) != (Show.Boss() ? 0 : Show.End()))
		{
			throw runtime_error("Play All 항목 전환 오류 · " + Entry.name);
		}

		const auto Left = Show.Player_Placement({160, 435}, 1.f);
		const auto Right = Show.Player_Placement({1120, 435}, 1.f);
		if (Left.bFaceLeft == Right.bFaceLeft || Left.bFaceLeft == Show.Encounter())
		{
			throw runtime_error("플레이어 양옆의 배우 방향 오류 · " + Entry.name);
		}
		bool bLeft{}, bRight{};
		for (int j = Show.First(), end = Show.End(); j < end; ++j)
		{
			if (Show.index != i || Show.frame != j || !Show.playing || !Show.all)
			{
				throw runtime_error("Play All 도중 표본 누락 · " + Entry.name);
			}
			if (!bLeft || !bRight)
			{
				for (const auto& Part : Show.frames[j])
				{
					const auto& V = Part.visual;
					// 해신낙연은 화면 전체를 쓰는 시연 시트다. 어둡게 하는 단색 배경만 있어도
					// 검사를 통과하지 않도록 실제 텍스처가 있는 컷인만 인정한다.
					const bool bCutin = Show.group == EFFECT_GROUP::KNIGHT && Entry.slot == 11 && !V.key.empty();
					if (Part.bWorld || (V.canvas && !bCutin) || V.color.w <= 0.f || V.rect.w <= 0.f || V.rect.h <= 0.f)
					{
						continue;
					}
					const auto OnScreen = [](const Visual& Item)
					{
						const auto& R = Item.rect;
						return R.x < 1280.f && R.y < 720.f && R.x + R.w > 0.f && R.y + R.h > 0.f;
					};
					bLeft |= OnScreen(Left.Place(V));
					bRight |= OnScreen(Right.Place(V));
				}
			}
			Show.Advance(s, 1.f / Rate);
		}
		if (!bLeft || !bRight)
		{
			throw runtime_error("플레이어 근처에 보이는 표본 없음 · " + Entry.name);
		}
	}
	if (Show.playing || Show.all || !Show.bFinished || Show.frame != Show.End() - 1)
	{
		throw runtime_error("Play All 종료 프레임 오류");
	}
	Show.Seek(Show.First());
	if (Show.bFinished || !Show.bSeekRequested || Show.playing)
	{
		throw runtime_error("종료 후 수동 탐색 오류");
	}
	Show.Play(-1);
	Show.Advance(s, float(Show.End() - Show.First() + 1) / Rate);
	if (Show.playing || !Show.bFinished)
	{
		throw runtime_error("단일 동작 종료 후 배우 또는 효과가 남음");
	}
}

static void Check_BossFilter(Studio& s, EffectShowcase& Show)
{
	// 첫 보스가 아닌 대상을 고른다. 필터가 사라지면 한 프레임 만에 다른 보스가 나오는 오류를 잡는다.
	const string Actor = Show.entries.back().actor;
	vector<int> Expected;
	for (int i = 0; i < int(Show.entries.size()); ++i)
	{
		if (Show.entries[i].actor == Actor)
		{
			Expected.push_back(i);
		}
	}

	Show.filterActor = Actor;
	Show.Play_All(s);
	for (const int i : Expected)
	{
		if (Show.index != i || !Show.all || !Show.playing || Show.frame != Show.First())
		{
			throw runtime_error("Play All 보스 선택 범위 오류 · " + Actor);
		}
		Show.Advance(s, (Show.End() - Show.First() + .01f) / Rate);
	}
	if (Show.playing || Show.all || Show.frame != Show.End() - 1)
	{
		throw runtime_error("보스별 재생이 마지막 프레임에서 멈추지 않았습니다.");
	}

	Show.repeat = true;
	Show.Play(-1);
	Show.all = true;
	Show.Advance(s, (Show.End() - Show.First() + 1.5f) / Rate);
	if (Show.index != Expected.front() || !Show.all || !Show.playing || Show.frame != Show.First() + 1 ||
		abs(Show.fraction - .5f) > .001f)
	{
		throw runtime_error("선택한 보스의 첫 동작으로 돌아오지 않았습니다.");
	}
}

// 실제 Open Editor에 열린 R의 원본 두 요소를 묶고 복제한 뒤 다시 읽는다.
// 선택과 겹치는 복제본을 포함한 결과를 검사한다. 파일과 원본 프레임은 바꾸지 않는다.
void Check_EffectGroups(Studio& s)
{
	auto& show = *s.resourceIndex->showcase;
	if (show.lanes.size() < 3)
	{
		throw runtime_error("그룹 재생 검사에 필요한 요소가 없습니다.");
	}
	show.sequence.boxes.clear();
	show.marked = {0, 1, 2};
	show.Create_Box(s, false);
	auto& boxes = show.sequence.boxes;
	const int first = boxes.front().first;
	const int size = boxes.front().duration;
	if (show.Composed(first).size() != show.frames.at(first).size())
	{
		throw runtime_error("그룹 생성 후 원본과 중복 재생했습니다.");
	}
	show.Create_Box(s, true);
	boxes[1].start = boxes[0].End() + 3;
	boxes[1].duration = size * 2;
	show.Store_Groups(s);
	show.Load_Groups(s);
	if (boxes.size() != 2 || !boxes[1].Ready() || boxes[1].duration != size * 2 || boxes[0].id == boxes[1].id)
	{
		throw runtime_error("이펙트 그룹의 문서 복원 오류");
	}
	const int cursor = show.frame;
	auto& timeline = show.sequence;
	const int second = boxes[1].start;
	const int high = 36000 - boxes[1].End();
	const vector<int> testRows{0, 1};
	const auto area = [&](ImVec2 a, ImVec2 b)
	{
		return Select_Area(timeline, testRows, a, b, 2.f, 20.f, 18.f);
	};
	const auto both = area({float(boxes[1].End() * 2), 79.f}, {0.f, 38.f});
	timeline.oldSelection = area({0.f, 41.f}, {float(boxes[0].End() * 2), 59.f});
	timeline.additive = true;
	const auto added = area({second * 2.f, 64.f}, {second * 2.f + 3.f, 74.f});
	if (both != set<int>{0, 1} || timeline.oldSelection != set<int>{0} || both != added)
	{
		throw runtime_error("이펙트 영역 역방향 선택 또는 Shift 추가 오류");
	}
	show.Select_Boxes(added, 1);
	timeline.oldStarts = {{0, first}, {1, second}};
	Move_Selection(timeline, -36000);
	if (show.frame != cursor || boxes[0].start != 0 || boxes[1].start != second - first)
	{
		throw runtime_error("이펙트 선택 또는 왼쪽 경계 이동 오류");
	}
	Move_Selection(timeline, 36000);
	if (boxes[0].start != first + high || boxes[1].End() != 36000)
	{
		throw runtime_error("이펙트 오른쪽 경계 이동 오류");
	}
	Move_Selection(timeline, 0);
	timeline.oldStarts.clear();
	timeline.oldSelection.clear();
	timeline.additive = false;
	show.Select_Box(1);
	show.Play(-1);
	show.sequence.solo = 1;
	show.Seek(show.First());
	const auto count = count_if(show.frames.at(first).begin(), show.frames.at(first).end(),
		[&](const auto& item){ return show.marked.contains(item.lane); });
	const auto& start = show.Composed(show.frame);
	if (count == 0 || int(start.size()) != count || start.front().sourceFrame != first ||
		!show.Composed(show.End()).empty() || show.Composed(show.First() + 1).front().sourceFrame != first)
	{
		throw runtime_error("이펙트 그룹 시작·배속·종료 경계 오류");
	}
	show.Select_Box(0);
	show.Seek(first);
	show.Scale.bFitRequested = true;
}

void Check_Showcase(Studio& s)
{
	Check_Draft(s);
	Check_FieldPreview();
	for (const auto& row : s.game.at("venusPatterns"))
	{
		const auto entry = Read_VenusBranch(row, Json::array());
		const auto contacts = [&](int after, Engine::float2_t target = GateTarget)
		{
			vector<Engine::SPRITE_RECT> boxes;
			Venus_Contacts(entry, entry.windup + after, target, [&](auto rect, bool) { boxes.push_back(rect); });
			return boxes;
		};
		if (!contacts(-1).empty() || !contacts(entry.logicTicks).empty())
		{
			throw runtime_error("베누스 판정 구간 밖 테두리 " + entry.action);
		}
		if (entry.formation == "spotlight")
		{
			const auto& safe = Shared::VenusSpotlight[1];
			const Engine::float2_t center{65.f + 50.f * safe.x, 265.f + 30.f * safe.y};
			const auto test = contacts(0);
			if (test.size() != 1 || test.front().x != center.x - 100.f || test.front().y != center.y - 60.f ||
				!contacts(entry.logicTicks - 14, center).empty() || contacts(entry.logicTicks - 14).size() != 1)
			{
				throw runtime_error("스포트라이트 안전·구속 판정 오류");
			}
		}
		if (entry.formation == "constellation" &&
			(contacts(0).size() != 1 || !contacts(4).empty() ||
			 contacts(Shared::VENUS_STAR_LINE_HIT - entry.windup).size() != size(Shared::VENUS_STAR_LINE_Y) ||
			 !contacts(Shared::VENUS_STAR_LINE_END + 1 - entry.windup).empty()))
		{
			throw runtime_error("별자리 낙하·이동 열 판정 시간 오류");
		}
	}
	// 항구의 세 분신과 연쇄 낙하, 미궁 촉수의 적중 전후를 60 Hz 표본으로 확인한다.
	for (const auto& entries : {Read_Harbor(s), Read_Paradox()})
	{
		for (const auto& entry : entries)
		{
			for (int i = 0; i < entry.ticks * Steps; ++i)
			{
				int count = 0;
				Encounter_Contacts(entry, i, [&](ImVec2, ImVec2, ImVec2, ImVec2) { ++count; });
				const int hits = int(count_if(entry.cues.begin(), entry.cues.end(), [&](const auto& cue)
				{
					return cue.patternId != "paradox.nantia.change" && uint64_t(i / Steps) == cue.hitTick;
				}));
				if (count < hits || (!hits && count))
				{
					throw runtime_error("적중 시각과 판정 표시 불일치 " + entry.pattern);
				}
			}
		}
	}
	Visual Marker{};
	Marker.rect = {SkillFeet.x - 10.f, SkillFeet.y - 25.f, 20.f, 25.f};
	Marker.rotation = .25f;

	const FIELD_PLACEMENT Left{SkillTarget, {300, 400}, 1.5f, true};
	const auto Flipped = Left.Place(Marker);

	if (Flipped.rect.x != 510.f || Flipped.rect.y != 362.5f || Flipped.uv.z != -1.f ||
		Flipped.rotation != -.25f || Flipped.rect.w != 30.f)
	{
		throw runtime_error("플레이어 주변 반전·확대 정렬 오류");
	}

	Marker.canvas = true;

	if (Left.Place(Marker).rect.x != Marker.rect.x || Left.Place(Marker).uv.z != 1.f)
	{
		throw runtime_error("고정 컷인에 필드 변환이 적용됐습니다.");
	}

	if (Skill_Ticks(1, 3, "weaponmaster.w") != 92 || Skill_Ticks(2, 7, "ghostblade.s") != 42 ||
		Skill_Ticks(1, 2, "weaponmaster.ctrl") != 120 || Skill_Ticks(2, 2, "ghostblade.ctrl") != 74 ||
		Skill_Ticks(1, 2, "custom") != 30 || Skill_Ticks(2, 7, "custom") != 8 ||
		Client::CEffect::Default_CastID("weaponmaster/handling") != "weaponmaster.alt")
	{
		throw runtime_error("수련장 시연과 교체된 효과의 재생 구간 오류");
	}

	const auto strAsset = s.selectedAsset;
	const auto strOwner = s.ownerFilter;
	const auto Layout = s.windows;

	for (const auto group : {EFFECT_GROUP::KNIGHT, EFFECT_GROUP::VENUS, EFFECT_GROUP::WEAPON_MASTER,
							 EFFECT_GROUP::GHOST_BLADE, EFFECT_GROUP::ACTION, EFFECT_GROUP::PARADOX, EFFECT_GROUP::HARBOR})
	{
		Select_Showcase(s, group);

		const auto& p = s.resourceIndex->showcase;

		if (!p || p->group != group)
			throw runtime_error("전투 효과 준비 실패");

		if (group == EFFECT_GROUP::KNIGHT && (p->entries.size() != 18 ||
			p->entries[1].name.find(Shared::g_BreakerPractice[0].pName) == string::npos ||
			p->entries[16].node != "focus" || p->entries[17].node != "surge"))
		{
			throw runtime_error("브레이커 기술명·분기 목록 불일치");
		}

		for (int i = 0; i < int(p->entries.size()); ++i)
		{
			if (i > 0)
			{
				p->Select(s, i);
			}
			if (i != p->index || p->lanes.empty())
			{
				throw runtime_error("Play All 순서 오류");
			}

			const auto& Entry = p->entries[i];

			if (Entry.ticks <= 0 || Entry.ticks * Steps != p->End() - p->First())
			{
				throw runtime_error("표시한 시간과 전체 재생 구간 불일치 · " + Entry.name);
			}

			if (!p->Boss() && Entry.slot >= 0 &&
				(!p->casts.front() || !p->casts.back() || p->casts.front()->total != Entry.ticks ||
				 p->casts.back()->left != 1 || p->casts.back()->effectId != Entry.effect))
			{
				throw runtime_error("시연 첫 시전과 마지막 틱 불일치 · " + Entry.name);
			}

			if (group == EFFECT_GROUP::WEAPON_MASTER && Entry.slot == -2)
			{
				const int iAttack = Skill_Ticks(1, 11, "weaponmaster.alt") * Steps;

				if (!p->casts.at(iAttack - 1) || !p->casts.at(iAttack) ||
					p->casts.at(iAttack - 1)->skill != 11 || p->casts.at(iAttack)->skill != 7 ||
					none_of(p->lanes.begin(), p->lanes.end(), [](const Lane& Track)
					{
						return Track.source == "effect/weaponmaster/handling";
					}))
				{
					throw runtime_error("이기어검술과 기본 공격의 검 발사 연계 누락");
				}
			}

			if (group == EFFECT_GROUP::VENUS)
			{
				Check_VenusPlayback(s, *p);
			}
			else if (group == EFFECT_GROUP::PARADOX)
			{
				Check_ParadoxPlayback(s, *p);
			}
			else if (group == EFFECT_GROUP::HARBOR)
			{
				const auto key = Entry.pattern.substr(Entry.pattern.rfind('.') + 1);
				const auto path = "Harbor/" + Entry.actor + "/";
				if (p->entries.size() != size(Shared::HarborPatterns) || !s.resourceIndex->positions.contains(p->Background()))
				{
					throw runtime_error("항구의 배경 또는 패턴 목록 누락");
				}
				for (const auto& sheet : {path + key + ".png", path + "fx-" + key + "-ready.png", path + "fx-" + key + ".png"})
				{
					if (!s.resourceIndex->clips.contains(sheet) ||
						none_of(p->lanes.begin(), p->lanes.end(), [&](const auto& lane) { return lane.source == sheet; }))
					{
						throw runtime_error("항구 동작 또는 이펙트 누락 " + sheet);
					}
				}
			}

			if (const auto& Sample = p->entries[i].sample)
			{
				// 초안의 타격 직전·직후 한 장씩 확인한다. 판정 원은 타격 시트가 끝나기 전에 사라질 수 있다.
				const auto HasLayer = [&](int iFrame, int iLane)
				{
					if (iFrame < 0 || iFrame >= int(p->frames.size()))
					{
						return false;
					}

					const auto& Output = p->frames[iFrame];

					return any_of(Output.begin(), Output.end(), [&](const Layer& Item) { return Item.lane == iLane; });
				};
				const int iHit = Sample->impact.start * Steps;

				if (!HasLayer(iHit - 1, 0) || HasLayer(iHit, 0) || HasLayer(iHit - 1, 1) || !HasLayer(iHit, 1) ||
					HasLayer(iHit - 1, 2) || !HasLayer(iHit, 2) || HasLayer(Sample->hitEnd * Steps, 2))
				{
					throw runtime_error("전조·타격·판정 구간 오류 · " + p->entries[i].pattern);
				}
			}

			if (group == EFFECT_GROUP::KNIGHT)
			{
				// 연계의 E 구간에는 통 파편이 있어야 하며, 그 다음 단독 E에 남아서는 안 된다.
				const auto slot = p->entries[i].slot;

				if (slot == -1 || slot == 4)
				{
					const int begin = slot == -1 ? 12 * Steps : 0;
					bool debris = false;

					for (int j = begin; j < p->End(); ++j)
						for (const auto& layer : p->frames[j])
							debris |= layer.visual.pass == Pass::COLOR;

					if (debris != (slot == -1))
						throw runtime_error("W → E 연계 이력 분리 오류");
				}
			}

			if (!p->Boss())
			{
				for (const auto& Output : p->frames)
				{
					for (const auto& Item : Output)
					{
						const auto& V = Item.visual;

						if (!V.key.starts_with("effect/"))
						{
							continue;
						}

						const auto ID = V.key.substr(7);

						if (!s.resourceIndex->positions.contains(ID) || !s.resourceIndex->clips.contains(ID))
						{
							throw runtime_error("실전 시트 미등록 " + V.key);
						}

						if (V.key.starts_with("effect/rep/") &&
							(!Find_ReplayCell(s, V) || (V.pass != Pass::REPLAY_ALPHA && V.pass != Pass::REPLAY_LIGHT)))
						{
							throw runtime_error("시연 IMG 원본 또는 패스 누락 " + V.key);
						}
					}
				}
			}

			if (p->lanes.size() >= 3)
			{
				p->marked = {0, 2};
				p->PlayGroup();

				const auto& First = p->lanes[0].ranges;
				const auto& Last = p->lanes[2].ranges;

				if (!p->Includes(0) || p->Includes(1) || !p->Includes(2) ||
					p->First() != min(First.front().first, Last.front().first) ||
					p->End() != max(First.back().second, Last.back().second))
				{
					throw runtime_error("그룹의 트랙·시각 불일치");
				}
			}

			for (int k = 0; k < int(p->lanes.size()); ++k)
			{
				p->Play(k);
				bool visible = false;

				for (int j = p->First(); j < p->End(); ++j)
					for (const auto& layer : p->frames.at(j))
						if (layer.lane == k && layer.visual.color.w > 0)
							visible = true;

				vector<Visual> preview;
				if (group == EFFECT_GROUP::VENUS &&
					Venus::Draw_Preview(s.game.at("venusPatterns").at(i), 0.f, GateTarget, GateFeet, *p->assets, preview))
				{
					// 고유 기믹은 공통 경고 원과 타격 시트를 생략할 수 있다. 해당 행의 유효 시간은 그대로 유지한다.
					continue;
				}

				const bool bTransparent = group == EFFECT_GROUP::VENUS && (k == 1 || k == 2) &&
					s.game.at("venusPatterns").at(i).at(k == 1 ? "ready" : "impact").at("alpha") == 0;
				if (visible == bTransparent)
					throw runtime_error("Solo 출력 누락 · " + p->lanes[k].name);
			}

		}

		if (group == EFFECT_GROUP::KNIGHT)
		{
			Check_ElementPreview(s, *p);
		}
		Check_ShowcaseTiming(s, *p);
		Check_PlayQueue(s, *p);

		if (group == EFFECT_GROUP::VENUS)
		{
			Check_VenusEdit(s, *p);
		}
		else if (p->Encounter())
		{
			Check_BossFilter(s, *p);
		}
	}

	const auto PreviousCommands = s.commands;

	if (!Play_FieldBoss(s, 3, "venus.3.4.sink") || s.resourceIndex->showcase->group != EFFECT_GROUP::VENUS ||
		s.resourceIndex->showcase->entries.at(s.resourceIndex->showcase->index).phase != 4)
	{
		throw runtime_error("필드 소환 패턴의 관문·페이즈 선택 오류");
	}

	for (const auto& Example : Examples)
	{
		if (!Play_FieldBoss(s, Example.gate, Example.id) || !s.windows.clientPreview ||
			s.commands.request != PreviousCommands.request || s.commands.destination != PreviousCommands.destination)
		{
			throw runtime_error(string("필드 소환이 방 전환을 요청했거나 패턴을 찾지 못했습니다. ") + Example.id);
		}
	}

	s.windows = Layout;
	s.commands = PreviousCommands;
	Select_Showcase(s, EFFECT_GROUP::SOURCE);
	s.selectedAsset = strAsset;
	s.ownerFilter = strOwner;
}

NS_END

