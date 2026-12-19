#include "Cook.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Cook
{
using namespace std;

using ACTION_INDEX = unordered_map<string, const Json*>;
using ACTION_KEYS = unordered_set<string>;

static void Check_Action(bool bValid, const string& strReason)
{
	if (!bValid)
	{
		Require(false, "액션 문서 검증 실패 · " + strReason);
	}
}

// 선택 필드를 읽는 동안 원본에 새 키를 추가하지 않는다. 생략 여부를 구별할 때는 contains를 먼저 검사한다.
static const Json& Action_Field(const Json& Row, const string& strKey)
{
	static const Json Missing;
	const auto iter = Row.find(strKey);
	return iter == Row.end() ? Missing : *iter;
}

static const string& Action_Text(const Json& Value)
{
	static const string Empty;
	return Value.is_string() ? Value.get_ref<const string&>() : Empty;
}

static const string& Text_Field(const Json& Row, const string& strKey)
{
	return Action_Text(Action_Field(Row, strKey));
}

static string Action_Value(const Json& Value)
{
	if (Value.is_string())
	{
		return Action_Text(Value);
	}
	if (Value.is_number_float())
	{
		return format("{}", Value.get<double>());
	}
	return Value.dump();
}

static bool Action_Range(const Json& Value, double dMin, double dMax)
{
	if (!Value.is_number())
	{
		return false;
	}
	const double dValue = Value.get<double>();
	return isfinite(dValue) && dMin <= dValue && dValue <= dMax;
}

static bool Action_Integer(const Json& Value, int iMin, int iMax)
{
	return Action_Range(Value, iMin, iMax) && trunc(Value.get<double>()) == Value.get<double>();
}

static bool Is_ActionID(const string& strID)
{
	static constexpr string_view Letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
	return !strID.empty() && strID.size() <= 96 && Letters.find(strID.front()) != string_view::npos &&
		strID.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == string::npos;
}

// 저작 문서에서 문자열 길이는 UTF-16 단위다. 보조 평면의 문자는 두 칸이며 한글은 한 칸이다.
static bool Action_Label(const string& strName, size_t iLimit, bool bAllowNull = false)
{
	size_t iUnits = 0;
	bool bVisible = false;
	for (size_t i = 0; i < strName.size();)
	{
		const auto ch = static_cast<unsigned char>(strName[i++]);
		const size_t iTail = ch < 0x80 ? 0 : ch < 0xe0 ? 1 : ch < 0xf0 ? 2 : 3;
		if (iTail > strName.size() - i || (!bAllowNull && ch == 0))
		{
			return false;
		}

		unsigned int code = iTail == 0 ? ch : ch & (0x7fU >> (iTail + 1));
		for (size_t j = 0; j < iTail; ++j)
		{
			code = (code << 6) | (static_cast<unsigned char>(strName[i++]) & 0x3fU);
		}
		iUnits += code > 0xffff ? 2 : 1;
		if (iUnits > iLimit)
		{
			return false;
		}

		const bool bBlank = (code >= 9 && code <= 13) || code == 0x20 || code == 0xa0 || code == 0x1680 ||
			(code >= 0x2000 && code <= 0x200a) || code == 0x2028 || code == 0x2029 || code == 0x202f ||
			code == 0x205f || code == 0x3000 || code == 0xfeff;
		bVisible |= !bBlank;
	}
	return bVisible;
}

static bool Is_ActionKind(const string& strKind)
{
	return strKind == "actor" || strKind == "effect" || strKind == "stage" || strKind == "collider" ||
		strKind == "sound" || strKind == "scene" || strKind == "cinematic";
}

// start는 포함하고 end는 제외한다. 문서에서 정수 여부를 먼저 확인한 뒤 틱으로 변환한다.
static bool Is_ActionSpan(const Json& Cue, int iDuration)
{
	const auto& Start = Action_Field(Cue, "start");
	return Action_Integer(Start, 0, iDuration - 1) &&
		Action_Integer(Action_Field(Cue, "end"), Start.get<int>() + 1, iDuration);
}

static void Check_StyleField(const string& strPath, const string& strKey, const Json& Value)
{
	struct STYLE_RANGE
	{
		const char* pName;
		double dMin;
		double dMax;
	};
	static constexpr STYLE_RANGE Ranges[] = {
		{"x", -4096, 4096}, {"y", -4096, 4096}, {"rotation", -360, 360}, {"scaleX", .01, 8}, {"scaleY", .01, 8},
		{"velocityX", -4096, 4096}, {"velocityY", -4096, 4096}, {"delay", 0, 60}, {"lifetime", 0, 60}, {"dissolve", 0, 1}
	};

	for (const auto& Range : Ranges)
	{
		if (strKey == Range.pName)
		{
			// 편집기가 저장한 0.01f는 double의 0.01보다 조금 작다.
			Check_Action(Action_Range(Value, static_cast<float>(Range.dMin), Range.dMax),
				format("{} 값은 {} 이상 {} 이하의 숫자여야 합니다.", strPath, Range.dMin, Range.dMax));
			return;
		}
	}

	if (strKey == "visible")
	{
		Check_Action(Value.is_boolean(), strPath + " 값은 true 또는 false여야 합니다.");
	}
	else if (strKey == "pass")
	{
		Check_Action(Value == "inherit" || Value == "alpha" || Value == "additive", strPath + " 합성 방식");
	}
	else if (strKey == "color")
	{
		Check_Action(Value.is_array() && Value.size() == 4, strPath + " RGBA 성분 네 개가 필요합니다.");
		for (size_t i = 0; i < Value.size(); ++i)
		{
			Check_Action(Action_Range(Value.at(i), 0, 1),
				format("{}[{}] 값은 0 이상 1 이하의 숫자여야 합니다.", strPath, i));
		}
	}
	else
	{
		Require(false, "이펙트 설정에 지원하지 않는 항목이 있습니다 · " + strPath);
	}
}

static void Check_EffectStyles(const Json& Game, const ACTION_INDEX& Effects)
{
	if (!Game.contains("effectStyles"))
	{
		return;
	}

	const auto& Styles = Game.at("effectStyles");
	Check_Action(Styles.is_object(), "effectStyles 객체");
	for (const auto& [strID, Row] : Styles.items())
	{
		const string strPath = "effectStyles." + strID;
		Check_Action(Effects.contains(strID), strPath + " 카탈로그에 없는 클립");
		Check_Action(Row.is_object(), strPath + " 설정 객체");
		for (const auto& [strKey, Value] : Row.items())
		{
			Check_StyleField(strPath + "." + strKey, strKey, Value);
		}
	}
}

static void Check_EffectSequences(const Json& Book)
{
	if (!Book.contains("effectSequences"))
	{
		return;
	}

	const auto& Sequences = Book.at("effectSequences");
	Check_Action(Sequences.is_object(), "effectSequences 객체");
	for (const auto& [strKey, Groups] : Sequences.items())
	{
		Check_Action(Action_Label(strKey, 512), "effectSequences 이펙트 키");
		const string strPath = "effectSequences." + strKey;
		Check_Action(Groups.is_array() && Groups.size() <= 64, strPath + " 그룹 목록은 최대 64개입니다.");

		ACTION_KEYS IDs;
		for (size_t i = 0; i < Groups.size(); ++i)
		{
			const auto& Group = Groups.at(i);
			const string strAt = format("{}[{}]", strPath, i);
			const auto& strID = Text_Field(Group, "id");
			Check_Action(Is_ActionID(strID) && IDs.insert(strID).second, strAt + " 그룹 ID 중복 또는 형식");
			Check_Action(Action_Label(Text_Field(Group, "name"), 128), strAt + " 그룹 이름");

			const auto& Start = Action_Field(Group, "start");
			Check_Action(Action_Integer(Start, 0, 35999) &&
				Action_Integer(Action_Field(Group, "duration"), 1, 36000 - Start.get<int>()),
				strAt + " 시작 프레임과 길이가 60Hz 기준 36000프레임을 벗어납니다.");

			const auto& Members = Action_Field(Group, "members");
			ACTION_KEYS Keys;
			const string strError = strAt + " 그룹 요소 키는 중복 없이 1~512개입니다.";
			Check_Action(Members.is_array() && !Members.empty() && Members.size() <= 512, strError);
			for (const auto& Member : Members)
			{
				const auto& strMember = Action_Text(Member);
				Check_Action(Action_Label(strMember, 1024) && Keys.insert(strMember).second, strError);
			}
		}
	}
}

// 미카엘라의 판정 네 박스는 저장할 때 편집할 수 있고 게시할 때만 게임 문서의 값과 맞아야 한다.
static constexpr pair<string_view, string_view> BossRoles[] = {
	{"warning", "effect"}, {"impact", "effect"}, {"hit", "stage"}, {"hitbox", "collider"}
};

static void Check_BossBinding(const Json& Action, const Json& Pattern, const ACTION_INDEX& Bindings)
{
	const auto& strID = Text_Field(Action, "id");
	const string strLabel = strID + " 보스 판정 · ";
	const string strSequence = "michaela." + Text_Field(Pattern, "id");
	Check_Action(strID == strSequence, strLabel + "액션 ID를 서버 sequenceId " + strSequence + "에 맞추세요.");
	for (const auto& Role : BossRoles)
	{
		const string strKey(Role.first);
		Check_Action(Bindings.contains(strKey), strLabel + strKey + " 박스가 없습니다.");
	}

	const auto& Warning = *Bindings.at("warning");
	const auto& Impact = *Bindings.at("impact");
	const auto& Logic = *Bindings.at("hit");
	const auto& Collider = *Bindings.at("hitbox");
	const int iHitTick = Pattern.at("at").get<int>() + Pattern.at("windup").get<int>();
	const auto Compare = [&](const string& strField, const Json& Actual, const Json& Expected)
	{
		if (Actual != Expected)
		{
			Require(false, strLabel + strField + "의 편집값 " + Action_Value(Actual) + "과 패턴값 " +
				Action_Value(Expected) + "이 다릅니다. Boss Tool에서 Apply 후 다시 Cook하세요.");
		}
	};

	Compare("warning.start", Warning.at("start"), Pattern.at("at"));
	Compare("warning.end", Warning.at("end"), iHitTick);
	Compare("impact.start", Impact.at("start"), iHitTick);
	Compare("hit.start", Logic.at("start"), iHitTick);
	Compare("hit.duration (logicDuration)", Logic.at("end").get<int>() - Logic.at("start").get<int>(),
		Pattern.at("logicDuration"));
	Compare("hitbox.start", Collider.at("start"), iHitTick);
	Compare("hitbox.radius", Collider.at("radius"), Pattern.at("radius"));
	Compare("hitbox.damage", Collider.at("damage"), Pattern.at("damage"));
	Compare("hitbox.target", Collider.at("target"), Pattern.at("target"));
	Compare("warning.asset", Warning.at("asset"), Pattern.at("telegraphEffect"));
	Compare("impact.asset", Impact.at("asset"), Pattern.at("impactEffect"));
}

static void Check_LogicTracks(const Json& Action, const ACTION_INDEX& Definitions, bool bRaid)
{
	const auto& Tracks = Action_Field(Action, "tracks");
	const auto& strID = Text_Field(Action, "id");
	Check_Action(Tracks.is_array(), "Logic 배치 목록");
	if (bRaid)
	{
		const bool bPlayer = any_of(Tracks.begin(), Tracks.end(), [](const Json& Cue)
		{
			return Cue.contains("colliderId") || Cue.contains("percent") || Cue.contains("quad");
		});
		Check_Action(!Action.contains("skillEffectId") && !bPlayer, strID + " 레이드에 캐릭터 타격 연결 불가");
	}

	for (const auto& Cue : Tracks)
	{
		if (!Cue.contains("logicId"))
		{
			continue;
		}

		const auto iter = Definitions.find(Text_Field(Cue, "logicId"));
		Check_Action(Text_Field(Cue, "kind") == "stage" && iter != Definitions.end(), strID + " Logic 연결");
		if (Text_Field(Cue, "role") == "hit" || Cue.contains("colliderId"))
		{
			const auto& strType = Text_Field(*iter->second, "type");
			const auto& Start = Action_Field(Cue, "start");
			const auto& End = Action_Field(Cue, "end");
			Check_Action(strType != "RESULT" && (strType != "TRIGGER" ||
				(Start.is_number() && End.is_number() && End.get<double>() == Start.get<double>() + 1)),
				strID + " Logic 판정 구간");
		}
	}
}

static string Venus_ActionKey(const Json& Row)
{
	return "venus." + Action_Value(Action_Field(Row, "gate")) + "." +
		Action_Value(Action_Field(Row, "phase")) + "." + Action_Value(Action_Field(Row, "id"));
}

void Validate_Logic(const Json& Book, const Json& Game, const Json* pDrafts)
{
	static const Json NoRows = Json::array();
	const auto& Rows = Book.contains("logicCatalog") ? Book.at("logicCatalog") : NoRows;
	Check_Action(Rows.is_array() && Rows.size() <= 256, "logicCatalog 목록");
	ACTION_INDEX Definitions;
	for (const auto& Row : Rows)
	{
		const auto& strID = Text_Field(Row, "id");
		const auto& strType = Text_Field(Row, "type");
		const auto& strTarget = Text_Field(Row, "target");
		Check_Action(strID.starts_with("logic-") && strID.size() >= 7 && strID.size() <= 15 &&
			strID[6] != '0' && strID.find_first_not_of("0123456789", 6) == string::npos && !Definitions.contains(strID),
			"Logic ID 중복 또는 형식");
		Check_Action(Action_Label(Text_Field(Row, "name"), 32) &&
			(strType == "DURATION" || strType == "TRIGGER" || strType == "RESULT"), strID + " Logic 이름·종류");
		Check_Action(Action_Range(Action_Field(Row, "radius"), .1, 32) &&
			Action_Integer(Action_Field(Row, "damage"), 1, 1000000) && (strTarget == "first" || strTarget == "all"),
			strID + " Logic 판정값");
		Check_Action((!Row.contains("defaultTicks") || Action_Integer(Row.at("defaultTicks"), 1, 1200)) &&
			(!Row.contains("sourcePatternId") || Is_ActionID(Text_Field(Row, "sourcePatternId"))),
			strID + " Logic 원본 패턴");
		Definitions.emplace(strID, &Row);
	}

	// 뒤에 정의된 RESULT도 참조할 수 있으므로 ID를 모두 모은 뒤 연결을 검사한다.
	for (const auto& Row : Rows)
	{
		const auto& ResultID = Action_Field(Row, "resultId");
		const auto iter = Definitions.find(Action_Text(ResultID));
		Check_Action(ResultID == "" || (Row.at("type") != "RESULT" && iter != Definitions.end() &&
			iter->second->at("type") == "RESULT"), Text_Field(Row, "id") + " Logic 결과 연결");
	}

	for (const auto& Action : Book.at("actions"))
	{
		Check_LogicTracks(Action, Definitions, false);
	}
	if (pDrafts)
	{
		Check_Action(Action_Field(*pDrafts, "version") == 1 && Action_Field(*pDrafts, "actions").is_array(),
			"레이드 초안 형식");
		for (const auto& Action : pDrafts->at("actions"))
		{
			Check_LogicTracks(Action, Definitions, true);
		}
	}

	if (!Book.contains("venusActions"))
	{
		return;
	}

	const auto& Venus = Book.at("venusActions");
	Check_Action(Venus.is_object(), "베누스 동작 목록");
	ACTION_KEYS Keys;
	for (const auto& Row : Game.at("venusPatterns"))
	{
		Keys.insert(Venus_ActionKey(Row));
	}
	for (const auto& [strID, Action] : Venus.items())
	{
		const auto& Row = Action_Field(Action, "venus");
		Check_Action(Row.is_object() && Keys.contains(strID) && strID == Text_Field(Action, "id") &&
			strID == Text_Field(Action, "patternId") && strID == Venus_ActionKey(Row) &&
			Action_Integer(Action_Field(Action, "duration"), 1, 1200), "베누스 동작 ID·길이");
		Check_LogicTracks(Action, Definitions, true);

		const auto& Tracks = Action.at("tracks");
		const int iDuration = Action.at("duration").get<int>();
		Check_Action(Tracks.size() <= 256 && all_of(Tracks.begin(), Tracks.end(), [iDuration](const Json& Cue)
		{
			return Is_ActionKind(Text_Field(Cue, "kind")) && Is_ActionSpan(Cue, iDuration);
		}), strID + " 베누스 배치 구간");
	}
}

static ACTION_KEYS Skill_Keys(const Json& Game, int iJob)
{
	const auto& Job = Game.at("classes").at(iJob);
	const auto& Skills = Job.at("skills");
	ACTION_KEYS Keys;
	for (size_t i = 0; i < Skills.size(); ++i)
	{
		// 브레이커 Q는 서버가 스킬 트리에서 선택하는 분기별 효과 ID를 쓴다.
		if (iJob != 0 || i != 1)
		{
			Keys.insert(Text_Field(Skills.at(i), "effectId"));
		}
	}

	if (iJob == 0)
	{
		for (const auto& Skill : Game.at("extraSkills"))
		{
			Keys.insert(Text_Field(Skill, "id"));
		}
		for (const auto& Skill : Action_Field(Job, "additionalSkills"))
		{
			Keys.insert(Text_Field(Skill, "effectId"));
		}
		for (const auto* pBranch : {"base", "focus", "surge"})
		{
			Keys.insert(Text_Field(Game.at("tree").at(pBranch).at("skill"), "effectId"));
		}
		Keys.insert(Text_Field(Game.at("neoAwakening"), "effectId"));
	}
	return Keys;
}

static Json Resolve_Quad(const Json& Area, const ACTION_INDEX& Cues, const string& strAt)
{
	const auto ValidSize = [](const Json& Value)
	{
		return Action_Range(Value, 0, 64) && Value.get<double>() > 0;
	};
	Check_Action(Action_Field(Area, "anchor").is_string() && Action_Range(Action_Field(Area, "dx"), -64, 64) &&
		Action_Range(Action_Field(Area, "dy"), -64, 64) && ValidSize(Action_Field(Area, "width")) &&
		ValidSize(Action_Field(Area, "height")), strAt + " quad 좌표·크기");

	string strAnchor = Text_Field(Area, "anchor");
	Json X = Area.at("dx"), Y = Area.at("dy");
	if (strAnchor.starts_with("cue:"))
	{
		// cue:actor는 캔버스 좌표를 가리킨다. 시전자를 매 틱 따라가는 actor와 구분한다.
		const auto iter = Cues.find(strAnchor.substr(4));
		Check_Action(iter != Cues.end() && (iter->second->at("kind") == "actor" || iter->second->at("kind") == "effect"),
			strAt + " quad 부모 배치");
		strAnchor = "cast";
		X = X.get<double>() + (iter->second->at("x").get<double>() - 320) / 25;
		Y = Y.get<double>() + (iter->second->at("y").get<double>() - 240) / 15;
		Check_Action(Action_Range(X, -64, 64) && Action_Range(Y, -64, 64), strAt + " quad 부모 합산 좌표");
	}

	Check_Action(strAnchor == "cast" || strAnchor == "actor" || strAnchor == "target", strAt + " quad 기준점");
	return {{"anchor", strAnchor}, {"dx", X}, {"dy", Y}, {"width", Area.at("width")}, {"height", Area.at("height")}};
}

// 한 액션 안에서만 같은 ID를 찾는다. 추후 서버의 피격 순서는 원본 트랙의 순서와 같다.
static void Append_PlayerHits(const Json& Action, const Json& Game, ACTION_KEYS& Taken, Json& Hits)
{
	static constexpr array<string_view, 3> Jobs{"character/breaker", "character/diver", "character/keeper"};
	static constexpr array<string_view, 3> Prefixes{"breaker.", "weaponmaster.", "ghostblade."};
	const auto& strID = Text_Field(Action, "id");
	const auto& strEffectID = Text_Field(Action, "skillEffectId");
	const auto job = find(Jobs.begin(), Jobs.end(), Text_Field(Action, "owner"));
	const int iJob = job == Jobs.end() ? -1 : static_cast<int>(job - Jobs.begin());
	if (Action.contains("skillEffectId"))
	{
		Check_Action(iJob >= 0 && strID.starts_with(Prefixes[iJob]) && Is_ActionID(strEffectID) &&
			strEffectID == (iJob == 0 ? strID.substr(Prefixes[0].size()) : strID) &&
			Skill_Keys(Game, iJob).contains(strEffectID), strID + " skillEffectId 직업별 시전 키");
	}

	const auto& Tracks = Action.at("tracks");
	ACTION_INDEX Cues;
	unordered_map<string, Json> Quads;
	for (const auto& Cue : Tracks)
	{
		Cues.emplace(Text_Field(Cue, "id"), &Cue);
	}
	for (const auto& Cue : Tracks)
	{
		if (!Cue.contains("quad"))
		{
			continue;
		}
		const auto& strCueID = Text_Field(Cue, "id");
		const string strAt = strID + " / " + strCueID;
		Check_Action(iJob >= 0 && Cue.at("kind") == "collider", strAt + " 캐릭터 collider에만 quad 허용");
		Quads.emplace(strCueID, Resolve_Quad(Cue.at("quad"), Cues, strAt));
	}

	int iCount = 0;
	for (const auto& Cue : Tracks)
	{
		if (!Cue.contains("colliderId") && !Cue.contains("percent"))
		{
			continue;
		}

		const string strAt = strID + " / " + Text_Field(Cue, "id");
		Check_Action(iJob >= 0 && Cue.at("kind") == "stage", strAt + " 캐릭터 Logic 배치");
		Check_Action(Is_ActionID(strEffectID), strAt + " skillEffectId 누락");
		Check_Action(Action_Integer(Action_Field(Cue, "percent"), 1, 1000), strAt + " percent 피해 배율");

		const auto& strCollider = Text_Field(Cue, "colliderId");
		const auto area = Cues.find(strCollider);
		const auto quad = Quads.find(strCollider);
		Check_Action(area != Cues.end() && quad != Quads.end(), strAt + " colliderId 또는 quad 연결");

		// Logic과 Collider가 동시에 활성화된 구간만 게시한다. 두 박스가 끝점만 맞닿으면 타격이 없다.
		const Json& Collider = *area->second;
		const int iStart = max(Cue.at("start").get<int>(), Collider.at("start").get<int>());
		const int iEnd = min(Cue.at("end").get<int>(), Collider.at("end").get<int>());
		Check_Action(iStart < iEnd, strAt + " Logic과 Collider 판정 구간이 겹치지 않습니다.");

		if (++iCount == 1)
		{
			const string strKey = to_string(iJob) + "/" + strEffectID;
			Check_Action(Taken.insert(strKey).second, strAt + " skillEffectId 중복 " + strKey);
		}
		Check_Action(iCount <= 32, strAt + " 스킬별 타격은 최대 32개입니다.");

		Json Hit = {{"effectId", strEffectID}, {"job", iJob}, {"start", iStart}, {"end", iEnd}};
		Hit.update(quad->second);
		Hit["percent"] = Cue.at("percent");
		Hits.push_back(move(Hit));
	}
}

static bool Is_PathPart(string_view strPart)
{
	return !strPart.empty() &&
		strPart.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == string_view::npos;
}

static bool Is_ActionOwner(string_view strOwner)
{
	const size_t iSlash = strOwner.find('/');
	if (iSlash == string_view::npos)
	{
		return false;
	}

	string strType(strOwner.substr(0, iSlash));
	for (char& c : strType)
	{
		if (c >= 'A' && c <= 'Z')
		{
			c = static_cast<char>(c + ('a' - 'A'));
		}
	}
	if (strType != "character" && strType != "boss" && strType != "monster" && strType != "world")
	{
		return false;
	}
	strOwner.remove_prefix(iSlash + 1);
	while (true)
	{
		const auto i = strOwner.find('/');
		if (!Is_PathPart(strOwner.substr(0, i)))
		{
			return false;
		}
		if (i == string_view::npos)
		{
			return true;
		}
		strOwner.remove_prefix(i + 1);
	}
}

static bool Is_ResourceName(string_view strID, string_view strFolder, string_view strExt, bool bNested = false)
{
	if (!strID.starts_with(strFolder) || !strID.ends_with(strExt) || strID.size() <= strFolder.size() + strExt.size())
	{
		return false;
	}

	strID.remove_prefix(strFolder.size());
	strID.remove_suffix(strExt.size());
	while (bNested)
	{
		const auto i = strID.find('/');
		if (i == string_view::npos)
		{
			break;
		}
		if (!Is_PathPart(strID.substr(0, i)))
		{
			return false;
		}
		strID.remove_prefix(i + 1);
	}
	return Is_PathPart(strID);
}

static vector<string> Motion_Parts(const string& strID)
{
	vector<string> Parts;
	size_t iBegin = 0;
	for (;;)
	{
		const auto iEnd = strID.find('/', iBegin);
		Parts.push_back(strID.substr(iBegin, iEnd - iBegin));
		if (iEnd == string::npos || Parts.size() > 5)
		{
			return Parts;
		}
		iBegin = iEnd + 1;
	}
}

// 파일과 동작표 확인 결과는 이번 저장·게시 안에서만 재사용한다.
struct ACTION_RESOURCES
{
	ACTION_INDEX Effects;
	unordered_map<string, string> Sounds;
	ACTION_KEYS Layers;
	ACTION_KEYS Heads{"default"};
	ACTION_KEYS Verified;
	Json Motions;

	void Check_File(const string& strID)
	{
		if (!Verified.contains(strID))
		{
			Check_Action(fs::is_regular_file(fs::path("Resource") / fs::u8path(strID)), strID + " 리소스 누락");
			Verified.insert(strID);
		}
	}

	const Json& Get_Motions()
	{
		if (Motions.is_null())
		{
			Motions = Read_Json("Data/actorMotions.json");
		}
		return Motions;
	}

	void Check_Poses(const string& strStem)
	{
		for (int i = 0; i < 4; ++i)
		{
			Check_File(strStem + to_string(i) + ".png");
		}
	}
};

static void Check_ActorAsset(ACTION_RESOURCES& Resources, const string& strID, const string& strAt)
{
	if (strID == "motion/pilot" || strID == "motion/diver" || strID == "motion/keeper")
	{
		for (const auto* pPose : {"", "_1", "_2", "_3"})
		{
			Resources.Check_File("Actor/" + strID.substr(7) + pPose + ".png");
		}
	}
	else if (strID == "motion/crab" || strID == "motion/wisp" || strID == "motion/warden")
	{
		const string strActor = strID.substr(7);
		const auto& Clips = Action_Field(Action_Field(Resources.Get_Motions(), strActor), "clips");
		const auto& Clip = Action_Field(Clips, strActor == "warden" ? "attack" : "idle");
		Check_Action((Clip.is_array() && !Clip.empty()) || !Action_Text(Clip).empty(), strAt + " 몬스터 기본 동작");
		Resources.Check_File("Actor/Motion/" + strActor + "/body.png");
	}
	else if (strID.starts_with("motion/field/"))
	{
		const auto Parts = Motion_Parts(strID);
		const auto& strJob = Parts.at(2);
		const bool bVariant = strJob == "pilot" && Parts.size() == 5 && (Parts[4] == "winter" || Parts[4] == "odyssey");
		Check_Action((Parts.size() <= 4 || bVariant) && (strJob == "pilot" || strJob == "diver" ||
			strJob == "keeper" || strJob == "crab" || strJob == "wisp" || strJob == "warden"), strAt + " 필드 모션");
		const auto& Bank = Action_Field(Resources.Get_Motions(), strJob);
		Check_Action(Parts.size() >= 4 && Action_Field(Bank, "clips").contains(Parts[3]), strAt + " 동작 종류");

		const auto Layer = [&](const string& strName)
		{
			Check_Action(Action_Field(Bank, "layers").contains(strName), strAt + " 필드 부위");
			Resources.Check_File("Actor/Motion/" + strJob + "/" + strName + ".png");
		};
		if (strJob == "pilot")
		{
			Layer("base");
			Layer("default");
			Layer(bVariant ? Parts[4] : "anchor");
		}
		else
		{
			Layer("body");
		}
	}
	else if (strID.starts_with("motion/appearance/"))
	{
		const auto strLayer = strID.substr(18);
		Check_Action(Resources.Layers.contains(strLayer), strAt + " 외형 모션");
		Resources.Check_Poses("Appearance/" + strLayer);
	}
	else if (strID.starts_with("motion/fitting/"))
	{
		const auto Parts = Motion_Parts(strID);
		Check_Action(Parts.size() == 4 && (Parts[2] == "anchor" || Parts[2] == "odyssey" || Parts[2] == "winter") &&
			Resources.Heads.contains(Parts[3]) && Resources.Layers.contains(Parts[2]) &&
			Resources.Layers.contains(Parts[3]), strAt + " 착용 모션");
		Resources.Check_Poses("Appearance/base");
		Resources.Check_Poses("Appearance/" + Parts[3]);
		Resources.Check_Poses("Appearance/" + Parts[2]);
	}
	else if (strID == "motion/trial/Bag" || strID == "motion/trial/BagOutline" || strID == "motion/trial/Master" ||
		strID == "motion/trial/Student" || strID == "motion/trial/Sparring")
	{
		Resources.Check_Poses("Trial/" + strID.substr(13));
	}
	else
	{
		Check_Action(Is_ResourceName(strID, "Actor/", ".png", true) || Is_ResourceName(strID, "Trial/", ".png", true) ||
			Is_ResourceName(strID, "Appearance/", ".png", true), strAt + " 배우 자원");
		Resources.Check_File(strID);
	}
}

static void Check_TrackAsset(ACTION_RESOURCES& Resources, const Json& Cue, const string& strAt)
{
	Check_Action(Action_Field(Cue, "asset").is_string(), strAt + " 자원 ID");
	const auto& strID = Text_Field(Cue, "asset");
	const auto& strKind = Text_Field(Cue, "kind");
	if (strKind == "actor")
	{
		Check_ActorAsset(Resources, strID, strAt);
	}
	else if (strKind == "scene")
	{
		Check_Action(Is_ResourceName(strID, "Map/", ".png"), strAt + " 장면 프로필");
		Resources.Check_File(strID);
	}
	else if (strKind == "sound")
	{
		const auto iter = Resources.Sounds.find(strID);
		bool bValid = Is_ResourceName(strID, "Audio/", ".wav") && iter != Resources.Sounds.end() && iter->second == strID;
		for (const auto* pPath : {"SkillAudio/", "BossAudio/", "EncounterAudio/", "SceneAudio/", "Music/", "Paradox/Vanitas/"})
		{
			bValid |= Is_ResourceName(strID, pPath, ".wav");
		}
		Check_Action(bValid, strAt + " 음원 연결");
		Resources.Check_File(strID);
	}
	else if (strKind == "effect" || strKind == "cinematic")
	{
		const auto iter = Resources.Effects.find(strID);
		Check_Action(iter != Resources.Effects.end() && (Text_Field(Cue, "role").empty() ||
			Text_Field(*iter->second, "category") == "boss"), strAt + " 이펙트 연결");
	}
	else
	{
		Check_Action(strID.empty(), strAt + " 판정 트랙은 자원 ID를 사용하지 않습니다");
	}
}

static ACTION_INDEX Check_Tracks(ACTION_RESOURCES& Resources, const Json& Action)
{
	const auto& strID = Text_Field(Action, "id");
	const bool bBoss = !Text_Field(Action, "patternId").empty();
	const int iDuration = Action.at("duration").get<int>();
	ACTION_KEYS CueIDs;
	ACTION_INDEX Bindings;
	vector<string> GroupOrder;
	unordered_map<string, size_t> Groups;
	for (const auto& Cue : Action.at("tracks"))
	{
		const auto& ID = Action_Field(Cue, "id");
		const auto& strKind = Text_Field(Cue, "kind");
		const string strAt = strID + " / " + (ID.is_null() ? "" : Action_Value(ID));
		Check_Action(Is_ActionID(Action_Text(ID)) && CueIDs.insert(Action_Text(ID)).second &&
			Is_ActionKind(strKind) && Action_Label(Text_Field(Cue, "label"), 128, true), strAt + " 트랙 ID·종류·이름");
		if (Cue.contains("group"))
		{
			const auto& strGroup = Text_Field(Cue, "group");
			Check_Action(Is_ActionID(strGroup), strAt + " 그룹 ID");
			if (++Groups[strGroup] == 1)
			{
				GroupOrder.push_back(strGroup);
			}
		}

		Check_Action(Is_ActionSpan(Cue, iDuration), strAt + " 재생 구간");
		Check_Action(Action_Integer(Action_Field(Cue, "x"), -4096, 4096) &&
			Action_Integer(Action_Field(Cue, "y"), -4096, 4096) &&
			Action_Integer(Action_Field(Cue, "size"), 1, 2048), strAt + " 프리뷰 좌표");
		const auto& Radius = Action_Field(Cue, "radius");
		const auto& strTarget = Text_Field(Cue, "target");
		Check_Action(Action_Range(Radius, 0, 100) && Radius.get<double>() > 0 &&
			Action_Integer(Action_Field(Cue, "damage"), 0, 1000000) && (strTarget == "all" || strTarget == "first"),
			strAt + " 충돌 설정");
		Check_Action(Action_Field(Cue, "role").is_string(), strAt + " 트랙 역할");
		const auto& strRole = Text_Field(Cue, "role");
		if (!strRole.empty())
		{
			const bool bBossRole = bBoss && any_of(begin(BossRoles), end(BossRoles), [&](const auto& Role)
			{
				return Role.first == strRole && Role.second == strKind;
			});
			const bool bBackdrop = strID == "breaker.neo" && strKind == "scene" && strRole == "backdrop";
			Check_Action((bBossRole || bBackdrop) && Bindings.emplace(strRole, &Cue).second, strAt + " 트랙 역할");
		}
		Check_TrackAsset(Resources, Cue, strAt);
	}

	for (const auto& strGroup : GroupOrder)
	{
		Check_Action(Groups.at(strGroup) >= 2, strID + " / " + strGroup + " 그룹에 박스가 두 개 이상 있어야 합니다.");
	}
	return Bindings;
}

Json Validate_AndBakeActions(const Json& Book, const Json& Game, bool bStrictCook)
{
	const auto& Actions = Action_Field(Book, "actions");
	Check_Action(Action_Field(Book, "version") == 1 && Actions.is_array() && !Actions.empty() && Actions.size() <= 256,
		"version/actions");
	Validate_Logic(Book, Game);
	Check_EffectSequences(Book);

	ACTION_RESOURCES Resources;
	const auto Catalog = Read_Json("Data/effectCatalog.json");
	for (const auto& Effect : Catalog.at("effects"))
	{
		Resources.Effects[Text_Field(Effect, "id")] = &Effect;
	}
	Check_EffectStyles(Game, Resources.Effects);

	const auto Sounds = Read_Json("Data/soundCatalog.json");
	for (const auto& Sound : Sounds.at("sounds"))
	{
		Resources.Sounds[Text_Field(Sound, "id")] = Text_Field(Sound, "file");
	}

	// 판정 길이의 기본값은 대조용 사본에만 채운다. Save에서 기존 문서의 생략 필드를 보존한다.
	unordered_map<string, Json> Patterns;
	const auto& Rows = Game.at("patterns");
	for (size_t i = 0; i < Rows.size(); ++i)
	{
		const auto& Row = Rows.at(i);
		const int iDuration = Read_LogicDuration(Row, Game.at("period").get<int>(), format("patterns[{}]", i));
		auto& Pattern = Patterns[Text_Field(Row, "id")];
		Pattern = Row;
		Pattern["logicDuration"] = iDuration;
	}

	const auto Appearance = Read_Json(fs::u8path("Assets/브레이커_장비_출처.json"));
	const auto& Layers = Appearance.at("layers");
	for (auto iter = Layers.begin(); iter != Layers.end(); ++iter)
	{
		Resources.Layers.insert(iter.key());
	}
	for (const auto& Item : Game.at("items"))
	{
		if (Text_Field(Item, "kind") == "hair")
		{
			Resources.Heads.insert(Text_Field(Item, "id"));
		}
	}

	Json Hits = Json::array();
	ACTION_KEYS IDs, Linked, Taken;
	for (const auto& Action : Actions)
	{
		const auto& strID = Text_Field(Action, "id");
		const auto& strOwner = Text_Field(Action, "owner");
		const auto& strPattern = Text_Field(Action, "patternId");
		Check_Action(Is_ActionID(strID) && IDs.insert(strID).second &&
			Action_Label(Text_Field(Action, "name"), 128, true), "액션 식별자·이름");
		Check_Action(Is_ActionOwner(strOwner), strID + " 소유자");
		Check_Action(Action_Field(Action, "patternId").is_string() && (strPattern.empty() ||
			(strOwner == "boss/warden" && Patterns.contains(strPattern) && Linked.insert(strPattern).second)),
			strID + " 판정 패턴");
		const auto& Tracks = Action_Field(Action, "tracks");
		Check_Action(Action_Integer(Action_Field(Action, "duration"), 1, 12000) && Tracks.is_array() &&
			Tracks.size() <= 256, strID + " 트랙 길이");

		const auto Bindings = Check_Tracks(Resources, Action);
		Append_PlayerHits(Action, Game, Taken, Hits);
		if (bStrictCook && !strPattern.empty())
		{
			Check_BossBinding(Action, Patterns.at(strPattern), Bindings);
		}
	}
	return Hits;
}
}
