#include "Resources.h"
#include "EffectShowcase.h"
#include "FieldPreview.h"
#include "Sprite.h"
#include "Sequence.h"
#include "WorkbenchMovies.h"
#include "StudioMain.h"
#include "RaidActions.h"
#include "RaidResources.h"
#include "ClientEditor.h"
#include "EditorSession.h"
#include "Composition.h"
#include "ToolWindows.h"
#include "../../Shared/Public/Shared_Defines.h"
#include "imgui.h"
#include "SequenceAudio.h"
#pragma comment(lib, "winmm.lib")

NS_BEGIN(DnfStudio)

static SequenceCursor cursor;

// 카탈로그는 저작 문서가 소유한다. 선택과 Apply 전 입력은 다시 열 때 폐기한다.
static constexpr array logicTypes{"DURATION", "TRIGGER", "RESULT"};
struct LOGIC_EDITOR
{
	weak_ptr<ResourceIndex> document;
	string selected, windowAction, windowCue, templateId;
	char name[132]{}, rename[132]{};
	int type{}, startMs{}, lifetimeMs{}, previousStart = -1, previousEnd = -1;
	Json original, draft;
};
static LOGIC_EDITOR logicEditor;

static int Value(const Json& entry, const char* key)
{
	return entry.at(key).get<int>();
}

static int Pattern_Period(const Studio& s, const Json& take)
{
	return take.contains("venus") ? Value(take, "duration") : Value(s.game, "period");
}

static int Minimum_Logic(const Json& take)
{
	if (!take.contains("venus"))
	{
		return 1;
	}

	const auto& form = take.at("venus").at("formation");
	return form == "prison" ? 19 : form == "spotlight" ? 15 : 1;
}

static Json* ById(Json& entries, const string& id)
{
	for (auto& entry : entries)
	{
		if (entry.at("id") == id)
		{
			return &entry;
		}
	}

	return nullptr;
}

static const Json* Find_Logic(const Studio& s, const string& id)
{
	if (id.empty() || !s.actions.contains("logicCatalog"))
	{
		return nullptr;
	}
	for (const auto& logic : s.actions.at("logicCatalog"))
	{
		if (logic.at("id") == id)
		{
			return &logic;
		}
	}
	return nullptr;
}

static const Asset* FindAsset(const Studio& s, const string& id)
{
	if (s.resourceIndex)
	{
		const auto& positions = s.resourceIndex->positions;
		const auto it = positions.find(id);
		if (it != positions.end() && it->second < s.assets.size() && s.assets[it->second].id == id)
		{
			return &s.assets[it->second];
		}
	}
	for (const auto& asset : s.assets)
	{
		if (asset.id == id)
		{
			return &asset;
		}
	}

	return nullptr;
}

static bool Fits(const Studio& s, const string& kind, const Asset& asset)
{
	if (kind == "actor")
	{
		return asset.id.starts_with("motion/") ||
			   (asset.id.starts_with("Raid/") && asset.group.starts_with("애니메이션/")) ||
			   ((asset.id.starts_with("Actor/") || asset.id.starts_with("Appearance/")) &&
				asset.id.ends_with(".png"));
	}

	if (kind == "sound")
	{
		return Is_SequenceSound(asset.id);
	}

	if (kind == "scene")
	{
		return asset.id.starts_with("Map/") && asset.id.ends_with(".png");
	}

	if (kind == "effect" && asset.id.starts_with("Raid/") && asset.group.starts_with("이펙트/"))
	{
		return true;
	}

	if (kind == "effect" || kind == "cinematic")
	{
		for (const auto& effect : s.effects.at("effects"))
		{
			if (effect.at("id") == asset.id)
			{
				return true;
			}
		}
	}

	return false;
}

// 직업을 고르면 같은 종류의 직업 자원과 공용 자원만 배치 후보로 보여 준다.
// 이미 저장한 다른 직업의 명시적 참조는 그대로 재생하고 상세에서도 열어 볼 수 있다.
static bool CanPick(const Studio& s, const string& kind, const Asset& asset, string_view documentOwner = {})
{
	if (!Fits(s, kind, asset))
	{
		return false;
	}

	// 시트 원본은 편집 전용이므로 제품 카탈로그를 참조하는 박스에는 추가할 수 없다.
	if (asset.id.starts_with("Raid/") && !s.selectedAction.starts_with("raid.") && !s.selectedAction.starts_with("venus."))
	{
		return false;
	}

	const auto& parent = s.windows.effectReturn;
	// 전체 보기에서는 필터가 비어 있어도 실제 배치 대상의 직업은 유지한다.
	const string_view filter = documentOwner.empty() ? string_view(parent ? parent->owner : s.ownerFilter) : documentOwner;
	if (filter.empty())
	{
		return true;
	}

	const string owner = AssetOwner(s, asset.id);
	const auto page = parent ? parent->page : s.page;
	return owner.empty() || owner == filter || (page == TOOL_PAGE::BOSS && owner == "boss/warden");
}

static bool Active(const Json& cue, int tick)
{
	return tick >= Value(cue, "start") && tick < Value(cue, "end");
}

bool Describe_Sequence(const Studio& s, string& action, int& tick, int& layers, string& texture)
{
	if (cursor.finished)
	{
		action.clear();
		texture.clear();
		tick = layers = 0;
		return false;
	}
	if (Shared::Find_HarborPattern(s.selectedAction))
	{
		int frame{};
		const bool ok = Describe_Showcase(s, action, frame, layers, texture);
		tick = frame / 3;
		return ok;
	}
	action.clear();
	texture.clear();
	tick = layers = 0;

	if ((s.page != TOOL_PAGE::ACTION && s.page != TOOL_PAGE::BOSS) ||
		s.selectedAction.empty() || cursor.action != s.selectedAction)
	{
		return false;
	}

	const auto& book = s.selectedAction.starts_with("raid.") ? s.raidActions : s.actions;

	const bool venus = s.selectedAction.starts_with("venus.");
	if (!venus && !book.contains("actions"))
	{
		return false;
	}

	for (const auto& take : venus ? s.venusActions : book.at("actions"))
	{
		if (take.at("id") != s.selectedAction)
		{
			continue;
		}

		action = s.selectedAction;
		tick = cursor.tick;
		bool selected = false;

		for (const auto& cue : take.at("tracks"))
		{
			if (!Active(cue, tick))
			{
				continue;
			}

			++layers;

			if (selected || cue.at("kind") == "sound" || cue.at("asset") == "")
			{
				continue;
			}

			const auto& id = cue.at("asset").get_ref<const string&>();

			if (const auto* asset = FindAsset(s, id))
			{
				texture = asset->path.empty() ? id : asset->path;
				selected = cue.at("id") == cursor.cue;
			}
		}

		return true;
	}

	return false;
}

static const COMPOSITION_LANE* FindLane(const Json& cue)
{
	const int row = RowIndex(cue.at("kind").get_ref<const string&>());

	return row >= 0 ? &lanes[row] : nullptr;
}

static Json* Role(Json& take, const char* role, const char* kind)
{
	for (auto& cue : take.at("tracks"))
	{
		if (cue.at("role") == role && cue.at("kind") == kind)
		{
			return &cue;
		}
	}

	return nullptr;
}

static bool BossEffect(const Studio& s, const string& id)
{
	for (const auto& e : s.effects.at("effects"))
	{
		if (e.at("id") == id)
		{
			return e.at("category") == "boss";
		}
	}

	return false;
}

// 게임 게시기와 같은 UTF-16 길이로 검사한다. 빈칸뿐인 이름은 게임 패턴 목록을 구별할 수 없다.
static bool ValidPatternName(const string& name)
{
	wchar_t wide[33]{};
	const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name.c_str(), -1, wide, 33);

	if (length < 2)
	{
		return false;
	}

	WORD types[32]{};

	if (!GetStringTypeW(CT_CTYPE1, wide, length - 1, types))
	{
		return false;
	}

	for (int i = 0; i < length - 1; ++i)
	{
		if (!(types[i] & C1_SPACE) && wide[i] != 0xfeff)
		{
			return true;
		}
	}

	return false;
}

static bool Valid_Logic(const Studio& s, const Json& logic)
{
	const auto& id = logic.at("id").get_ref<const string&>();
	const auto& type = logic.at("type").get_ref<const string&>();
	const auto& result = logic.at("resultId").get_ref<const string&>();
	const auto* outcome = Find_Logic(s, result);
	const double radius = logic.at("radius").get<double>();
	if (logic.contains("defaultTicks") && (!logic.at("defaultTicks").is_number_integer() ||
		logic.at("defaultTicks") < 1 || logic.at("defaultTicks") > 1200))
	{
		return false;
	}
	if (logic.contains("sourcePatternId") && (!logic.at("sourcePatternId").is_string() ||
		logic.at("sourcePatternId") == ""))
	{
		return false;
	}
	return id.starts_with("logic-") && id.size() > 6 && id.size() <= 15 && id[6] != '0' &&
		id.find_first_not_of("0123456789", 6) == string::npos &&
		logic.at("name").get_ref<const string&>().find('\0') == string::npos && ValidPatternName(logic.at("name")) &&
		find(logicTypes.begin(), logicTypes.end(), type) != logicTypes.end() &&
		radius >= .1 && radius <= 32. && logic.at("damage").is_number_integer() &&
		logic.at("damage") >= 1 && logic.at("damage") <= 1000000 &&
		(logic.at("target") == "first" || logic.at("target") == "all") &&
		(result.empty() || (type != "RESULT" && outcome && outcome->at("type") == "RESULT"));
}

// DNF에서 한 번의 판정은 Logic의 시간과 Collider의 반경·대상·피해를 함께 읽는다.
// 연결한 RESULT는 피해량만 공급한다. TRIGGER는 한 틱, DURATION은 지정한 구간 동안 판정한다.
static void Copy_LogicValues(const Studio& s, const Json& logic, Json& cue)
{
	const auto* result = Find_Logic(s, logic.at("resultId"));
	cue["radius"] = logic.at("radius");
	cue["target"] = logic.at("target");
	cue["damage"] = result ? result->at("damage") : logic.at("damage");
}

static bool Check_HitLogic(const Studio& s, const Json& cue, string& reason)
{
	if (!cue.contains("logicId"))
	{
		return true;
	}
	const auto* logic = Find_Logic(s, cue.at("logicId"));
	if (!logic || logic->at("type") == "RESULT")
	{
		reason = "RESULT는 DURATION 또는 TRIGGER의 Outcomes에 연결하세요.";
		return false;
	}
	if (logic->at("type") == "TRIGGER" && Value(cue, "end") != Value(cue, "start") + 1)
	{
		reason = "TRIGGER는 한 틱(50 ms)만 판정합니다.";
		return false;
	}
	return true;
}

// actionSequences의 시작·끝은 모두 액션 안의 틱이다. 경고가 끝난 순간에 피해가 시작되므로
// warning.end, impact.start, hit.start, hitbox.start 네 값이 하나의 판정 틱을 가리켜야 한다.
static bool Read_BossTiming(Json& take, int period, BOSS_PATTERN_EDIT& edit, string& reason)
{
	const Json* warning = Role(take, "warning", "effect");
	const Json* impact = Role(take, "impact", "effect");
	const Json* hit = Role(take, "hit", "stage");

	if (!warning || !impact || !hit)
	{
		reason = "전조 효과(warning), 타격 효과(impact), 로직(hit)이 모두 필요합니다.";
		return false;
	}

	edit.iWarningTick = Value(*warning, "start");
	edit.iHitTick = Value(*warning, "end");

	if (edit.iWarningTick < 0 || edit.iHitTick <= edit.iWarningTick || edit.iHitTick >= period)
	{
		reason = "전조를 한 틱 이상 유지하고 주기가 끝나기 전에 타격하도록 지정하세요.";
		return false;
	}

	if (Value(*impact, "start") != edit.iHitTick || Value(*hit, "start") != edit.iHitTick)
	{
		reason = "타격 효과와 로직의 시작을 전조 종료 " + to_string(edit.iHitTick) + "틱에 맞추세요.";
		return false;
	}

	// 판단 1. Pattern은 한 주기의 예약이고 Logic은 그 안에서 적중을 검사할 시간이다.
	// end 틱은 제외한다. 예를 들어 [53, 56)이면 53, 54, 55 세 번 진입 여부를 검사한다.
	const int iLogicEnd = Value(*hit, "end");

	if (iLogicEnd <= edit.iHitTick || iLogicEnd > period || iLogicEnd > Value(take, "duration"))
	{
		reason = "Logic 종료를 타격 시작 뒤, 액션 길이와 패턴 주기 안에 두세요.";
		return false;
	}

	edit.iLogicDurationTicks = iLogicEnd - edit.iHitTick;
	if (edit.iLogicDurationTicks < Minimum_Logic(take))
	{
		reason = format("구속 해제 연출을 포함해 판정 길이를 {}틱 이상으로 지정하세요.", Minimum_Logic(take));
		return false;
	}

	// 관문 시트의 파일명과 서버가 보내는 공통 효과 ID는 서로 다른 값이다.
	edit.strWarningAsset = take.contains("venus") ? take.at("venus").at("telegraphEffect") : warning->at("asset");
	edit.strImpactAsset = take.contains("venus") ? take.at("venus").at("impactEffect") : impact->at("asset");

	return true;
}

static bool Read_BossHitbox(Json& take, BOSS_PATTERN_EDIT& edit, string& reason)
{
	// 판단 1. 표시 사각형의 x, y, size는 미리보기 좌표다. 서버는 칸 단위의 반경과 대상 정책만 사용한다.
	const Json* box = Role(take, "hitbox", "collider");

	if (!box || Value(*box, "start") != edit.iHitTick)
	{
		reason = "콜라이더(hitbox)가 전조 종료 " + to_string(edit.iHitTick) + "틱에 시작해야 합니다.";
		return false;
	}

	edit.dRadius = box->at("radius").get<double>();

	if (!(edit.dRadius > 0.0 && edit.dRadius <= 32.0))
	{
		reason = "서버 판정 반경은 0보다 크고 32칸 이하여야 합니다.";
		return false;
	}

	// 판단 2. 일반 편집 박스에는 피해량 0을 둘 수 있다. 서버 패턴으로 확정할 때는 Read_Integer와 같은 범위다.
	edit.iDamage = Value(*box, "damage");

	if (edit.iDamage < 1 || edit.iDamage > 1000000)
	{
		reason = "보스 패턴의 피해량은 1~1,000,000 사이여야 합니다.";
		return false;
	}

	edit.strTarget = box->at("target");

	if (edit.strTarget != "all" && edit.strTarget != "first")
	{
		reason = "전조를 놓을 대상은 전체(all) 또는 첫 대상(first)이어야 합니다.";
		return false;
	}

	return true;
}

// 미카엘라의 15틱 전조 시작과 53틱 타격을 저장하면 at=15, windup=38이다.
// ID와 편집기가 소유하지 않는 나머지 필드는 현재 문서에서 보존한다. 마지막 swap 전에는 원본이 바뀌지 않는다.
static void Write_BossPattern(Json& pattern, const BOSS_PATTERN_EDIT& edit)
{
	Json next = pattern;
	next["name"] = edit.strName;
	next["at"] = edit.iWarningTick;
	next["windup"] = edit.iHitTick - edit.iWarningTick;

	// 기존 한 틱 패턴은 다시 저장해도 불필요한 필드를 추가하지 않는다.
	if (edit.iLogicDurationTicks != 1 || next.contains("logicDuration"))
	{
		next["logicDuration"] = edit.iLogicDurationTicks;
	}

	next["telegraphEffect"] = edit.strWarningAsset;
	next["impactEffect"] = edit.strImpactAsset;
	next["radius"] = edit.dRadius;
	next["damage"] = edit.iDamage;
	next["target"] = edit.strTarget;
	pattern.swap(next);
}

// Logic 연결과 Play Pattern, Apply가 같은 시간·반경·피해량·자산 규칙으로 검사한다.
// 검증 중에는 저작본과 현재 서버가 실행하는 패턴 모두 그대로 둔다.
static bool Read_BossAction(const Studio& s, Json& take, int period, BOSS_PATTERN_EDIT& edit, string& reason)
{
	if (!Read_BossTiming(take, period, edit, reason) || !Read_BossHitbox(take, edit, reason))
	{
		return false;
	}
	if (!Check_HitLogic(s, *Role(take, "hit", "stage"), reason))
	{
		return false;
	}

	if (!BossEffect(s, edit.strWarningAsset) || !BossEffect(s, edit.strImpactAsset))
	{
		reason = "전조와 타격에는 boss 분류의 이펙트 ID가 필요합니다.";
		return false;
	}

	edit.strName = take.at("name");

	if (take.contains("venus"))
	{
		if (edit.strName.size() > 128 || edit.strName.find_first_not_of(" \r\n\t") == string::npos ||
			period < 10 || period > 1200 || edit.dRadius < .1)
		{
			reason = "관문 이름은 1~128바이트, 주기는 10~1200틱, 반경은 0.1칸 이상이어야 합니다.";
			return false;
		}
	}
	else if (!ValidPatternName(edit.strName))
	{
		reason = "서버 패턴 이름을 공백 이외의 문자를 포함해 32자 이내로 입력하세요.";
		return false;
	}

	return true;
}

static bool Apply_BossAction(const Studio& s, Json& game, Json& take, string& reason)
{
	Json* pattern = take.contains("venus") ? VenusPattern(game, take) : ById(game.at("patterns"), take.at("patternId"));

	if (!pattern)
	{
		reason = "patternId와 일치하는 게임 패턴이 없습니다.";
		return false;
	}

	BOSS_PATTERN_EDIT edit;

	if (!Read_BossAction(s, take, Pattern_Period(s, take), edit, reason))
	{
		return false;
	}

	if (take.contains("venus"))
	{
		if (pattern->at("name") != edit.strName)
		{
			(*pattern)["source"] = "description";
		}

		(*pattern)["period"] = take.at("duration");
		(*pattern)["ready"] = Role(take, "warning", "effect")->at("options");
		(*pattern)["impact"] = Role(take, "impact", "effect")->at("options");
	}

	Write_BossPattern(*pattern, edit);

	return true;
}

// 관문별 편집과 기존 패턴의 Apply는 같은 검증을 거친다. 저장과 게시 시점은 별도로 선택한다.
static bool Apply(Studio& s, Json& take, string& reason)
{
	if (!Apply_BossAction(s, s.game, take, reason))
	{
		return false;
	}

	if (take.contains("venus"))
	{
		take["venus"] = *VenusPattern(s.game, take);
		if (s.resourceIndex)
		{
			s.resourceIndex->showcase.reset();
		}
	}

	return true;
}

// Play Pattern은 선택한 패턴 하나, Complete Play는 현재 관문의 모든 패턴을 한 실행 사본에 넣는다.
// 베누스 실습은 선택한 페이즈로 한정하고 실험용 초안은 기존 방식으로만 재생한다.
static bool Prepare_Raid(Studio& s, Json& game, const string& patternId, int& phase, string& strBranch)
{
	game = s.game;
	const auto list = RaidPatterns(s, s.commands.bossIndex);
	auto selected = ranges::find_if(list, [&](const Json* action)
	{
		return patternId.empty() ? action->at("id") == s.selectedAction : action->at("patternId") == patternId;
	});

	if (patternId.empty() && selected == list.end() && !list.empty() && list.front()->contains("venus"))
	{
		selected = list.begin();
	}

	if (selected != list.end() && (*selected)->contains("venus"))
	{
		const auto& row = (*selected)->at("venus");
		phase = Value(row, "phase");
		strBranch = patternId.empty() ? "" : row.at("id").get<string>();
		for (Json* action : list)
		{
			if (!action->contains("venus") || Value(action->at("venus"), "phase") != phase ||
				(!patternId.empty() && action != *selected))
			{
				continue;
			}

			if (!Apply_BossAction(s, game, *action, s.status))
			{
				return false;
			}
		}

		return true;
	}

	auto& patterns = game.at("patterns");
	patterns = Json::array();

	for (Json* action : list)
	{
		if (action->contains("venus"))
		{
			continue;
		}

		const string id = action->at("patternId");

		if (!patternId.empty() && id != patternId)
		{
			continue;
		}

		if (ById(patterns, id))
		{
			s.status = "중복된 패턴 ID · " + id;
			return false;
		}

		const Json* source = ById(s.game.at("patterns"), id);
		patterns.push_back(source ? *source : Json{{"id", id}});
		string reason;

		if (!Apply_BossAction(s, game, *action, reason))
		{
			s.status = id + " · " + reason;
			return false;
		}
	}

	if (patterns.empty() || patterns.size() > 12)
	{
		s.status = "현재 보스에 실행할 패턴을 1~12개 준비하세요.";
		return false;
	}

	return true;
}

bool RequestRaidPlayback(Studio& s, RAID_PLAY mode, const string& patternId)
{
	// 판단 1. 박스가 미완성인 동안에도 Client Preview와 Default는 쓸 수 있다.
	// 피해 판정을 실행하는 경우만 현재 편집본을 검사한다. 실패한 경우 실행 중인 사본을 유지한다.
	Json game;
	int phase = 0;
	string branch;

	switch (mode)
	{
	case RAID_PLAY::DEFAULT:
	case RAID_PLAY::PREVIEW:
		break;
	case RAID_PLAY::PATTERN:
		if (patternId.empty() || !Prepare_Raid(s, game, patternId, phase, branch))
		{
			return false;
		}
		break;
	case RAID_PLAY::COMPLETE:
		if (!Prepare_Raid(s, game, {}, phase, branch))
		{
			return false;
		}
		break;
	default:
		return false;
	}

	StopSequence();
	auto& commands = s.commands;
	commands.mapId = "vault";
	commands.destination = Client::LEVEL::RAID;
	commands.patternId = mode == RAID_PLAY::PATTERN || mode == RAID_PLAY::PREVIEW ? patternId : string();
	commands.previewGame.swap(game);
	commands.venusPhase = phase;
	commands.venusPattern = move(branch);
	commands.request = mode;

	// F1을 다른 도구 위에서 열어도 해당 도구의 미리보기 텍스처가 실제 전투를 가리지 않게 한다.
	s.windows.clientPreview = mode == RAID_PLAY::PREVIEW;

	// 레벨을 읽는 시간은 미리보기 시간에서 제외한다. 실제로 진입한 프레임에 첫 음성과 커서를 시작한다.
	cursor.previewWaiting = mode == RAID_PLAY::PREVIEW;

	return true;
}

// 목록에서 다른 액션을 선택하더라도 이미 재생 중인 표본의 수명과 배치는 바뀌지 않는다.
struct SOURCE_PREVIEW
{
	weak_ptr<ResourceIndex> document;
	string action, kind, id, skill;
	double elapsed{}, duration{};
	Json take;
};
static SOURCE_PREVIEW sourcePreview;

void StopSequence()
{
	cursor.playing = false;
	cursor.subframe = 0;
	cursor.previewWaiting = false;
	cursor.finished = false;
	sourcePreview = {};
	Stop_SequenceAudio();
	cursor.drag = 0;
}

// 게이트별 실험본은 Cook 대상과 저장 위치가 다르다. 트랙 편집 제어는 공통으로 쓰고
// 실제로 편집한 액션의 문서만 저장 대상으로 표시한다.
static void Mark_ActionChanged(Studio& s)
{
	if (s.selectedAction.starts_with("raid."))
	{
		s.dirtyRaids = true;
	}
	else
	{
		s.dirtyActions = true;
	}
}

static Json* Selected_Action(Studio& s)
{
	if (s.selectedAction.starts_with("venus."))
	{
		return s.venusActions.contains(s.selectedAction) ? &s.venusActions.at(s.selectedAction) : nullptr;
	}

	if (s.selectedAction.starts_with("raid."))
	{
		return ById(s.raidActions.at("actions"), s.selectedAction);
	}

	return ById(s.actions.at("actions"), s.selectedAction);
}

// 같은 시트가 여러 번 놓인 액션에서 원본 ID만으로는 어느 배치를 고른 것인지 알 수 없다.
// 같은 트랙에 이미 고른 원본이 있으면 교체 후보를 유지한다. 원본까지 따라가려면 상세에서 연다.
static void Select_Cue(Studio& s, const Json& take, const Json& box, bool extend = false)
{
	const auto& id = box.at("id").get_ref<const string&>();
	const string group = box.value("group", "");
	const bool remove = extend && cursor.selection.contains(id);

	if (!extend)
	{
		cursor.selection.clear();
	}

	for (const auto& member : take.at("tracks"))
	{
		if (member.at("id") != id && (group.empty() || member.value("group", "") != group))
		{
			continue;
		}

		const auto& key = member.at("id").get_ref<const string&>();

		if (remove)
		{
			cursor.selection.erase(key);
		}
		else
		{
			cursor.selection.insert(key);
		}
	}

	cursor.cue = remove ? (cursor.selection.empty() ? string() : *cursor.selection.begin()) : id;

	for (const auto& selected : take.at("tracks"))
	{
		if (selected.at("id") != cursor.cue)
		{
			continue;
		}

		cursor.tick = Value(selected, "start");

		const auto& kind = selected.at("kind").get_ref<const string&>();
		cursor.kind = RowIndex(kind);
		cursor.requestedTab = cursor.kind;
		cursor.backdrop = kind == "scene";
		cursor.cutin = kind == "cinematic";
		cursor.assetSearch[0] = '\0';

		if (kind == "stage" && selected.contains("logicId"))
		{
			logicEditor.selected = selected.at("logicId").get<string>();
		}

		const auto* candidate = FindAsset(s, s.selectedAsset);

		if (selected.contains("asset") && selected.at("asset") != "" && (take.contains("venus") || !candidate || !CanPick(s, kind, *candidate)))
		{
			s.SelectAsset(selected.at("asset"));
		}

		break;
	}

	s.showBox = !cursor.cue.empty();
}

// 한 액션에서 편집한 박스와 Apply가 바꾼 패턴 한 행만 보관한다. 저장 리비전, 소켓,
// 실행 중인 방, 다른 패턴의 속성은 이력 복원 대상에 포함하지 않는다.
struct SEQUENCE_STATE
{
	Json take, pattern;
	string cue;
	set<string> selection;
	int tick{};
};

struct SEQUENCE_HISTORY
{
	weak_ptr<ResourceIndex> document;
	SEQUENCE_STATE current;
	vector<SEQUENCE_STATE> undo, redo;
	bool continuous = false;
	bool catalogChanged = false;
};
static SEQUENCE_HISTORY history;

static Json* Game_Pattern(Studio& s, const Json& take)
{
	if (take.contains("venus"))
	{
		return VenusPattern(s.game, take);
	}

	const auto& id = take.at("patternId").get_ref<const string&>();

	return id.empty() || IsRaidDraft(take) ? nullptr : ById(s.game.at("patterns"), id);
}

static SEQUENCE_STATE Capture_Sequence(Studio& s, const Json& take)
{
	const auto* pattern = Game_Pattern(s, take);

	return {take, pattern ? *pattern : Json(), cursor.cue, cursor.selection, cursor.tick};
}

static bool Same_Sequence(Studio& s, const Json& take)
{
	if (history.current.take != take)
	{
		return false;
	}

	const auto* pattern = Game_Pattern(s, take);

	return pattern ? *pattern == history.current.pattern : history.current.pattern.is_null();
}

static void Begin_SequenceEdit(Studio& s, const Json& take)
{
	// 새 문서를 열거나 다른 도구에서 사용처가 변경된 뒤 이전 이력으로 덮어쓰지 않는다.
	if (history.document.lock() != s.resourceIndex || !Same_Sequence(s, take))
	{
		history = {};
		history.document = s.resourceIndex;
		history.current = Capture_Sequence(s, take);
	}

	history.current.cue = cursor.cue;
	history.current.selection = cursor.selection;
	history.current.tick = cursor.tick;
}

static void End_SequenceEdit(Studio& s, Json& take, bool active)
{
	// 관문 배치는 액션 문서에 보관하고 유효한 판정 변경은 게임 저작본과 함께 이력에 담는다.
	if (take.contains("venus") && history.current.take != take)
	{
		const auto before = take.at("venus");
		if (Apply(s, take, s.status) && before != take.at("venus"))
		{
			s.dirtyGame = true;
		}
	}

	// 한 번의 정의 편집은 여러 액션을 바꾼다. 이전 액션 한 개의 Undo로 삭제된 ID를 되살리지 않는다.
	if (history.catalogChanged)
	{
		history = {};
		return;
	}

	if (!Same_Sequence(s, take))
	{
		if (!history.continuous)
		{
			if (history.undo.size() == 40)
			{
				history.undo.erase(history.undo.begin());
			}

			history.undo.push_back(move(history.current));
		}

		history.redo.clear();
		history.current = Capture_Sequence(s, take);
		history.continuous = active;
	}
	else if (!active)
	{
		history.continuous = false;
	}
}

static void Restore_Sequence(Studio& s, Json& take, bool redo)
{
	auto& from = redo ? history.redo : history.undo;
	auto& to = redo ? history.undo : history.redo;

	if (from.empty() || !Same_Sequence(s, take))
	{
		return;
	}

	StopSequence();
	to.push_back(Capture_Sequence(s, take));
	auto& state = from.back();

	if (auto* pattern = Game_Pattern(s, take); pattern && *pattern != state.pattern)
	{
		pattern->swap(state.pattern);
		s.dirtyGame = true;
		if (take.contains("venus") && s.resourceIndex)
		{
			s.resourceIndex->showcase.reset();
		}
	}

	if (take != state.take)
	{
		take.swap(state.take);
		Mark_ActionChanged(s);
	}

	cursor.cue = state.cue;

	if (const auto* selected = ById(take.at("tracks"), cursor.cue))
	{
		Select_Cue(s, take, *selected);
	}

	cursor.selection = state.selection;
	cursor.tick = state.tick;
	from.pop_back();
	history.current = Capture_Sequence(s, take);
	history.continuous = false;
	s.status = redo ? "현재 액션을 다시 적용했습니다." : "현재 액션 변경을 취소했습니다.";
}

static string New_Group(const Json& tracks)
{
	set<string> used;

	for (const auto& cue : tracks)
	{
		used.insert(cue.value("group", ""));
	}

	for (int i = 1;; ++i)
	{
		const string id = "group-" + to_string(i);

		if (!used.contains(id))
		{
			return id;
		}
	}
}

static void Group_Selection(Studio& s, Json& take, bool ungroup)
{
	if (cursor.selection.size() < 2)
	{
		return;
	}

	auto& tracks = take.at("tracks");
	const string group = ungroup ? "" : New_Group(tracks);

	for (auto& cue : tracks)
	{
		if (!cursor.selection.contains(cue.at("id").get_ref<const string&>()))
		{
			continue;
		}

		if (ungroup)
		{
			cue.erase("group");
		}
		else
		{
			cue["group"] = group;
		}
	}

	StopSequence();
	Mark_ActionChanged(s);
}

static string New_CueID(Json& tracks, const string& kind)
{
	for (int i = 1;; ++i)
	{
		const string id = kind + "-" + to_string(i);

		if (!ById(tracks, id))
		{
			return id;
		}
	}
}

static bool Duplicate_Selection(Studio& s, Json& take)
{
	auto& tracks = take.at("tracks");

	if (cursor.selection.empty() || tracks.size() + cursor.selection.size() > 256)
	{
		s.status = "복제 후 한 액션의 박스 수는 256개 이하여야 합니다.";
		return false;
	}

	// 같은 구간·자산을 유지하고 배치 ID와 그룹만 새로 만든다. 서버 hit 등 유일한 역할은
	// 복제하지 않는다. 복제한 한 쌍은 Bind를 눌러야 기존 판정을 대신한다.
	Json next = tracks;
	string active;
	set<string> copies;
	map<string, string> groups, remap;

	for (const auto& cue : tracks)
	{
		const auto& id = cue.at("id").get_ref<const string&>();

		if (!cursor.selection.contains(id))
		{
			continue;
		}

		Json copy = cue;
		const string key = New_CueID(next, cue.at("kind"));
		copy["id"] = key;
		copy["role"] = "";

		if (cue.contains("group"))
		{
			auto& group = groups[cue.at("group").get_ref<const string&>()];

			if (group.empty())
			{
				group = New_Group(next);
			}

			copy["group"] = group;
		}

		if (id == cursor.cue)
		{
			active = key;
		}

		remap.emplace(id, key);
		copies.insert(key);
		next.push_back(move(copy));
	}

	if (copies.size() != cursor.selection.size() || active.empty())
	{
		s.status = "선택한 박스를 찾을 수 없어 복제하지 않았습니다.";
		return false;
	}

	// 한 쌍을 함께 복제하면 새 판정은 새 범위를 가리킨다. 단독 복제는 원래 연결을 유지한다.
	for (size_t i = tracks.size(); i < next.size(); ++i)
	{
		auto& box = next[i];
		const auto collider = box.value("colliderId", "");
		if (remap.contains(collider))
		{
			box["colliderId"] = remap.at(collider);
		}
		if (box.contains("quad"))
		{
			auto& anchor = box.at("quad").at("anchor").get_ref<string&>();
			if (anchor.starts_with("cue:") && remap.contains(anchor.substr(4)))
			{
				anchor = "cue:" + remap.at(anchor.substr(4));
			}
		}
	}

	StopSequence();
	tracks.swap(next);
	cursor.selection = move(copies);
	cursor.cue = active;
	cursor.tick = Value(*ById(tracks, active), "start");
	s.showBox = true;
	Mark_ActionChanged(s);
	s.status = "같은 위치에 복제했습니다. 선택한 박스를 끌어 옮기세요.";

	return true;
}

static bool Is_BossAnimation(const Json& cue)
{
	if (cue.at("kind") != "actor")
	{
		return false;
	}

	const auto& asset = cue.at("asset").get_ref<const string&>();

	return asset == "motion/warden" || asset.starts_with("motion/field/warden/") || asset.starts_with("Raid/");
}

// 한 배우의 기본 박스가 패턴 전체를 덮을 수 있다. 겹친 구간은 나중에 시작한 동작을 사용하고,
// 시작 틱까지 같으면 뒤에 추가한 박스를 선택한다. 끝 틱에는 다시 이전 동작을 읽는다.
static const Json* Find_BossAnimation(const Json& take, int tick)
{
	const Json* selected = nullptr;

	for (const auto& cue : take.at("tracks"))
	{
		if (!Is_BossAnimation(cue) || !Active(cue, tick))
		{
			continue;
		}

		if (!selected || Value(cue, "start") >= Value(*selected, "start"))
		{
			selected = &cue;
		}
	}

	return selected;
}

RAID_PREVIEW_POSE SampleRaidPreview(Studio& s)
{
	RAID_PREVIEW_POSE pose;
	const auto* take = Selected_Action(s);

	if (!take || s.page != TOOL_PAGE::BOSS || s.commands.mode != RAID_PLAY::PREVIEW ||
		take->at("patternId") != s.commands.patternId)
	{
		return pose;
	}

	// 판단 1. Animation이 비어 있으면 대기다. 전조와 피격은 독립된 트랙이므로 몸을 바꾸지 않는다.
	if (take->contains("venus"))
	{
		pose.iPhase = Value(take->at("venus"), "phase");
		pose.fSeconds = float(cursor.tick) / Dnf::TicksPerSecond;
	}

	const auto* cue = Find_BossAnimation(*take, cursor.tick);

	if (!cue)
	{
		return pose;
	}

	// 판단 2. 기존 motion/warden은 공격 박스다. 명시한 대기·보행은 해당 클립을 사용한다.
	// 커서에서 시작 틱을 빼므로 정지하거나 뒤로 탐색해도 같은 프레임을 다시 얻는다.
	const auto& asset = cue->at("asset").get_ref<const string&>();
	pose.strClip = "attack";

	if (asset == "motion/field/warden/walk" || asset.ends_with("/walk.png"))
	{
		pose.strClip = "walk";
	}
	else if (asset == "motion/field/warden/idle" || asset.ends_with("/idle.png"))
	{
		pose.strClip = "idle";
	}

	pose.fSeconds = float(cursor.tick - Value(*cue, "start")) / Dnf::TicksPerSecond;

	return pose;
}

static string_view ActionGroup(const string& owner);

// 이펙트 상세에서 사용처를 열면 해당 박스의 첫 틱과 선택을 한 번에 넘긴다.
void Seek_SequenceSample(int tick)
{
	StopSequence();
	cursor.tick = max(0, tick);
}

void OpenSequenceCue(Studio& s, const Json& action, const Json& cue)
{
	StopSequence();

	const string owner = action.at("owner");
	const bool boss = owner.starts_with("boss/");

	if (boss)
	{
		for (int i = 0; i < int(raidBosses.size()); ++i)
		{
			if (owner == raidBosses[i].owner)
			{
				s.commands.bossIndex = i;
				break;
			}
		}
	}

	if (boss || (!s.ownerFilter.empty() && s.ownerFilter != owner))
	{
		s.ownerFilter = OwnerName(owner) ? owner : string();
	}

	cursor.search[0] = '\0';
	s.selectedAction = action.at("id").get<string>();
	cursor.action = s.selectedAction;
	cursor.group = !boss && cue.at("kind") == "cinematic" ? "Sequence" : ActionGroup(owner);
	cursor.region.clear();
	cursor.floor = 0;
	SetPage(s, boss ? TOOL_PAGE::BOSS : TOOL_PAGE::ACTION);
	s.windows.bMovies = false;
	Select_Cue(s, action, cue);
	s.windows.clientPreview = !s.windows.clientConnected || (boss && s.commands.mode == RAID_PLAY::PREVIEW);
	s.effectsOnly = false;
}

// 각 WAV의 파일 경로는 설치된 자원 ID에서만 얻는다. 개별 별칭에서 밀리초로 시작하므로 여러 채널이 겹칠 수 있다.
// 로딩이나 창 이동에 걸린 시간을 한 번에 소비하면 첫 프레임에서 끝 자세로 건너뛴다.
// 프레임마다 한 곳에서만 진행하고 화면과 Preview, 소리가 같은 표본을 읽는다.
static double Preview_Step()
{
	return clamp(double(ImGui::GetIO().DeltaTime), 0., .05);
}

static void Advance(Studio& s, const Json& take)
{
	if (!cursor.playing)
	{
		return;
	}

	const int duration = max(1, Value(take, "duration"));
	cursor.elapsed += Preview_Step();
	int frame = int(cursor.elapsed * Dnf::TicksPerSecond * 3 + 1e-6);
	if (frame >= duration * 3)
	{
		if (!cursor.repeat)
		{
			StopSequence();
			cursor.tick = duration - 1;
			cursor.finished = true;
			return;
		}
		Stop_SequenceAudio();
		frame %= duration * 3;
		cursor.elapsed -= double(duration) / Dnf::TicksPerSecond;
	}
	cursor.tick = frame / 3;
	cursor.subframe = frame % 3;
	Play_SequenceAudio(s, take, frame);
}

static void End_SourcePreview(Studio& s)
{
	if (!sourcePreview.kind.empty())
	{
		StopSequence();
		cursor.finished = true;
	}
	s.windows.strPreviewMotion.clear();
}

static void Show_Playback(Studio& s)
{
	s.windows.clientPreview = true;
	if (s.windows.clientConnected)
	{
		ShowPanel(s, PANEL::PREVIEW);
	}
}

static void Begin_SourcePreview(Studio& s, const string& kind, const string& id, double duration)
{
	StopSequence();
	sourcePreview = {s.resourceIndex, s.selectedAction, kind, id, {}, 0., duration, {}};
	Show_Playback(s);
}

static void Advance_SourcePreview(Studio& s)
{
	auto& p = sourcePreview;
	if (p.kind.empty())
	{
		return;
	}
	p.elapsed += Preview_Step();
	if (p.document.lock() != s.resourceIndex || p.action != s.selectedAction ||
		!s.windows.clientPreview || p.elapsed >= p.duration)
	{
		End_SourcePreview(s);
		return;
	}

	const int frame = int(p.elapsed * Dnf::TicksPerSecond * 3);
	if (p.kind == "action")
	{
		Play_SequenceAudio(s, p.take, frame);
		for (const auto& clip : p.take.at("tracks"))
		{
			if (clip.at("kind") == "actor" && Active(clip, frame / 3))
			{
				s.windows.strPreviewMotion = clip.at("asset").get<string>();
				s.windows.dPreviewSeconds = p.elapsed - double(Value(clip, "start")) / Dnf::TicksPerSecond;
				s.windows.fPreviewSize = 2.f * clip.value("size", 130);
				break;
			}
		}
	}
	else if (!p.skill.empty())
	{
		Play_EffectAudio(s, p.skill, frame);
	}
}

static void SetPlaying(Studio& s, const Json& take)
{
	if (cursor.playing)
	{
		StopSequence();
		return;
	}
	if (cursor.finished || cursor.tick >= Value(take, "duration") - 1)
	{
		cursor.tick = 0;
	}

	StopSequence();
	cursor.elapsed = double(cursor.tick) / Dnf::TicksPerSecond;
	cursor.playing = true;
	Show_Playback(s);
	if (Ready_SkillPages(s, take.at("id").get_ref<const string&>()))
	{
		Play_SequenceAudio(s, take, cursor.tick * 3);
	}
}

// 독립 미리보기에는 실제 레벨이 없다. 선택한 관문의 공격 시트를 같은 시각에 샘플링해
// 프레임마다 달라지는 잘림 영역과 발 오프셋을 보존한다. 트랙의 130은 기본 편집 크기다.
static void Draw_BossSample(Studio& s, ImDrawList* draw, const Json& cue, ImVec2 feet, float size, int tick, int bossIndex)
{
	const auto& look = s.raids->bosses.at(bossIndex);
	const double time = double(tick - Value(cue, "start")) / Dnf::TicksPerSecond;
	const auto& clip = look.attack.Sample_Once(time) ? look.attack : look.idle;
	const auto& part = clip.sheet;
	auto* texture = s.Texture(part.strTexture);

	if (!texture)
	{
		return;
	}

	const auto& frame = clip.Sample(time);
	const auto& r = frame.Source;
	const auto uv = Engine::CSprite::Atlas_UV(r, part.vSheetSize, false);
	const float scale = size / 260.f * look.scale;
	const auto rect = Engine::CSprite::Frame_Rect(frame, {feet.x, feet.y}, scale, false);
	const ImVec2 top{rect.x, rect.y};
	const ImVec2 bottom{rect.x + rect.w, rect.y + rect.h};
	draw->AddImage((ImTextureID)texture, top, bottom, {uv.x, uv.y}, {uv.x + uv.z, uv.y + uv.w});
}

// 이펙트 이름을 교체해도 스킬 슬롯의 판정은 유지된다. 자세 전용 액션에는 공격 키가 없다.
static string Player_SkillKey(const Json& take)
{
	const auto& id = take.at("id").get_ref<const string&>();
	const auto& owner = take.at("owner");
	if (owner == "character/breaker" && id.starts_with("breaker."))
	{
		return id.substr(8);
	}
	if ((owner == "character/diver" && id.starts_with("weaponmaster.")) ||
		(owner == "character/keeper" && id.starts_with("ghostblade.")))
	{
		return id;
	}
	return {};
}

static const Json* Find_Track(const Json& take, const string& id)
{
	for (const auto& cue : take.at("tracks"))
	{
		if (cue.at("id") == id)
		{
			return &cue;
		}
	}
	return nullptr;
}

// 시전 위치를 640×360 캔버스의 (320,240)에, 예시 표적을 전방 세 칸에 둔다.
// 부모는 배치의 고정 기준점이다. Cook에서 같은 환산을 거쳐 서버에 타일 오프셋만 전달한다.
static ImVec2 Anchor_Position(const Json& take, const string& anchor)
{
	if (anchor.starts_with("cue:"))
	{
		if (const auto* parent = Find_Track(take, anchor.substr(4)))
		{
			return {float(Value(*parent, "x")), float(Value(*parent, "y"))};
		}
	}
	return {anchor == "target" ? 395.f : 320.f, 240.f};
}

static Json Player_Quad(const Json& cue)
{
	if (cue.contains("quad"))
	{
		return cue.at("quad");
	}
	const float radius = clamp(cue.value("radius", 2.f), .05f, 32.f);
	return {{"anchor", "cast"}, {"dx", clamp((Value(cue,"x") - 320.f) / 25.f, -64.f, 64.f)},
		{"dy", clamp((Value(cue,"y") - 240.f) / 15.f, -64.f, 64.f)}, {"width", radius * 2.f}, {"height", radius * 2.f}};
}

static void Draw_PlayerQuad(const Json& take, const Json& cue, ImDrawList* draw, ImVec2 origin, float scale, int tick)
{
	const auto quad = Player_Quad(cue);
	const auto pivot = Anchor_Position(take, quad.at("anchor"));
	const ImVec2 center{origin.x + (pivot.x + 25.f * quad.at("dx").get<float>()) * scale,
		origin.y + (pivot.y + 15.f * quad.at("dy").get<float>()) * scale};
	const ImVec2 half{12.5f * scale * quad.at("width").get<float>(), 7.5f * scale * quad.at("height").get<float>()};
	const ImVec2 lo{center.x - half.x, center.y - half.y}, hi{center.x + half.x, center.y + half.y};
	int percent = 0;
	for (const auto& logic : take.at("tracks"))
	{
		if (logic.contains("colliderId") && logic.at("colliderId") == cue.at("id") && Active(logic, tick))
		{
			percent += Value(logic, "percent");
		}
	}
	const bool active = Active(cue, tick) && percent > 0;
	draw->AddRectFilled(lo, hi, IM_COL32(255, 221, 18, active ? 58 : 18));
	draw->AddRect(lo, hi, IM_COL32(255, 228, 56, 255), 0.f, 0, active ? 2.5f : 1.5f);
}

static Json Default_Quad()
{
	return {{"anchor", "target"}, {"dx", 0.0}, {"dy", 0.0}, {"width", 4.0}, {"height", 3.0}};
}

// 타일 반경의 외접 사각형만 그린다. 수치와 연결 정보는 Box Detail에서 확인한다.
static void Draw_Collider(ImDrawList* draw, const Json& cue, ImVec2 center, float scale, bool highlight)
{
	const float radius = cue.value("radius", 0.f) * scale;
	const ImVec2 lo{center.x - radius * 25.f, center.y - radius * 15.f};
	const ImVec2 hi{center.x + radius * 25.f, center.y + radius * 15.f};
	draw->AddRectFilled(lo, hi, IM_COL32(255, 221, 18, highlight ? 58 : 28));
	draw->AddRect(lo, hi, IM_COL32(255, 228, 56, 255), 0.f, 0, highlight ? 2.5f : 1.5f);
}

// DrawAssetAt은 사각형 안에서 시트 전체의 경계를 중앙 정렬한다. 그 안의 발 피벗을 목적 위치에 맞춘다.
static void Draw_FieldMotion(Studio& s, ImDrawList& draw, const string& id, double seconds, ImVec2 feet, float side)
{
	ImVec2 corner{feet.x - side * .5f, feet.y - side};
	const auto it = s.resourceIndex->clips.find(id);
	if (it != s.resourceIndex->clips.end() && !it->second.frames.empty() && !it->second.frames.front().regions.empty())
	{
		const auto& bounds = it->second.bounds;
		const int extent = max(bounds[2], bounds[3]);
		if (extent > 0)
		{
			if (id.starts_with("motion/field/"))
			{
				// 동작 전체의 무기 여백에 따라 본체가 작아지지 않도록 필드 도트 배율을 유지한다.
				side *= float(extent) * (2.f * 720.f / 1080.f) / 260.f;
			}
			const float k = side / extent;
			corner.x = feet.x + k * bounds[0] - (side - k * bounds[2]) * .5f;
			corner.y = feet.y + k * bounds[1] - (side - k * bounds[3]) * .5f;
		}
	}
	DrawAssetAt(s, id, seconds, corner, {side, side}, 0.f, &draw);
}

// 두 출력이 같은 프레임의 커서를 읽는다. 창을 한 개 더 열어도 애니메이션·사운드를 두 번 진행하지 않는다.
static void DrawComposition(Studio& s, const Json& take, ImDrawList* draw, ImVec2 origin, float w,
							bool onBoss = false, bool onField = false, const Json* preview = nullptr, int sourceFrame = -1)
{
	const float scale = w / 640.f, h = 360.f * scale;
	const ImVec2 bottom{origin.x + w, origin.y + h};
	int tick = sourceFrame >= 0 ? sourceFrame / 3 : cursor.tick;
	int subframe = sourceFrame >= 0 ? sourceFrame % 3 : cursor.subframe;
	if (preview)
	{
		// 한 틱짜리 Trigger도 살펴볼 수 있게 짧은 구간의 마지막 표본을 유지한다.
		const int first = Value(*preview, "start");
		const int frames = clamp(int(sourcePreview.elapsed * Dnf::TicksPerSecond * 3),
			0, max(0, (Value(*preview, "end") - first) * 3 - 1));
		tick = first + frames / 3;
		subframe = frames % 3;
	}
	string selected = cursor.cue;
	if (preview)
	{
		selected = preview->value("colliderId", preview->at("id").get<string>());
		if (!preview->contains("colliderId") && preview->at("role") == "hit")
		{
			for (const auto& box : take.at("tracks"))
			{
				if (box.at("kind") == "collider" && box.at("role") == "hitbox")
				{
					selected = box.at("id").get<string>();
					break;
				}
			}
		}
	}

	if (!onBoss && !onField)
	{
		draw->AddRectFilled(origin, bottom, IM_COL32(14, 19, 26, 255));
	}

	draw->PushClipRect(onField ? ImVec2{0, 0} : origin, onField ? ImVec2{1280, 720} : bottom, true);

	const auto owner = take.value("owner", "");
	const auto* bossCue = owner.starts_with("boss/") ? Find_BossAnimation(take, tick) : nullptr;
	int bossIndex = s.commands.bossIndex;
	if (sourceFrame >= 0 && bossCue)
	{
		for (int i = 0; i < int(raidBosses.size()); ++i)
		{
			if (raidBosses[i].owner == owner)
			{
				bossIndex = i;
				break;
			}
		}
	}
	const bool gate = take.contains("venus");
	const bool defaultActor = !bossCue || (bossCue->at("id") == "actor" &&
		bossCue->at("asset").get_ref<const string&>().ends_with("/attack.png"));
	if (gate)
	{
		const auto& row = take.at("venus");
		const float age = float(tick - Value(row, "at")) + subframe / 3.f;
		Draw_VenusStage(s, row, age, *draw, origin, w / 1280.f, onBoss, defaultActor, onField);
	}

	const auto key = Player_SkillKey(take);
	const auto& actionId = take.at("id").get_ref<const string&>();
	const auto* skill = key.empty() ? nullptr : Find_Track(take, "skill");
	const auto drawSkill = [&](bool ground)
	{
		if (!skill || skill->at("asset") != key || !Active(*skill, tick) || skill->contains("options") ||
			(skill->at("kind") != "cinematic" && skill->at("kind") != "effect"))
		{
			return false;
		}
		const bool cut = skill->at("kind") == "cinematic";
		const ImVec2 shift{scale * (Value(*skill, "x") - (cut ? 320 : 395)),
			scale * (Value(*skill, "y") - (cut ? 180 : 240))};
		const ImVec2 placement{origin.x + shift.x, origin.y + shift.y};
		return Draw_SkillEffectFrame(s, *draw, actionId, (tick - Value(*skill, "start")) * 3 + subframe, placement,
			w / 1280.f, ground, onField ? shift : placement, onField ? 1.f : w / 1280.f);
	};

	for (const char* layer : {"scene", "actor", "effect", "cinematic", "collider", "stage"})
	{
		if (skill && string_view(layer) == "actor")
		{
			drawSkill(true);
		}
		// 게임 레벨이 이미 그린 배경과 배우는 유지한다. 시퀀서의 기준점 (320,250)은
		// 640×360 편집 화면에서 보스의 발이다. 같은 오프셋을 실제 보스 위치에 붙인다.
		if (((onBoss || onField) && string_view(layer) == "scene") || (onBoss && string_view(layer) == "actor"))
		{
			continue;
		}

		for (const auto& cue : take.at("tracks"))
		{
			const bool playerArea = cue.at("kind") == "collider" && !key.empty();
			const bool selectedArea = playerArea && preview && cue.at("id") == selected;
			if (cue.at("kind") != layer || (!selectedArea && !Active(cue, tick)) || cue.contains("options"))
			{
				continue;
			}

			ImVec2 center{origin.x + scale * Value(cue, "x"), origin.y + scale * Value(cue, "y")};

			if (onBoss && string_view(layer) != "cinematic")
			{
				center.x += s.commands.bossX - scale * 320.f;
				center.y += s.commands.bossY - scale * 250.f;
			}

			const float size = scale * Value(cue, "size");
			const auto kind = cue.at("kind").get<string>();

			if ((gate && defaultActor && &cue == bossCue) || (bossCue && &cue != bossCue && Is_BossAnimation(cue)))
			{
				continue;
			}

			if (&cue == bossCue && s.raids && cue.at("asset") == "motion/warden" &&
				!s.raids->bosses.at(bossIndex).bFieldActor)
			{
				Draw_BossSample(s, draw, cue, center, size, tick, bossIndex);
			}
			else if ((onField || !key.empty()) && kind == "actor")
			{
				const auto& asset = cue.at("asset").get_ref<const string&>();
				const int elapsed = tick - Value(cue, "start");
				const int ticks = Value(cue, "end") - Value(cue, "start");
				const bool cast = !key.empty() && cue.at("id") == "actor" &&
					(!cue.contains("castMotion") || cue.at("castMotion") == asset);
				// 접속 중에는 실제 장비와 이동을 포함한 Compose를 사용한다. 직접 교체한 클립도 보존한다.
				if (cast && (Draw_SkillPose(s, *draw, actionId, elapsed * 3 + subframe, ticks, center, size / 260.f) ||
					Draw_SkillMotion(s, *draw, actionId, asset, elapsed + subframe / 3.f, ticks, center, size / 260.f)))
				{
					continue;
				}
				Draw_FieldMotion(s, *draw, asset, double(elapsed) / Dnf::TicksPerSecond, center, size);
			}
			else if (playerArea)
			{
				Draw_PlayerQuad(take, cue, draw, origin, scale, tick);
			}
			else if (&cue == skill && drawSkill(false))
			{
				continue;
			}
			else if (kind == "collider")
			{
				// 관문은 패턴 표에서 여러 위치와 안전 영역을 따로 계산한다.
				if (gate && cue.at("role") == "hitbox")
				{
					continue;
				}
				Draw_Collider(draw, cue, center, scale,
					(preview || cursor.highlightCollider) && cue.at("id") == selected);
			}
			else if (kind == "stage")
			{
				continue;
			}
			else
			{
				const bool wide = kind == "scene" || kind == "cinematic";
				const float viewHeight = wide ? size * 9.f / 16.f : size;

				DrawAssetAt(s, cue.at("asset"), (tick - Value(cue, "start") + subframe / 3.) / Dnf::TicksPerSecond,
							{center.x - size / 2, center.y - viewHeight / 2}, {size, viewHeight}, w / 1280.f, draw);
			}
		}
	}

	draw->PopClipRect();
}

// 클립은 원래 FPS로, 스킬은 실제 전투 합성의 60Hz 표본으로 확인한다.
// 판정 미리보기에는 같은 액션을 빌리되 별도 시각을 넘겨 선택·저장·서버 실행을 건드리지 않는다.
static bool Draw_SourcePreview(Studio& s, const Json& take, ImDrawList& draw, ImVec2 feet, float zoom, bool field)
{
	const auto& p = sourcePreview;
	if (p.kind.empty() || p.action != s.selectedAction || p.document.lock() != s.resourceIndex)
	{
		return false;
	}
	const double seconds = p.elapsed;
	const ImVec2 origin{feet.x - 640.f * zoom, feet.y - 480.f * zoom};
	if (p.kind == "stage" || p.kind == "collider")
	{
		const auto* box = Find_Track(take, p.id);
		if (!box)
		{
			return false;
		}
		DrawComposition(s, take, &draw, origin, 1280.f * zoom, false, field, box);
	}
	else if (p.kind == "action")
	{
		DrawComposition(s, p.take, &draw, origin, 1280.f * zoom, false, field, nullptr,
			int(seconds * Dnf::TicksPerSecond * 3));
	}
	else if (p.kind == "actor")
	{
		Draw_FieldMotion(s, draw, p.id, seconds, feet, 260.f * zoom);
	}
	else
	{
		const int frame = int(seconds * EFFECT_PREVIEW_FPS);
		if (!p.skill.empty() && Draw_SkillEffectFrame(s, draw, p.skill, frame, origin, zoom, true, origin, zoom))
		{
			Draw_SkillEffectFrame(s, draw, p.skill, frame, origin, zoom, false, origin, zoom);
			return true;
		}
		const bool wide = p.kind == "scene" || p.kind == "cinematic";
		const float width = (wide ? 480.f : 300.f) * zoom;
		const float height = wide ? width * 9.f / 16.f : width;
		DrawAssetAt(s, p.id, seconds, {feet.x - width * .5f, feet.y - height * .75f}, {width, height}, zoom, &draw);
	}
	return true;
}

void DrawClientSequence(Studio& s, ImDrawList& draw)
{
	if (cursor.finished)
	{
		return;
	}
	const auto& windows = s.windows;
	const auto* take = Selected_Action(s);
	const bool harbor = Shared::Find_HarborPattern(s.selectedAction) != nullptr;
	if (harbor && !sourcePreview.kind.empty())
	{
		take = &sourcePreview.take;
	}
	if (windows.clientConnected)
	{
		const auto view = Read_FieldView();
		if (!view || !windows.clientPreview)
		{
			return;
		}
		const auto& camera = view->pLevel->Get_FieldCamera();
		const auto player = camera.World_ToCanvas(view->vFeet);
		const float zoom = camera.Get_Zoom();
		const auto feet = Preview_Feet(player, zoom);
		if (take && Draw_SourcePreview(s, *take, draw, {feet.x, feet.y}, zoom, true))
		{
			return;
		}
		if (harbor)
		{
			Draw_ShowcaseOutput(s, draw);
			return;
		}
		if (!take || (s.page == TOOL_PAGE::ACTION && !windows.bActionNearPlayer))
		{
			return;
		}

		if (s.page == TOOL_PAGE::BOSS)
		{
			if (s.commands.mode == RAID_PLAY::PATTERN || s.commands.mode == RAID_PLAY::COMPLETE)
			{
				return;
			}
			if (s.commands.current == Client::LEVEL::RAID && s.commands.mode == RAID_PLAY::PREVIEW &&
				take->at("patternId") == s.commands.patternId)
			{
				DrawComposition(s, *take, &draw, {}, 1280.f, true);
				return;
			}
			// 미리보기에는 현재 월드의 카메라만 빌린다. 실습 서버로 바꾸거나 맵을 그리지 않는다.
			const auto origin = camera.World_ToCanvas({});
			DrawComposition(s, *take, &draw, {origin.x, origin.y}, 1280.f * zoom, false, true);
			return;
		}
		DrawComposition(s, *take, &draw, {feet.x - 640.f * zoom, feet.y - 480.f * zoom}, 1280.f * zoom, false, true);
		return;
	}

	// WARP에서만 별도 게임 표면을 채운다. 실행 중인 클라이언트는 여기까지 내려오지 않는다.
	if (take && Draw_SourcePreview(s, *take, draw, {640.f, 480.f}, 1.f, false))
	{
		return;
	}
	else if (harbor)
	{
		Draw_ShowcaseOutput(s, draw);
	}
	else if (take)
	{
		DrawComposition(s, *take, &draw, {}, 1280.f);
	}
}

static void DrawPreview(Studio& s, const Json& take)
{
	const auto avail = ImGui::GetContentRegionAvail();

	if (avail.x < 1.f || avail.y < 1.f)
	{
		return;
	}

	const float w = clamp(min(avail.x, avail.y * 16.f / 9.f), 1.f, 2000.f);
	const float scale = w / 640.f, h = 360.f * scale;
	ImVec2 origin = ImGui::GetCursorScreenPos();
	origin.x += max(0.f, (avail.x - w) * .5f);
	origin.y += max(0.f, (avail.y - h) * .5f);
	auto& draw = *ImGui::GetWindowDrawList();
	const ImVec2 bottom{origin.x + w, origin.y + h};
	draw.PushClipRect(origin, bottom, true);
	draw.AddRectFilled(origin, bottom, IM_COL32(14, 19, 26, 255));
	if (!cursor.finished && !Draw_SourcePreview(s, take, draw, {origin.x + 320.f * scale, origin.y + 240.f * scale}, scale * .5f, false))
	{
		DrawComposition(s, take, &draw, origin, w);
	}
	draw.PopClipRect();
	MarkPreview(s, origin, {w, h});
	ImGui::Dummy(avail);
}

static string OwnerLabel(const string& id, const Json& first)
{
	if (const char* name = OwnerName(id))
	{
		return name;
	}

	if (id == "monster/crab")
	{
		return "고블린";
	}

	if (id == "monster/wisp")
	{
		return "고블린 궁수";
	}

	if (id.starts_with("world/"))
	{
		const auto& name = first.at("name").get_ref<const string&>();

		return name.substr(0, name.find(" · "));
	}

	return id;
}

// 캐릭터와 보스는 주체별, 몬스터와 마을 배치는 같은 World Object 아래에서 지역별로 찾는다.
static string_view ActionGroup(const string& owner)
{
	if (owner.starts_with("boss/"))
	{
		return "Boss";
	}

	if (owner.starts_with("character/"))
	{
		return "Character";
	}

	if (owner.starts_with("monster/") || owner.starts_with("object/") || owner.starts_with("world/"))
	{
		return "Object";
	}

	return "All";
}

static bool In_Region(const Json& map, const string& region, const string& owner)
{
	if (owner.starts_with("world/" + region + "/") || owner.starts_with("object/" + region + "/"))
	{
		return true;
	}

	const auto& spawns = map.at("spawns");
	return owner.starts_with("monster/") && any_of(spawns.begin(), spawns.end(), [&](const Json& spawn)
	{
		return spawn.at("kind") == owner.substr(8);
	});
}

static bool MatchesAction(const Studio& s, const Json& action, string_view group)
{
	const auto& owner = action.at("owner").get_ref<const string&>();

	if (!s.ownerFilter.empty() && s.ownerFilter != owner)
	{
		return false;
	}

	if (group == "Sequence")
	{
		// 컷인을 원래 액션에서 직접 연다. 편집용 두 번째 사본을 만들지 않는다.
		const auto& tracks = action.at("tracks");
		return any_of(tracks.begin(), tracks.end(), [](const Json& cue) { return cue.at("kind") == "cinematic"; });
	}
	if (group == "Object" && !cursor.region.empty())
	{
		const auto& maps = s.game.at("maps");
		return maps.contains(cursor.region) && In_Region(maps.at(cursor.region), cursor.region, owner);
	}

	return group == "All" || ActionGroup(owner) == group;
}

// 액션 문서에 없는 관문별 패턴과 연습용 초안도 같은 목록에서 찾는다.
static bool Matches_BossRegion(int index)
{
	using Category = COMPOSITION_CATEGORY;
	const auto category = Boss_Category(raidBosses.at(index).boss);
	if (cursor.region == "michaela")
	{
		return category == Category::BOSS_MICHAELA;
	}
	if (cursor.region == "venus")
	{
		return category == Category::BOSS_VENUS && (!cursor.floor || cursor.floor == index);
	}
	return cursor.region != "harbor" && cursor.region != "paradox";
}

// 관문 선택은 편집 대상을 바꾼다. 로컬 판정은 별도 명령으로만 요청한다.
static int Draw_PatternTree(Studio& s, bool filtered = false)
{
	int shown = 0;

	for (int boss = 0; boss < int(raidBosses.size()); ++boss)
	{
		if (filtered && !Matches_BossRegion(boss))
		{
			continue;
		}
		const auto& target = raidBosses[boss];
		map<int, vector<const Json*>> phases;
		int count = 0;

		for (const auto* take : RaidPatterns(s, boss))
		{
			const int phase = take->contains("venus") ? Value(take->at("venus"), "phase") : 0;
			if (cursor.search[0] && string_view(target.title).find(cursor.search) == string_view::npos &&
				take->at("name").get_ref<const string&>().find(cursor.search) == string::npos &&
				take->at("id").get_ref<const string&>().find(cursor.search) == string::npos &&
				take->at("patternId").get_ref<const string&>().find(cursor.search) == string::npos)
			{
				continue;
			}

			phases[IsRaidDraft(*take) ? -1 : phase].push_back(take);
			++count;
		}

		if (!count)
		{
			continue;
		}

		shown += count;
		if (cursor.search[0] || (s.page == TOOL_PAGE::BOSS && boss == s.commands.bossIndex && cursor.action != s.selectedAction))
		{
			ImGui::SetNextItemOpen(true);
		}

		if (!ImGui::TreeNodeEx(target.owner, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth,
			"%s  (%d)", target.shortcut, count))
		{
			continue;
		}

		for (const auto& [phase, patterns] : phases)
		{
			if (phase != 0)
			{
				const string title = phase < 0 ? "Editor Draft" : format("{}페이즈", phase);
				if (cursor.search[0])
				{
					ImGui::SetNextItemOpen(true);
				}

				if (!ImGui::TreeNodeEx(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth))
				{
					continue;
				}
			}

			for (const auto* take : patterns)
			{
				const auto& id = take->at("id").get_ref<const string&>();
				const auto& name = take->at("name").get_ref<const string&>();
				ImGui::PushID(id.c_str());
				if (ImGui::Selectable(name.c_str(), s.selectedAction == id))
				{
					s.commands.bossIndex = boss;
					s.page = TOOL_PAGE::BOSS;
					s.ownerFilter = target.owner;
					s.selectedAction = id;
					ShowPanel(s, PANEL::TIMELINE);
				}

				if (s.selectedAction == id && cursor.action != id)
				{
					ImGui::SetScrollHereY(.4f);
				}
				ImGui::SetItemTooltip("%s\n%s  ·  %d ms  ·  %zu boxes", name.c_str(), id.c_str(),
					CompositionTimeline::Milliseconds(Value(*take, "duration")), take->at("tracks").size());
				ImGui::PopID();
			}

			if (phase != 0)
			{
				ImGui::TreePop();
			}
		}

		ImGui::TreePop();
	}

	return shown;
}

// 액션 이름과 파일 순서는 키 배치와 다를 수 있다. 양쪽 목록은 Effect Tool의 실제 슬롯을
// 액션 ID로 연결한다. 같은 슬롯의 두 번째 동작부터는 별도 분기로 표시한다.
struct ACTION_SKILL
{
	string title, key, effect;
	size_t order;
	bool branch;
};
using ACTION_SKILLS = map<string, ACTION_SKILL>;

static const ACTION_SKILLS& Read_ActionSkills(const Studio& s)
{
	// 목록과 Animation 탭이 같은 프레임에 같은 직업의 키 표를 두 번 만들지 않는다.
	static weak_ptr<ResourceIndex> document;
	static int frame = -1;
	static ACTION_SKILLS skills;
	if (frame == ImGui::GetFrameCount() && document.lock() == s.resourceIndex)
	{
		return skills;
	}
	frame = ImGui::GetFrameCount();
	document = s.resourceIndex;
	skills.clear();
	set<pair<int, int>> slots;
	for (const auto& binding : Read_SkillBindings(s))
	{
		if (binding.action.empty())
		{
			continue;
		}
		const bool branch = !slots.emplace(binding.job, binding.slot).second;
		skills.emplace(binding.action, ACTION_SKILL{format("[{}] {}", binding.key, binding.name),
			binding.key, binding.effect, skills.size(), branch});
	}
	return skills;
}

static const ACTION_SKILL* Find_ActionSkill(const ACTION_SKILLS& skills, const Json& action)
{
	const auto it = skills.find(action.at("id").get_ref<const string&>());
	return it == skills.end() ? nullptr : &it->second;
}

static const string& Action_Title(const ACTION_SKILLS& skills, const Json& action)
{
	const auto* skill = Find_ActionSkill(skills, action);
	return skill ? skill->title : action.at("name").get_ref<const string&>();
}

static void Sort_ActionSkills(const ACTION_SKILLS& skills, vector<const Json*>& actions)
{
	const auto order = [&](const Json* action)
	{
		const auto* skill = Find_ActionSkill(skills, *action);
		return skill ? skill->order : skills.size();
	};
	stable_sort(actions.begin(), actions.end(), [&](const Json* a, const Json* b) { return order(a) < order(b); });
}

static void Draw_SkillSection(const ACTION_SKILLS& skills, const Json& action, int& previous)
{
	if (!action.at("owner").get_ref<const string&>().starts_with("character/"))
	{
		return;
	}
	const auto* skill = Find_ActionSkill(skills, action);
	const int section = !skill ? 2 : skill->branch ? 1 : 0;
	if (section != previous)
	{
		ImGui::SeparatorText(section == 0 ? "스킬" : section == 1 ? "스킬 분기" : "자세 · 기타");
		previous = section;
	}
}

static string Fold_ActionText(string text)
{
	for (auto& c : text)
	{
		if (c >= 'A' && c <= 'Z')
		{
			c = char(c - 'A' + 'a');
		}
	}
	return text;
}

static bool Matches_ActionSearch(const ACTION_SKILLS& skills, const Json& action, const char* query, bool animationOnly)
{
	if (!query[0])
	{
		return true;
	}
	const auto* skill = Find_ActionSkill(skills, action);
	const auto& owner = action.at("owner").get_ref<const string&>();
	string text = Action_Title(skills, action) + " " + OwnerLabel(owner, action) + " " + owner +
		" " + action.at("id").get_ref<const string&>() + " " + action.value("patternId", "");
	if (skill)
	{
		text += " " + skill->effect;
	}
	for (const auto& cue : action.at("tracks"))
	{
		if (!animationOnly || cue.at("kind") == "actor")
		{
			text += " " + cue.at("asset").get_ref<const string&>();
			// 기본 skill 배치의 예전 이름이 다른 키의 검색 결과에 다시 나오지 않게 한다.
			if (!animationOnly && (!skill || cue.at("id") != "skill"))
			{
				text += " " + cue.at("label").get_ref<const string&>();
			}
		}
	}
	text = Fold_ActionText(move(text));
	istringstream words{Fold_ActionText(query)};
	for (string word; words >> word;)
	{
		// 단일 키 Q, A 등은 경로에 우연히 포함된 알파벳과 구분한다.
		const bool key = (word.size() == 1 && word[0] >= 'a' && word[0] <= 'z') ||
			word == "ctrl" || word == "alt" || word == "space";
		if (key ? (!skill || Fold_ActionText(skill->key) != word) : text.find(word) == string::npos)
		{
			return false;
		}
	}
	return true;
}

static void DrawTree(Studio& s)
{
	map<string, map<string, vector<const Json*>>> groups;
	const bool all = cursor.group == "All" && s.ownerFilter.empty();
	const auto& skills = Read_ActionSkills(s);

	for (const auto& take : s.actions.at("actions"))
	{
		const string owner = take.at("owner"), type = owner.substr(0, owner.find('/'));

		if (!MatchesAction(s, take, cursor.group) || (all && type == "boss" && take.at("patternId") != ""))
		{
			continue;
		}

		if (!Matches_ActionSearch(skills, take, cursor.search, false))
		{
			continue;
		}

		groups[type][owner].push_back(&take);
	}

	const int patterns = all ? Draw_PatternTree(s) : 0;
	if (groups.empty() && !patterns && !all && cursor.group != "Sequence")
	{
		ImGui::TextDisabled("일치하는 액션이 없습니다.");
	}

	for (auto& [type, owners] : groups)
	{
		const char* title = type == "boss"		? "보스"
							: type == "world" || type == "object" ? "월드 오브젝트"
							: type == "monster" ? "몬스터"
												: "캐릭터";

		if (cursor.search[0])
		{
			ImGui::SetNextItemOpen(true);
		}

		if (!ImGui::TreeNodeEx(title, ImGuiTreeNodeFlags_DefaultOpen))
		{
			continue;
		}

		for (auto& [owner, actions] : owners)
		{
			if (cursor.search[0])
			{
				ImGui::SetNextItemOpen(true);
			}

			if (!ImGui::TreeNodeEx(owner.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth,
				"%s  (%zu)", OwnerLabel(owner, *actions.front()).c_str(), actions.size()))
			{
				continue;
			}

			if (type == "character")
			{
				Sort_ActionSkills(skills, actions);
			}
			int section = -1;
			for (auto* action : actions)
			{
				const string id = action->at("id");
				Draw_SkillSection(skills, *action, section);
				ImGui::PushID(id.c_str());

				if (ImGui::Selectable(Action_Title(skills, *action).c_str(), s.selectedAction == id))
				{
					s.selectedAction = id;
					if (cursor.group == "Sequence")
					{
						StopSequence();
						cursor.action = id;
						const auto& tracks = action->at("tracks");
						const auto cue = find_if(tracks.begin(), tracks.end(), [](const Json& item) { return item.at("kind") == "cinematic"; });
						if (cue != tracks.end())
						{
							Select_Cue(s, *action, *cue);
						}
					}
					ShowPanel(s, PANEL::TIMELINE);
				}

				ImGui::SetItemTooltip("%s  ·  %d ms  ·  %zu boxes", id.c_str(),
					CompositionTimeline::Milliseconds(Value(*action, "duration")), action->at("tracks").size());
				ImGui::PopID();
			}

			ImGui::TreePop();
		}

		ImGui::TreePop();
	}
}

static bool EditText(const char* label, Json& field)
{
	char text[256]{};
	const string previous = field.get<string>();

	if (previous.size() >= sizeof(text))
	{
		return false;
	}

	copy(previous.begin(), previous.end(), text);

	if (!ImGui::InputText(label, text, sizeof(text)) || !text[0])
	{
		return false;
	}

	field = string(text);

	return true;
}

static void ChangeAsset(Studio& s, Json& cue)
{
	const string kind = cue.at("kind");

	if (kind == "stage" || kind == "collider")
	{
		return;
	}

	const string current = cue.at("asset");
	const auto assign = [&](const string& asset)
	{
		if (kind == "actor" && cue.at("id") == "actor" && !cue.contains("castMotion") &&
			current.starts_with("motion/field/") && current != asset)
		{
			cue["castMotion"] = current;
		}
		cue["asset"] = asset;
	};
	const bool required = cue.at("role") == "warning" || cue.at("role") == "impact";
	const auto accepts = [&](const Asset& asset)
	{
		return CanPick(s, kind, asset) && (!required || BossEffect(s, asset.id));
	};
	const Asset* active = FindAsset(s, current);

	if (ImGui::BeginCombo("자원", active ? active->name.c_str() : current.c_str()))
	{
		for (const auto& a : s.assets)
		{
			if (!accepts(a))
			{
				continue;
			}

			ImGui::PushID(a.id.c_str());

			if (ImGui::Selectable(a.name.c_str(), a.id == current))
			{
				assign(a.id);
				Mark_ActionChanged(s);
				StopSequence();
			}

			ImGui::SetItemTooltip("%s\n%s", a.group.c_str(), a.id.c_str());
			ImGui::PopID();
		}

		ImGui::EndCombo();
	}

	ImGui::TextWrapped("%s", cue.at("asset").get_ref<const string&>().c_str());

	const Asset* selected = FindAsset(s, s.selectedAsset);

	if (selected && accepts(*selected) && ImGui::Button("리소스 트리의 선택 적용"))
	{
		assign(selected->id);
		Mark_ActionChanged(s);
		StopSequence();
	}

	const bool effect = kind == "effect" || kind == "cinematic";

	if (ImGui::Button(effect ? "이펙트 상세에서 보기" : "통합 리소스에서 보기"))
	{
		StopSequence();

		const string id = cue.at("asset");

		if (effect)
		{
			Open_EffectSource(s, id);
			return;
		}

		s.SelectAsset(id);
		s.resourceCategory = RESOURCE_GROUP::ALL;
		s.page = TOOL_PAGE::RESOURCES;
		s.effectsOnly = false;
	}
}

static string SelectedKind()
{
	if (cursor.kind == 0 && cursor.backdrop)
	{
		return "scene";
	}

	if (cursor.kind == 1 && cursor.cutin)
	{
		return "cinematic";
	}

	return lanes[cursor.kind].kind;
}

static void AddCue(Studio& s, Json& take)
{
	auto& tracks = take.at("tracks");

	if (tracks.size() >= 256)
	{
		s.status = "액션당 256개까지 배치할 수 있습니다.";
		return;
	}

	const string kind = SelectedKind();
	string resource;

	if (kind != "stage" && kind != "collider")
	{
		const Asset* selected = FindAsset(s, s.selectedAsset);

		if (selected && CanPick(s, kind, *selected))
		{
			resource = selected->id;
		}

		if (resource.empty())
		{
			s.status = "Composition Resources에서 현재 트랙에 사용할 원본을 먼저 선택하세요.";
			return;
		}
	}

	const string id = New_CueID(tracks, kind);
	const int tick = clamp(cursor.tick, 0, Value(take, "duration") - 1);
	const char* label = lanes[cursor.kind].label;

	if (kind == "scene")
	{
		label = "배경";
	}

	if (kind == "cinematic")
	{
		label = "컷인";
	}

	tracks.push_back({{"id", id},
					  {"kind", kind},
					  {"role", ""},
					  {"asset", resource},
					  {"label", label},
					  {"start", tick},
					  {"end", min(Value(take, "duration"), tick + 10)},
					  {"x", 320},
					  {"y", 180},
					  {"size", 100},
					  {"radius", 2.0},
					  {"damage", 0},
					  {"target", "all"}});

	if (kind == "collider" && !Player_SkillKey(take).empty())
	{
		tracks.back()["quad"] = Default_Quad();
	}
	else if (kind == "collider" && take.at("patternId") != "")
	{
		// 기존 판정의 수치는 초기값으로만 복사한다. Bind 전까지 새 박스는 미리보기다.
		if (const auto* current = Role(take, "hitbox", "collider"))
		{
			for (const char* key : {"radius", "damage", "target", "x", "y"})
			{
				tracks.back()[key] = current->at(key);
			}
		}
	}

	Select_Cue(s, take, tracks.back());
	Mark_ActionChanged(s);
	StopSequence();
}

// 편집 중인 베누스 사본이 있으면 저장본 대신 그 사본만 센다. 닫아 둔 관문의 배치도 삭제를 막는다.
template<class Visitor>
static void Visit_LogicBoxes(Studio& s, Visitor visit)
{
	const auto scan = [&](Json& action)
	{
		for (auto& cue : action.at("tracks"))
		{
			if (cue.contains("logicId"))
			{
				visit(action, cue);
			}
		}
	};
	for (auto* document : {&s.actions, &s.raidActions})
	{
		if (document->contains("actions"))
		{
			for (auto& action : document->at("actions"))
			{
				scan(action);
			}
		}
	}
	for (auto& action : s.venusActions)
	{
		if (!action.is_null())
		{
			scan(action);
		}
	}
	if (s.actions.contains("venusActions"))
	{
		for (auto& action : s.actions.at("venusActions"))
		{
			if (!s.venusActions.contains(action.at("id").get_ref<const string&>()))
			{
				scan(action);
			}
		}
	}
}

static int Logic_References(Studio& s, const string& id)
{
	int uses = 0;
	Visit_LogicBoxes(s, [&](const Json&, const Json& cue)
	{
		if (cue.at("logicId") == id)
		{
			++uses;
		}
	});
	for (const auto& logic : s.actions.at("logicCatalog"))
	{
		if (logic.at("resultId") == id)
		{
			++uses;
		}
	}
	return uses;
}

// 베누스는 관문과 페이즈마다 tide/sink가 반복되므로 다른 관문의 동명 패턴과 구분한다.
static string Logic_TemplateID(const Json& row)
{
	const auto& id = row.at("id").get_ref<const string&>();
	return row.contains("gate") ? format("venus.{}.{}.{}", Value(row, "gate"), Value(row, "phase"), id) : id;
}

static const Json* Find_LogicTemplate(const Studio& s, const string& id)
{
	for (const char* key : {"patterns", "venusPatterns"})
	{
		for (const auto& row : s.game.at(key))
		{
			if (Logic_TemplateID(row) == id)
			{
				return &row;
			}
		}
	}
	return nullptr;
}

static string Create_Logic(Studio& s, const string& name, const string& type, const string& templateId = {})
{
	if ((s.actions.contains("logicCatalog") && s.actions.at("logicCatalog").size() >= 256) ||
		!ValidPatternName(name) || find(logicTypes.begin(), logicTypes.end(), type) == logicTypes.end())
	{
		s.status = "Logic 이름은 1~32자, 전체 정의는 최대 256개입니다.";
		return {};
	}
	const string id = s.actions.contains("logicCatalog") ? New_CueID(s.actions.at("logicCatalog"), "logic") : "logic-1";
	Json logic = {{"id", id}, {"name", name}, {"type", type}, {"radius", 2.0},
		{"damage", 10}, {"target", "all"}, {"resultId", ""}};
	if (!templateId.empty())
	{
		const auto* source = Find_LogicTemplate(s, templateId);
		if (!source)
		{
			s.status = "선택한 보스 판정을 찾을 수 없습니다.";
			return {};
		}
		logic["sourcePatternId"] = templateId;
		logic["defaultTicks"] = source->value("logicDuration", 1);
		for (const char* field : {"radius", "damage", "target"})
		{
			logic[field] = source->at(field);
		}
	}
	if (!Valid_Logic(s, logic))
	{
		s.status = "선택한 원본의 시간과 판정 수치를 확인하세요.";
		return {};
	}
	s.actions["logicCatalog"].push_back(move(logic));
	s.dirtyActions = history.catalogChanged = true;
	s.status = "Logic을 만들었습니다. Append로 현재 틱에 배치하세요.";
	return id;
}

static bool Delete_Logic(Studio& s, const string& id)
{
	if (!Find_Logic(s, id) || Logic_References(s, id) != 0)
	{
		s.status = "배치와 Outcomes 연결을 해제한 뒤 삭제하세요.";
		return false;
	}
	auto& catalog = s.actions.at("logicCatalog");
	for (auto it = catalog.begin(); it != catalog.end(); ++it)
	{
		if (it->at("id") == id)
		{
			catalog.erase(it);
			s.dirtyActions = history.catalogChanged = true;
			s.status = "사용하지 않는 Logic을 삭제했습니다.";
			return true;
		}
	}
	return false;
}

static string Logic_Label(const Json& logic)
{
	return logic.at("name").get<string>() + " [" + logic.at("type").get<string>() + "]";
}

static bool Apply_LogicValues(Studio& s, const Json& values)
{
	const string id = values.at("id");
	if (!Valid_Logic(s, values) || !Find_Logic(s, id))
	{
		s.status = "이름·반경·피해량 또는 RESULT 연결을 확인하세요.";
		return false;
	}
	auto* definition = ById(s.actions.at("logicCatalog"), id);
	const bool renamed = definition->at("name") != values.at("name");
	*definition = values;
	// 배치의 시간·ID와 패턴 안의 역할은 유지한다. RESULT를 바꿨을 때는 이 결과를 쓰는 판정도 갱신한다.
	Visit_LogicBoxes(s, [&](Json& action, Json& cue)
	{
		const auto* logic = Find_Logic(s, cue.at("logicId"));
		if (!logic || (logic->at("id") != id && logic->at("resultId") != id))
		{
			return;
		}
		if (renamed && logic->at("id") == id)
		{
			cue["label"] = Logic_Label(*logic);
		}
		if (!renamed)
		{
			Copy_LogicValues(s, *logic, cue);
			if (cue.at("role") == "hit")
			{
				if (auto* area = Role(action, "hitbox", "collider"))
				{
					Copy_LogicValues(s, *logic, *area);
				}
			}
		}
		s.dirtyRaids |= IsRaidDraft(action);
	});
	s.dirtyActions = history.catalogChanged = true;
	s.status = renamed ? "Logic 이름을 변경했습니다." : "연결한 배치를 갱신했습니다. 게임 판정은 패턴별 Apply로 반영합니다.";
	return true;
}

static bool Append_Logic(Studio& s, Json& take, const string& id)
{
	const auto* logic = Find_Logic(s, id);
	if (!logic || take.at("tracks").size() >= 256)
	{
		s.status = "Logic을 선택하고 박스 수가 256개 미만인지 확인하세요.";
		return false;
	}
	cursor.kind = RowIndex("stage");
	AddCue(s, take);
	auto& cue = take.at("tracks").back();
	cue["logicId"] = id;
	cue["label"] = Logic_Label(*logic);
	const int length = logic->at("type") == "DURATION" ? logic->value("defaultTicks", int(Dnf::TicksPerSecond)) : 1;
	cue["end"] = min(Value(take, "duration"), Value(cue, "start") + length);
	Copy_LogicValues(s, *logic, cue);
	s.status = "Logic을 현재 틱에 배치했습니다. Box Detail에서 구간을 조절하세요.";
	return true;
}

// 패턴 하나가 같은 대상에게 줄 수 있는 피해는 한 번이다. 전조 종료, 타격 이펙트, 로직과 콜라이더가 서로 다른 틱에 남지 않게
// 사본에서 네 구간을 검증한다. 한 구간이라도 액션 끝을 넘으면 기존 박스와 서버 패턴을 모두 보존한다.
static bool Move_Strike(Json& take, int tick)
{
	Json next = take;
	Json* warn = Role(next, "warning", "effect");

	if (!warn || tick <= Value(*warn, "start"))
	{
		return false;
	}

	(*warn)["end"] = tick;

	for (const auto& role : {"impact", "hit", "hitbox"})
	{
		const char* kind = string_view(role) == "impact" ? "effect"
						   : string_view(role) == "hit"	 ? "stage"
														 : "collider";
		Json* cue = Role(next, role, kind);

		if (!cue)
		{
			return false;
		}

		int end = tick + Value(*cue, "end") - Value(*cue, "start");
		if (next.contains("venus") && string_view(role) == "impact")
		{
			const auto* logic = Role(next, "hit", "stage");
			if (!logic)
			{
				return false;
			}

			end = min(Value(next, "duration"), tick + max(8, Value(*logic, "end") - Value(*logic, "start")));
			if (auto* actor = ById(next.at("tracks"), "actor"))
			{
				(*actor)["start"] = warn->at("start");
				(*actor)["end"] = end;
			}
		}

		if (end > Value(next, "duration"))
		{
			return false;
		}

		(*cue)["start"] = tick;
		(*cue)["end"] = end;
	}

	take.swap(next);

	return true;
}

// 연결된 박스의 시작을 옮기면 네 역할의 타격 틱도 함께 이동한다.
// 그룹 이동은 모두 범위에 들어온 경우에만 적용한다. 입력 중인 원본 주소는 교체하지 않는다.
static bool Edit_Interval(const Studio& s, Json& take, const string& id, int start, int end,
						  const set<string>& moving, string& reason)
{
	Json next = take;
	auto& tracks = next.at("tracks");
	const auto* selected = ById(tracks, id);

	if (!selected || start < 0 || end <= start || end > Value(next, "duration"))
	{
		reason = "박스는 액션 안에서 한 틱 이상 유지해야 합니다.";
		return false;
	}

	const int shift = start - Value(*selected, "start");
	// 같은 타격에 묶인 두 박스의 양끝은 함께 움직인다. Ungroup하면 겹치는 시간을 독립적으로 조정한다.
	const auto group = selected->value("group", "");
	string partner;
	if (!group.empty() && (selected->contains("colliderId") || selected->contains("quad")))
	{
		for (const auto& other : tracks)
		{
			if (other.value("group", "") == group &&
				(other.value("colliderId", "") == id || selected->value("colliderId", "") == other.at("id").get_ref<const string&>()) &&
				other.at("start") == selected->at("start") && other.at("end") == selected->at("end"))
			{
				partner = other.at("id");
				break;
			}
		}
	}
	int hit = -1, length = 0;

	for (auto& box : tracks)
	{
		const auto& key = box.at("id").get_ref<const string&>();

		if (key != id && key != partner && !moving.contains(key))
		{
			continue;
		}

		const int a = key == id ? start : Value(box, "start") + shift;
		const int b = key == id || key == partner ? end : Value(box, "end") + shift;

		if (a < 0 || b > Value(next, "duration"))
		{
			reason = "선택한 그룹이 액션 범위를 벗어나 이동을 취소했습니다.";
			return false;
		}

		box["start"] = a;
		box["end"] = b;
		if (box.contains("colliderId") && !Check_HitLogic(s, box, reason))
		{
			return false;
		}

		const auto& role = box.at("role");

		if (next.at("patternId") == "" || role == "")
		{
			continue;
		}

		hit = role == "warning" ? b : a;

		if (role == "hit" || role == "hitbox")
		{
			length = b - a;
		}
	}

	if (hit >= 0)
	{
		if (length > 0)
		{
			for (auto& box : tracks)
			{
				if (box.at("role") == "hit" || box.at("role") == "hitbox")
				{
					box["start"] = hit;
					box["end"] = hit + length;
				}
			}
		}

		if (!Move_Strike(next, hit))
		{
			reason = "전조, 타격 연출, 판정의 길이를 액션 안에 맞추세요.";
			return false;
		}

		BOSS_PATTERN_EDIT edit;

		if (!Read_BossTiming(next, Pattern_Period(s, next), edit, reason) ||
			!Check_HitLogic(s, *Role(next, "hit", "stage"), reason))
		{
			return false;
		}
	}

	for (size_t i = 0; i < take.at("tracks").size(); ++i)
	{
		auto& box = take.at("tracks").at(i);
		const auto& replacement = next.at("tracks").at(i);
		box["start"] = replacement.at("start");
		box["end"] = replacement.at("end");
	}

	return true;
}

// 그룹의 Logic과 Collider가 한 쌍이면 복제한 상자끼리 함께 연결한다.
// 한쪽만 선택한 경우에는 기존 상대를 유지한다. Logic은 시간, Collider는 판정 수치를 제공한다.
static bool Bind_ServerHit(const Studio& s, Json& take, const string& cueId, string& reason)
{
	Json next = take;
	Json* selected = ById(next.at("tracks"), cueId);
	Json* previous = Role(next, "hit", "stage");
	Json* hitbox = Role(next, "hitbox", "collider");

	if (next.at("patternId") == "" || !selected || !previous || !hitbox ||
		(selected->at("kind") != "stage" && selected->at("kind") != "collider"))
	{
		reason = "보스의 hit와 hitbox가 있는 패턴에서 Logic 또는 Collider를 선택하세요.";
		return false;
	}

	Json* logic = selected->at("kind") == "stage" ? selected : nullptr;
	Json* area = selected->at("kind") == "collider" ? selected : nullptr;
	const string group = selected->value("group", "");

	if (!group.empty())
	{
		for (auto& member : next.at("tracks"))
		{
			if (&member == selected || member.value("group", "") != group ||
				(member.at("kind") != "stage" && member.at("kind") != "collider"))
			{
				continue;
			}

			auto& partner = member.at("kind") == "stage" ? logic : area;

			if (partner)
			{
				reason = "하나의 판정 그룹에는 Logic과 Collider를 한 개씩 지정하세요.";
				return false;
			}

			partner = &member;
		}
	}

	logic = logic ? logic : previous;
	area = area ? area : hitbox;
	if (!Check_HitLogic(s, *logic, reason))
	{
		return false;
	}
	if (const auto* definition = Find_Logic(s, logic->value("logicId", "")))
	{
		Copy_LogicValues(s, *definition, *area);
	}

	const int start = Value(*logic, "start");
	const int end = Value(*logic, "end");
	(*previous)["role"] = "";
	(*hitbox)["role"] = "";
	(*logic)["role"] = "hit";
	(*area)["role"] = "hitbox";
	(*area)["start"] = start;
	(*area)["end"] = end;

	if (!Move_Strike(next, start))
	{
		reason = "Logic 시작을 전조 시작 뒤에 두고 타격 연출이 액션 안에서 끝나게 하세요.";
		return false;
	}

	BOSS_PATTERN_EDIT edit;

	if (!Read_BossAction(s, next, Pattern_Period(s, take), edit, reason))
	{
		return false;
	}

	take.at("tracks").swap(next.at("tracks"));

	return true;
}

// 복제하거나 추가한 이펙트의 구간을 기준으로 기존 역할만 옮긴다. 교체한 원본 박스는 삭제하지 않는다.
// 전조는 종료 틱으로, 타격은 시작 틱으로 나머지 세 박스를 이동시킨다.
static bool Bind_BossEffect(const Studio& s, Json& take, const string& cueId, const char* role, string& reason)
{
	Json next = take;
	auto* selected = ById(next.at("tracks"), cueId);
	auto* previous = Role(next, role, "effect");
	const bool warning = string_view(role) == "warning";

	if ((!warning && string_view(role) != "impact") || next.at("patternId") == "" ||
		!previous || !selected || selected->at("kind") != "effect" || selected->at("role") != "" ||
		!BossEffect(s, selected->at("asset")))
	{
		reason = "역할이 비어 있는 boss 분류의 이펙트를 선택하세요.";
		return false;
	}

	(*previous)["role"] = "";
	(*selected)["role"] = role;

	const int tick = Value(*selected, warning ? "end" : "start");

	if (!Move_Strike(next, tick))
	{
		reason = "전조를 한 틱 이상 유지하고 타격과 판정이 액션 안에서 끝나게 하세요.";
		return false;
	}

	BOSS_PATTERN_EDIT edit;

	if (!Read_BossAction(s, next, Pattern_Period(s, take), edit, reason))
	{
		return false;
	}

	take.at("tracks").swap(next.at("tracks"));

	return true;
}

// Add / Append는 미리보기 박스만 만든다. 서버 연결은 이 버튼으로 명시한 경우에만 바꾼다.
static void Draw_LogicBinding(Studio& s, Json& take)
{
	if (take.at("patternId") == "")
	{
		return;
	}

	const auto* selected = ById(take.at("tracks"), cursor.cue);

	if (selected && selected->at("kind") == "effect" && selected->at("role") == "")
	{
		if (take.contains("venus"))
		{
			ImGui::TextWrapped("고유 전조·타격은 관문별 시트를 사용합니다. 추가 효과는 이 화면에서만 재생됩니다.");
			return;
		}

		if (!BossEffect(s, selected->at("asset")))
		{
			ImGui::TextWrapped("전조와 타격에 연결하려면 boss 분류의 이펙트를 고르세요.");
			return;
		}

		const bool warning = ImGui::Button("Bind Warning");
		ImGui::SetItemTooltip("선택한 전조의 종료에 타격과 판정 시작을 맞춥니다.");
		ImGui::SameLine();

		const bool impact = ImGui::Button("Bind Impact");
		ImGui::SetItemTooltip("선택한 타격의 시작에 전조 종료와 판정 시작을 맞춥니다.");

		if ((warning || impact) && Bind_BossEffect(s, take, cursor.cue, warning ? "warning" : "impact", s.status))
		{
			StopSequence();
			Mark_ActionChanged(s);
			cursor.tick = Value(*ById(take.at("tracks"), cursor.cue), "start");
			s.status = "새 이펙트를 패턴에 연결했습니다. 이전 박스는 미리보기로 남습니다.";
		}

		return;
	}

	if (!selected || (selected->at("kind") != "stage" && selected->at("kind") != "collider"))
	{
		return;
	}

	const bool logic = selected->at("kind") == "stage";
	bool bound = selected->at("role") == (logic ? "hit" : "hitbox");
	const char* button = logic ? (bound ? "Sync Server Hit" : "Bind Server Hit")
							   : (bound ? "Sync Collider" : "Bind Collider");

	if (ImGui::Button(button))
	{
		if (Bind_ServerHit(s, take, cursor.cue, s.status))
		{
			Mark_ActionChanged(s);
			StopSequence();
			selected = ById(take.at("tracks"), cursor.cue);
			cursor.tick = Value(*selected, "start");
			bound = true;
			s.status = "서버 판정 구간을 연결했습니다. Play Pattern으로 확인하세요.";
		}
	}

	ImGui::SetItemTooltip("Logic의 시간과 Collider의 반경·피해를 연결합니다. 그룹에 둘 다 있으면 한 쌍으로 바꿉니다.");
	ImGui::TextWrapped("%s  [%d, %d)", bound ? "패턴 판정" : "미리보기",
		Value(*selected, "start"), Value(*selected, "end"));

	if (!bound)
	{
		ImGui::TextWrapped("연결하면 기존 판정은 미리보기로 남습니다. 패턴당 판정 한 개를 사용합니다.");
	}
}

static const char* Box_Scope(const Json& take, const Json& cue)
{
	const auto& role = cue.at("role");

	if (take.at("patternId") != "" && role != "")
	{
		if (IsRaidDraft(take))
		{
			return "LOCAL · 관문 연습";
		}

		return role == "hit" || role == "hitbox" ? "SERVER · 패턴 판정" : "BOTH · 전조 / 타격";
	}

	if (cue.contains("colliderId") || (cue.contains("quad") &&
		any_of(take.at("tracks").begin(), take.at("tracks").end(), [&](const Json& item)
		{
			return item.contains("colliderId") && item.at("colliderId") == cue.at("id");
		})))
	{
		return "PvE · 스킬 판정";
	}
	if (cue.at("kind") == "stage" || cue.at("kind") == "collider")
	{
		return "PREVIEW · 미연결";
	}

	// Client의 Read_CueKind에서 실제로 읽는 종류만 실행용으로 표시한다.
	if (cue.at("kind") == "sound")
	{
		return IsRaidDraft(take) ? "LOCAL · 관문 소리" : "CLIENT · 소리";
	}

	if (take.at("id") == "breaker.neo" &&
		(role == "backdrop" || cue.at("kind") == "effect" || cue.at("kind") == "cinematic"))
	{
		return "CLIENT · 진 각성";
	}

	return "PREVIEW · 연출";
}

// 두 입력 경로 모두 마지막 배치가 잘리지 않는 범위에서만 길이를 바꾼다.
static bool Apply_SequenceLength(Studio& s, Json& take, int ticks)
{
	int minimum = take.contains("venus") ? 10 : 1;
	for (const auto& cue : take.at("tracks"))
	{
		minimum = max(minimum, Value(cue, "end"));
	}

	const int maximum = take.contains("venus") ? 1200 : 12000;
	if (ticks < minimum || ticks > maximum)
	{
		s.status = format("전체 길이는 마지막 박스를 포함해 {}~{} ms까지 설정할 수 있습니다.",
			CompositionTimeline::Milliseconds(minimum), CompositionTimeline::Milliseconds(maximum));
		return false;
	}

	if (ticks != Value(take, "duration"))
	{
		StopSequence();
		take["duration"] = ticks;
		cursor.tick = min(cursor.tick, ticks - 1);
		Mark_ActionChanged(s);
		s.status = format("전체 길이를 {} ms로 변경했습니다.", CompositionTimeline::Milliseconds(ticks));
	}
	return true;
}

static void Draw_ActionSettings(Studio& s, Json& take)
{
	if (EditText("액션 이름", take.at("name")))
	{
		Mark_ActionChanged(s);
	}

	const string patternId = take.at("patternId");

	if (!patternId.empty())
	{
		const Json* pattern = Game_Pattern(s, take);

		if (pattern)
		{
			ImGui::TextWrapped("서버 패턴  %s (%s)", pattern->at("name").get_ref<const string&>().c_str(),
							   patternId.c_str());
		}
	}

	int duration = Value(take, "duration");
	if (ImGui::InputInt("총 틱", &duration))
	{
		Apply_SequenceLength(s, take, duration);
	}
}

static void Draw_VenusOptions(Json& options)
{
	bool boss = options.at("anchor") == "boss";
	bool once = options.at("once");
	int xy[2] = {Value(options, "x"), Value(options, "y")};
	int size = Value(options, "size");
	float alpha = options.at("alpha");

	if (ImGui::Checkbox("보스 위치 기준", &boss))
	{
		options["anchor"] = boss ? "boss" : "target";
	}

	if (ImGui::DragInt2("위치 (px)", xy, 1.f, -1280, 1280, "%d", ImGuiSliderFlags_AlwaysClamp))
	{
		options["x"] = xy[0];
		options["y"] = xy[1];
	}

	if (ImGui::DragInt("표시 크기", &size, 1.f, 8, 1024, "%d", ImGuiSliderFlags_AlwaysClamp))
	{
		options["size"] = size;
	}

	if (ImGui::SliderFloat("불투명도", &alpha, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
	{
		options["alpha"] = alpha;
	}

	if (ImGui::Checkbox("첫 원에만 표시", &once))
	{
		options["once"] = once;
	}
}

static void Delete_Boxes(Studio& s, Json& take, const set<string>& selection)
{
	auto& tracks = take.at("tracks");
	map<string, size_t> remaining;
	for (const auto& box : tracks)
	{
		if (selection.contains(box.at("id").get_ref<const string&>()))
		{
			if (take.at("patternId") != "" && box.at("role") != "")
			{
				s.status = "서버 판정에 연결된 필수 박스를 포함해 삭제할 수 없습니다.";
				return;
			}
		}
		else
		{
			const auto anchor = box.contains("quad") ? box.at("quad").value("anchor", "") : "";
			if (selection.contains(box.value("colliderId", "")) ||
				(anchor.starts_with("cue:") && selection.contains(anchor.substr(4))))
			{
				s.status = "연결된 Logic 또는 Collider를 같이 선택하거나 연결을 먼저 해제하세요.";
				return;
			}
			if (box.contains("group"))
			{
				++remaining[box.at("group").get_ref<const string&>()];
			}
		}
	}

	for (auto it = tracks.begin(); it != tracks.end();)
	{
		if (selection.contains(it->at("id").get_ref<const string&>()))
		{
			it = tracks.erase(it);
			continue;
		}
		if (it->contains("group") && remaining.at(it->at("group").get_ref<const string&>()) == 1)
		{
			it->erase("group");
		}
		++it;
	}

	cursor.cue.clear();
	cursor.selection.clear();
	Mark_ActionChanged(s);
	StopSequence();
}

// 사용자 입력은 ms, 저장 구간은 [시작 틱, 종료 틱)이다. 드래그와 같은 검사를 통과해야 시간을 바꾼다.
static bool Apply_LogicWindow(Studio& s, Json& take, const string& id, int startMs, int lifetimeMs)
{
	const auto* cue = ById(take.at("tracks"), id);
	const int durationMs = CompositionTimeline::Milliseconds(Value(take, "duration"));
	if (!cue || cue->at("kind") != "stage" || startMs < 0 || startMs >= durationMs ||
		lifetimeMs <= 0 || lifetimeMs > durationMs - startMs)
	{
		s.status = "시작과 지속 시간을 액션 범위 안에 지정하세요.";
		return false;
	}
	const int step = Dnf::MillisecondsPerTick;
	const int start = (startMs + step / 2) / step;
	const int length = max(1, (lifetimeMs + step / 2) / step);
	if (!Edit_Interval(s, take, id, start, start + length, {}, s.status))
	{
		return false;
	}
	StopSequence();
	cursor.tick = start;
	Mark_ActionChanged(s);
	s.status = format("Logic 구간 [{}, {}) ms", start * step, (start + length) * step);
	return true;
}

static void Draw_LogicValues(Studio& s, const Json& logic)
{
	auto& edit = logicEditor;
	if (edit.original != logic)
	{
		edit.original = edit.draft = logic;
	}
	auto& draft = edit.draft;
	const bool result = draft.at("type") == "RESULT";
	ImGui::TextWrapped("같은 Logic을 쓰는 모든 배치에 적용됩니다.");
	ImGui::SeparatorText(result ? "Outcome" : draft.at("type") == "TRIGGER" ? "Trigger" : "Judgement");
	if (!result)
	{
		ImGui::TextDisabled("%s", draft.at("type") == "TRIGGER" ? "AREA_OVERLAP · 1틱" : "AREA_OVERLAP · 구간 내 1회");
		float radius = draft.at("radius");
		if (ImGui::DragFloat("반경 (타일)", &radius, .1f, .1f, 32.f, "%.1f", ImGuiSliderFlags_AlwaysClamp))
		{
			draft["radius"] = radius;
		}
		bool first = draft.at("target") == "first";
		if (ImGui::Checkbox("첫 생존자에만 원 생성", &first))
		{
			draft["target"] = first ? "first" : "all";
		}
		ImGui::SeparatorText("Outcomes");
		const auto* chosen = Find_Logic(s, draft.at("resultId"));
		if (ImGui::BeginCombo("Success", chosen ? chosen->at("name").get_ref<const string&>().c_str() : "직접 피해량"))
		{
			if (ImGui::Selectable("직접 피해량", !chosen))
			{
				draft["resultId"] = "";
			}
			for (const auto& item : s.actions.at("logicCatalog"))
			{
				if (item.at("type") != "RESULT")
				{
					continue;
				}
				ImGui::PushID(item.at("id").get_ref<const string&>().c_str());
				if (ImGui::Selectable(item.at("name").get_ref<const string&>().c_str(), chosen == &item))
				{
					draft["resultId"] = item.at("id");
				}
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
	}
	const auto* linked = Find_Logic(s, draft.at("resultId"));
	if (linked)
	{
		ImGui::Text("RESULT  ·  피해량 %d", Value(*linked, "damage"));
	}
	else
	{
		int damage = Value(draft, "damage");
		if (ImGui::InputInt("피해량", &damage))
		{
			draft["damage"] = clamp(damage, 1, 1000000);
		}
	}
	if (ImGui::Button("Apply Values"))
	{
		Apply_LogicValues(s, draft);
	}
	ImGui::SameLine();
	if (ImGui::Button("Revert"))
	{
		draft = logic;
	}
}

// 역할 연결은 tracks를 교체할 수 있다. 교체했으면 호출자가 이전 참조를 사용하지 않도록 즉시 알린다.
// 같은 Collider를 여러 번 연결해도 한 Logic의 유효 구간은 두 박스가 실제로 겹치는 부분뿐이다.
static void Bind_PlayerHit(Json& take, Json& logic, Json& area)
{
	take["skillEffectId"] = Player_SkillKey(take);
	area["quad"] = Player_Quad(area);
	logic["colliderId"] = area.at("id");
	logic["percent"] = logic.value("percent", 100);
}

static void Append_PlayerHit(Studio& s, Json& take)
{
	auto& tracks = take.at("tracks");
	const auto count = count_if(tracks.begin(), tracks.end(), [](const Json& box) { return box.contains("colliderId"); });
	if (tracks.size() > 254 || count >= 32)
	{
		s.status = "스킬 하나에 타격 32개, 박스 256개까지 추가할 수 있습니다.";
		return;
	}

	const int tick = clamp(cursor.tick, 0, Value(take, "duration") - 1);
	Json area = {{"id", New_CueID(tracks, "collider")}, {"kind", "collider"}, {"role", ""}, {"asset", ""},
		{"label", format("{}타 범위", count + 1)}, {"start", tick}, {"end", tick + 1}, {"group", New_Group(tracks)},
		{"x", 395}, {"y", 240}, {"size", 100}, {"radius", 2.0}, {"damage", 0}, {"target", "all"}};
	Json logic = area;
	logic["kind"] = "stage";
	logic["id"] = New_CueID(tracks, "stage");
	logic["label"] = format("{}타", count + 1);
	area["quad"] = Default_Quad();
	Bind_PlayerHit(take, logic, area);
	tracks.push_back(move(logic));
	tracks.push_back(move(area));
	StopSequence();
	Select_Cue(s, take, tracks.back());
	Mark_ActionChanged(s);
	s.status = "Logic과 Collider를 추가했습니다. Logic에서 배율을 조정하세요.";
}

static void Draw_PlayerLogic(Studio& s, Json& take, Json& logic)
{
	auto& tracks = take.at("tracks");
	const string key = logic.value("colliderId", "");
	const auto* bound = ById(tracks, key);
	const string title = bound ? bound->at("label").get<string>() + " · " + key : "미연결";
	if (ImGui::BeginCombo("Collider", title.c_str()))
	{
		if (ImGui::Selectable("미연결", !bound))
		{
			logic.erase("colliderId");
			logic.erase("percent");
			Mark_ActionChanged(s);
		}
		for (auto& area : tracks)
		{
			if (area.at("kind") != "collider")
			{
				continue;
			}
			const string id = area.at("id");
			const string row = area.at("label").get<string>() + " · " + id;
			if (ImGui::Selectable(row.c_str(), id == key))
			{
				Bind_PlayerHit(take, logic, area);
				Mark_ActionChanged(s);
			}
		}
		ImGui::EndCombo();
	}

	if (const auto* area = ById(tracks, logic.value("colliderId", "")))
	{
		int percent = Value(logic, "percent");
		if (ImGui::DragInt("피해 배율", &percent, 1.f, 1, 1000, "%d%%", ImGuiSliderFlags_AlwaysClamp))
		{
			logic["percent"] = percent;
			Mark_ActionChanged(s);
		}
		const int a = max(Value(logic, "start"), Value(*area, "start"));
		const int b = min(Value(logic, "end"), Value(*area, "end"));
		if (a < b)
		{
			ImGui::TextColored({1.f,.86f,.3f,1.f}, "PvE  [%d, %d) ms  ·  대상별 1회", CompositionTimeline::Milliseconds(a), CompositionTimeline::Milliseconds(b));
		}
		else
		{
			ImGui::TextColored({1.f,.46f,.34f,1.f}, "두 박스가 겹치지 않습니다.");
		}
		if (ImGui::SmallButton("Collider 열기"))
		{
			StopSequence();
			Select_Cue(s, take, *area);
		}
	}
}

static void Draw_QuadSettings(Studio& s, Json& take, Json& cue)
{
	ImGui::SeparatorText("Collider · Quad");
	auto quad = Player_Quad(cue);
	const string anchor = quad.at("anchor");
	const auto title = [&](const string& key) -> string
	{
		if (key == "cast")
		{
			return "Cast · 시전 위치";
		}
		if (key == "actor")
		{
			return "Actor · 시전자 추적";
		}
		if (key == "target")
		{
			return "Target · 시전 시 표적 위치";
		}
		if (key.starts_with("cue:"))
		{
			if (const auto* source = Find_Track(take, key.substr(4)))
			{
				return string(source->at("kind") == "actor" ? "Animation · " : "Effect · ") +
					source->at("label").get<string>() + " (" + key.substr(4) + ")";
			}
		}
		return key;
	};
	bool changed = false;
	if (ImGui::BeginCombo("Anchor", title(anchor).c_str()))
	{
		const auto option = [&](const string& key)
		{
			if (ImGui::Selectable(title(key).c_str(), anchor == key) && anchor != key)
			{
				quad["anchor"] = key;
				quad["dx"] = quad["dy"] = 0.f;
				changed = true;
			}
		};
		for (const char* key : {"cast", "actor", "target"})
		{
			option(key);
		}
		for (const auto& parent : take.at("tracks"))
		{
			if (parent.at("kind") == "actor" || parent.at("kind") == "effect")
			{
				option("cue:" + parent.at("id").get<string>());
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("배치 기준점은 시전 위치에 대한 고정 오프셋입니다. 예시 표적은 전방 3칸입니다.");
	float xy[] = {quad.at("dx"),quad.at("dy")};
	float wh[] = {quad.at("width"),quad.at("height")};
	if (ImGui::DragFloat2("Offset", xy, .05f, -64.f, 64.f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
	{
		quad["dx"] = xy[0];
		quad["dy"] = xy[1];
		changed = true;
	}
	if (ImGui::DragFloat2("Size", wh, .05f, .05f, 64.f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
	{
		quad["width"] = wh[0];
		quad["height"] = wh[1];
		changed = true;
	}
	if (changed)
	{
		cue["quad"] = move(quad);
		Mark_ActionChanged(s);
	}
	ImGui::TextDisabled("단위 · 칸   |   너비 × 높이");
	ImGui::SeparatorText("Linked Logic");
	for (auto& logic : take.at("tracks"))
	{
		if (logic.at("kind") != "stage")
		{
			continue;
		}
		const auto* definition = Find_Logic(s, logic.value("logicId", ""));
		if (definition && definition->at("type") == "RESULT")
		{
			continue;
		}
		ImGui::PushID(logic.at("id").get_ref<const string&>().c_str());
		bool linked = logic.contains("colliderId") && logic.at("colliderId") == cue.at("id");
		if (ImGui::Checkbox("##linked", &linked))
		{
			if (linked)
			{
				Bind_PlayerHit(take, logic, cue);
			}
			else
			{
				logic.erase("colliderId");
				logic.erase("percent");
			}
			Mark_ActionChanged(s);
		}
		ImGui::SameLine();
		const auto label = format("{}  ·  {} ms  ·  {}%", logic.at("label").get_ref<const string&>(),
			CompositionTimeline::Milliseconds(Value(logic, "start")), logic.value("percent", 100));
		if (ImGui::Selectable(label.c_str(), linked))
		{
			StopSequence();
			Select_Cue(s, take, logic);
		}
		ImGui::PopID();
	}
}

static bool Draw_LogicBox(Studio& s, Json& take, Json& cue)
{
	auto& edit = logicEditor;
	const auto* definition = Find_Logic(s, cue.value("logicId", ""));
	const string id = cue.at("id");
	const int start = Value(cue, "start"), end = Value(cue, "end");
	if (edit.windowAction != s.selectedAction || edit.windowCue != id || edit.previousStart != start || edit.previousEnd != end)
	{
		edit.windowAction = s.selectedAction;
		edit.windowCue = id;
		edit.previousStart = start;
		edit.previousEnd = end;
		edit.startMs = CompositionTimeline::Milliseconds(start);
		edit.lifetimeMs = CompositionTimeline::Milliseconds(end - start);
	}

	ImGui::SeparatorText("Logic Box");
	ImGui::TextWrapped("%s  ·  %s", id.c_str(), cue.at("label").get_ref<const string&>().c_str());
	bool enabled = cue.at("role") == "hit";
	const auto* fallback = ById(take.at("tracks"), "hit");
	const bool canDisable = fallback && fallback->at("kind") == "stage" && fallback->at("role") == "";
	if (definition)
	{
		ImGui::TextDisabled("%s", definition->at("id").get_ref<const string&>().c_str());
	}
	if (!Player_SkillKey(take).empty())
	{
		if (!definition || definition->at("type") != "RESULT")
		{
			Draw_PlayerLogic(s, take, cue);
		}
	}
	else
	{
		ImGui::BeginDisabled(take.at("patternId") == "" || (enabled && !canDisable) || (definition && definition->at("type") == "RESULT"));
		const bool bind = ImGui::Checkbox("Enabled in gameplay", &enabled);
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		{
			ImGui::SetTooltip("패턴당 판정 한 개가 필요합니다. 선택 시 기존 판정을 교체하고 해제 시 기존 hit로 돌아갑니다.");
		}
		if (bind && Bind_ServerHit(s, take, enabled ? id : "hit", s.status))
		{
			StopSequence();
			Mark_ActionChanged(s);
			s.status = enabled ? "패턴에 연결했습니다. Play Pattern으로 검사하세요." : "기본 hit로 되돌렸습니다.";
			return true;
		}
	}

	ImGui::InputInt("Start ms", &edit.startMs, Dnf::MillisecondsPerTick, 1000);
	ImGui::InputInt("Lifetime ms", &edit.lifetimeMs, Dnf::MillisecondsPerTick, 1000);
	if (ImGui::Button("Apply Window") && Apply_LogicWindow(s, take, id, edit.startMs, edit.lifetimeMs))
	{
		edit.previousStart = -1;
		return true;
	}
	ImGui::TextDisabled("Pattern %d ms  ·  %d ms 단위 반올림",
		CompositionTimeline::Milliseconds(Value(take, "duration")), Dnf::MillisecondsPerTick);
	if (Player_SkillKey(take).empty() && definition && ImGui::TreeNodeEx("Logic values", ImGuiTreeNodeFlags_DefaultOpen))
	{
		Draw_LogicValues(s, *definition);
		ImGui::TreePop();
	}
	if (definition && definition->at("type") == "RESULT")
	{
		ImGui::TextWrapped("DURATION 또는 TRIGGER의 Outcomes에서 이 RESULT를 선택해 피해량을 연결하세요.");
	}
	return false;
}

static void DrawDetails(Studio& s, Json& take)
{
	auto& tracks = take.at("tracks");
	Json* selected = ById(tracks, cursor.cue);
	const auto& patternId = take.at("patternId").get_ref<const string&>();
	const float fieldLabel = ImGui::CalcTextSize("반경 (타일)").x + ImGui::GetStyle().ItemInnerSpacing.x;
	ImGui::PushItemWidth(-fieldLabel);
	ImGui::TextWrapped("%s  ·  %s", take.at("id").get_ref<const string&>().c_str(),
		take.at("name").get_ref<const string&>().c_str());

	if (!selected || ImGui::CollapsingHeader("액션 설정"))
	{
		Draw_ActionSettings(s, take);
	}

	const char* name = selected ? selected->at("label").get_ref<const string&>().c_str() : "발생 선택";

	if (ImGui::BeginCombo("발생", name))
	{
		for (auto& c : tracks)
		{
			const string id = c.at("id");
			ImGui::PushID(id.c_str());

			if (ImGui::Selectable(c.at("label").get_ref<const string&>().c_str(), id == cursor.cue))
			{
				StopSequence();
				Select_Cue(s, take, c);
			}

			ImGui::PopID();
		}

		ImGui::EndCombo();
	}

	selected = ById(tracks, cursor.cue);

	if (selected)
	{
		auto& cue = *selected;
		if (cue.at("kind") == "stage" && Draw_LogicBox(s, take, cue))
		{
			ImGui::PopItemWidth();
			return;
		}
		ImGui::TextWrapped("%s  ·  %s  ·  %s", Box_Scope(take, cue), FindLane(cue)->label,
			cue.at("id").get_ref<const string&>().c_str());
		ImGui::SetItemTooltip("배치 ID  %s\n역할  %s", cue.at("id").get_ref<const string&>().c_str(),
			cue.at("role").get_ref<const string&>().c_str());

		if (!patternId.empty())
		{
			const auto* logic = Role(take, "hit", "stage");
			const auto* area = Role(take, "hitbox", "collider");

			if (logic && area)
			{
				ImGui::TextColored({1.f, .72f, .42f, 1.f}, "%s  [%d, %d)  ·  %d ms",
					logic == selected ? "Logic" : "연결된 판정", Value(*logic, "start"), Value(*logic, "end"),
					CompositionTimeline::Milliseconds(Value(*logic, "end") - Value(*logic, "start")));
				ImGui::TextColored({.60f, .92f, .84f, 1.f}, "Collider  %.1f칸  ·  피해 %d  ·  %s",
					area->at("radius").get<double>(), Value(*area, "damage"),
					area->at("target").get_ref<const string&>().c_str());

				for (const auto* partner : {logic, area})
				{
					if (partner != selected && ImGui::SmallButton(partner == logic ? "Logic 열기" : "Collider 열기"))
					{
						StopSequence();
						Select_Cue(s, take, *partner);
						ImGui::PopItemWidth();
						return;
					}
				}

				if (!IsRaidDraft(take))
				{
					if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize("Collider 열기   Apply · 서버 반영").x + 32.f)
					{
						ImGui::SameLine();
					}

					if (ImGui::SmallButton("Apply · 서버 반영") && Apply(s, take, s.status))
					{
						s.dirtyGame = true;
						s.status = "패턴을 게임 저작본에 반영했습니다. Save 후 Cook으로 게시하세요.";
					}

					ImGui::SetItemTooltip("게임 저작본 한 행만 갱신합니다. 실행 중인 방의 값은 유지합니다.");
				}
			}
		}

		if (cue.contains("group"))
		{
			ImGui::TextDisabled("%s  ·  %d개 선택", cue.at("group").get_ref<const string&>().c_str(),
				static_cast<int>(cursor.selection.size()));
		}

		if (!cue.contains("logicId") && EditText("이름", cue.at("label")))
		{
			Mark_ActionChanged(s);
		}

		int start = Value(cue, "start"), end = Value(cue, "end");
		const bool playerHit = cue.contains("colliderId") || cue.contains("quad");
		const bool strike = playerHit || cue.at("role") == "hit" || cue.at("role") == "hitbox" || cue.at("role") == "impact";
		const auto applyTime = [&](int a, int b)
		{
			if (Edit_Interval(s, take, cursor.cue, a, b, {}, s.status))
			{
				Mark_ActionChanged(s);
				StopSequence();
				cursor.tick = a;
				s.status = "선택한 박스의 시간과 연결된 판정 구간을 갱신했습니다.";
			}
		};

		if (ImGui::InputInt(strike ? "타격 틱" : "시작 틱", &start))
		{
			// 한 틱 판정을 53에서 63으로 옮겨도 기존 종료 54에 막히지 않도록 길이를 보존한다.
			start = clamp(start, 0, Value(take, "duration") - 1);
			applyTime(start, strike ? start + end - Value(cue, "start") : end);
			end = Value(cue, "end");
		}

		if (strike)
		{
			ImGui::SetItemTooltip("%s", playerHit ? "그룹 안에서 시작과 끝이 일치하는 Logic과 Collider를 함께 옮깁니다." :
				"길이를 유지하면서 전조 종료와 타격·Logic·Collider 시작을 함께 옮깁니다.");
		}

		ImGui::BeginDisabled(take.contains("venus") && cue.at("role") == "impact");
		if (ImGui::InputInt("종료 틱", &end))
		{
			applyTime(Value(cue, "start"), end);
		}
		ImGui::EndDisabled();
		if (take.contains("venus") && cue.at("role") == "impact")
		{
			ImGui::TextWrapped("종료 시각은 Logic 지속 틱에 맞춰집니다. 타격 연출은 최소 8틱입니다.");
		}

		if (cue.at("kind") == "stage")
		{
			const int begin = Value(cue, "start");
			int count = Value(cue, "end") - begin;

			if (ImGui::InputInt("지속 틱", &count))
			{
				count = clamp(count, cue.at("role") == "hit" ? Minimum_Logic(take) : 1, Value(take, "duration") - begin);
				applyTime(begin, begin + count);
			}

			ImGui::SetItemTooltip("Logic Duration (ticks) · 종료 틱은 포함하지 않습니다.");
		}

		ImGui::TextDisabled("[%d, %d) ms  ·  %d ms", CompositionTimeline::Milliseconds(Value(cue, "start")),
			CompositionTimeline::Milliseconds(Value(cue, "end")),
			CompositionTimeline::Milliseconds(Value(cue, "end") - Value(cue, "start")));
		if (cue.contains("options"))
		{
			ImGui::TextWrapped("%s", cue.at("asset").get_ref<const string&>().c_str());
			Draw_VenusOptions(cue.at("options"));
		}
		else
		{
			ChangeAsset(s, cue);
		}

		if (take.at("id") == "breaker.neo" && cue.at("kind") == "scene")
		{
			bool backdrop = cue.at("role") == "backdrop";

			if (ImGui::Checkbox("게임 컷인 배경으로 사용", &backdrop))
			{
				if (backdrop)
				{
					for (auto& other : take.at("tracks"))
					{
						if (other.at("kind") == "scene" && other.at("role") == "backdrop")
						{
							other["role"] = "";
						}
					}
				}

				cue["role"] = backdrop ? "backdrop" : "";
				Mark_ActionChanged(s);
			}
		}

		const bool playerQuad = cue.at("kind") == "collider" && !Player_SkillKey(take).empty();
		if (!playerQuad && cue.at("kind") != "sound" && !cue.contains("options"))
		{
			int xy[2] = {Value(cue, "x"), Value(cue, "y")}, size = Value(cue, "size");

			if (ImGui::DragInt2("위치", xy, 1.f, -4096, 4096, "%d", ImGuiSliderFlags_AlwaysClamp))
			{
				cue["x"] = xy[0];
				cue["y"] = xy[1];
				Mark_ActionChanged(s);
			}

			if (cue.at("kind") != "collider" && cue.at("kind") != "stage" &&
				ImGui::DragInt("표시 크기", &size, 1.f, 1, 2048, "%d", ImGuiSliderFlags_AlwaysClamp))
			{
				cue["size"] = size;
				Mark_ActionChanged(s);
			}
		}

		if (playerQuad)
		{
			Draw_QuadSettings(s, take, cue);
		}
		else if (cue.at("kind") == "collider")
		{
			float radius = cue.at("radius");
			int damage = Value(cue, "damage");

			if (ImGui::DragFloat("반경 (타일)", &radius, .1f, .1f, 32.f, "%.1f", ImGuiSliderFlags_AlwaysClamp))
			{
				cue["radius"] = radius;
				Mark_ActionChanged(s);
			}

			if (ImGui::InputInt("피해량", &damage))
			{
				cue["damage"] = clamp(damage, take.contains("venus") ? 1 : 0, 1000000);
				Mark_ActionChanged(s);
			}

			bool first = cue.at("target") == "first";

			if (ImGui::Checkbox("첫 생존자에만 원 생성", &first))
			{
				cue["target"] = first ? "first" : "all";
				Mark_ActionChanged(s);
			}

			ImGui::Checkbox("선택 범위 음영과 수치", &cursor.highlightCollider);
			ImGui::SetItemTooltip("현재 박스가 활성인 틱에만 표시합니다. 이 설정은 저장하거나 게시하지 않습니다.");
			ImGui::TextWrapped("위치는 미리보기 좌표입니다. 서버는 전조 시작 때 원의 중심을 고정하고 반경 안의 생존자를 검사합니다.");
		}

		// 서버의 4개 필수 역할은 일반 박스로 재생성할 수 없다. 이 경우 시간과 자원만 변경한다.
		const bool required = !patternId.empty() && !cue.at("role").get_ref<const string&>().empty();
		ImGui::BeginDisabled(required);

		if (ImGui::Button(cue.at("kind") == "stage" ? "Delete Logic Box" : "선택 발생 삭제"))
		{
			Delete_Boxes(s, take, {cursor.cue});
		}

		ImGui::EndDisabled();

		if (required)
		{
			ImGui::TextDisabled("서버 패턴 필수 역할");
		}
	}

	ImGui::Separator();

	if (ImGui::BeginCombo("트랙 종류", lanes[cursor.kind].label))
	{
		for (int i = 0; i < int(lanes.size()); ++i)
		{
			if (ImGui::Selectable(lanes[i].label, i == cursor.kind))
			{
				cursor.kind = i;
				cursor.requestedTab = i;
			}
		}

		ImGui::EndCombo();
	}

	if (cursor.kind == 0)
	{
		ImGui::Checkbox("배경으로 추가", &cursor.backdrop);
	}

	if (cursor.kind == 1)
	{
		ImGui::Checkbox("컷인으로 추가", &cursor.cutin);
	}

	if (ImGui::Button("현재 틱에 발생 추가"))
	{
		if (cursor.kind == RowIndex("stage") && Find_Logic(s, logicEditor.selected))
		{
			Append_Logic(s, take, logicEditor.selected);
		}
		else
		{
			AddCue(s, take);
		}
	}

	// 연결 성공 시 tracks가 교체되므로 앞서 읽은 selected를 이 지점 이후에는 사용하지 않는다.
	Draw_LogicBinding(s, take);
	ImGui::PopItemWidth();
}

// 원본 탭은 Animation/Effect에 배경과 컷인을 포함한다. 시간표에서는 일곱 종류를 각각 편집한다.
// 문서의 stage 키는 서버 Logic이다. Stages 행은 배우의 배치와 그룹을 시간순으로 읽어 표시한다.
static size_t Sequence_Lane(string_view kind)
{
	const auto found = ranges::find_if(sequenceLanes, [kind](const auto& lane) { return kind == lane.kind; });
	return size_t(found - sequenceLanes.begin());
}

using COLLAPSED_ROWS = array<bool, sequenceLanes.size()>;

struct SEQUENCE_ROWS
{
	array<int, sequenceLanes.size()> first{}, height{};
	vector<int> offsets, stages, soundOffsets;
	vector<size_t> order;
	int stageRows = 1;
	int count{};
};

static SEQUENCE_ROWS Arrange_Rows(const Json& tracks, const COLLAPSED_ROWS& collapsed, int minimumWidthTicks = 1,
	const vector<SEQUENCE_SOUND>& sounds = {})
{
	SEQUENCE_ROWS rows;
	rows.order.resize(tracks.size());
	rows.offsets.resize(tracks.size());
	rows.stages.resize(tracks.size());
	iota(rows.order.begin(), rows.order.end(), size_t{});
	// 뒤에 추가한 클립이 앞 시각으로 이동해도 같은 줄을 재사용한다. 재생 순서인 tracks는 그대로 둔다.
	stable_sort(rows.order.begin(), rows.order.end(), [&](size_t left, size_t right)
	{
		return Value(tracks.at(left), "start") < Value(tracks.at(right), "start");
	});

	array<vector<int>, sequenceLanes.size()> ends;
	map<string, int> groups;
	int stage = 0;

	for (size_t i : rows.order)
	{
		const auto& box = tracks.at(i);
		const auto& kind = box.at("kind").get_ref<const string&>();
		auto& lane = ends.at(Sequence_Lane(kind));
		const int start = Value(box, "start");
		auto slot = find_if(lane.begin(), lane.end(), [start](int end) { return end <= start; });
		rows.offsets[i] = int(slot - lane.begin());
		if (slot == lane.end())
		{
			lane.push_back(max(start + minimumWidthTicks, Value(box, "end")));
		}
		else
		{
			*slot = max(start + minimumWidthTicks, Value(box, "end"));
		}

		if (kind == "actor")
		{
			const string group = box.value("group", "");
			if (!group.empty() && groups.contains(group))
			{
				rows.stages[i] = groups.at(group);
			}
			else
			{
				rows.stages[i] = ++stage;
				groups[group] = stage;
			}
		}
	}

	// 게임이 자동으로 재생하는 원음은 수동 배치와 분리한다. 저작 문서에 복제하면 두 번 들린다.
	auto& audio = ends.at(Sequence_Lane("sound"));
	const size_t first = audio.size();
	for (const auto& sound : sounds)
	{
		const int start = int(sound.startMs / Dnf::MillisecondsPerTick);
		const int end = max(start + minimumWidthTicks, int(ceil(sound.endMs / Dnf::MillisecondsPerTick)));
		auto slot = find_if(audio.begin() + first, audio.end(), [start](int until) { return until <= start; });
		rows.soundOffsets.push_back(int(slot - audio.begin()));
		if (slot == audio.end())
		{
			audio.push_back(end);
		}
		else
		{
			*slot = end;
		}
	}

	rows.stageRows = max(1, int(ends.front().size()));
	rows.count = rows.stageRows;
	for (size_t i = 0; i < ends.size(); ++i)
	{
		rows.first[i] = rows.count;
		rows.height[i] = collapsed[i] ? 1 : max(1, int(ends[i].size()));
		rows.count += rows.height[i];
	}
	return rows;
}

// 같은 틱에 겹쳐 보이는 짧은 박스도 목록에서는 ID로 직접 고를 수 있다.
static void Draw_BoxList(Studio& s, Json& take)
{
	ImGui::SeparatorText("Boxes");

	const auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable |
					   ImGuiTableFlags_ScrollY;
	const float minTable = ImGui::GetTextLineHeightWithSpacing() * 3.f + ImGui::GetStyle().CellPadding.y * 6.f;

	if (!ImGui::BeginTable("##boxes", 4, flags, {0.f, max(minTable, ImGui::GetContentRegionAvail().y)}))
	{
		return;
	}

	ImGui::TableSetupScrollFreeze(0, 1);
	const char* widest = "Scene Profile";
	ImGui::TableSetupColumn("Track", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize(widest).x);
	ImGui::TableSetupColumn("Box", ImGuiTableColumnFlags_WidthStretch);

	const float msWidth = max(ImGui::CalcTextSize("600000").x, ImGui::CalcTextSize("Start ms").x);
	ImGui::TableSetupColumn("Start ms", ImGuiTableColumnFlags_WidthFixed, msWidth);
	ImGui::TableSetupColumn("End ms", ImGuiTableColumnFlags_WidthFixed, msWidth);
	ImGui::TableHeadersRow();

	for (const auto& box : take.at("tracks"))
	{
		const auto& id = box.at("id").get_ref<const string&>();
		const auto& lane = sequenceLanes.at(Sequence_Lane(box.at("kind").get_ref<const string&>()));
		ImGui::PushID(id.c_str());
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		const auto color = CompositionTimeline::TrackColor(lane.kind, true);
		ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(color), "%s", lane.label);
		ImGui::TableSetColumnIndex(1);

		if (ImGui::Selectable(box.at("label").get_ref<const string&>().c_str(), cursor.selection.contains(id),
							  ImGuiSelectableFlags_SpanAllColumns))
		{
			StopSequence();
			Select_Cue(s, take, box, ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift);
		}

		ImGui::SetItemTooltip("%s  ·  %s", id.c_str(), Box_Scope(take, box));
		ImGui::TableSetColumnIndex(2);
		ImGui::Text("%d", CompositionTimeline::Milliseconds(Value(box, "start")));
		ImGui::TableSetColumnIndex(3);
		ImGui::Text("%d", CompositionTimeline::Milliseconds(Value(box, "end")));
		ImGui::PopID();
	}

	ImGui::EndTable();
}

// 창 폭이 부족하면 다음 조작을 아래 줄에 둔다. 도킹·분리된 창의 실제 글꼴 크기로 폭을 계산한다.
static void SameLineIfFits(float width)
{
	const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;

	if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right)
	{
		ImGui::SameLine();
	}
}

static float ButtonWidth(const char* label)
{
	return ImGui::CalcTextSize(label).x + 2.f * ImGui::GetStyle().FramePadding.x;
}

static void Shift_Selection(Studio& s, Json& take, int shift)
{
	const auto* selected = ById(take.at("tracks"), cursor.cue);
	if (!selected)
	{
		return;
	}

	const int start = Value(*selected, "start") + shift;
	const int end = Value(*selected, "end") + shift;
	if (Edit_Interval(s, take, cursor.cue, start, end, cursor.selection, s.status))
	{
		StopSequence();
		Mark_ActionChanged(s);
		cursor.tick = start;
		s.status = format("선택 구간 [{}, {})틱", start, end);
	}
}

static void Dispatch_Workbench(Studio& s, Json& take, COMPOSITION_WORKBENCH_ACTION action)
{
	using Action = COMPOSITION_WORKBENCH_ACTION;
	switch (action)
	{
	case Action::PLAY_PREVIEW:
		SetPlaying(s, take);
		break;
	case Action::STOP_PREVIEW:
		StopSequence();
		cursor.finished = true;
		break;
	case Action::DELETE_SELECTION:
		Delete_Boxes(s, take, cursor.selection);
		break;
	}
}

static void Draw_EditCommands(Studio& s, Json& take, bool historyOnly)
{
	const auto& io = ImGui::GetIO();
	const bool key = !io.WantTextInput && !ImGui::IsAnyItemActive() &&
		!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
	const auto command = [&](const char* label, const char* tip, bool enabled, ImGuiKey shortcut)
	{
		SameLineIfFits(ButtonWidth(label));
		ImGui::BeginDisabled(!enabled || cursor.drag != 0);

		const bool pressed = ImGui::Button(label);
		ImGui::SetItemTooltip("%s", tip);
		ImGui::EndDisabled();
		const bool modifier = shortcut == ImGuiKey_Delete ? !io.KeyCtrl : io.KeyCtrl;
		return enabled && !cursor.drag && (pressed || (key && modifier && ImGui::IsKeyPressed(shortcut, false)));
	};

	if (historyOnly)
	{
		if (command("Undo", "Ctrl+Z · 현재 액션의 마지막 변경 취소", !history.undo.empty(), ImGuiKey_Z))
		{
			Restore_Sequence(s, take, false);
		}
		if (command("Redo", "Ctrl+Y · 취소한 변경 다시 적용", !history.redo.empty(), ImGuiKey_Y))
		{
			Restore_Sequence(s, take, true);
		}
		return;
	}

	ImGui::TextUnformatted("Selected Box");
	if (command("Delete", "Delete · 선택한 박스 삭제, 서버 필수 역할은 보존", !cursor.selection.empty(), ImGuiKey_Delete))
	{
		Dispatch_Workbench(s, take, COMPOSITION_WORKBENCH_ACTION::DELETE_SELECTION);
	}

	if (command("Duplicate", "Ctrl+D · 선택한 배치 복제, 서버 역할은 기존 박스에 유지", !cursor.selection.empty(), ImGuiKey_D))
	{
		Duplicate_Selection(s, take);
	}

	if (command("Set Group", "Shift 또는 Ctrl+클릭으로 여러 박스를 선택한 후 Ctrl+G로 묶습니다.", cursor.selection.size() > 1, ImGuiKey_G))
	{
		Group_Selection(s, take, false);
	}

	const auto* selected = ById(take.at("tracks"), cursor.cue);

	if (command("Ungroup", "Ctrl+U · 배치를 남기고 그룹 해제", selected && selected->contains("group"), ImGuiKey_U))
	{
		Group_Selection(s, take, true);
	}

	if (command("< Earlier", "Ctrl+왼쪽 · 선택을 한 틱 앞으로 이동", selected != nullptr, ImGuiKey_LeftArrow))
	{
		Shift_Selection(s, take, -1);
	}
	if (command("Later >", "Ctrl+오른쪽 · 선택을 한 틱 뒤로 이동", selected != nullptr, ImGuiKey_RightArrow))
	{
		Shift_Selection(s, take, 1);
	}
	size_t stages = 0;
	for (const auto& item : take.at("tracks"))
	{
		if (item.at("kind") == "actor" && cursor.selection.contains(item.at("id").get_ref<const string&>()))
		{
			++stages;
		}
	}
	SameLineIfFits(ImGui::CalcTextSize("256 Stages + 256 lane boxes").x);
	ImGui::TextDisabled("%zu Stages + %zu lane boxes", stages, cursor.selection.size() - stages);
}

static void Draw_RaidCommand(Studio& s, const Json& take, const char* title, RAID_PLAY mode, const char* tip)
{
	SameLineIfFits(ButtonWidth(title));
	ImGui::BeginDisabled(s.commands.destination != Client::LEVEL::END);
	if (ImGui::Button(title))
	{
		const bool single = mode == RAID_PLAY::PATTERN || mode == RAID_PLAY::PREVIEW;
		RequestRaidPlayback(s, mode, single ? take.at("patternId").get<string>() : string{});
		if (mode == RAID_PLAY::DEFAULT)
		{
			cursor.tick = 0;
		}
	}
	ImGui::SetItemTooltip("%s", tip);
	ImGui::EndDisabled();
}

static void Draw_RaidStatus(const Studio& s)
{
	const auto& commands = s.commands;
	const auto* pSession = CClientEditor::Get().Get_Session();

	if (pSession && pSession->Uses_RaidPreset() && commands.current == Client::LEVEL::RAID)
	{
		const char* mode = "Default";

		switch (commands.mode)
		{
		case RAID_PLAY::PREVIEW: mode = "Client Preview"; break;
		case RAID_PLAY::PATTERN: mode = "Play Pattern"; break;
		case RAID_PLAY::COMPLETE: mode = "Complete Play"; break;
		default: break;
		}

		ImGui::TextDisabled("%s  ·  %s", raidBosses.at(pSession->Get_BossIndex()).shortcut, mode);
		ImGui::SetItemTooltip("%s", commands.patternId.c_str());
		SameLineIfFits(ImGui::GetFontSize() * 8.f);
	}

	ImGui::TextDisabled("%s", s.status.c_str());
	ImGui::SetItemTooltip("%s", s.status.c_str());
}

static void Draw_Lifetime(Studio& s, Json& take, bool generated)
{
	const int duration = Value(take, "duration");
	const auto& id = take.at("id").get_ref<const string&>();
	if (cursor.lifetimeAction != id || cursor.lastDuration != duration)
	{
		if (cursor.lifetimeAction != id)
		{
			// 짧은 캐릭터 스킬의 확대값으로 긴 보스 패턴이 잘리지 않도록 처음 한 번 맞춘다.
			cursor.scale.bFitRequested = true;
		}
		cursor.lifetimeAction = id;
		cursor.lastDuration = duration;
		cursor.lifetimeMs = CompositionTimeline::Milliseconds(duration);
	}
	cursor.scale.Draw_Zoom();
	SameLineIfFits(145.f + ButtonWidth("Full lifetime ms"));
	ImGui::BeginDisabled(generated);
	ImGui::SetNextItemWidth(145.f);
	ImGui::InputInt("Full lifetime ms", &cursor.lifetimeMs, 100, 1000);
	ImGui::SetItemTooltip("전체 길이 · 50 ms 단위 · 배치한 박스의 끝보다 짧게 설정할 수 없습니다.");
	SameLineIfFits(ButtonWidth("Apply"));
	if (ImGui::Button("Apply"))
	{
		const int ms = clamp(cursor.lifetimeMs, 0, 600001);
		const int ticks = ms > 600000 ? 12001 : (ms + Dnf::MillisecondsPerTick / 2) / Dnf::MillisecondsPerTick;
		if (Apply_SequenceLength(s, take, ticks))
		{
			cursor.lifetimeMs = CompositionTimeline::Milliseconds(ticks);
		}
	}
	ImGui::EndDisabled();
	SameLineIfFits(ButtonWidth("Fit"));
	if (ImGui::Button("Fit"))
	{
		cursor.scale.bFitRequested = true;
	}
	SameLineIfFits(180.f);
	ImGui::SetNextItemWidth(150.f);
	if (ImGui::SliderInt("##tick", &cursor.tick, 0, Value(take, "duration") - 1, "%d 틱", ImGuiSliderFlags_AlwaysClamp))
	{
		StopSequence();
	}
	SameLineIfFits(ButtonWidth("Loop") + ImGui::GetFrameHeight());
	ImGui::Checkbox("Loop", &cursor.repeat);
	if (s.windows.clientConnected && s.page == TOOL_PAGE::ACTION &&
		(take.at("owner").get_ref<const string&>().starts_with("character/") ||
		 take.at("owner").get_ref<const string&>().starts_with("monster/")))
	{
		SameLineIfFits(ButtonWidth("플레이어 옆에 배치") + ImGui::GetFrameHeight());
		ImGui::Checkbox("플레이어 옆에 배치", &s.windows.bActionNearPlayer);
	}
	if (!generated && !Player_SkillKey(take).empty())
	{
		SameLineIfFits(ButtonWidth("+ Hit"));
		if (ImGui::Button("+ Hit"))
		{
			Append_PlayerHit(s, take);
		}
		ImGui::SetItemTooltip("현재 틱에 100%% 타격과 노란 사각형을 한 쌍으로 추가합니다.");
		int hits = 0, total = 0;
		for (const auto& box : take.at("tracks"))
		{
			if (box.contains("colliderId"))
			{
				++hits;
				total += Value(box, "percent");
			}
		}
		SameLineIfFits(140.f);
		if (hits > 0)
		{
			ImGui::TextColored({1.f,.86f,.3f,1.f}, "%d Hit  ·  %d%%", hits, total);
		}
		else
		{
			ImGui::TextDisabled("기존 단일 판정");
		}
	}
}

static void Draw_Playback(Studio& s, Json& take, COLLAPSED_ROWS& collapsed, bool& boxes, bool generated)
{
	const bool boss = s.page == TOOL_PAGE::BOSS && !generated;
	if (!generated)
	{
		if (ImGui::Button("Save"))
		{
			s.Save();
		}
		SameLineIfFits(ButtonWidth("Play"));
	}
	if (ImGui::Button("Play") && !cursor.playing)
	{
		Dispatch_Workbench(s, take, COMPOSITION_WORKBENCH_ACTION::PLAY_PREVIEW);
	}
	SameLineIfFits(ButtonWidth("Stop"));
	if (ImGui::Button("Stop"))
	{
		Dispatch_Workbench(s, take, COMPOSITION_WORKBENCH_ACTION::STOP_PREVIEW);
	}
	SameLineIfFits(ButtonWidth("Reset"));
	if (ImGui::Button("Reset"))
	{
		StopSequence();
		cursor.tick = 0;
	}
	if (boss)
	{
		Draw_RaidCommand(s, take, "Play Pattern", RAID_PLAY::PATTERN, "현재 접속을 종료하고 로컬 레이드에서 판정까지 실행합니다. 현재 맵에서 연출만 확인하려면 Play를 누르세요.");
	}
	if (!generated)
	{
		Draw_EditCommands(s, take, true);
	}
	if (boss)
	{
		ImGui::BeginDisabled(s.commands.mode == RAID_PLAY::DEFAULT || s.commands.mode == RAID_PLAY::NONE);
		Draw_RaidCommand(s, take, "Stop Pattern", RAID_PLAY::DEFAULT, "실습 전투를 중단하고 보스를 대기시킵니다.");
		ImGui::EndDisabled();
	}
	SameLineIfFits(ImGui::CalcTextSize("Unsaved changes | 600000 / 600000 ms (paused)").x);
	ImGui::TextDisabled("%s | %d / %d ms%s", s.dirtyRaids || s.dirtyActions || s.dirtyGame ? "Unsaved changes" : "Saved",
		CompositionTimeline::Milliseconds(cursor.tick), CompositionTimeline::Milliseconds(Value(take, "duration")),
		cursor.playing ? "" : " (paused)");

	ImGui::TextUnformatted(take.at("name").get_ref<const string&>().c_str());
	ImGui::SetItemTooltip("%s", s.selectedAction.c_str());
	SameLineIfFits(ImGui::GetFontSize() * 12.f);
	Draw_RaidStatus(s);
	Draw_Lifetime(s, take, generated);
	if (!generated)
	{
		Draw_EditCommands(s, take, false);
	}
	if (ImGui::Button("Collapse rows"))
	{
		collapsed.fill(true);
	}
	SameLineIfFits(ButtonWidth("Expand rows"));
	if (ImGui::Button("Expand rows"))
	{
		collapsed.fill(false);
	}
	if (generated)
	{
		SameLineIfFits(ButtonWidth("첫 판정"));
		if (ImGui::Button("첫 판정"))
		{
			StopSequence();
			cursor.tick = Value(take.at("tracks").front(), "end");
		}
		SameLineIfFits(ButtonWidth("Save"));
		if (ImGui::Button("Save"))
		{
			s.Save();
		}
		SameLineIfFits(ButtonWidth("Cook"));
		if (ImGui::Button("Cook"))
		{
			s.Cook();
		}
		SameLineIfFits(ButtonWidth("Preview"));
		if (ImGui::Button("Preview"))
		{
			ShowPanel(s, PANEL::PREVIEW);
		}
		ImGui::TextDisabled("적중 시점 연동 · 선택 %d개", int(cursor.selection.size()));
		return;
	}
	SameLineIfFits(ButtonWidth("Boxes") + ImGui::GetFrameHeight());
	ImGui::Checkbox("Boxes", &boxes);
	if (boss)
	{
		Draw_RaidCommand(s, take, "Local Raid Preview", RAID_PLAY::PREVIEW, "로컬 레이드로 이동해 연출만 재생합니다. 현재 맵에서는 Play를 사용하세요.");
		Draw_RaidCommand(s, take, "Complete Play", RAID_PLAY::COMPLETE, "선택한 관문 전체를 실습합니다.");
	}
	SameLineIfFits(ButtonWidth("Resources"));
	if (ImGui::Button("Resources"))
	{
		ShowPanel(s, PANEL::RESOURCES);
	}
	SameLineIfFits(ButtonWidth("Details"));
	if (ImGui::Button("Details"))
	{
		s.showBox = true;
	}
	SameLineIfFits(ButtonWidth("Preview"));
	if (ImGui::Button("Preview"))
	{
		cursor.finished = false;
		ShowPanel(s, PANEL::PREVIEW);
	}
	SameLineIfFits(ButtonWidth("Cook"));
	ImGui::BeginDisabled(IsRaidDraft(take));
	if (ImGui::Button("Cook"))
	{
		s.Cook();
	}
	ImGui::EndDisabled();
	if (IsRaidDraft(take) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("관문 초안은 Save로 별도 보관합니다. Play Pattern에서 현재 초안을 실행하세요.");
	}
}

// 이동할 박스와 함께 바뀌는 전조·타격·판정도 사본에서만 계산한다.
// 잘못된 구간이거나 Esc로 취소한 경우에는 원래 색과 위치를 그대로 그린다.
static Json Preview_Interval(const Studio& s, const Json& take, int mouseTick, string& reason)
{
	const int duration = Value(take, "duration");
	int start = cursor.oldStart, end = cursor.oldEnd, dt = mouseTick - cursor.grabTick;

	if (cursor.drag == 1)
	{
		dt = clamp(dt, -start, duration - end);
		start += dt;
		end += dt;
	}
	else if (cursor.drag == 2)
	{
		start = clamp(start + dt, 0, end - 1);
	}
	else if (cursor.drag == 3)
	{
		end = clamp(end + dt, start + 1, duration);
	}

	if (start == cursor.oldStart && end == cursor.oldEnd)
	{
		return {};
	}

	Json draft = take;

	if (!Edit_Interval(s, draft, cursor.cue, start, end, cursor.drag == 1 ? cursor.selection : set<string>{}, reason))
	{
		return {};
	}

	return draft;
}

static const char* Short_BossLabel(string_view kind, string_view role)
{
	if (role == "impact")
	{
		return "타격";
	}

	if (role == "warning")
	{
		return "전조";
	}

	if (kind == "scene")
	{
		return "배경";
	}

	if (kind == "cinematic")
	{
		return "컷인";
	}

	constexpr const char* labels[] = {"동작", "효과", "범위", "소리", "판정"};
	return labels[RowIndex(kind)];
}

// Draw_Bar의 양쪽 손잡이에 각각 7px를 남긴다. 실제 글꼴로 재서 한글 한 글자가 중간에 잘리지 않게 한다.
static bool Draw_SequenceBar(ImDrawList* draw, ImVec2 begin, ImVec2 end, string_view kind, string_view role,
						 const char* title, bool selected, ImU32 color)
{
	const float room = end.x - begin.x - 14.f;
	const auto paint = [&](const char* text)
	{
		CompositionTimeline::Draw_Bar(draw, RowIndex(kind), begin, end, text, selected, true, color);
	};

	if (room > 0.f)
	{
		// 도구 글자 크기 설정을 존중하되 작은 박스에만 크기를 조금씩 낮춘다.
		const float base = ImGui::GetStyle().FontSizeBase;

		for (const char* text : {title, Short_BossLabel(kind, role)})
		{
			if (ImGui::CalcTextSize(text).x <= room)
			{
				paint(text);
				return true;
			}

			for (float scale : {.85f, .75f, .65f})
			{
				if (ImGui::GetFontSize() * scale < 13.f)
				{
					break;
				}

				ImGui::PushFont(nullptr, base * scale);
				const bool fits = ImGui::CalcTextSize(text).x <= room;

				if (fits)
				{
					paint(text);
				}

				ImGui::PopFont();

				if (fits)
				{
					return true;
				}
			}
		}
	}

	paint("");
	return false;
}

// 드래그 중에는 선택 후보만 그린다. Esc를 누르면 기존 선택과 커서가 유지된다.
struct BOX_MARQUEE
{
	ImVec2 anchor{};
	bool additive{};
	set<string> candidates;

	void Include(const Json& tracks, const Json& box)
	{
		candidates.insert(box.at("id").get<string>());
		const auto group = box.value("group", "");
		if (!group.empty())
		{
			for (const auto& other : tracks)
			{
				if (other.value("group", "") == group)
				{
					candidates.insert(other.at("id").get<string>());
				}
			}
		}
	}
};
static BOX_MARQUEE marquee;
static Json Make_HarborTimeline(const Shared::HARBOR_PATTERN& rule);

static void Store_HarborRules(Studio& s, const HarborRules& rules)
{
	Json rows = Json::array();
	for (const auto& item : rules)
	{
		rows.push_back({{"id",item.id},{"start",item.start},{"windup",item.windup},
			{"tail",item.tail},{"damage",item.damage},{"radius",item.radius}});
	}
	s.game["harborPatterns"] = move(rows);
	s.dirtyGame = true;
	s.status = "항구 패턴 수정 · Save and Cook 후 서버를 다시 시작하면 적용됩니다.";
}

// 항구 패턴은 하나의 전조 시간에서 모든 원의 전조 끝·피격·판정이 파생된다.
// 선택한 적중 박스를 옮기면 서버가 읽는 windup을 바꾸고 연동된 모든 행을 다시 만든다.
static Json Preview_HarborInterval(const Studio& s, const Json& box, int index, int delta, string& reason)
{
	if (delta == 0)
	{
		return {};
	}
	auto rules = Harbor_Rules(s);
	auto& rule = rules.at(index);
	const auto role = box.at("role").get<string>();
	if (cursor.drag == 3 && (role == "impact" || (role == "animation" && Value(box, "start") > 0)))
	{
		rule.tail += delta;
	}
	else
	{
		rule.windup += delta;
	}
	if (!Shared::Valid_HarborPatterns(rules))
	{
		reason = "전조 12~120틱, 적중 4~60틱과 다음 패턴 시작 시각을 확인하세요.";
		return {};
	}
	return Make_HarborTimeline(rule);
}

// 한 커서에서 시작 포함·끝 제외 박스를 그린다. 몸통은 길이를 보존하고 양 끝은 한 틱 이상을 보장한다.
static void DrawTimeline(Studio& s, Json& take, int harborIndex = -1)
{
	const bool generated = harborIndex >= 0;
	static COLLAPSED_ROWS collapsedNext{};
	static bool showBoxes = false;
	const bool boxes = showBoxes && !generated;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {5.f, 2.f});
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {5.f, 2.f});
	Draw_Playback(s, take, collapsedNext, showBoxes, generated);
	ImGui::PopStyleVar(2);

	// 행 이름 클릭은 다음 레이아웃에 반영한다. 접힌 한 행을 그리는 도중 여러 행의 번호를 읽지 않는다.
	const auto collapsed = collapsedNext;
	const int duration = Value(take, "duration");
	const float availableWidth = ImGui::GetContentRegionAvail().x;
	const float label = CompositionTimeline::LabelWidth(max(1.f, availableWidth));
	const float boxHeight = CompositionTimeline::BoxHeight();
	const float row = CompositionTimeline::RowHeight();
	const float ruler = CompositionTimeline::RulerHeight();
	auto& tracks = take.at("tracks");

	// 모니터의 DPI는 글꼴에 이미 반영되어 있다. 가로 위치는 문서 시각과 px/s만으로 결정한다.
	const float pixelsPerSecond = cursor.scale.Resolve(availableWidth - label - 24.f, float(duration) / Dnf::TicksPerSecond);
	const float scale = pixelsPerSecond / Dnf::TicksPerSecond;
	const auto sounds = Sequence_Sounds(s, take);
	const SEQUENCE_ROWS layout = Arrange_Rows(tracks, collapsed, int(ceil(8.f / scale)), sounds);
	const int count = layout.count;
	const auto firstRow = [&](string_view kind)
	{
		return layout.first.at(Sequence_Lane(kind));
	};

	// 큰 배율과 동시 발생이 많은 액션은 시간표 안에서만 스크롤한다. 재생 버튼은 항상 위에 남는다.
	const float height = ruler + count * row;
	const float scrollHeight = ImGui::GetStyle().ScrollbarSize + ImGui::GetStyle().ItemSpacing.y;
	const float minCanvas = ruler + 3.f * row + scrollHeight;

	const float available = ImGui::GetContentRegionAvail().y;
	const float canvas = min(height + scrollHeight, max(minCanvas, boxes ? available * .58f : available));
	const float gutter = height > canvas ? ImGui::GetStyle().ScrollbarSize : 0.f;
	const float viewWidth = max(1.f, availableWidth - gutter - 2.f);
	const float width = max(viewWidth, label + duration * scale + 8.f);

	// 확대 중 커서가 화면 밖으로 나가면 해당 틱 근처에서 다시 재생을 볼 수 있게 한다.
	// 스크롤바를 직접 끄는 동안에는 보려는 위치를 유지한다.
	ImGui::SetNextWindowContentSize({width, height});

	if (!ImGui::BeginChild("##tracks", {0.f, canvas}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar))
	{
		ImGui::EndChild();
		cursor.drag = 0;
		return;
	}

	if (ImGui::IsWindowHovered())
	{
		cursor.scale.Wheel(ImGui::GetIO().MouseWheel);
	}
	const auto origin = ImGui::GetCursorScreenPos();
	const float rulerY = origin.y + ImGui::GetScrollY();
	const float left = origin.x + label;
	const float labelsRight = left + ImGui::GetScrollX();
	const bool sourceClock = sourcePreview.kind == "action" && sourcePreview.id == take.at("id").get_ref<const string&>();
	const float frameTick = sourceClock ? float(sourcePreview.elapsed * Dnf::TicksPerSecond) : cursor.tick + cursor.subframe / 3.f;
	const float playhead = label + frameTick * scale;

	if ((cursor.playing || sourceClock) && width > viewWidth && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		const float scroll = ImGui::GetScrollX();

		if (playhead < scroll + label || playhead > scroll + viewWidth)
		{
			ImGui::SetScrollX(max(0.f, playhead - label - (viewWidth - label) * .25f));
		}
	}

	auto* draw = ImGui::GetWindowDrawList();
	ImGui::InvisibleButton("##액션시간", {width, height});
	draw->AddRectFilled(origin, {origin.x + width, origin.y + ruler + count * row}, IM_COL32(29, 34, 40, 255));

	const float mouseX = ImGui::GetIO().MousePos.x, mouseY = ImGui::GetIO().MousePos.y;

	// 창 밖의 마우스 좌표는 ImGui가 매우 큰 음수로 표시할 수 있다. 정수 변환 전에 범위를 제한한다.
	const float localTick = clamp((mouseX - left) / scale, 0.f, static_cast<float>(duration - 1));
	const int mouseTick = static_cast<int>(localTick);
	const bool release = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
	const bool dragging = ImGui::IsMouseDown(ImGuiMouseButton_Left) || release;
	Json draft;
	string reason;

	if (cursor.drag >= 1 && cursor.drag <= 3 && dragging && !ImGui::IsKeyPressed(ImGuiKey_Escape, false) &&
		ById(tracks, cursor.cue))
	{
		draft = generated ? Preview_HarborInterval(s, *ById(tracks, cursor.cue), harborIndex, mouseTick - cursor.grabTick, reason)
			: Preview_Interval(s, take, mouseTick, reason);
	}

	// LostArk의 CompositionSequencer처럼 이동 전 박스 위에 노란 사각형을 덧칠하지 않는다.
	// 보스는 사본의 위치에 트랙 고유색과 선택 테두리를 한 번만 그린다.
	const auto& shown = !draft.is_null() ? draft.at("tracks") : tracks;

	// 목록의 주소가 아니라 분류와 자원 ID를 받는다. 액션이나 필터가 바뀌었으면 원본을 다시 검증한다.
	string dropped;
	bool dropPreview = false;

	if (!generated && ImGui::BeginDragDropTarget())
	{
		if (const auto* payload = ImGui::AcceptDragDropPayload("DNF_SEQUENCE_ASSET",
			ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
		{
			const string data(static_cast<const char*>(payload->Data), static_cast<size_t>(payload->DataSize));
			const string prefix = SelectedKind() + "\n";
			const auto* asset = data.starts_with(prefix) ? FindAsset(s, data.substr(prefix.size())) : nullptr;

			if (asset && mouseX >= labelsRight && mouseX < left + duration * scale && mouseY >= rulerY + ruler &&
				CanPick(s, SelectedKind(), *asset))
			{
				dropPreview = true;

				if (payload->IsDelivery())
				{
					dropped = asset->id;
				}
			}
		}

		ImGui::EndDragDropTarget();
	}

	// 확대해도 트랙 이름과 접기 버튼은 화면 왼쪽에 남는다.
	const float labelX = labelsRight - label;
	const float laneWidth = origin.x + width - labelX;
	draw->PushClipRect({labelX, rulerY + ruler}, {origin.x + width, origin.y + height}, true);
	CompositionTimeline::Draw_Lane(draw, 1, {labelX, origin.y + ruler}, laneWidth, label, row * layout.stageRows,
		IM_COL32_WHITE, "Stages");
	for (size_t i = 0; i < sequenceLanes.size(); ++i)
	{
		const auto& lane = sequenceLanes[i];
		const float y = origin.y + ruler + layout.first[i] * row;
		const float laneHeight = row * layout.height[i];
		CompositionTimeline::Draw_Lane(draw, i % 2, {labelX, y}, laneWidth, label, laneHeight,
			CompositionTimeline::TrackColor(lane.kind, true), lane.label);
		const float mid = y + row * .5f;
		const float half = min(row, ImGui::GetFrameHeight()) * .5f;
		const float x = labelsRight - half - 4.f;
		const bool hovered = ImGui::IsItemHovered() && mouseX < labelsRight && mouseY >= max(y, rulerY + ruler) && mouseY < y + laneHeight;
		draw->AddRectFilled({x - half, mid - half}, {x + half, mid + half},
			ImGui::GetColorU32(hovered ? ImGuiCol_ButtonHovered : ImGuiCol_Button));
		if (collapsed[i])
		{
			draw->AddTriangleFilled({x - 3, mid - 5}, {x + 4, mid}, {x - 3, mid + 5}, IM_COL32_WHITE);
		}
		else
		{
			draw->AddTriangleFilled({x - 5, mid - 3}, {x + 5, mid - 3}, {x, mid + 4}, IM_COL32_WHITE);
		}

		if (hovered)
		{
			ImGui::SetTooltip("%s · %s", lane.label, generated || mouseX >= x - half ? "행 접기 / 펼치기" : "리소스 열기");
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			{
				if (generated || mouseX >= x - half)
				{
					collapsedNext[i] = !collapsed[i];
				}
				else
				{
					collapsedNext[i] = false;
					cursor.requestedTab = RowIndex(lane.kind);
					cursor.backdrop = string_view(lane.kind) == "scene";
					cursor.cutin = string_view(lane.kind) == "cinematic";
					ShowPanel(s, PANEL::RESOURCES);
				}
			}
		}
	}

	draw->PushClipRect({labelsRight, rulerY + ruler}, {origin.x + width, origin.y + height}, true);
	string over;
	int mode = 0;

	// 한 틱짜리 판정의 사각형은 실제 폭으로 남긴다. 같은 줄의 다음 배치 전까지만 설명을 쓴다.
	vector<float> nextEdge(count, origin.x + width);
	vector<float> spaceUntil(shown.size());

	for (auto it = layout.order.rbegin(); it != layout.order.rend(); ++it)
	{
		const auto& box = shown.at(*it);
		const auto& kind = box.at("kind").get_ref<const string&>();
		if (collapsed.at(Sequence_Lane(kind)))
		{
			continue;
		}
		auto& edge = nextEdge.at(firstRow(kind) + layout.offsets.at(*it));
		spaceUntil.at(*it) = edge;
		edge = left + Value(box, "start") * scale;
	}

	const bool selecting = cursor.drag == 5 && dragging;
	const ImVec2 anchor{left + marquee.anchor.x, origin.y + marquee.anchor.y};
	const ImVec2 lo{min(anchor.x, mouseX), min(anchor.y, mouseY)}, hi{max(anchor.x, mouseX), max(anchor.y, mouseY)};
	marquee.candidates.clear();
	if (selecting && marquee.additive)
	{
		marquee.candidates = cursor.selection;
	}
	for (size_t pos : layout.order)
	{
		const auto& c = shown.at(pos);
		const auto& kind = c.at("kind").get_ref<const string&>();
		const float y = origin.y + ruler + (firstRow(kind) + layout.offsets.at(pos)) * row;
		const float a = left + Value(c, "start") * scale;

		// 한 틱의 폭이 작아도 선택할 수 있게 화면 표시에만 최소 너비를 둔다.
		const float b = max(a + 8.f, left + Value(c, "end") * scale);
		const float top = y + 1.f;
		const auto& key = c.at("id").get_ref<const string&>();
		const auto& title = c.at("label").get_ref<const string&>();
		if (selecting && hi.x >= a && lo.x <= b)
		{
			const float stageTop = origin.y + ruler + layout.offsets.at(pos) * row;
			if ((kind == "actor" && hi.y >= stageTop && lo.y <= stageTop + row) ||
				(!collapsed.at(Sequence_Lane(kind)) && hi.y >= top && lo.y <= top + boxHeight))
			{
				marquee.Include(shown, c);
			}
		}
		const bool selected = selecting ? marquee.candidates.contains(key) : cursor.selection.contains(key);
		if (kind == "actor")
		{
			const float stageY = origin.y + ruler + layout.offsets.at(pos) * row;
			const string name = "STAGE_" + to_string(layout.stages.at(pos));
			CompositionTimeline::Draw_Bar(draw, 0, {a, stageY + 1.f}, {b, stageY + 1.f + boxHeight},
				name.c_str(), selected, false, CompositionTimeline::StageColor);
			if (mouseX >= labelsRight && mouseX >= a && mouseX < b && mouseY >= stageY && mouseY < stageY + row)
			{
				over = key;
				mode = 1;
			}
		}
		if (collapsed.at(Sequence_Lane(kind)))
		{
			continue;
		}
		const auto color = CompositionTimeline::TrackColor(kind);
		const bool outside = !Draw_SequenceBar(draw, {a, top}, {b, top + boxHeight}, kind, c.at("role").get_ref<const string&>(),
			title.c_str(), selected, color);

		if (outside)
		{
			const string caption = title + "  [" +
				to_string(Value(c, "start")) + ", " + to_string(Value(c, "end")) + ")";
			const float room = spaceUntil.at(pos) - b - 10.f;

			if (room >= ImGui::CalcTextSize(caption.c_str()).x)
			{
				CompositionTimeline::Draw_Label(draw, {b, top}, room + 8.f, boxHeight, caption.c_str(),
					cursor.selection.contains(key) ? CompositionTimeline::SelectedColor : CompositionTimeline::TrackColor(kind, true));
			}
		}

		if (mouseX >= labelsRight && mouseX >= a && mouseX < b && mouseY >= y && mouseY < y + row)
		{
			over = c.at("id");

			const float edge = min(5.f, (b - a) / 4);
			mode = mouseX - a < edge ? 2 : b - mouseX < edge ? 3 : 1;
		}
	}

	if (!collapsed.at(Sequence_Lane("sound")))
	{
		for (size_t i = 0; i < sounds.size(); ++i)
		{
			const auto& sound = sounds[i];
			const float y = origin.y + ruler + (firstRow("sound") + layout.soundOffsets[i]) * row;
			const float top = y + (row - boxHeight) * .5f;
			const float a = left + float(sound.startMs / Dnf::MillisecondsPerTick) * scale;
			const float b = min(left + duration * scale, max(a + 8.f, left + float(sound.endMs / Dnf::MillisecondsPerTick) * scale));
			if (b <= a)
			{
				continue;
			}
			CompositionTimeline::Draw_Bar(draw, RowIndex("sound"), {a, top}, {b, top + boxHeight},
				sound.label.c_str(), false, false, CompositionTimeline::TrackColor("sound"));
			if (mouseX >= labelsRight && mouseX >= a && mouseX < b && mouseY >= y && mouseY < y + row && ImGui::IsWindowHovered())
			{
				ImGui::SetTooltip("게임 원음 · 자동  %.0f – %.0f ms\n%s\n%s", sound.startMs, sound.endMs, sound.label.c_str(), sound.asset.c_str());
			}
		}
	}

	if (dropPreview)
	{
		const string kind = SelectedKind();
		const float laneY = origin.y + ruler + firstRow(kind) * row;
		const float x = left + mouseTick * scale;
		const float right = max(x + 8.f, left + min(duration, mouseTick + 10) * scale);

		const float top = laneY + (row - boxHeight) * .5f;
		const char* title = kind == "scene" ? "Scene Profile" : lanes[cursor.kind].label;
		Draw_SequenceBar(draw, {x, top}, {right, top + boxHeight}, kind, {}, title, true, CompositionTimeline::TrackColor(kind));
	}

	if (mouseY < rulerY + ruler)
	{
		over.clear();
	}
	if (ImGui::IsItemHovered() && !over.empty())
	{
		ImGui::SetMouseCursor(mode == 1 ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_ResizeEW);

		const Json* hovered = ById(tracks, over);
		ImGui::SetTooltip("%s  [%d, %d) ms\n%s · %s\nShift 또는 Ctrl+클릭으로 여러 배치 선택", hovered->at("label").get_ref<const string&>().c_str(),
						  CompositionTimeline::Milliseconds(Value(*hovered, "start")),
						  CompositionTimeline::Milliseconds(Value(*hovered, "end")), over.c_str(), generated ? "항구 · 전체 판정 동시 이동" : Box_Scope(take, *hovered));
	}

	if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && mouseX >= labelsRight &&
		(mouseX < left + duration * scale || !over.empty()))
	{
		StopSequence();
		cursor.oldTick = cursor.tick;
		cursor.grabTick = mouseTick;
		const bool extend = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
		if (over.empty())
		{
			if (mouseY < rulerY + ruler)
			{
				cursor.drag = 4;
				cursor.tick = mouseTick;
			}
			else
			{
				cursor.drag = 5;
				marquee.anchor = {mouseX - left, mouseY - origin.y};
				marquee.additive = extend;
			}
		}
		else
		{
			const auto& c = *ById(tracks, over);
			if (extend || !cursor.selection.contains(over))
			{
				Select_Cue(s, take, c, extend);
			}
			else
			{
				auto selected = move(cursor.selection);
				Select_Cue(s, take, c);
				cursor.selection = move(selected);
			}
			if (generated)
			{
				s.showBox = false;
			}
			if (cursor.cue == over)
			{
				cursor.tick = clamp(mouseTick, Value(c, "start"), Value(c, "end") - 1);
			}
			cursor.drag = extend ? 0 : mode;
			cursor.oldStart = Value(c, "start");
			cursor.oldEnd = Value(c, "end");
		}
	}

	// Box Detail을 열면 도킹 탭이 포커스를 가져갈 수 있다. 시작한 드래그는 버튼을 놓을 때까지 시간표가 맡는다.
	if (cursor.drag && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		cursor.drag = 0;
		cursor.tick = cursor.oldTick;
	}

	if (cursor.drag && dragging)
	{
		if (cursor.drag == 4)
		{
			cursor.tick = mouseTick;
		}
		else if (cursor.drag == 5)
		{
			draw->AddRectFilled(lo, hi, IM_COL32(83, 157, 245, 43));
			draw->AddRect(lo, hi, IM_COL32(148, 201, 255, 255));
			if (release)
			{
				cursor.selection = move(marquee.candidates);
				if (!cursor.selection.contains(cursor.cue))
				{
					cursor.cue = cursor.selection.empty() ? string{} : *cursor.selection.begin();
				}
			}
		}
		else if (!reason.empty())
		{
			ImGui::SetTooltip("%s", reason.c_str());

			if (release)
			{
				s.status = reason;
			}
		}
		else if (!draft.is_null())
		{
			auto& changed = draft.at("tracks");
			const auto& cue = *ById(changed, cursor.cue);
			const int start = Value(cue, "start"), end = Value(cue, "end");
			cursor.tick = cursor.drag == 3 ? end - 1 : start;

			ImGui::SetTooltip("[%d, %d)  ·  %d ms  ·  Esc 취소", start, end,
				CompositionTimeline::Milliseconds(end - start));

			if (release)
			{
				if (generated)
				{
					auto rules = Harbor_Rules(s);
					auto& rule = rules.at(harborIndex);
					rule.windup = Value(changed.front(), "end");
					rule.tail = Value(draft, "duration") - rule.windup - Shared::Harbor_Delay(rule);
					Store_HarborRules(s, rules);
				}
				else
				{
					Mark_ActionChanged(s);
				}
				take.swap(draft);
			}
		}

		if (release)
		{
			cursor.drag = 0;
		}
	}
	else
	{
		cursor.drag = 0;
	}

	draw->PopClipRect();
	draw->PopClipRect();
	draw->PushClipRect({labelsRight, rulerY}, {origin.x + width, origin.y + height}, true);
	CompositionTimeline::Draw_Ruler(draw, {origin.x, rulerY}, label, ruler, origin.y + height, duration, scale);
	const float x = sourceClock || cursor.playing ? left + frameTick * scale : left + cursor.tick * scale;
	CompositionTimeline::Draw_Cursor(draw, x, rulerY, origin.y + height);
	draw->PopClipRect();
	ImGui::EndChild();

	if (!dropped.empty())
	{
		collapsedNext.at(Sequence_Lane(SelectedKind())) = false;
		s.SelectAsset(dropped);
		cursor.tick = mouseTick;
		AddCue(s, take);
	}

	if (boxes)
	{
		Draw_BoxList(s, take);
	}
}

// 필터가 바뀌었을 때만 첫 액션으로 이동한다. 같은 대상에서 골라 둔 액션과 커서 위치는 유지한다.
static bool SelectVisibleAction(Studio& s, string_view group = "All")
{
	auto& takes = s.actions.at("actions");
	Json* previous = ById(takes, s.selectedAction);

	if (previous && MatchesAction(s, *previous, group))
	{
		return true;
	}

	StopSequence();
	cursor.search[0] = '\0';
	s.selectedAction.clear();

	if (group == "Character" || s.ownerFilter.starts_with("character/"))
	{
		for (const auto& binding : Read_SkillBindings(s))
		{
			const auto* action = ById(takes, binding.action);
			if (action && MatchesAction(s, *action, group))
			{
				s.selectedAction = binding.action;
				return true;
			}
		}
	}

	for (const auto& candidate : takes)
	{
		if (MatchesAction(s, candidate, group))
		{
			s.selectedAction = candidate.at("id").get<string>();
			return true;
		}
	}

	return false;
}

// 통합 리소스에서 쓰는 분류 경로로 묶는다. 긴 원본 프레임 목록은 화면에 들어오는 행만 제출한다.
// 선택은 설치된 ID 하나다. 검색·접기·미리보기만으로 액션 문서에 박스를 만들지 않는다.
static void Draw_AssetTree(Studio& s, const string& kind)
{
	map<string_view, vector<const Asset*>> folders;

	for (const auto& asset : s.assets)
	{
		// 효과 ID는 아틀라스 인덱스에 등록되어 있다. 해당하지 않는 파일은 JSON 목록과 대조할 필요가 없다.
		if ((kind == "effect" || kind == "cinematic") && !s.resourceIndex->clips.contains(asset.id))
		{
			continue;
		}

		if (!CanPick(s, kind, asset))
		{
			continue;
		}

		if (cursor.assetSearch[0] && asset.name.find(cursor.assetSearch) == string::npos &&
			asset.id.find(cursor.assetSearch) == string::npos && asset.group.find(cursor.assetSearch) == string::npos &&
			asset.source.find(cursor.assetSearch) == string::npos)
		{
			continue;
		}

		folders[asset.group].push_back(&asset);
	}

	if (folders.empty())
	{
		ImGui::TextDisabled("표시할 리소스가 없습니다.");
	}

	for (const auto& [path, entries] : folders)
	{
		if (cursor.assetSearch[0])
		{
			ImGui::SetNextItemOpen(true);
		}

		if (!ImGui::TreeNodeEx(path.data(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth,
							   "%s  (%d)", path.data(), static_cast<int>(entries.size())))
		{
			continue;
		}

		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(entries.size()));

		while (clipper.Step())
		{
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
			{
				const auto& asset = *entries[i];
				ImGui::PushID(asset.id.c_str());

				if (ImGui::Selectable(asset.name.c_str(), s.selectedAsset == asset.id))
				{
					s.SelectAsset(asset.id);
				}

				if (ImGui::BeginDragDropSource())
				{
					const string payload = kind + "\n" + asset.id;
					ImGui::SetDragDropPayload("DNF_SEQUENCE_ASSET", payload.data(), payload.size());
					ImGui::Text("%s  ·  %s", lanes[cursor.kind].label, asset.name.c_str());
					ImGui::EndDragDropSource();
				}

				ImGui::SetItemTooltip("%s\n%s\n시간표에 끌어 놓으면 해당 시각에 추가합니다.", asset.id.c_str(), asset.source.c_str());
				ImGui::PopID();
			}
		}

		ImGui::TreePop();
	}
}

// 콜라이더와 로직은 이미지가 없다. 선택한 액션이 보관하는 박스를 원본 목록과 같은 자리에서 찾는다.
static void Draw_LogicTree(Studio& s, Json& take, const string& kind)
{
	if (!ImGui::TreeNodeEx("현재 액션", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth))
	{
		return;
	}

	int matches = 0;

	for (const auto& cue : take.at("tracks"))
	{
		const auto& label = cue.at("label").get_ref<const string&>();
		const auto& id = cue.at("id").get_ref<const string&>();

		if (cue.at("kind") != kind)
		{
			continue;
		}

		if (cursor.assetSearch[0] && label.find(cursor.assetSearch) == string::npos &&
			id.find(cursor.assetSearch) == string::npos)
		{
			continue;
		}

		++matches;
		ImGui::PushID(id.c_str());

		if (ImGui::Selectable(label.c_str(), cursor.selection.contains(id)))
		{
			StopSequence();
			Select_Cue(s, take, cue, ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift);
		}

		ImGui::SetItemTooltip("%s  [%d, %d)", id.c_str(), Value(cue, "start"), Value(cue, "end"));
		ImGui::PopID();
	}

	if (!matches)
	{
		ImGui::TextDisabled("일치하는 박스가 없습니다.");
	}

	ImGui::TreePop();
}

// Preview는 실제 배치의 시작에서만 재생한다. 정의만 선택한 상태에서는 임시 박스나 서버 판정을 만들지 않는다.
static const Json* Logic_PreviewBox(const Json& take, const string& id)
{
	const Json* first = nullptr;
	for (const auto& cue : take.at("tracks"))
	{
		if (cue.value("logicId", "") != id)
		{
			continue;
		}
		if (cue.at("id") == cursor.cue)
		{
			return &cue;
		}
		if (!first || Value(cue, "start") < Value(*first, "start"))
		{
			first = &cue;
		}
	}
	return first;
}

static void Draw_LogicTemplates(const Studio& s, LOGIC_EDITOR& edit)
{
	if (cursor.assetSearch[0])
	{
		ImGui::SetNextItemOpen(true);
	}
	if (!ImGui::TreeNodeEx("기존 보스 판정", ImGuiTreeNodeFlags_SpanAvailWidth))
	{
		return;
	}
	for (const char* key : {"patterns", "venusPatterns"})
	{
		for (const auto& row : s.game.at(key))
		{
			const string id = Logic_TemplateID(row);
			const string& name = row.at("name").get_ref<const string&>();
			const int gate = row.value("gate", 0);
			const string owner = gate ? format("{}관문 {}페이즈", gate, Value(row, "phase")) : "미카엘라";
			const string title = owner + " · " + name;
			if (cursor.assetSearch[0] && title.find(cursor.assetSearch) == string::npos && id.find(cursor.assetSearch) == string::npos)
			{
				continue;
			}
			ImGui::PushID(id.c_str());
			if (ImGui::Selectable(title.c_str(), edit.templateId == id))
			{
				// 템플릿만 선택한다. 현재 관문·편집 대상·저장 문서는 Create 전까지 바꾸지 않는다.
				edit.templateId = id;
				edit.type = 0;
				snprintf(edit.name, sizeof(edit.name), "%s", name.c_str());
			}
			ImGui::SetItemTooltip("%s\n%d ms  ·  반경 %.1f칸  ·  피해 %d  ·  %s\nCreate Logic으로 복사합니다.",
				id.c_str(), CompositionTimeline::Milliseconds(row.value("logicDuration", 1)),
				row.at("radius").get<double>(), Value(row, "damage"), row.at("target").get_ref<const string&>().c_str());
			ImGui::PopID();
		}
	}
	ImGui::TreePop();
}

static void Draw_LogicCatalog(Studio& s, Json& take)
{
	auto& edit = logicEditor;
	const auto* catalog = s.actions.contains("logicCatalog") ? &s.actions.at("logicCatalog") : nullptr;
	ImGui::SeparatorText("Logic Catalog");
	ImGui::TextDisabled("Logic %zu개  ·  기존 보스 판정 %zu개", catalog ? catalog->size() : size_t{},
		s.game.at("patterns").size() + s.game.at("venusPatterns").size());
	ImGui::SetItemTooltip("%s", s.status.c_str());
	ImGui::SetNextItemWidth(-1.f);
	ImGui::InputTextWithHint("##logic-search", "이름 · ID 검색", cursor.assetSearch, sizeof(cursor.assetSearch));
	const float reserve = ImGui::GetFrameHeightWithSpacing() * 6.f + ImGui::GetTextLineHeightWithSpacing() * 4.f;
	const float height = max(ImGui::GetTextLineHeightWithSpacing() * 5.f, ImGui::GetContentRegionAvail().y - reserve);
	if (ImGui::BeginChild("##logic-list", {0.f, height}, ImGuiChildFlags_Borders))
	{
		if (catalog && !catalog->empty())
		{
			for (const char* type : logicTypes)
			{
				if (!ImGui::TreeNodeEx(type, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth))
				{
					continue;
				}
				for (const auto& logic : *catalog)
				{
					const auto& id = logic.at("id").get_ref<const string&>();
					const auto& name = logic.at("name").get_ref<const string&>();
					if (logic.at("type") != type || (cursor.assetSearch[0] && name.find(cursor.assetSearch) == string::npos &&
						id.find(cursor.assetSearch) == string::npos))
					{
						continue;
					}
					ImGui::PushID(id.c_str());
					if (ImGui::Selectable(name.c_str(), edit.selected == id))
					{
						edit.selected = id;
					}
					ImGui::SetItemTooltip("%s  ·  %s", type, id.c_str());
					ImGui::PopID();
				}
				ImGui::TreePop();
			}
		}
		else
		{
			ImGui::TextDisabled("Create Logic으로 정의를 추가하세요.");
		}
		Draw_LogicTemplates(s, edit);
		Draw_LogicTree(s, take, "stage");
	}
	ImGui::EndChild();

	ImGui::SeparatorText("Create Logic");
	if (!edit.templateId.empty())
	{
		ImGui::TextDisabled("원본 %s", edit.templateId.c_str());
		SameLineIfFits(ButtonWidth("해제"));
		if (ImGui::SmallButton("해제"))
		{
			edit.templateId.clear();
			edit.name[0] = '\0';
		}
	}
	for (int i = 0; i < int(logicTypes.size()); ++i)
	{
		if (i)
		{
			SameLineIfFits(ButtonWidth(logicTypes[i]) + ImGui::GetFrameHeight());
		}
		ImGui::RadioButton(logicTypes[i], &edit.type, i);
	}
	const auto width = ButtonWidth("Create Logic");
	ImGui::SetNextItemWidth(max(76.f, ImGui::GetContentRegionAvail().x - width - ImGui::GetStyle().ItemSpacing.x));
	ImGui::InputTextWithHint("##logic-name", "Logic display name", edit.name, sizeof(edit.name));
	SameLineIfFits(width);
	ImGui::BeginDisabled(!ValidPatternName(edit.name));
	if (ImGui::Button("Create Logic"))
	{
		const string id = Create_Logic(s, edit.name, logicTypes[edit.type], edit.templateId);
		if (!id.empty())
		{
			edit.selected = id;
			edit.templateId.clear();
			edit.name[0] = cursor.assetSearch[0] = '\0';
		}
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("공백 이외의 글자를 포함해 1~32자로 입력하세요.");
	}

	ImGui::SeparatorText("Selected Logic");
	const auto* selected = Find_Logic(s, edit.selected);
	if (!selected)
	{
		ImGui::TextDisabled("위에서 Logic을 만들거나 선택하세요.");
		if (ImGui::Button("Add / Append"))
		{
			AddCue(s, take);
		}
		ImGui::SetItemTooltip("공유 정의를 사용하지 않는 기본 Logic 박스를 현재 틱에 추가합니다.");
		return;
	}

	const string id = edit.selected;
	const string name = selected->at("name");
	const int references = Logic_References(s, id);
	ImGui::TextUnformatted(name.c_str());
	SameLineIfFits(ButtonWidth("Rename"));
	if (ImGui::Button("Rename"))
	{
		snprintf(edit.rename, sizeof(edit.rename), "%s", name.c_str());
		ImGui::OpenPopup("Rename Logic");
	}
	if (ImGui::BeginPopup("Rename Logic"))
	{
		ImGui::InputText("##logic-rename", edit.rename, sizeof(edit.rename));
		ImGui::BeginDisabled(!ValidPatternName(edit.rename));
		if (ImGui::Button("Rename"))
		{
			Json renamed = *selected;
			renamed["name"] = edit.rename;
			if (Apply_LogicValues(s, renamed))
			{
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::EndDisabled();
		ImGui::EndPopup();
	}
	ImGui::TextDisabled("%s  ·  %s  ·  참조 %d개", id.c_str(), selected->at("type").get_ref<const string&>().c_str(), references);
	if (selected->contains("sourcePatternId"))
	{
		ImGui::SetItemTooltip("원본 %s  ·  %d ms", selected->at("sourcePatternId").get_ref<const string&>().c_str(),
			CompositionTimeline::Milliseconds(selected->value("defaultTicks", 1)));
	}
	ImGui::BeginDisabled(references != 0);
	const bool remove = ImGui::Button("Delete Logic");
	ImGui::EndDisabled();
	if (references && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("모든 배치와 Outcomes 연결을 해제해야 삭제할 수 있습니다.");
	}
	if (remove && Delete_Logic(s, id))
	{
		edit.selected.clear();
		return;
	}
	SameLineIfFits(ButtonWidth("Append"));
	if (ImGui::Button("Append"))
	{
		Append_Logic(s, take, id);
		return;
	}
	SameLineIfFits(ButtonWidth("Preview"));
	const auto* preview = Logic_PreviewBox(take, id);
	ImGui::BeginDisabled(!preview);
	const bool playing = preview && sourcePreview.kind == "stage" && sourcePreview.id == preview->at("id").get_ref<const string&>();
	if (ImGui::Button(playing ? "Stop Preview" : "Preview") && preview)
	{
		if (playing)
		{
			End_SourcePreview(s);
		}
		else
		{
			Begin_SourcePreview(s, "stage", preview->at("id"),
				max(1., double(Value(*preview, "end") - Value(*preview, "start")) / Dnf::TicksPerSecond));
		}
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s", preview ? "선택한 구간부터 화면만 재생합니다. 서버 판정은 Play Pattern으로 확인하세요." :
			"현재 액션에 Append한 뒤 재생할 수 있습니다.");
	}
}

static void Preview_AssetButton(Studio& s, const string& kind, const Asset& asset)
{
	const auto& id = asset.id;
	const bool playing = sourcePreview.kind == kind && sourcePreview.id == id;
	if (!ImGui::Button(playing ? "Stop Preview" : "Preview"))
	{
		return;
	}
	if (playing)
	{
		End_SourcePreview(s);
		return;
	}
	if (kind == "sound")
	{
		Preview_Sound(s, asset.id);
		return;
	}

	const int count = AssetFrames(s, id);
	Begin_SourcePreview(s, kind, id, count > 1 ? count / max(1., AssetFps(s, id)) : 2.);
	if (kind == "effect" || kind == "cinematic")
	{
		for (const auto& binding : Read_SkillBindings(s))
		{
			if (binding.effect == id && !binding.action.empty())
			{
				sourcePreview.skill = binding.action;
				sourcePreview.duration = double(binding.ticks) / Dnf::TicksPerSecond;
				if (Ready_SkillPages(s, binding.action))
				{
					Play_EffectAudio(s, binding.action, 0);
				}
				break;
			}
		}
	}
}

static void Draw_GameSounds(Studio& s, const Json& take)
{
	const auto sounds = Sequence_Sounds(s, take);
	if (sounds.empty())
	{
		return;
	}

	ImGui::SeparatorText("Sound · 게임 원음");
	const float height = min(5.f, float(sounds.size())) * ImGui::GetFrameHeightWithSpacing();
	if (ImGui::BeginChild("##game-sounds", {0.f, height}))
	{
		for (int i = 0; i < int(sounds.size()); ++i)
		{
			const auto& sound = sounds[i];
			ImGui::PushID(i);
			if (ImGui::SmallButton("Preview"))
			{
				Preview_Sound(s, sound.asset);
			}
			ImGui::SameLine();
			ImGui::Text("%.0f ms  %s", sound.startMs, sound.label.c_str());
			ImGui::SetItemTooltip("%s", sound.asset.c_str());
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
}

// 원본 ms는 그대로 두고, 사용자가 편집을 시작할 때만 저작 문서의 20 Hz 정수 틱으로 옮긴다.
static bool Copy_SkillSounds(Studio& s, Json& take)
{
	const auto sounds = Sequence_Sounds(s, take);
	auto& tracks = take.at("tracks");
	if (sounds.empty() || Player_SkillKey(take).empty() || tracks.size() + sounds.size() > 256)
	{
		return false;
	}

	const auto first = tracks.size();
	const int duration = Value(take, "duration");
	for (const auto& sound : sounds)
	{
		if (sound.startMs >= duration * Dnf::MillisecondsPerTick)
		{
			continue;
		}
		const int tick = clamp(int(round(sound.startMs / Dnf::MillisecondsPerTick)), 0, duration - 1);
		const int length = max(1, int(ceil((sound.endMs - sound.startMs) / Dnf::MillisecondsPerTick)));
		tracks.push_back({{"id", New_CueID(tracks, "sound")}, {"kind", "sound"}, {"role", ""},
			{"asset", sound.asset}, {"label", sound.label}, {"start", tick}, {"end", min(duration, tick + length)},
			{"x", 320}, {"y", 180}, {"size", 100}, {"radius", 2.0}, {"damage", 0}, {"target", "all"}});
	}
	if (tracks.size() == first)
	{
		return false;
	}
	StopSequence();
	Select_Cue(s, take, tracks.at(first));
	Mark_ActionChanged(s);
	return true;
}

static void Draw_ResourceTab(Studio& s, Json& take)
{
	const string kind = SelectedKind();
	if (kind == "sound")
	{
		Draw_GameSounds(s, take);
		if (!Player_SkillKey(take).empty())
		{
			if (!Sequence_Sounds(s, take).empty())
			{
				if (ImGui::Button("원음 전체를 편집 박스로 복사") && !Copy_SkillSounds(s, take))
				{
					s.status = "사용 가능한 원음과 배치 수를 확인하세요.";
				}
				ImGui::SetItemTooltip("50 ms 단위로 복사합니다. 배치를 모두 지우면 원본 시각으로 돌아갑니다.");
			}
			ImGui::TextWrapped("직접 추가한 Sound가 있으면 스킬 기본음 대신 해당 배치를 재생합니다.");
		}
		ImGui::SeparatorText("Sound Resources");
	}
	if (kind == "stage")
	{
		Draw_LogicCatalog(s, take);
		return;
	}
	const bool logic = kind == "collider" || kind == "stage";
	const auto* asset = logic ? nullptr : FindAsset(s, s.selectedAsset);
	const auto* cue = logic ? ById(take.at("tracks"), cursor.cue) : nullptr;
	const bool ready = logic ? cue && cue->at("kind") == kind : asset && CanPick(s, kind, *asset);

	if (ready && logic)
	{
		ImGui::Text("선택  %s  ·  %s", cue->at("label").get_ref<const string&>().c_str(),
					cue->at("id").get_ref<const string&>().c_str());
	}
	else if (ready)
	{
		ImGui::Text("선택  %s  ·  %s", asset->name.c_str(), asset->id.c_str());
		ImGui::SetItemTooltip("%s\n%s", asset->path.c_str(), asset->source.c_str());
	}
	else
	{
		ImGui::TextDisabled("%s", logic ? "새 박스는 현재 틱에 추가됩니다." : "목록에서 원본을 선택하세요.");
	}

	ImGui::BeginDisabled(!ready);

	if (asset)
	{
		Preview_AssetButton(s, kind, *asset);
	}
	else
	{
		const string id = logic && ready ? cue->at("id").get<string>() : "";
		const bool playing = sourcePreview.kind == kind && sourcePreview.id == id;
		if (ImGui::Button(playing ? "Stop Preview" : "Preview") && ready)
		{
			if (playing)
			{
				End_SourcePreview(s);
			}
			else
			{
				Begin_SourcePreview(s, kind, id, max(1., double(Value(*cue, "end") - Value(*cue, "start")) / Dnf::TicksPerSecond));
			}
		}
	}

	ImGui::EndDisabled();
	SameLineIfFits(ButtonWidth("Add / Append"));
	ImGui::BeginDisabled(!logic && !ready);

	if (ImGui::Button("Add / Append"))
	{
		AddCue(s, take);
		s.showBox = true;
	}

	ImGui::EndDisabled();

	if (kind == "stage" || kind == "collider")
	{
		// 추가 직후에는 배열 주소가 달라질 수 있어 ID로 선택을 다시 찾는다.
		Draw_LogicBinding(s, take);
	}

	if (cursor.kind == 0 || cursor.kind == 1)
	{
		const bool actor = cursor.kind == 0;
		const char* label = actor ? "배경으로 추가" : "컷인으로 추가";

		SameLineIfFits(ImGui::GetFrameHeight() + ImGui::CalcTextSize(label).x + ImGui::GetStyle().ItemInnerSpacing.x);
		ImGui::Checkbox(label, actor ? &cursor.backdrop : &cursor.cutin);
	}

	ImGui::SetNextItemWidth(-1.f);
	ImGui::InputTextWithHint("##find-asset", "이름 · ID · 원본 경로 검색", cursor.assetSearch, sizeof(cursor.assetSearch));

	const float listHeight = max(ImGui::GetTextLineHeightWithSpacing() * 3.f, ImGui::GetContentRegionAvail().y);

	if (ImGui::BeginChild("##available", {0.f, listHeight}, ImGuiChildFlags_Borders))
	{
		if (logic)
		{
			Draw_LogicTree(s, take, kind);
		}
		else
		{
			Draw_AssetTree(s, kind);
		}
	}

	ImGui::EndChild();
}

static vector<const Json*> Animation_Clips(const Json& source)
{
	vector<const Json*> clips;
	for (const auto& box : source.at("tracks"))
	{
		if (box.at("kind") == "actor")
		{
			clips.push_back(&box);
		}
	}
	stable_sort(clips.begin(), clips.end(), [](const Json* left, const Json* right)
	{
		return Value(*left, "start") < Value(*right, "start");
	});
	return clips;
}

// 입력 액션과 목적지가 같을 수도 있다. 원본의 Animation 길이와 자원을 모두 읽은 뒤 한 번만 교체한다.
// 선택한 단계에 이어 붙일 때는 기존 그룹을 사용하고, 새 단계는 독립된 배치 ID를 받는다.
static bool Append_Action(Studio& s, Json& take, const Json& source, bool toSelected)
{
	const auto clips = Animation_Clips(source);
	if (source.at("owner") != take.at("owner") || clips.empty())
	{
		s.status = "현재 대상과 같은 배우의 Animation을 선택하세요.";
		return false;
	}

	Json next = take.at("tracks");
	if (next.size() + clips.size() > 256)
	{
		s.status = "추가 후 한 액션의 박스 수는 256개 이하여야 합니다.";
		return false;
	}

	string group;
	if (toSelected)
	{
		auto* selected = ById(next, cursor.cue);
		if (!selected || selected->at("kind") != "actor")
		{
			s.status = "Stages 또는 Animation에서 이어 붙일 구간을 선택하세요.";
			return false;
		}
		group = selected->contains("group") ? selected->at("group").get<string>() : New_Group(next);
		(*selected)["group"] = group;
	}

	int tick = 0;
	for (const auto& box : next)
	{
		if (box.at("kind") == "actor" && (!toSelected || box.value("group", "") == group))
		{
			tick = max(tick, Value(box, "end"));
		}
	}

	const int first = tick;
	const int duration = Value(take, "duration");
	for (const auto* clip : clips)
	{
		const auto* asset = FindAsset(s, clip->at("asset"));
		if (!asset || !CanPick(s, "actor", *asset))
		{
			s.status = "목적지에 배치할 수 없는 Animation이 포함되어 있습니다.";
			return false;
		}

		Json copy = *clip;
		copy["id"] = New_CueID(next, "actor");
		copy["role"] = "";
		copy.erase("group");
		if (toSelected)
		{
			copy["group"] = group;
		}
		copy["start"] = tick;
		tick += Value(*clip, "end") - Value(*clip, "start");
		copy["end"] = tick;
		next.push_back(move(copy));
	}

	// 베누스 관문의 길이는 서버 주기와 같다. 미리보기용 동작을 추가할 때 주기를 암묵적으로 바꾸지 않는다.
	if (tick > 12000 || (take.contains("venus") && tick > duration))
	{
		s.status = take.contains("venus") ? "추가 구간이 관문 주기를 넘습니다. 먼저 총 틱을 조정하세요." :
			"추가 구간이 최대 12000틱을 넘습니다.";
		return false;
	}

	StopSequence();
	take.at("tracks").swap(next);
	take["duration"] = max(duration, tick);
	Select_Cue(s, take, take.at("tracks").back());
	Mark_ActionChanged(s);
	s.status = format("Animation {}개 추가 · [{}, {})틱{}", clips.size(), first, tick,
		take.contains("venus") ? " · 시퀀서 연출" : "");
	return true;
}

// 원본 동작은 별도 시계로 확인한다. 오른쪽의 편집 액션, 재생 커서와 서버 미리보기는 그대로 둔다.
static void Draw_AnimationSource(Studio& s, Json& take)
{
	static string sourceId, targetId;
	static char search[128]{};
	if (targetId != s.selectedAction)
	{
		targetId = s.selectedAction;
		sourceId = targetId;
		search[0] = '\0';
	}

	const auto& skills = Read_ActionSkills(s);
	// 편집 중인 배우를 맨 위에 둔다. 다른 배우의 동작도 비교할 수 있게 목록에 남긴다.
	map<pair<bool, string>, vector<const Json*>> folders;
	const Json* source = nullptr;
	const auto collect = [&](const Json& action)
	{
		const auto& owner = action.at("owner").get_ref<const string&>();
		const auto& id = action.at("id").get_ref<const string&>();
		if (id == sourceId)
		{
			source = &action;
		}
		const auto& tracks = action.at("tracks");
		if (any_of(tracks.begin(), tracks.end(), [](const Json& cue) { return cue.at("kind") == "actor"; }) &&
			Matches_ActionSearch(skills, action, search, true))
		{
			folders[{owner != take.at("owner").get_ref<const string&>(), owner}].push_back(&action);
		}
	};

	for (const auto& action : s.actions.at("actions"))
	{
		if (action.at("patternId") == "")
		{
			collect(action);
		}
	}
	for (int i = 0; i < int(raidBosses.size()); ++i)
	{
		for (const auto* action : RaidPatterns(s, i))
		{
			collect(*action);
		}
	}
	if (!source)
	{
		source = &take;
		sourceId = targetId;
	}

	ImGui::SetNextItemWidth(-1.f);
	ImGui::InputTextWithHint("##find-motion", "키 · 스킬 · 배우 · 클립 검색", search, sizeof(search));
	ImGui::SeparatorText("Selected Action");
	ImGui::TextUnformatted(Action_Title(skills, *source).c_str());
	ImGui::SetItemTooltip("%s", sourceId.c_str());

	// 첫 번째 버튼이 목적지의 tracks를 바꿀 수 있다. 원본 배치의 포인터는 버튼 처리 전에만 쓴다.
	const auto clips = Animation_Clips(*source);
	const float lines = clamp(float(clips.size()), 1.f, 3.f);
	if (ImGui::BeginChild("##slots", {0.f, lines * ImGui::GetTextLineHeightWithSpacing() + 2.f * ImGui::GetStyle().WindowPadding.y},
		ImGuiChildFlags_Borders))
	{
		for (size_t i = 0; i < clips.size(); ++i)
		{
			const auto& asset = clips[i]->at("asset").get_ref<const string&>();
			const int ms = CompositionTimeline::Milliseconds(Value(*clips[i], "end") - Value(*clips[i], "start"));
			ImGui::Text("%02zu  %d ms  ·  %s", i + 1, ms, asset.c_str());
			ImGui::SetItemTooltip("%s", asset.c_str());
		}
		if (clips.empty())
		{
			ImGui::TextDisabled("Animation 없음");
		}
	}
	ImGui::EndChild();

	const bool previewing = sourcePreview.kind == "action" && sourcePreview.id == sourceId;
	ImGui::BeginDisabled(clips.empty());
	if (ImGui::Button(previewing ? "Stop Preview" : "Preview Action"))
	{
		if (previewing)
		{
			End_SourcePreview(s);
		}
		else
		{
			Begin_SourcePreview(s, "action", sourceId, double(Value(*source, "duration")) / Dnf::TicksPerSecond);
			sourcePreview.take = *source;
			if (Ready_SkillPages(s, sourceId))
			{
				Play_SequenceAudio(s, sourcePreview.take, 0);
			}
			s.windows.strPreviewMotion = clips.front()->at("asset").get<string>();
			s.windows.dPreviewSeconds = 0.;
			s.windows.fPreviewSize = 2.f * clips.front()->value("size", 130);
		}
	}
	ImGui::SetItemTooltip("Preview와 플레이어 오른쪽에서 배우·이펙트·판정·사운드를 함께 한 번 재생합니다.");
	ImGui::EndDisabled();

	const bool compatible = !clips.empty() && source->at("owner") == take.at("owner");
	ImGui::BeginDisabled(!compatible);
	SameLineIfFits(ButtonWidth("Append Action as Stages"));
	if (ImGui::Button("Append Action as Stages"))
	{
		Append_Action(s, take, *source, false);
	}
	ImGui::SetItemTooltip("마지막 Animation 뒤에 원본 클립들을 순서대로 배치합니다.");
	const auto* selected = ById(take.at("tracks"), cursor.cue);
	ImGui::BeginDisabled(!selected || selected->at("kind") != "actor");
	if (ImGui::Button("Append Action to Selected Stage"))
	{
		Append_Action(s, take, *source, true);
	}
	ImGui::SetItemTooltip("선택한 단계 뒤에 클립을 이어 붙이고 같은 그룹에 넣습니다.");
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	ImGui::TextDisabled("Append target  ·  %s", Action_Title(skills, take).c_str());
	if (!compatible)
	{
		ImGui::TextDisabled("같은 배우의 동작만 추가할 수 있습니다.");
	}
	else if (take.contains("venus"))
	{
		ImGui::TextDisabled("Save로 추가한 동작을 보관합니다.");
	}

	const float height = max(ImGui::GetTextLineHeightWithSpacing() * 4.f, ImGui::GetContentRegionAvail().y);
	if (ImGui::BeginChild("##motion-tree", {0.f, height}, ImGuiChildFlags_Borders))
	{
		for (auto& [folder, actions] : folders)
		{
			const auto& owner = folder.second;
			if (search[0])
			{
				ImGui::SetNextItemOpen(true);
			}
			const auto flags = ImGuiTreeNodeFlags_SpanAvailWidth |
				(take.at("owner") == owner ? ImGuiTreeNodeFlags_DefaultOpen : 0);
			if (!ImGui::TreeNodeEx(owner.c_str(), flags, "%s  (%zu)", OwnerLabel(owner, *actions.front()).c_str(), actions.size()))
			{
				continue;
			}
			if (owner.starts_with("character/"))
			{
				Sort_ActionSkills(skills, actions);
			}
			int section = -1;
			for (const auto* action : actions)
			{
				const auto& id = action->at("id").get_ref<const string&>();
				const auto& name = Action_Title(skills, *action);
				const auto& tracks = action->at("tracks");
				const auto count = count_if(tracks.begin(), tracks.end(), [](const Json& cue) { return cue.at("kind") == "actor"; });
				Draw_SkillSection(skills, *action, section);
				ImGui::PushID(id.c_str());
				if (ImGui::Selectable(format("{}  |  {} clips", name, count).c_str(), sourceId == id))
				{
					sourceId = id;
					End_SourcePreview(s);
				}
				ImGui::SetItemTooltip("%s\n%s", name.c_str(), id.c_str());
				ImGui::PopID();
			}
			ImGui::TreePop();
		}
		if (folders.empty())
		{
			ImGui::TextDisabled("일치하는 애니메이션이 없습니다.");
		}
	}
	ImGui::EndChild();
}

static void Draw_AppendPanel(Studio& s, Json& take)
{
	if (!ImGui::BeginTabBar("##composition-tabs", ImGuiTabBarFlags_FittingPolicyScroll))
	{
		return;
	}

	for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
	{
		const auto flags = cursor.requestedTab == i ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;

		if (ImGui::BeginTabItem(lanes[i].label, nullptr, flags))
		{
			if (cursor.kind != i)
			{
				cursor.assetSearch[0] = '\0';
			}

			cursor.kind = i;
			static bool actions = true;
			if (i == 0)
			{
				if (cursor.requestedTab == 0)
				{
					actions = !cursor.backdrop;
				}
				ImGui::SeparatorText("Animation Resources");
				if (ImGui::RadioButton("Actions", actions))
				{
					actions = true;
					cursor.backdrop = false;
				}
				SameLineIfFits(ButtonWidth("Clips / Scene") + ImGui::GetFrameHeight());
				if (ImGui::RadioButton("Clips / Scene", !actions))
				{
					actions = false;
				}
			}
			if (i == 0 && actions)
			{
				Draw_AnimationSource(s, take);
			}
			else
			{
				Draw_ResourceTab(s, take);
			}
			ImGui::EndTabItem();
		}
	}

	cursor.requestedTab = -1;
	if (ImGui::BeginTabItem("Catalog"))
	{
		Draw_ResourceCatalog(s, true, Draw_CatalogCommands);
		ImGui::EndTabItem();
	}
	ImGui::EndTabBar();
}

static void Draw_BossPattern(Studio& s, Json& take)
{
	ImGui::SeparatorText("Boss Pattern");

	if (EditText("Pattern Name", take.at("name")))
	{
		Mark_ActionChanged(s);
	}

	const bool draft = IsRaidDraft(take);
	if (take.contains("venus"))
	{
		const auto& row = take.at("venus");
		ImGui::TextWrapped("%d관문 · %d페이즈 · %s", Value(row, "gate"), Value(row, "phase"),
			row.at("formation").get_ref<const string&>().c_str());
		ImGui::TextWrapped("Save로 시퀀서 배치를 보관합니다. 게임 판정은 Bind와 Apply로 연결하고 Cook으로 게시하세요.");
		ImGui::TextWrapped("Play Pattern은 0틱부터 한 패턴, Complete Play는 이 페이즈 전체를 한 주기 재생합니다.");
	}
	ImGui::TextWrapped("%s  ·  %s", take.contains("venus") ? take.at("venus").at("boss").get_ref<const string&>().c_str() :
		raidBosses.at(s.commands.bossIndex).title,
		draft ? "Editor Draft" : "Game Pattern");
	BOSS_PATTERN_EDIT edit;
	string reason;

	if (Read_BossTiming(take, Pattern_Period(s, take), edit, reason) && Read_BossHitbox(take, edit, reason))
	{
		ImGui::Text("주기 %d틱 · 시작 %d · 타격 %d", Pattern_Period(s, take), edit.iWarningTick, edit.iHitTick);
		ImGui::Text("Logic   [%d, %d)   %d ms", edit.iHitTick,
			edit.iHitTick + edit.iLogicDurationTicks, edit.iLogicDurationTicks * Dnf::MillisecondsPerTick);
		ImGui::Text("반경 %.1f칸 · 피해량 %d", edit.dRadius, edit.iDamage);

		if (const Json* pattern = Game_Pattern(s, take))
		{
			// 편집 중인 액션, 마지막 Apply 결과, 현재 실행 중인 방은 각각 별개다.
			Json pending = *pattern;
			edit.strName = take.at("name");
			Write_BossPattern(pending, edit);

			if (pending != *pattern)
			{
				ImGui::TextColored({1.f, .74f, .33f, 1.f}, "Apply 전 · 저작본 타격 %d틱",
					Value(*pattern, "at") + Value(*pattern, "windup"));
				ImGui::SetItemTooltip("Play Pattern은 현재 편집값으로 실행합니다. Cook 전에 Apply로 저작본과 맞추세요.");
			}
		}
	}
	else
	{
		ImGui::TextWrapped("%s", reason.c_str());
	}

	// 1틱짜리 판정도 시간표를 확대하지 않고 현재 역할을 따라 열 수 있다.
	for (const char* role : {"warning", "impact", "hit", "hitbox"})
	{
		const string_view key = role;
		const char* kind = key == "hit" ? "stage" : key == "hitbox" ? "collider" : "effect";

		if (const auto* cue = Role(take, role, kind))
		{
			const char* label = key == "warning" ? "전조" : key == "impact" ? "타격" :
				key == "hit" ? "Logic" : "Collider";

			if (key != "warning")
			{
				SameLineIfFits(ButtonWidth(label));
			}

			if (ImGui::Button(label))
			{
				StopSequence();
				Select_Cue(s, take, *cue);
			}

			ImGui::SetItemTooltip("%s  ·  [%d, %d)  ·  Box Detail", cue->at("label").get_ref<const string&>().c_str(),
				Value(*cue, "start"), Value(*cue, "end"));
		}
	}

	if (const Json* warning = Role(take, "warning", "effect"))
	{
		int strike = Value(*warning, "end");
		ImGui::SetNextItemWidth(ImGui::CalcTextSize("12000").x + 2.f * ImGui::GetFrameHeightWithSpacing());

		if (ImGui::InputInt("타격 틱", &strike))
		{
			if (strike > 0 && strike < Pattern_Period(s, take) && Move_Strike(take, strike))
			{
				StopSequence();
				Mark_ActionChanged(s);
				cursor.tick = strike;
			}
			else
			{
				s.status = "전조 시작 뒤, 모든 타격 박스가 액션 안에 들어가는 틱을 지정하세요.";
			}
		}
	}

	if (!draft && ImGui::Button("Apply · 서버 패턴 반영") && Apply(s, take, s.status))
	{
		s.dirtyGame = true;
		s.status = "패턴 사본에 반영했습니다. Save로 보관한 뒤 Cook으로 게시합니다.";
	}

	ImGui::TextWrapped("전조 종료와 타격·콜라이더·로직 시작을 함께 옮깁니다. 개별 값은 Box Detail에서 편집합니다.");

	if (draft)
	{
		ImGui::TextWrapped("편집기 전용 패턴입니다. Save로 저장하고 Play Pattern에서 현재 초안의 판정을 확인합니다.");
	}

	if (ImGui::CollapsingHeader("Raid Resources"))
	{
		DrawRaidResources(s);
	}
}

// 목록을 닫거나 다른 창을 도킹해도 대상 ID는 편집기에 남는다. 탭을 다시 열 때 같은 위치를 보여 준다.
// 사용처는 ID로 유지한다. 효과의 소유자 필터와 선택한 원본이 원래 액션의 선택을 덮지 않게 한다.
static void Open_ActionEffects(Studio& s)
{
	End_SourcePreview(s);
	const auto* take = Selected_Action(s);
	const string pattern = take ? take->value("patternId", "") : "";
	const TOOL_WINDOWS::EFFECT_RETURN previous{s.page, s.selectedAction, s.ownerFilter, s.selectedAsset, s.windows.bMovies};
	SetPage(s, TOOL_PAGE::EFFECT);
	s.windows.effectReturn = previous;
	s.windows.clientPreview = !s.windows.clientConnected;
	s.windows.strPreviewMotion.clear();
	s.windows.reset = true;
	if (s.windows.tabBar)
	{
		s.windows.tabs[size_t(TOOL_PAGE::EFFECT)] = true;
	}

	if (!Select_ActionEffect(s, previous.action, pattern))
	{
		// 전용 재생 표본이 없는 배치라면 이 액션에 실제로 연결된 원본을 먼저 연다.
		if (take)
		{
			const auto& tracks = take->at("tracks");
			const auto Open = [&](const Json& cue)
			{
				return (cue.at("kind") == "effect" || cue.at("kind") == "cinematic") &&
					s.resourceIndex->clips.contains(cue.at("asset").get_ref<const string&>()) &&
					Open_EffectSource(s, cue.at("asset").get_ref<const string&>());
			};
			const auto selected = find_if(tracks.begin(), tracks.end(), [](const Json& cue) { return cue.at("id") == cursor.cue; });
			if ((selected != tracks.end() && Open(*selected)) || any_of(tracks.begin(), tracks.end(), Open))
			{
				s.windows.clientPreview = !s.windows.clientConnected;
				return;
			}
		}
		s.status = "연결된 재생 표본이 없습니다. All Effects에서 원본을 선택하세요.";
		Select_Showcase(s, EFFECT_GROUP::SOURCE);
	}
}

static void Return_Action(Studio& s)
{
	if (!s.windows.effectReturn)
	{
		return;
	}

	const auto previous = *s.windows.effectReturn;
	SetPage(s, previous.page);
	s.selectedAction = previous.action;
	s.ownerFilter = previous.owner;
	s.SelectAsset(previous.asset);
	s.windows.bMovies = previous.bMovies;
	s.windows.clientPreview = !s.windows.clientConnected;
	s.windows.reset = true;
}

// 통합 리소스의 분류를 저작 트랙으로 변환한다. 효과를 편집 중이면 이전 문서가 추가 대상이다.
void Draw_CatalogCommands(Studio& s, const Asset& asset)
{
	auto* take = Selected_Action(s);
	const auto& parent = s.windows.effectReturn;
	if (!take || s.windows.bMovies || (parent && (parent->bMovies || parent->action != s.selectedAction)))
	{
		return;
	}

	string kind;
	for (const auto* candidate : {"actor", "scene", "sound", "effect"})
	{
		if (CanPick(s, candidate, asset, take->at("owner").get_ref<const string&>()))
		{
			kind = candidate;
			break;
		}
	}
	if (kind.empty())
	{
		ImGui::TextDisabled("현재 액션에 배치할 수 없는 원본입니다.");
		return;
	}

	if (!parent)
	{
		Preview_AssetButton(s, kind, asset);
		SameLineIfFits(ButtonWidth("Append"));
	}
	if (ImGui::Button(parent ? "Append to Action" : "Append"))
	{
		const bool restore = parent.has_value();
		if (restore)
		{
			Return_Action(s);
			Begin_SequenceEdit(s, *take);
		}
		End_SourcePreview(s);
		cursor.kind = RowIndex(kind);
		cursor.backdrop = kind == "scene";
		cursor.cutin = false;
		s.SelectAsset(asset.id);
		AddCue(s, *take);
		s.showBox = true;
		if (restore)
		{
			End_SequenceEdit(s, *take, false);
		}
	}
	ImGui::SetItemTooltip("%s · %s · %d ms", s.selectedAction.c_str(), kind.c_str(), CompositionTimeline::Milliseconds(cursor.tick));
}

static const char* Target_Filter(optional<COMPOSITION_WORKBENCH_TARGET> target)
{
	using Target = COMPOSITION_WORKBENCH_TARGET;
	if (target)
	{
		switch (*target)
		{
		case Target::BOSS: return "Boss";
		case Target::CHARACTER: return "Character";
		case Target::WORLD_OBJECT: return "Object";
		case Target::SEQUENCE: return "Sequence";
		case Target::MOVIE: return "Movie";
		case Target::EFFECT: return "Effect";
		}
	}
	return "All";
}

// 대상은 편집 명령을 정하고, 문자열 필터는 이미 저장된 원본의 소유자를 찾는다.
static void Select_Target(Studio& s, optional<COMPOSITION_WORKBENCH_TARGET> target)
{
	using Target = COMPOSITION_WORKBENCH_TARGET;
	if (target == Target::EFFECT)
	{
		Open_ActionEffects(s);
		return;
	}
	Return_Action(s);
	End_SourcePreview(s);
	StopSequence();
	s.windows.strPreviewMotion.clear();
	s.windows.clientPreview = !s.windows.clientConnected;
	s.windows.bMovies = target == Target::MOVIE;
	if (s.windows.bMovies)
	{
		return;
	}

	const string group = Target_Filter(target);
	if (cursor.group != group)
	{
		cursor.group = group;
		cursor.region.clear();
		cursor.floor = 0;
		cursor.search[0] = '\0';
		s.ownerFilter = target == Target::BOSS ? raidBosses.at(s.commands.bossIndex).owner : "";
	}
	SetPage(s, target == Target::BOSS ? TOOL_PAGE::BOSS : TOOL_PAGE::ACTION);
}

static bool Draw_ActionGroups(Studio& s)
{
	using Target = COMPOSITION_WORKBENCH_TARGET;
	struct ROW
	{
		optional<Target> target;
		const char* label;
	};
	static constexpr ROW rows[] = {
		{Target::BOSS, "Boss"}, {Target::CHARACTER, "Character"},
		{Target::WORLD_OBJECT, "World Object · 몬스터"}, {Target::SEQUENCE, "Sequence · 연출"},
		{Target::MOVIE, "Movie · 영상"}, {Target::EFFECT, "Effect"},
		{nullopt, "All · 전체 액션"}};

	ImGui::SeparatorText("Composition Actions");
	const auto& layout = s.windows;
	const string_view group = s.page == TOOL_PAGE::EFFECT ? "Effect" :
		layout.bMovies ? "Movie" : string_view(cursor.group);
	for (const auto& row : rows)
	{
		const bool selected = group == Target_Filter(row.target);
		if (ImGui::Selectable(row.label, selected) && !selected)
		{
			const auto previousPage = s.page;
			Select_Target(s, row.target);
			if (s.page != previousPage)
			{
				return false;
			}
			// 같은 창 안에서 분류만 바꿀 때도 나머지 탭을 계속 제출해야 도킹 순서가 유지된다.
			ShowPanel(s, PANEL::LIST);
			break;
		}
	}
	ImGui::Separator();
	if (layout.bMovies)
	{
		Draw_WorkbenchMovies(s);
		return false;
	}
	return true;
}

void Draw_EffectDocuments(Studio& s)
{
	if (!s.windows.effectReturn)
	{
		return;
	}
	if (ImGui::Button("< Action Workbench"))
	{
		Return_Action(s);
		return;
	}
	ImGui::SameLine();
	ImGui::TextDisabled("%s", s.selectedAction.c_str());
	Draw_ActionGroups(s);
}

static void Draw_TargetFilter(Studio& s)
{
	if (cursor.group == "Character")
	{
		ImGui::SetNextItemWidth(-1.f);
		const auto* name = OwnerName(s.ownerFilter);
		if (ImGui::BeginCombo("##job", name && !s.ownerFilter.empty() ? name : "전체 직업"))
		{
			for (const auto& owner : owners)
			{
				if (*owner.id && !*owner.job)
				{
					continue;
				}
				if (ImGui::Selectable(*owner.id ? owner.name : "전체 직업", owner.id == s.ownerFilter))
				{
					s.ownerFilter = owner.id;
					cursor.search[0] = '\0';
				}
			}
			ImGui::EndCombo();
		}
	}
	else if (cursor.group == "Object")
	{
		// 신규 던전은 maps의 배치 정보로 수집한다. 문서에 없는 몬스터의 가상 동작은 추가하지 않는다.
		const auto& maps = s.game.at("maps");
		if (!maps.contains(cursor.region))
		{
			cursor.region.clear();
		}
		const string name = cursor.region.empty() ? "전체 지역" : maps.at(cursor.region).at("name").get<string>();
		ImGui::SetNextItemWidth(-1.f);
		if (ImGui::BeginCombo("##region", name.c_str()))
		{
			if (ImGui::Selectable("전체 지역", cursor.region.empty()))
			{
				cursor.region.clear();
			}
			for (const auto& [region, map] : maps.items())
			{
				const auto& actions = s.actions.at("actions");
				if (!any_of(actions.begin(), actions.end(), [&](const Json& action)
					{
						return In_Region(map, region, action.at("owner"));
					}))
				{
					continue;
				}
				if (ImGui::Selectable(map.at("name").get_ref<const string&>().c_str(), cursor.region == region))
				{
					cursor.region = region;
				}
			}
			ImGui::EndCombo();
		}
	}

	ImGui::SetNextItemWidth(-1.f);
	ImGui::InputTextWithHint("##action-search", "키 · 스킬 · ID · 배치 · 원본 검색", cursor.search, sizeof(cursor.search));
}

// 같은 보스를 여는 두 탭은 같은 selectedAction을 읽는다. 삭제·재로드 후 이전 프레임의 포인터를
// 다시 사용하지 않고 새 목록의 ID에서 현재 편집할 행을 한 번 더 찾는다.
static Json* Select_BossAction(Studio& s)
{
	const auto patterns = RaidPatterns(s, s.commands.bossIndex);

	for (auto* action : patterns)
	{
		if (action->at("id") == s.selectedAction)
		{
			return action;
		}
	}

	StopSequence();
	s.selectedAction.clear();

	if (patterns.empty())
	{
		return nullptr;
	}

	s.selectedAction = patterns.front()->at("id").get<string>();

	return patterns.front();
}

// 콘텐츠 필터와 실제 선택한 관문은 다르다. 전체를 볼 때도 편집 대상은 기존 한 개를 유지한다.
static void Draw_BossContent(Studio& s)
{
	static constexpr pair<const char*, const char*> content[] = {
		{"", "미카엘라 / 베누스 · 전체 관문"}, {"michaela", "미카엘라"}, {"venus", "미의 여신 베누스"},
		{"harbor", "항구 · 루브라 / 셀게이퍼"}, {"paradox", "역설의 미궁 · 전투 표본"}};
	const auto current = ranges::find_if(content, [](const auto& item) { return item.first == cursor.region; });
	ImGui::SetNextItemWidth(-1.f);
	if (!ImGui::BeginCombo("##content", current == end(content) ? content[0].second : current->second))
	{
		return;
	}
	for (const auto& [id, label] : content)
	{
		if (!ImGui::Selectable(label, cursor.region == id) || cursor.region == id)
		{
			continue;
		}
		StopSequence();
		cursor.search[0] = '\0';
		cursor.region = id;
		cursor.floor = 0;
		if (cursor.region == "harbor")
		{
			Open_HarborSequence(s, 0);
		}
		else if (cursor.region == "paradox")
		{
			s.selectedAction.clear();
			s.ownerFilter.clear();
		}
		else
		{
			int& boss = s.commands.bossIndex;
			const int next = cursor.region == "michaela" ? 0 : cursor.region == "venus" ? max(1, boss) : boss;
			// 분류를 살펴볼 때는 연결 중인 세션을 끊지 않는다. 관문 이동은 직접 선택한 경우만 요청한다.
			boss = next;
			s.ownerFilter = raidBosses.at(boss).owner;
			Select_BossAction(s);
		}
	}
	ImGui::EndCombo();
}

static void Draw_Gate(Studio& s)
{
	if (cursor.region != "venus")
	{
		return;
	}
	int next = cursor.floor;
	for (int i = 0; i < int(raidBosses.size()); ++i)
	{
		const char* label = i == 0 ? "전체" : raidBosses[i].shortcut;
		if (i)
		{
			SameLineIfFits(ButtonWidth(label));
		}
		if (ImGui::Selectable(label, cursor.floor == i, ImGuiSelectableFlags_None, {ButtonWidth(label), 0.f}))
		{
			next = i;
		}
	}
	cursor.floor = next;
	if (next > 0 && next != s.commands.bossIndex)
	{
		s.commands.bossIndex = next;
		s.ownerFilter = raidBosses[next].owner;
		cursor.search[0] = '\0';
		Select_BossAction(s);
		ShowPanel(s, PANEL::TIMELINE);
	}
}

// 미궁의 보스는 서버 코드와 원본 JSON을 함께 쓰므로 타격 문서처럼 편집할 수 없다.
// Effect Tool에서 실제 재생하는 항목 ID로만 열고 존재하지 않는 층은 표시하지 않는다.
static void Draw_ParadoxTree(Studio& s)
{
	try
	{
		const auto& actions = Paradox_Actions();
		ImGui::TextDisabled("역설의 미궁 · Effect Tool에서 재생");
		if (cursor.group == "Boss")
		{
			const string label = cursor.floor ? format("{}층", cursor.floor) : "전체 층";
			ImGui::SetNextItemWidth(-1.f);
			if (ImGui::BeginCombo("##floor", label.c_str()))
			{
				set<int> floors{0};
				for (const auto& row : actions)
				{
					floors.insert(row.floor);
				}
				for (int floor : floors)
				{
					if (ImGui::Selectable(floor ? format("{}층", floor).c_str() : "전체 층", cursor.floor == floor))
					{
						cursor.floor = floor;
					}
				}
				ImGui::EndCombo();
			}
			ImGui::SetNextItemWidth(-1.f);
			ImGui::InputTextWithHint("##maze-search", "층 · 보스 · 패턴 · ID 검색", cursor.search, sizeof(cursor.search));
		}

		map<pair<int, string>, vector<const PARADOX_ACTION*>> bosses;
		for (const auto& row : actions)
		{
			if ((cursor.group == "Sequence" && !row.transition) || (cursor.group == "Boss" && cursor.floor && cursor.floor != row.floor) ||
				(cursor.search[0] && row.name.find(cursor.search) == string::npos && row.id.find(cursor.search) == string::npos))
			{
				continue;
			}
			bosses[{row.floor, row.boss}].push_back(&row);
		}
		if (bosses.empty() && cursor.group == "Boss")
		{
			ImGui::TextDisabled("일치하는 패턴이 없습니다.");
		}
		for (const auto& [key, rows] : bosses)
		{
			const auto title = format("{}층 · {}", key.first, key.second);
			if (!ImGui::TreeNodeEx(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth))
			{
				continue;
			}
			const PARADOX_ACTION* selected = nullptr;
			for (const auto* row : rows)
			{
				ImGui::PushID(row->id.c_str());
				const auto prefix = title + " · ";
				const auto label = row->name.starts_with(prefix) ? row->name.substr(prefix.size()) : row->name;
				if (ImGui::Selectable(label.c_str()))
				{
					selected = row;
				}
				ImGui::SetItemTooltip("Play · %s · %d ms", row->id.c_str(), CompositionTimeline::Milliseconds(row->ticks));
				ImGui::PopID();
			}
			ImGui::TreePop();
			if (selected)
			{
				Open_ParadoxAction(s, selected->id);
				return;
			}
		}
	}
	catch (const exception& error)
	{
		ImGui::TextWrapped("미궁 원본을 읽을 수 없습니다. %s", error.what());
	}
}

static void Draw_PatternCommands(Studio& s)
{
	const Json* selected = Select_BossAction(s);

	if (ImGui::Button("New Pattern"))
	{
		cursor.patternName[0] = '\0';
		ImGui::OpenPopup("New Pattern");
	}

	if (ImGui::BeginPopup("New Pattern"))
	{
		ImGui::InputTextWithHint("##name", "패턴 이름", cursor.patternName, sizeof(cursor.patternName));
		ImGui::BeginDisabled(!ValidPatternName(cursor.patternName));

		if (ImGui::Button("Add"))
		{
			if (AddRaidPattern(s, s.commands.bossIndex, cursor.patternName))
			{
				cursor.search[0] = '\0';
				ShowPanel(s, PANEL::TIMELINE);
			}

			ImGui::CloseCurrentPopup();
		}

		ImGui::EndDisabled();
		ImGui::TextDisabled("1~32자");
		ImGui::EndPopup();

		// Add가 배열을 재할당할 수 있다. 선택 ID로 방금 생성한 편집본을 다시 얻는다.
		selected = Select_BossAction(s);
	}

	SameLineIfFits(ButtonWidth("Delete"));

	const bool removable = selected && IsRaidDraft(*selected);
	ImGui::BeginDisabled(!removable);

	if (ImGui::Button("Delete"))
	{
		ImGui::OpenPopup("Delete Pattern");
	}

	ImGui::EndDisabled();

	if (selected && !removable && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("배포 문서에 연결된 기본 패턴은 유지합니다.");
	}

	if (ImGui::BeginPopup("Delete Pattern"))
	{
		ImGui::Text("Delete %s?", s.selectedAction.c_str());

		if (ImGui::Button("Delete Draft") && DeleteRaidPattern(s, s.selectedAction))
		{
			StopSequence();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	SameLineIfFits(ButtonWidth("Save"));

	if (ImGui::Button("Save"))
	{
		s.Save();
	}

	SameLineIfFits(ButtonWidth("Reload Patterns"));

	if (ImGui::Button("Reload Patterns"))
	{
		// Studio의 확인 창에서 미저장 편집을 먼저 처리한다. 탭이 보유한 포인터는 다음 프레임에 다시 얻는다.
		s.windows.reload = true;
	}

	ImGui::SetItemTooltip("패턴을 포함한 모든 편집 문서를 디스크에서 다시 엽니다.");
	SameLineIfFits(ButtonWidth("Modified"));
	ImGui::TextDisabled("%s", s.dirtyRaids || s.dirtyActions || s.dirtyGame ? "Modified" : "Saved");
}

static void Draw_BossList(Studio& s)
{
	Draw_Gate(s);
	Draw_PatternCommands(s);
	ImGui::SetNextItemWidth(-1.f);
	ImGui::InputTextWithHint("##pattern-search", "전체 관문 · 패턴 이름 · ID 검색", cursor.search, sizeof(cursor.search));

	const float height = max(ImGui::GetTextLineHeightWithSpacing() * 5.f,
		ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing());

	if (!ImGui::BeginListBox("##patterns", {-1.f, height}))
	{
		return;
	}

	if (!Draw_PatternTree(s, true))
	{
		ImGui::TextDisabled("%s", cursor.search[0] ? "일치하는 패턴이 없습니다." : "New Pattern으로 패턴을 추가하세요.");
	}

	ImGui::EndListBox();

	if (ImGui::Button("Rename / Edit"))
	{
		ShowPanel(s, PANEL::WORKBENCH);
	}

	SameLineIfFits(ButtonWidth("Publish"));
	ImGui::BeginDisabled(s.selectedAction.starts_with("raid."));
	if (ImGui::Button("Publish"))
	{
		s.Cook();
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Apply를 마친 게임 패턴을 포함해 Save and Cook을 실행합니다. 연습 초안은 제외됩니다.");
}

static void Draw_HarborRows(Studio& s, int index)
{
	int gate = -1;
	for (int i = 0; i < int(size(Shared::HarborPatterns)); ++i)
	{
		const auto& rule = Shared::HarborPatterns[i];
		const string_view title = rule.gate == 1 ? "왜곡된 욕신, 루브라" : "비정의 셀게이퍼";
		if (cursor.search[0] && title.find(cursor.search) == string_view::npos &&
			string_view(rule.name).find(cursor.search) == string_view::npos &&
			string_view(rule.id).find(cursor.search) == string_view::npos)
		{
			continue;
		}
		if (gate != rule.gate)
		{
			gate = rule.gate;
			ImGui::SeparatorText(title.data());
		}
		if (ImGui::Selectable(rule.name, index == i))
		{
			Open_HarborSequence(s, i);
			return;
		}
		ImGui::SetItemTooltip("%s", rule.id);
	}
	if (gate < 0 && index >= 0)
	{
		ImGui::TextDisabled("일치하는 패턴이 없습니다.");
	}
}

static Json* Draw_ActionList(Studio& s)
{
	// 외부에서 사용처 또는 F1 경로로 들어오면 이전 도구의 분류가 새 선택을 가리지 않게 한다.
	if (s.page == TOOL_PAGE::BOSS)
	{
		if (cursor.group != "Boss" || (cursor.region == "paradox" ?
			!s.ownerFilter.empty() : !Matches_BossRegion(s.commands.bossIndex)))
		{
			cursor.region.clear();
			cursor.floor = 0;
			cursor.search[0] = '\0';
		}
		cursor.group = "Boss";
	}
	else if (s.ownerFilter.starts_with("character/") && cursor.group != "Sequence")
	{
		cursor.group = "Character";
		cursor.region.clear();
		cursor.floor = 0;
	}
	else if (cursor.group == "Boss" || s.ownerFilter.starts_with("boss/"))
	{
		cursor.group = "Character";
		s.ownerFilter.clear();
		cursor.region.clear();
		cursor.floor = 0;
	}

	const auto page = s.page;
	const bool visible = BeginPanel(s, PANEL::LIST);

	if (visible)
	{
		if (!Draw_ActionGroups(s))
		{
			EndPanel(s);
			return s.page == page && s.windows.bMovies ? Selected_Action(s) : nullptr;
		}
		if (s.page == page && page == TOOL_PAGE::BOSS)
		{
			Draw_BossContent(s);
		}
	}

	if (s.page != page || (page == TOOL_PAGE::BOSS && cursor.region == "harbor"))
	{
		EndPanel(s);
		return nullptr;
	}

	// 현재 관문과 다른 관문의 패턴도 같은 트리에서 선택할 수 있다.
	if (s.windows.bMovies)
	{
		EndPanel(s);
		return Selected_Action(s);
	}
	if (s.page == TOOL_PAGE::BOSS)
	{
		if (cursor.region == "paradox")
		{
			if (visible)
			{
				Draw_ParadoxTree(s);
			}
			EndPanel(s);
			return nullptr;
		}
		if (visible)
		{
			Draw_BossList(s);
		}

		EndPanel(s);
		return Select_BossAction(s);
	}

	// 먼저 선택한 대상의 유효성을 확인한다. 이번 프레임 트리에서 클릭한 액션 ID는 아래에서 다시 얻는다.
	if (visible)
	{
		Draw_TargetFilter(s);
	}
	SelectVisibleAction(s, cursor.group);

	if (visible)
	{
		if (ImGui::BeginChild("##actions", {0.f, 0.f}))
		{
			DrawTree(s);
			if (cursor.group == "All")
			{
				Draw_HarborRows(s, -1);
			}
			if (cursor.group == "Sequence" || cursor.group == "All")
			{
				Draw_ParadoxTree(s);
			}
		}

		ImGui::EndChild();
	}

	EndPanel(s);

	return ById(s.actions.at("actions"), s.selectedAction);
}

static void Update_Selection(Studio& s)
{
	if (cursor.action != s.selectedAction)
	{
		StopSequence();
		cursor.action = s.selectedAction;
		cursor.tick = 0;
		cursor.cue.clear();
		cursor.selection.clear();
		cursor.assetSearch[0] = '\0';
	}
	else if (!cursor.cue.empty())
	{
		auto* take = Selected_Action(s);

		if (!take || !ById(take->at("tracks"), cursor.cue))
		{
			StopSequence();
			cursor.cue.clear();
			cursor.selection.clear();
		}
		else if (history.document.lock() != s.resourceIndex)
		{
			// 같은 액션 ID로 다시 읽은 문서라도 옛 그룹의 다른 박스는 없어질 수 있다.
			const int tick = cursor.tick;

			Select_Cue(s, *take, *ById(take->at("tracks"), cursor.cue));
			cursor.tick = tick;
		}
	}
}

static void Draw_Workbench(Studio& s, Json& take)
{
	ImGui::TextWrapped("%s  ·  %s", take.at("name").get_ref<const string&>().c_str(), s.selectedAction.c_str());
	ImGui::TextWrapped("길이 %d틱  ·  박스 %d개  ·  현재 %d틱", Value(take, "duration"),
				static_cast<int>(take.at("tracks").size()), cursor.tick);

	const auto* selected = ById(take.at("tracks"), cursor.cue);

	if (selected)
	{
		ImGui::TextWrapped("선택  %s  [%d, %d)", selected->at("label").get_ref<const string&>().c_str(),
						   Value(*selected, "start"), Value(*selected, "end"));
	}

	if (ImGui::Button("Box Detail"))
	{
		s.showBox = true;
	}

	SameLineIfFits(ButtonWidth("Resources"));

	if (ImGui::Button("Resources"))
	{
		ShowPanel(s, PANEL::RESOURCES);
	}

	SameLineIfFits(ButtonWidth("Preview"));

	if (ImGui::Button("Preview"))
	{
		cursor.finished = false;
		ShowPanel(s, PANEL::PREVIEW);
	}

	SameLineIfFits(ButtonWidth("Save"));

	if (ImGui::Button("Save"))
	{
		s.Save();
	}

	SameLineIfFits(ButtonWidth("Cook"));
	ImGui::BeginDisabled(IsRaidDraft(take));

	if (ImGui::Button("Cook"))
	{
		s.Cook();
	}

	ImGui::EndDisabled();

	if (s.page == TOOL_PAGE::BOSS)
	{
		Draw_BossPattern(s, take);
	}
	else
	{
		ImGui::SeparatorText("Action");
		ImGui::SetNextItemWidth(-90.f);

		if (EditText("액션 이름", take.at("name")))
		{
			Mark_ActionChanged(s);
		}

		if (ImGui::Button(cursor.playing ? "Pause" : "Play"))
		{
			SetPlaying(s, take);
		}

		SameLineIfFits(ButtonWidth("Reset"));

		if (ImGui::Button("Reset"))
		{
			StopSequence();
			cursor.tick = 0;
		}
	}
}

// 우측의 좁은 도킹 창은 패턴 목록과 상세를 탭으로 오간다. 창을 넓히면 목록까지 나란히 표시한다.
static Json* Draw_BossWorkbench(Studio& s)
{
	const bool wide = ImGui::GetContentRegionAvail().x >= 36.f * ImGui::GetFontSize();

	if (wide)
	{
		if (!ImGui::BeginTable("##BossWorkbench", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			return Select_BossAction(s);
		}

		ImGui::TableSetupColumn("Patterns", ImGuiTableColumnFlags_WidthStretch, .42f);
		ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthStretch, .58f);
		ImGui::TableNextColumn();
		Draw_BossList(s);
		ImGui::TableNextColumn();
	}
	else if (ImGui::Button("Back to Patterns"))
	{
		ShowPanel(s, PANEL::LIST);
	}

	ImGui::SeparatorText("로컬 레이드 이동 · 현재 접속 종료");
	DrawRaidDestinations(s);

	// F1과 공용인 관문 버튼도 대상을 바꿀 수 있다. 실제 편집 직전에 ID를 확정한다.
	Json* selected = Select_BossAction(s);

	Update_Selection(s);

	if (selected)
	{
		Draw_Workbench(s, *selected);
	}

	if (wide)
	{
		ImGui::EndTable();
	}

	return selected;
}

void Open_HarborSequence(Studio& s, int iPattern)
{
	StopSequence();
	if (s.page != TOOL_PAGE::BOSS)
	{
		SetPage(s, TOOL_PAGE::BOSS);
	}
	const auto& rule = Shared::HarborPatterns[clamp(iPattern, 0, int(size(Shared::HarborPatterns)) - 1)];
	cursor.group = "Boss";
	if (cursor.region != "harbor")
	{
		cursor.search[0] = '\0';
		cursor.floor = 0;
		cursor.region = "harbor";
	}
	s.windows.clientPreview = true;
	s.selectedAction = rule.id;
	s.ownerFilter = string("boss/") + rule.actor;
	cursor.tick = 0;
	cursor.cue.clear();
	cursor.selection.clear();
	for (const auto panel : {PANEL::LIST, PANEL::RESOURCES, PANEL::PREVIEW, PANEL::WORKBENCH, PANEL::TIMELINE})
	{
		ShowPanel(s, panel);
	}
}

static const char* Harbor_ShapeName(Shared::HARBOR_SHAPE shape)
{
	switch (shape)
	{
	case Shared::HARBOR_SHAPE::LANE: return "가로 띠";
	case Shared::HARBOR_SHAPE::CROSS: return "교차 검선";
	case Shared::HARBOR_SHAPE::OUTSIDE: return "원 바깥";
	case Shared::HARBOR_SHAPE::WALL: return "좌측과 위쪽";
	default: return "원 안쪽";
	}
}

// 시전은 하나여도 개별 원의 경고와 피해 시각이 다르다. 서버와 동일한 지연표에서 행을 만든다.
static Json Make_HarborTimeline(const Shared::HARBOR_PATTERN& rule)
{
	Json tracks = Json::array();
	const auto add = [&](const char* kind, const char* role, int start, int end, const string& name, int row)
	{
		tracks.push_back({{"kind",kind},{"role",role},{"start",start},{"end",end},{"label",name},{"id",format("{}.{}.{}",role,row,tracks.size())}});
	};
	const int duration = rule.windup + rule.tail + Shared::Harbor_Delay(rule);
	add("actor", "animation", 0, rule.windup, "준비 자세", 0);
	add("actor", "animation", rule.windup, duration, "공격 자세", 0);
	int i = 0;
	for (const auto& cue : Shared::Harbor_Cues(rule, 15, 6, -1, 8, 6, 0, "sample"))
	{
		const int start = int(cue.startTick), hit = int(cue.hitTick), end = int(cue.endTick);
		const auto shape = Shared::Harbor_Shape(rule, cue.circleIndex);
		const string label = format("{} · {} ({}, {})", i + 1, Harbor_ShapeName(shape), cue.x, cue.y);
		add("effect", "warning", start, hit, label + " 전조", 1 + i * 3);
		add("effect", "impact", hit, end, "적중", 1 + i * 3);
		add("collider", "hitbox", hit, hit + 1, label, 2 + i * 3);
		add("stage", "hit", hit, string_view(rule.id).ends_with(".cage") ? end : hit + 1,
			format("피해 {}{}", rule.damage, string_view(rule.id).ends_with(".cage") ? " · 구속" : ""), 3 + i * 3);
		++i;
	}
	return {{"owner",string("boss/") + rule.actor},{"id",rule.id},{"name",rule.name},{"duration",duration},{"tracks",move(tracks)}};
}

// 항구도 왼쪽에는 원본과 명령만 둔다. 선택한 패턴의 합성은 우측과 게임 화면에서만 그린다.
static void Draw_HarborResources(Studio& s, const Shared::HARBOR_PATTERN& rule, const Json& take)
{
	if (!ImGui::BeginTabBar("##composition-tabs", ImGuiTabBarFlags_FittingPolicyScroll))
	{
		return;
	}
	for (int i = 0; i < int(lanes.size()); ++i)
	{
		if (!ImGui::BeginTabItem(lanes[i].label, nullptr, cursor.requestedTab == i ? ImGuiTabItemFlags_SetSelected : 0))
		{
			continue;
		}

		cursor.kind = i;
		const string_view kind = lanes[i].kind;
		ImGui::SeparatorText(rule.name);
		if (kind == "sound")
		{
			Draw_GameSounds(s, take);
			ImGui::SeparatorText("Sound Resources");
			if (const auto* asset = FindAsset(s, s.selectedAsset); asset && Is_SequenceSound(asset->id))
			{
				Preview_AssetButton(s, "sound", *asset);
				ImGui::SameLine();
				ImGui::TextWrapped("%s", asset->name.c_str());
			}
			ImGui::SetNextItemWidth(-1.f);
			ImGui::InputTextWithHint("##find-asset", "이름 · ID · 원본 경로 검색", cursor.assetSearch, sizeof(cursor.assetSearch));
			if (ImGui::BeginChild("##available", {0, 0}, ImGuiChildFlags_Borders))
			{
				Draw_AssetTree(s, "sound");
			}
			ImGui::EndChild();
		}
		else
		{
			if (ImGui::Button("Preview Action"))
			{
				StopSequence();
				cursor.tick = 0;
				SetPlaying(s, take);
			}
			ImGui::SameLine();
			if (ImGui::Button("Stop Preview"))
			{
				StopSequence();
				cursor.finished = true;
			}
			const string id = rule.id;
			const string key = id.substr(id.rfind('.') + 1);
			const string folder = string("Harbor/") + rule.actor + "/";
			if (kind == "actor")
			{
				ImGui::TextWrapped("%s", (folder + key + ".png").c_str());
			}
			else if (kind == "effect")
			{
				for (const auto& suffix : {"-ready.png", ".png"})
				{
					const auto asset = folder + "fx-" + key + suffix;
					if (const auto* row = FindAsset(s, asset))
					{
						ImGui::PushID(asset.c_str());
						Preview_AssetButton(s, "effect", *row);
						ImGui::SameLine();
						ImGui::TextWrapped("%s", asset.c_str());
						ImGui::PopID();
					}
				}
			}
			for (const auto& box : take.at("tracks"))
			{
				if (box.at("kind").get_ref<const string&>() != kind)
				{
					continue;
				}
				const auto& keyId = box.at("id").get_ref<const string&>();
				const string label = format("{} ms  {}##{}", CompositionTimeline::Milliseconds(Value(box, "start")),
					box.at("label").get_ref<const string&>(), keyId);
				if (ImGui::Selectable(label.c_str(), cursor.selection.contains(keyId)))
				{
					StopSequence();
					Select_Cue(s, take, box, ImGui::GetIO().KeyShift || ImGui::GetIO().KeyCtrl);
					s.showBox = false;
					Show_Playback(s);
				}
			}
		}
		ImGui::EndTabItem();
	}
	cursor.requestedTab = -1;
	ImGui::EndTabBar();
}

static void Draw_HarborSequence(Studio& s, int index)
{
	if (BeginPanel(s, PANEL::LIST))
	{
		if (!Draw_ActionGroups(s))
		{
			if (!s.windows.bMovies && s.page != TOOL_PAGE::EFFECT && cursor.region != "harbor")
			{
				s.selectedAction.clear();
			}
			EndPanel(s);
			return;
		}
		if (s.page == TOOL_PAGE::BOSS)
		{
			Draw_BossContent(s);
		}
		if (cursor.region != "harbor")
		{
			if (Shared::Find_HarborPattern(s.selectedAction))
			{
				s.selectedAction.clear();
			}
			EndPanel(s);
			return;
		}
		ImGui::SetNextItemWidth(-1.f);
		ImGui::InputTextWithHint("##harbor-search", "보스 · 패턴 · ID 검색", cursor.search, sizeof(cursor.search));
		Draw_HarborRows(s, index);
		if (s.selectedAction != Shared::HarborPatterns[index].id)
		{
			EndPanel(s);
			return;
		}
	}
	EndPanel(s);
	auto rules = Harbor_Rules(s);
	auto& rule = rules[index];
	bool refresh = false;
	if (BeginPanel(s, PANEL::WORKBENCH))
	{
		ImGui::TextWrapped("%s  /  %s", rule.name, rule.id);
		ImGui::TextWrapped("주기 %d틱  ·  첫 적중 %d틱  ·  마지막 종료 %d틱", rule.period, rule.start + rule.windup,
			rule.start + rule.windup + rule.tail + Shared::Harbor_Delay(rule));
		const auto old = rule;
		bool changed = ImGui::InputInt("시작 틱", &rule.start);
		changed |= ImGui::InputInt("전조 틱", &rule.windup);
		changed |= ImGui::InputInt("적중 연출 틱", &rule.tail);
		changed |= ImGui::InputDouble("반경 / 반폭", &rule.radius, .1, .5, "%.2f");
		changed |= ImGui::InputInt("피해량", &rule.damage);
		if (ImGui::Button("패턴 기본값"))
		{
			rule = Shared::HarborPatterns[index];
			changed = true;
		}
		if (changed && Shared::Valid_HarborPatterns(rules))
		{
			Store_HarborRules(s, rules);
			refresh = true;
			StopSequence();
		}
		else if (changed)
		{
			rule = old;
			s.status = "패턴 간격 또는 수치 범위를 벗어나 이전 값을 유지했습니다.";
		}
		ImGui::TextWrapped("전조 12~120틱 · 적중 4~60틱 · 반경 0.5~8칸 · 피해 1~200. 뒤따르는 원까지 다음 패턴 전에 끝나야 합니다.");
		ImGui::TextWrapped("%s", s.status.c_str());
	}
	EndPanel(s);
	auto take = Make_HarborTimeline(rule);
	cursor.tick = clamp(cursor.tick, 0, Value(take,"duration") - 1);
	Advance(s, take);
	Advance_SourcePreview(s);
	if (BeginPanel(s, PANEL::TIMELINE))
	{
		DrawTimeline(s, take, index);
		const auto updated = Harbor_Rules(s);
		if (updated[index].windup != rule.windup || updated[index].tail != rule.tail)
		{
			rule = updated[index];
			refresh = true;
		}
	}
	EndPanel(s);
	if (BeginPanel(s, PANEL::DETAIL))
	{
		ImGui::TextWrapped("%s · %d틱 (%.2f초)", rule.name, cursor.tick, cursor.tick / 20.);
		for (const auto& cue : Shared::Harbor_Cues(rule,15,6,-1,8,6,0,"sample"))
		{
			ImGui::TextWrapped("%s · (%d, %d) · %d틱 적중", Harbor_ShapeName(Shared::Harbor_Shape(rule, cue.circleIndex)),
				int(cue.x), int(cue.y), int(cue.hitTick));
		}
		ImGui::TextWrapped("미리보기의 표적은 (8, 6)입니다. 전투에서는 시전할 때 실제 위치를 읽습니다.");
	}
	EndPanel(s);
	if (BeginPanel(s, PANEL::RESOURCES))
	{
		Draw_HarborResources(s, rule, take);
	}
	EndPanel(s);
	// 오른쪽 목록과 미리보기는 같은 탭 묶음이다. 비활성 탭에서도 중앙 클라이언트 출력을 준비한다.
	const bool visible = BeginPanel(s, PANEL::PREVIEW);
	if (!sourcePreview.kind.empty() && visible)
	{
		DrawPreview(s, take);
	}
	else if (!cursor.finished)
	{
		Draw_HarborFrame(s, index, cursor.tick * 3 + cursor.subframe, refresh, visible);
	}
	EndPanel(s);
}

void DrawSequence(Studio& s)
{
	if (logicEditor.document.lock() != s.resourceIndex)
	{
		logicEditor = {};
		logicEditor.document = s.resourceIndex;
	}
	if (const auto* pRule = Shared::Find_HarborPattern(s.selectedAction))
	{
		Draw_HarborSequence(s, int(pRule - Shared::HarborPatterns));
		return;
	}
	const auto page = s.page;
	Json* selected = Draw_ActionList(s);

	if (s.page != page || (page == TOOL_PAGE::BOSS && (cursor.region == "harbor" || cursor.region == "paradox")))
	{
		return;
	}

	Update_Selection(s);

	if (selected)
	{
		Begin_SequenceEdit(s, *selected);
	}

	if (BeginPanel(s, PANEL::WORKBENCH))
	{
		if (page == TOOL_PAGE::BOSS)
		{
			selected = Draw_BossWorkbench(s);
		}
		else if (selected)
		{
			Draw_Workbench(s, *selected);
		}
	}

	EndPanel(s);

	if (!selected)
	{
		return;
	}

	// 목록의 추가·삭제와 선택을 모두 처리한 뒤 시간표와 미리보기가 한 커서를 공유한다.
	// 전환이 완료되는 시점부터 재생해야 레벨을 준비하는 동안 전조나 음성의 앞부분을 놓치지 않는다.
	auto& take = *selected;

	if (history.current.take.is_null() || history.current.take.at("id") != take.at("id"))
	{
		Begin_SequenceEdit(s, take);
	}

	cursor.tick = clamp(cursor.tick, 0, Value(take, "duration") - 1);

	if (cursor.previewWaiting && s.commands.request == RAID_PLAY::NONE &&
		s.commands.current == Client::LEVEL::RAID && s.commands.mode == RAID_PLAY::PREVIEW)
	{
		cursor.previewWaiting = false;
		cursor.tick = 0;
		SetPlaying(s, take);
	}

	// 목록 클릭에서 준비를 시작한다. Play를 먼저 눌렀더라도 소리와 표본의 시계는 함께 출발한다.
	const string& requested = sourcePreview.kind == "action" ? sourcePreview.id :
		!sourcePreview.skill.empty() ? sourcePreview.skill : take.at("id").get_ref<const string&>();
	const bool ready = Ready_SkillPages(s, requested);
	if (ready)
	{
		Advance(s, take);
		Advance_SourcePreview(s);
	}

	if (BeginPanel(s, PANEL::RESOURCES))
	{
		Draw_AppendPanel(s, take);
	}

	EndPanel(s);

	if (s.page != page || take.at("id") != s.selectedAction)
	{
		End_SequenceEdit(s, take, false);
		return;
	}

	if (BeginPanel(s, PANEL::TIMELINE))
	{
		if (!ready)
		{
			ImGui::TextDisabled("스킬 시트 준비 중");
		}
		DrawTimeline(s, take);
	}
	else
	{
		cursor.drag = 0;
	}

	EndPanel(s);

	// 사용처에서 이동하거나 박스를 클릭·추가했을 때만 닫힌 상세 창을 복원한다.
	// 평소에는 직접 닫아 둔 창 상태를 유지한다. 창을 닫아도 선택한 박스의 ID는 남는다.
	if (s.showBox)
	{
		ShowPanel(s, PANEL::DETAIL);
		s.showBox = false;
	}

	if (BeginPanel(s, PANEL::DETAIL))
	{
		DrawDetails(s, take);
	}

	EndPanel(s);
	End_SequenceEdit(s, take, ImGui::IsAnyItemActive());

	if (s.page != page)
	{
		return;
	}

	// 시간표에서 옮긴 커서와 방금 편집한 위치·크기를 같은 프레임의 미리보기에 반영한다.
	if (BeginPanel(s, PANEL::PREVIEW))
	{
		const auto& shown = sourcePreview.kind == "action" ? sourcePreview.take : take;
		ImGui::TextUnformatted(shown.at("name").get_ref<const string&>().c_str());
		ImGui::SetItemTooltip("%s", shown.at("id").get_ref<const string&>().c_str());
		DrawPreview(s, take);
	}

	EndPanel(s);
}

// --check가 소유한 임시 문서에서 실제 Create Logic → Append → Detail 경로를 연다.
bool Open_LogicExample(Studio& s, string& reason)
{
	auto* take = ById(s.actions.at("actions"), "michaela.tide");
	const auto* hit = take ? Role(*take, "hit", "stage") : nullptr;
	if (!hit)
	{
		reason = "밀려오는 파문의 기존 판정 구간이 없습니다.";
		return false;
	}
	StopSequence();
	cursor = {};
	history = {};
	logicEditor = {};
	logicEditor.document = s.resourceIndex;
	s.commands.bossIndex = 0;
	SetPage(s, TOOL_PAGE::BOSS);
	s.selectedAction = cursor.action = "michaela.tide";
	cursor.group = "Boss";
	cursor.tick = Value(*hit, "start");
	logicEditor.selected = Create_Logic(s, "밀려오는 파문 · 범위 피해", "DURATION");
	if (logicEditor.selected.empty() || !Append_Logic(s, *take, logicEditor.selected))
	{
		reason = s.status;
		return false;
	}
	ShowPanel(s, PANEL::RESOURCES);
	ShowPanel(s, PANEL::DETAIL);
	return true;
}

// 통합 리소스의 Add / Append와 같은 경로를 사용한다. 잘못된 연결은 원래 판정을 유지하고
// 유효한 연결만 실행 사본에 제출되는지 임시 관문에서 확인한다.
static bool Check_LogicBinding(Studio& stage, Json& take, string& reason)
{
	const auto* logic = Role(take, "hit", "stage");
	const auto* warning = Role(take, "warning", "effect");

	if (!logic || !warning)
	{
		reason = "보스 검사에 필요한 Logic과 전조가 없습니다.";
		return false;
	}

	Json oldHit = *logic;
	const int begin = Value(*warning, "start");
	const int previousKind = cursor.kind;
	const int previousTick = cursor.tick;
	const string previousCue = cursor.cue;
	cursor.kind = RowIndex("stage");
	cursor.tick = begin;
	AddCue(stage, take);

	const string id = cursor.cue;
	cursor.kind = previousKind;
	cursor.tick = previousTick;
	cursor.cue = previousCue;

	const Json before = take;
	string failure;

	if (Bind_ServerHit(stage, take, id, failure) || failure.empty() || take != before)
	{
		reason = "전조 길이가 0인 Logic 연결에서 편집본을 보존하지 못했습니다.";
		return false;
	}

	const int start = max(begin + 1, Value(oldHit, "start") - 1);
	const int end = min({start + 3, Value(take, "duration"), Value(stage.game, "period")});
	auto* added = ById(take.at("tracks"), id);

	if (!added || added->at("role") != "")
	{
		reason = "새 Logic은 미리보기로 시작해야 합니다.";
		return false;
	}

	(*added)["start"] = start;
	(*added)["end"] = end;

	if (!Bind_ServerHit(stage, take, id, reason))
	{
		return false;
	}

	oldHit["role"] = "";

	const auto* old = ById(take.at("tracks"), oldHit.at("id"));
	const auto* box = Role(take, "hitbox", "collider");
	const auto* active = Role(take, "hit", "stage");

	if (!old || *old != oldHit || !active || active->at("id") != id ||
		!box || Value(*box, "start") != start || Value(*box, "end") != end ||
		!RequestRaidPlayback(stage, RAID_PLAY::PATTERN, take.at("patternId")))
	{
		reason = "서버 판정 연결 후 이전 Logic 보존 또는 콜라이더 동기화 실패";
		return false;
	}

	const auto& pattern = stage.commands.previewGame.at("patterns").front();

	if (Value(pattern, "windup") != start - begin || pattern.value("logicDuration", 1) != end - start)
	{
		reason = "새 Logic의 시작과 길이가 서버 실행 사본에 전달되지 않았습니다.";
		return false;
	}

	return true;
}

// 일반 던전에서 아직 열지 않은 관문의 Play Pattern을 눌러도 해당 보스와 새 판정만 요청해야 한다.
// 서로 다른 관문에서 같은 템플릿을 편집한 뒤에도 사본과 삭제 범위가 섞이지 않는지 확인한다.
static bool Check_VenusCommands(Studio& stage, string& reason)
{
	const auto game = stage.game;
	auto& commands = stage.commands;
	int count = 0;

	for (int gate = 1; gate <= 3; ++gate)
	{
		commands.bossIndex = gate;
		for (auto* take : RaidPatterns(stage, gate))
		{
			if (!take->contains("venus"))
			{
				continue;
			}

			++count;
			const auto source = take->at("venus");
			const int begin = Value(source, "at"), hit = begin + Value(source, "windup");
			const int length = source.value("logicDuration", 1);
			const int period = Value(source, "period");
			const int edited = length > Minimum_Logic(*take) ? length - 1 : min(length + 1, period - hit);
			const auto id = take->at("id").get<string>();
			stage.selectedAction = id;
			const auto* logic = Role(*take, "hit", "stage");
			const auto* warning = Role(*take, "warning", "effect");

			if (!logic || !warning || Selected_Action(stage) != take || Value(*warning, "start") != begin ||
				Value(*warning, "end") != hit || Value(*logic, "start") != hit || Value(*logic, "end") != hit + length ||
				!Edit_Interval(stage, *take, "hit", hit, hit + edited, {}, reason) ||
				Value(*Role(*take, "hitbox", "collider"), "end") != hit + edited ||
				Value(*Role(*take, "impact", "effect"), "end") != min(period, hit + max(8, edited)))
			{
				reason = "관문별 전조·Logic·충격 연결 실패 · " + id + " · " + reason;
				return false;
			}

			(*take)["name"] = "판정 편집 확인";
			Role(*take, "impact", "effect")->at("options")["size"] = 188;
			if (!RequestRaidPlayback(stage, RAID_PLAY::PATTERN, id) || commands.venusPhase != Value(source, "phase") ||
				commands.venusPattern != source.at("id").get_ref<const string&>() || stage.game != game)
			{
				reason = "관문별 판정 사본 오류 · " + id + " · " + stage.status;
				return false;
			}

			auto expected = game;
			auto* row = VenusPattern(expected, *take);
			row->update(Json{{"name", "판정 편집 확인"}, {"logicDuration", edited}, {"source", "description"}});
			(*row)["impact"]["size"] = 188;
			if (commands.previewGame != expected || !Apply(stage, *take, reason) || stage.game != expected ||
				!RequestRaidPlayback(stage, RAID_PLAY::COMPLETE) || !commands.venusPattern.empty() ||
				commands.venusPhase != Value(source, "phase") || commands.previewGame != expected)
			{
				reason = "게임 문서 반영 또는 같은 페이즈 전체 재생 오류 · " + id;
				return false;
			}

			stage.game = game;
		}
	}

	stage.selectedAction.clear();
	if (count != 12)
	{
		reason = "세 관문에 필요한 패턴 12개가 없습니다.";
		return false;
	}

	return true;
}

static bool Check_RaidCommands(Studio& stage, string& reason)
{
	// 긴 기본 박스가 있어도 뒤에 추가한 짧은 보행이 [2, 5) 동안만 앞선다.
	const Json sample = {{"tracks", Json::array({
		{{"kind", "actor"}, {"asset", "motion/warden"}, {"start", 0}, {"end", 8}},
		{{"kind", "actor"}, {"asset", "motion/field/warden/walk"}, {"start", 2}, {"end", 5}}
	})}};
	const auto& tracks = sample.at("tracks");

	if (Find_BossAnimation(sample, 2) != &tracks.at(1) || Find_BossAnimation(sample, 5) != &tracks.at(0) ||
		Find_BossAnimation(sample, 8) != nullptr)
	{
		reason = "미카엘라 기본 자세와 보행 박스의 선택 구간이 다릅니다.";
		return false;
	}

	const Json before = stage.game;
	stage.raidActions = {{"version", 1}, {"actions", Json::array()}};
	auto& commands = stage.commands;
	commands.current = Client::LEVEL::DUNGEON;

	for (int boss = 1; boss < static_cast<int>(raidBosses.size()); ++boss)
	{
		commands.bossIndex = boss;

		if (!AddRaidPattern(stage, boss, "편집 검사"))
		{
			reason = stage.status;
			return false;
		}

		Json* action = Select_BossAction(stage);

		if (boss == 3 && action && !Check_LogicBinding(stage, *action, reason))
		{
			return false;
		}

		Json* box = action ? Role(*action, "hitbox", "collider") : nullptr;

		if (!box || action->at("owner") != raidBosses[boss].owner)
		{
			reason = "관문별 보스 패턴 선택 실패";
			return false;
		}

		const string id = action->at("patternId");
		(*box)["damage"] = 100 + boss;

		if (!RequestRaidPlayback(stage, RAID_PLAY::PATTERN, id) ||
			commands.destination != Client::LEVEL::RAID || commands.bossIndex != boss ||
			commands.request != RAID_PLAY::PATTERN || commands.patternId != id ||
			commands.previewGame.at("patterns").size() != 1 ||
			commands.previewGame.at("patterns").front().at("damage") != 100 + boss)
		{
			reason = "선택 관문 이동 및 판정 사본 오류 · " + stage.status;
			return false;
		}

		(*box)["damage"] = 0;

		if (RequestRaidPlayback(stage, RAID_PLAY::COMPLETE) ||
			commands.previewGame.at("patterns").front().at("damage") != 100 + boss)
		{
			reason = "유효하지 않은 판정이 이전 요청을 변경했습니다.";
			return false;
		}

		(*box)["damage"] = 100 + boss;

		if (!RequestRaidPlayback(stage, RAID_PLAY::COMPLETE) || commands.previewGame.at("patterns").size() != 1 ||
			!RequestRaidPlayback(stage, RAID_PLAY::PREVIEW, id) || !commands.previewGame.empty() ||
			!RequestRaidPlayback(stage, RAID_PLAY::DEFAULT) || !commands.patternId.empty())
		{
			reason = "관문별 전체 실행 및 클라이언트 전용 재생 분리 실패";
			return false;
		}
	}

	const auto countDrafts = [&](int boss)
	{
		return ranges::count_if(RaidPatterns(stage, boss), [](const auto* action) { return IsRaidDraft(*action); });
	};

	if (!DeleteRaidPattern(stage, stage.selectedAction) || countDrafts(3) != 0 ||
		countDrafts(2) != 1 || stage.game != before)
	{
		reason = "실험 패턴 삭제 시 다른 관문이나 저작 문서가 바뀌었습니다.";
		return false;
	}

	return true;
}

// 저장하거나 실제 방을 열지 않고도 선택 → 묶기 → 복제 → 이동 → 판정 연결을 같은 경로로 검사한다.
static bool Check_GroupEditing(Studio& source, Json take, string& reason)
{
	Studio stage;
	stage.game = source.game;
	stage.effects = source.effects;
	stage.resourceIndex = source.resourceIndex;
	stage.page = TOOL_PAGE::BOSS;
	stage.selectedAction = take.at("id").get<string>();
	cursor.action = stage.selectedAction;
	auto& tracks = take.at("tracks");

	// 사용자가 추가한 별도 박스와 그룹은 이 테스트의 복제 개수에 포함하지 않는다.
	for (auto it = tracks.begin(); it != tracks.end();)
	{
		if (it->at("role") == "")
		{
			it = tracks.erase(it);
		}
		else
		{
			it->erase("group");
			++it;
		}
	}

	auto* logic = Role(take, "hit", "stage");
	auto* area = Role(take, "hitbox", "collider");

	if (!logic || !area)
	{
		reason = "그룹 검사를 위한 Logic과 Collider가 없습니다.";
		return false;
	}

	const string oldLogic = logic->at("id");
	const string oldArea = area->at("id");
	const int start = Value(*logic, "start");
	const int end = Value(*logic, "end");

	Select_Cue(stage, take, *logic);
	Select_Cue(stage, take, *area, true);
	Group_Selection(stage, take, false);

	const Json grouped = take;

	Begin_SequenceEdit(stage, take);

	if (!Duplicate_Selection(stage, take))
	{
		reason = stage.status;
		return false;
	}

	const auto copies = cursor.selection;
	const string copyArea = cursor.cue;
	const auto partner = find_if(copies.begin(), copies.end(), [&](const string& id) { return id != copyArea; });

	if (copies.size() != 2 || partner == copies.end())
	{
		reason = "두 박스 복제 후 선택 집합을 복원하지 못했습니다.";
		return false;
	}

	const string copyLogic = *partner;
	const Json duplicated = take;

	End_SequenceEdit(stage, take, false);
	Restore_Sequence(stage, take, false);

	if (take != grouped || !cursor.selection.contains(oldLogic) || !cursor.selection.contains(oldArea))
	{
		reason = "복제 실행 취소 시 원래 배치와 선택을 복원하지 못했습니다.";
		return false;
	}

	Restore_Sequence(stage, take, true);

	if (take != duplicated || copies != cursor.selection ||
		ById(take.at("tracks"), copyLogic)->at("group") == ById(take.at("tracks"), oldLogic)->at("group"))
	{
		reason = "복제 다시 실행에서 그룹 ID나 선택이 일치하지 않습니다.";
		return false;
	}

	Begin_SequenceEdit(stage, take);

	const int shift = min(2, Value(take, "duration") - end);

	if (!Edit_Interval(stage, take, copyLogic, start + shift, end + shift, copies, reason) ||
		Value(*ById(take.at("tracks"), oldLogic), "start") != start ||
		Value(*ById(take.at("tracks"), copyArea), "start") != start + shift)
	{
		reason = "그룹 복제 시 원본까지 이동했거나 복사한 Collider가 남았습니다.";
		return false;
	}

	string failure;
	const Json moved = take;

	if (Edit_Interval(stage, take, copyLogic, -1, 0, copies, failure) || take != moved)
	{
		reason = "잘못된 그룹 이동을 취소하지 못했습니다.";
		return false;
	}

	End_SequenceEdit(stage, take, false);

	if (shift > 0)
	{
		Restore_Sequence(stage, take, false);
	}

	Begin_SequenceEdit(stage, take);
	(*ById(take.at("tracks"), copyArea))["damage"] = 91;

	if (!Bind_ServerHit(stage, take, copyArea, reason) ||
		Role(take, "hit", "stage")->at("id") != copyLogic ||
		Role(take, "hitbox", "collider")->at("id") != copyArea ||
		ById(take.at("tracks"), oldLogic)->at("role") != "" || ById(take.at("tracks"), oldArea)->at("role") != "" ||
		!Apply(stage, take, reason) || Value(*Game_Pattern(stage, take), "damage") != 91)
	{
		reason = "복제한 Collider와 Logic을 함께 패턴에 반영하지 못했습니다. " + reason;
		return false;
	}

	End_SequenceEdit(stage, take, false);

	if (!history.redo.empty())
	{
		reason = "새 편집 뒤 이전 Redo가 남았습니다.";
		return false;
	}

	Restore_Sequence(stage, take, false);

	if (take != duplicated || stage.game != source.game)
	{
		reason = "Undo 시 서버 패턴과 액션을 함께 복원하지 못했습니다.";
		return false;
	}

	for (const char* role : {"warning", "impact"})
	{
		Json* original = Role(take, role, "effect");

		if (!original)
		{
			reason = "전조·타격 이펙트의 필수 역할을 찾을 수 없습니다.";
			return false;
		}

		const string originalId = original->at("id");

		Select_Cue(stage, take, *original);

		if (!Duplicate_Selection(stage, take))
		{
			reason = stage.status;
			return false;
		}

		Json bad = take;
		(*ById(bad.at("tracks"), cursor.cue))["asset"] = "missing";

		const Json before = bad;

		if (Bind_BossEffect(stage, bad, cursor.cue, role, failure) || bad != before ||
			!Bind_BossEffect(stage, take, cursor.cue, role, reason) ||
			Role(take, role, "effect")->at("id") != cursor.cue ||
			ById(take.at("tracks"), originalId)->at("role") != "")
		{
			reason = "이펙트 역할 교체 또는 잘못된 원본의 거절에 실패했습니다. " + reason;
			return false;
		}
	}

	// Box Detail의 타격 틱 입력도 시간표 드래그처럼 네 역할과 Apply 결과가 함께 이동해야 한다.
	const int desired = start + 10;

	if (desired + Value(*Role(take, "impact", "effect"), "end") - start <= Value(take, "duration") &&
		end + 10 <= min(Value(take, "duration"), Value(stage.game, "period")))
	{
		if (!Edit_Interval(stage, take, oldLogic, desired, end + 10, {}, reason) ||
			Value(*Role(take, "warning", "effect"), "end") != desired ||
			Value(*Role(take, "impact", "effect"), "start") != desired ||
			Value(*Role(take, "hitbox", "collider"), "start") != desired ||
			Value(*Role(take, "hitbox", "collider"), "end") != end + 10 ||
			!Apply(stage, take, reason))
		{
			reason = "타격을 열 틱 옮긴 뒤 박스와 저작본이 일치하지 않습니다. " + reason;
			return false;
		}

		const auto* pattern = Game_Pattern(stage, take);

		if (Value(*pattern, "at") + Value(*pattern, "windup") != desired)
		{
			reason = "타격 틱과 반영된 패턴의 전조 길이가 다릅니다.";
			return false;
		}
	}

	return true;
}

// 입력과 목적지가 같은 경우도 실제 추가 명령으로 확인한다. 검사 중에는 파일이나 현재 문서를 바꾸지 않는다.
static bool Check_AnimationStages(string& reason)
{
	const auto right = Preview_Feet({510.f, 420.f}, 1.f);
	const auto left = Preview_Feet({1200.f, 400.f}, .8f);
	if (right.x != 660.f || right.y != 420.f || left.x != 1080.f || left.y != 400.f)
	{
		reason = "필드 배우의 발 위치나 카메라 배율 오류";
		return false;
	}
	Studio studio;
	studio.selectedAction = "check.motion";
	studio.assets.push_back({"motion/warden", {}, {}, {}, {}});
	const Json actor = {{"kind", "actor"}, {"asset", "motion/warden"}, {"role", ""}, {"id", "actor"},
		{"label", "자세"}, {"start", 0}, {"end", 3}};
	const Json source = {{"owner", "boss/warden"}, {"id", studio.selectedAction}, {"patternId", ""},
		{"duration", 3}, {"tracks", Json::array({actor})}};
	Json take = source;
	Begin_SequenceEdit(studio, take);
	if (!Append_Action(studio, take, take, false) || Value(take, "duration") != 6 ||
		take.at("tracks").size() != 2 || take.at("tracks").back().at("id") == "actor" ||
		Value(take.at("tracks").back(), "start") != 3)
	{
		reason = "동작을 새 단계로 이어 붙이지 못했습니다.";
		return false;
	}
	End_SequenceEdit(studio, take, false);

	const Json separate = take;
	Begin_SequenceEdit(studio, take);
	if (!Append_Action(studio, take, source, true))
	{
		reason = studio.status;
		return false;
	}
	End_SequenceEdit(studio, take, false);

	const auto rows = Arrange_Rows(take.at("tracks"), {});
	if (rows.count != int(sequenceLanes.size()) + 1 || rows.stages != vector<int>{1, 2, 2} ||
		Value(take, "duration") != 9 || cursor.selection.size() != 2)
	{
		reason = "같은 단계의 클립 묶음 또는 빈 트랙 표시가 잘못되었습니다.";
		return false;
	}

	Restore_Sequence(studio, take, false);
	if (take != separate)
	{
		reason = "선택한 단계에 붙인 동작과 길이를 함께 취소하지 못했습니다.";
		return false;
	}

	Json longClip = source;
	longClip.at("tracks").front()["end"] = 12000;
	longClip["duration"] = 12000;
	if (Append_Action(studio, take, longClip, true) || take != separate)
	{
		reason = "동작 길이 초과 후 기존 단계가 바뀌었습니다.";
		return false;
	}
	return true;
}

static bool Check_LogicCatalog(const Studio& source, string& reason)
{
	Studio doc;
	doc.game = source.game;
	doc.effects = source.effects;
	doc.actions = source.actions;
	if (!Open_LogicExample(doc, reason))
	{
		return false;
	}
	auto& take = *Selected_Action(doc);
	const string id = logicEditor.selected;
	const string box = cursor.cue;
	const auto& row = doc.game.at("venusPatterns").front();
	const string sourceId = Logic_TemplateID(row);
	const string derived = Create_Logic(doc, "관문 원본 검사", "DURATION", sourceId);
	const auto* copied = Find_Logic(doc, derived);
	if (!copied || copied->at("sourcePatternId") != sourceId || copied->at("damage") != row.at("damage") ||
		copied->at("radius") != row.at("radius") || copied->at("target") != row.at("target") ||
		Value(*copied, "defaultTicks") != row.value("logicDuration", 1) || !Delete_Logic(doc, derived) ||
		doc.game != source.game || cursor.cue != box || doc.selectedAction != "michaela.tide" || doc.commands.bossIndex != 0)
	{
		reason = "다른 관문 판정의 복사본 또는 선택 대상이 잘못되었습니다.";
		return false;
	}
	const int start = Value(*Role(take, "hit", "stage"), "start");
	const int ms = CompositionTimeline::Milliseconds(start);
	const string trigger = Create_Logic(doc, "한 틱 판정", "TRIGGER");
	const string result = Create_Logic(doc, "접촉 피해", "RESULT");
	if (trigger.empty() || result.empty() || !Logic_PreviewBox(take, id) || Logic_References(doc, id) != 1 ||
		Delete_Logic(doc, id) || !Apply_LogicWindow(doc, take, box, ms, 150))
	{
		reason = "Logic 생성·배치·미리보기·구간 반영 검사 실패 · " + doc.status;
		return false;
	}
	const Json before = take;
	if (Apply_LogicWindow(doc, take, box, ms, 0) || Apply_LogicWindow(doc, take, box, -1, 100) ||
		Apply_LogicWindow(doc, take, box, ms, 600001) || take != before)
	{
		reason = "잘못된 Logic 구간에서 원래 배치가 달라졌습니다.";
		return false;
	}

	Json edited = *Find_Logic(doc, id);
	edited["name"] = "공유 판정";
	if (!Apply_LogicValues(doc, edited) || ById(take.at("tracks"), box)->at("label") != Logic_Label(edited))
	{
		reason = "Logic 이름이 배치에 반영되지 않았습니다.";
		return false;
	}
	edited["resultId"] = trigger;
	if (Apply_LogicValues(doc, edited))
	{
		reason = "RESULT 외의 연결을 허용했습니다.";
		return false;
	}
	edited["resultId"] = result;
	edited["radius"] = 3.5;
	edited["target"] = "first";
	if (!Apply_LogicValues(doc, edited) || Delete_Logic(doc, result) || !Bind_ServerHit(doc, take, box, reason))
	{
		reason = "공유 RESULT와 서버 판정 연결에 실패했습니다. " + reason;
		return false;
	}
	Json outcome = *Find_Logic(doc, result);
	outcome["damage"] = 72;
	if (!Apply_LogicValues(doc, outcome) || !RequestRaidPlayback(doc, RAID_PLAY::PATTERN, take.at("patternId")))
	{
		reason = "Logic 판정 실행 사본을 만들지 못했습니다. " + doc.status;
		return false;
	}
	const auto& pattern = doc.commands.previewGame.at("patterns").front();
	if (pattern.at("logicDuration") != 3 || pattern.at("damage") != 72 || pattern.at("radius") != 3.5 ||
		pattern.at("target") != "first" || doc.game != source.game)
	{
		reason = "판정 시간·피해·대상이 실행 사본과 다르거나 게임 저작본이 바뀌었습니다.";
		return false;
	}
	if (!Append_Logic(doc, take, trigger) || !Bind_ServerHit(doc, take, cursor.cue, reason) ||
		Apply_LogicWindow(doc, take, cursor.cue, ms, 150))
	{
		reason = "한 틱의 TRIGGER 판정 검증에 실패했습니다.";
		return false;
	}
	Delete_Boxes(doc, take, {box});
	if (!Delete_Logic(doc, id) || !Delete_Logic(doc, result))
	{
		reason = "연결을 해제한 Logic 정의를 삭제할 수 없습니다.";
		return false;
	}
	return true;
}

// 실제 UI가 쓰는 선택·본문 이동·양끝 조절·복제를 디스크에 쓰지 않는 사본으로 검사한다.
static bool Check_PlayerBoxes(string& reason)
{
	Studio doc;
	Json action = {{"id","breaker.q"}, {"owner","character/breaker"}, {"patternId",""},
		{"duration",59}, {"tracks",Json::array()}};
	cursor = {};
	cursor.tick = 7;
	Append_PlayerHit(doc, action);
	auto& tracks = action.at("tracks");
	const auto linked = [&](size_t first, int begin, int end)
	{
		const auto& logic = tracks.at(first);
		const auto& area = tracks.at(first + 1);
		return logic.at("colliderId") == area.at("id") && area.contains("quad") &&
			logic.at("start") == begin && logic.at("end") == end &&
			area.at("start") == begin && area.at("end") == end;
	};
	if (cursor.selection.size() != 2 || !linked(0, 7, 8) || !Edit_Interval(doc, action, cursor.cue, 18, 19, cursor.selection, reason) ||
		!linked(0, 18, 19) || !Edit_Interval(doc, action, cursor.cue, 18, 24, {}, reason) || !linked(0, 18, 24) ||
		!Duplicate_Selection(doc, action) || !linked(2, 18, 24) || !Edit_Interval(doc, action, cursor.cue, 27, 33, cursor.selection, reason) ||
		!linked(0, 18, 24) || !linked(2, 27, 33))
	{
		reason = "플레이어 Logic과 Quad의 묶음 이동·크기·복제 오류";
		return false;
	}
	const auto before = action;
	Delete_Boxes(doc, action, {cursor.cue});
	if (action != before || Edit_Interval(doc, action, cursor.cue, 51, 60, {}, reason) || action != before)
	{
		reason = "플레이어 판정 연결 또는 시간 범위 오류에서 기존 구간을 보존하지 못했습니다.";
		return false;
	}
	reason.clear();
	return true;
}

// 파일과 현재 편집 문서를 보존하면서 제품과 동일한 액션→패턴 경로의 성공·실패를 각각 재현한다.
bool CheckSequenceEditing(Studio& s, string& reason)
{
	struct RESTORE_SESSION
	{
		SequenceCursor previous = move(cursor);
		SEQUENCE_HISTORY edits = move(history);
		LOGIC_EDITOR logic = move(logicEditor);
		~RESTORE_SESSION()
		{
			cursor = move(previous);
			history = move(edits);
			logicEditor = move(logic);
		}
	} restore;

	cursor = {};
	history = {};

	try
	{
		if (!Check_AnimationStages(reason) || !Check_LogicCatalog(s, reason) || !Check_PlayerBoxes(reason))
		{
			return false;
		}
		cursor = {};
		history = {};
		logicEditor = {};

		Studio stage;
		stage.game = s.game;
		stage.effects = s.effects;
		stage.actions = s.actions;

		// 원음 편집과 항구의 연동 이동은 현재 저작 문서를 고치지 않는 사본으로 검증한다.
		stage.resourceIndex = s.resourceIndex;
		for (auto action : stage.actions.at("actions"))
		{
			if (!action.contains("skillEffectId"))
			{
				continue;
			}
			const auto sounds = Sequence_Sounds(stage, action);
			if (!sounds.empty() && (!Copy_SkillSounds(stage, action) || !Sequence_Sounds(stage, action).empty()))
			{
				reason = "스킬 원음의 편집 박스 전환 오류";
				return false;
			}
		}
		stage.resourceIndex.reset();
		const auto rules = Harbor_Rules(s);
		const int wall = int(rules.size()) - 1;
		const auto source = Make_HarborTimeline(rules[wall]);
		cursor.drag = 1;
		const int shift = rules[wall].windup == 12 ? 1 : -1;
		const auto moved = Preview_HarborInterval(s, source.at("tracks").back(), wall, shift, reason);
		if (moved.is_null() || Value(moved, "duration") - shift != Value(source, "duration") ||
			Value(moved.at("tracks").back(), "start") - shift != Value(source.at("tracks").back(), "start"))
		{
			reason = "항구 타격과 전조의 연동 이동 오류";
			return false;
		}
		cursor = {};
		stage.dirtyActions = false;

		if (!Check_VenusCommands(stage, reason) || !Check_RaidCommands(stage, reason))
		{
			return false;
		}

		for (const char* owner : {"character/breaker", "character/diver", "character/keeper", "boss/warden"})
		{
			stage.ownerFilter = owner;

			if (!SelectVisibleAction(stage) ||
				ById(stage.actions.at("actions"), stage.selectedAction)->at("owner") != owner)
			{
				reason = "대상 변경 후 첫 액션 선택에 실패했습니다.";
				return false;
			}
		}

		// 컷인과 지역 탐색은 편집 원본의 ID를 바꾸지 않고 기존 문서를 다시 선택해야 한다.
		stage.ownerFilter.clear();
		const auto& actions = stage.actions.at("actions");
		for (const auto& action : actions)
		{
			const auto& owner = action.at("owner").get_ref<const string&>();
			const auto& tracks = action.at("tracks");
			const bool cutin = any_of(tracks.begin(), tracks.end(), [](const Json& cue) { return cue.at("kind") == "cinematic"; });
			if (MatchesAction(stage, action, "Sequence") != cutin ||
				MatchesAction(stage, action, "Object") != (owner.starts_with("world/") ||
					owner.starts_with("monster/") || owner.starts_with("object/")))
			{
				reason = "Action Workbench · 연출 또는 월드 오브젝트 분류 오류";
				return false;
			}
		}
		const Json sampleMap = {{"spawns", Json::array({{{"kind", "crab"}}})}};
		if (!In_Region(sampleMap, "reef", "monster/crab") || In_Region(sampleMap, "reef", "monster/wisp") ||
			!In_Region(sampleMap, "dock", "world/dock/seria") || In_Region(sampleMap, "reef", "world/dock/seria"))
		{
			reason = "Action Workbench · 맵 배치 분류 오류";
			return false;
		}
		stage.ownerFilter = "character/missing";

		if (SelectVisibleAction(stage) || !stage.selectedAction.empty())
		{
			reason = "액션이 없는 대상에서 이전 선택이 남았습니다.";
			return false;
		}

		Json sample;

		for (const auto& take : s.actions.at("actions"))
		{
			if (!take.at("patternId").get_ref<const string&>().empty())
			{
				sample = take;
				break;
			}
		}

		if (sample.is_null())
		{
			reason = "시퀀서 검사에 게시 패턴이 필요합니다.";
			return false;
		}

		if (!Check_GroupEditing(s, sample, reason))
		{
			return false;
		}

		Json* authored = ById(stage.game.at("patterns"), sample.at("patternId"));

		if (!authored)
		{
			reason = "미카엘라 검사 대상 패턴이 없습니다.";
			return false;
		}

		auto *area = Role(sample, "hitbox", "collider"), *impact = Role(sample, "impact", "effect");

		if (!area || !impact)
		{
			reason = "검사 대상에 타격·피격 트랙이 없습니다.";
			return false;
		}

		stage.ownerFilter = "character/keeper";
		OpenSequenceCue(stage, sample, *impact);

		if (stage.page != TOOL_PAGE::BOSS || sample.at("owner") != stage.ownerFilter ||
			sample.at("id") != stage.selectedAction || impact->at("id") != cursor.cue ||
			cursor.tick != Value(*impact, "start") || stage.dirtyGame || stage.dirtyActions)
		{
			reason = "효과 사용처에서 타격 발생의 첫 틱을 열 수 없습니다.";
			return false;
		}

		// 상한으로 저장한 문서에서도 유효한 다른 피해량으로 변경해 본다.
		const int originalDamage = Value(*authored, "damage");
		const int damage = originalDamage == 1000000 ? originalDamage - 1 : originalDamage + 1;
		sample["name"] = "미카엘라 패턴 이름 검사";
		(*area)["damage"] = damage;

		if (!Apply(stage, sample, reason) || Value(*authored, "damage") != damage ||
			authored->at("name") != sample.at("name"))
		{
			return false;
		}

		const Json committed = *authored;
		Json shifted = sample;
		const int strike = Value(*impact, "start");

		if (!Move_Strike(shifted, strike) || shifted != sample ||
			Move_Strike(shifted, Value(shifted, "duration")) || shifted != sample ||
			RowIndex("cinematic") != RowIndex("effect") || RowIndex("scene") != RowIndex("actor") ||
			RowIndex("unknown") != -1)
		{
			reason = "전조와 타격 동기화 또는 호환 트랙 분류 검사 실패";
			return false;
		}

		// 편집 사본을 한 틱 앞당겨 서버에 기록된 길이까지 대조한다. 테스트가 끝나면 실제 문서에는 쓰지 않는다.
		const int start = Value(committed, "at");

		if (strike > start + 1)
		{
			// 다른 연출과 묶어 저장한 문서도 타격에 연결된 네 역할만 검사한다.
			cursor.selection = {cursor.cue};
			cursor.drag = 1;
			cursor.oldStart = strike;
			cursor.oldEnd = Value(*impact, "end");
			cursor.grabTick = strike;
			const Json preview = Preview_Interval(stage, sample, strike - 1, reason);
			cursor.drag = 0;

			if (!Move_Strike(shifted, strike - 1) || preview != shifted || Value(*impact, "start") != strike)
			{
				reason = "보스 타격 한 틱 이동 미리보기와 적용 위치가 다르거나 원본이 변경됐습니다.";
				return false;
			}

			if (!Apply(stage, shifted, reason) ||
				Value(*authored, "at") != start || Value(*authored, "windup") != strike - start - 1)
			{
				reason = "타격을 옮긴 뒤 전조 길이 변환에 실패했습니다.";
				return false;
			}

			*authored = committed;
		}

		string failure;
		Json window = sample;
		auto* logic = Role(window, "hit", "stage");
		(*logic)["end"] = strike + 3;

		if (!Apply(stage, window, reason) || authored->at("logicDuration") != 3)
		{
			reason = "Logic 길이를 게임 패턴으로 변환하지 못했습니다.";
			return false;
		}

		const auto active = *authored;
		(*logic)["end"] = strike;

		if (Apply(stage, window, failure) || *authored != active)
		{
			reason = "길이 0인 Logic이 이전 패턴을 덮어썼습니다.";
			return false;
		}

		*authored = committed;
		failure.clear();
		(*area)["damage"] = 0;

		if (Apply(stage, sample, failure) || failure.empty() || *authored != committed)
		{
			reason = "잘못된 피해량에서 기존 서버 패턴이 변경됐습니다.";
			return false;
		}

		(*area)["damage"] = damage;
		sample["name"] = string(33, 'x');
		failure.clear();

		if (Apply(stage, sample, failure) || failure.empty() || *authored != committed)
		{
			reason = "이름 길이 초과에서 직전 패턴을 보존하지 못했습니다.";
			return false;
		}

		sample["name"] = committed.at("name");
		(*impact)["start"] = Value(*impact, "start") + 1;
		failure.clear();

		if (Apply(stage, sample, failure) || failure.empty() || *authored != committed)
		{
			reason = "잘못된 타격 틱에서 직전 판정을 보존하지 못했습니다.";
			return false;
		}

		return true;
	}
	catch (const exception& error)
	{
		reason = error.what();
		return false;
	}
}

// 액션마다 박스 ID와 역할을 독립적으로 관리한다. 같은 warning 역할을 다른 보스 패턴에서도 쓸 수 있다.
static bool Check_Tracks(const Studio& s, const Json& take, int duration, string& reason)
{
	const auto& action = take.at("id").get_ref<const string&>();
	const auto& tracks = take.at("tracks");

	if (!tracks.is_array() || tracks.size() > 256)
	{
		reason = action + " · tracks에는 최대 256개 박스를 넣을 수 있습니다.";
		return false;
	}

	set<string> boxes, roles;
	map<string, int> groups;
	int playerHits = 0;
	const auto skill = Player_SkillKey(take);
	if (take.contains("skillEffectId") && (skill.empty() || take.at("skillEffectId") != skill))
	{
		reason = action + " · 플레이어 시전 키가 액션과 맞지 않습니다.";
		return false;
	}

	for (const auto& cue : tracks)
	{
		const auto& id = cue.at("id").get_ref<const string&>();
		const auto& role = cue.at("role").get_ref<const string&>();
		const auto& kind = cue.at("kind").get_ref<const string&>();
		const auto& asset = cue.at("asset").get_ref<const string&>();
		const string path = action + " · " + id;

		if (cue.contains("quad"))
		{
			const auto& area = cue.at("quad");
			const string anchor = area.at("anchor");
			const auto* parent = anchor.starts_with("cue:") ? Find_Track(take, anchor.substr(4)) : nullptr;
			const auto pivot = Anchor_Position(take, anchor);
			const float x = area.at("dx"), y = area.at("dy"), w = area.at("width"), h = area.at("height");
			if (skill.empty() || kind != "collider" || w <= 0 || h <= 0 || w > 64 || h > 64 ||
				abs(x) > 64 || abs(y) > 64 || (anchor != "cast" && anchor != "actor" && anchor != "target" &&
				(!parent || (parent->at("kind") != "actor" && parent->at("kind") != "effect") ||
					abs(x + (pivot.x - 320.f) / 25.f) > 64 || abs(y + (pivot.y - 240.f) / 15.f) > 64)))
			{
				reason = path + " · Quad의 부모·크기·위치를 확인하세요.";
				return false;
			}
		}
		if (cue.contains("colliderId") || cue.contains("percent"))
		{
			const auto* area = Find_Track(take, cue.value("colliderId", ""));
			const auto* definition = Find_Logic(s, cue.value("logicId", ""));
			const int percent = cue.value("percent", 0);
			if (++playerHits > 32 || kind != "stage" || !take.contains("skillEffectId") ||
				!area || !area->contains("quad") || percent < 1 || percent > 1000 ||
				(definition && definition->at("type") == "RESULT"))
			{
				reason = path + " · 스킬당 32타 이하, Collider와 피해 배율(1~1000%)을 지정하세요.";
				return false;
			}
			if (max(Value(cue,"start"), Value(*area,"start")) >= min(Value(cue,"end"), Value(*area,"end")))
			{
				reason = path + " · Logic과 Collider의 판정 구간이 겹치지 않습니다.";
				return false;
			}
		}

		if (cue.contains("logicId"))
		{
			if (kind != "stage" || !Find_Logic(s, cue.at("logicId")))
			{
				reason = path + " · Logic ID를 확인하세요.";
				return false;
			}
			if ((role == "hit" || cue.contains("colliderId")) && !Check_HitLogic(s, cue, reason))
			{
				return false;
			}
		}

		if (cue.contains("group"))
		{
			const auto& group = cue.at("group").get_ref<const string&>();
			constexpr string_view allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

			if (group.empty() || group.size() > 96 || allowed.find(group.front()) == string_view::npos ||
				group.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != string::npos)
			{
				reason = path + " · 잘못된 그룹 ID";
				return false;
			}

			++groups[group];
		}

		// 판단 1. 이름은 목록에 표시하고, ID로 선택한 박스를 다시 찾는다. 역할은 Apply가 찾는 연결 키다.
		if (id.empty() || !boxes.insert(id).second || cue.at("label").get_ref<const string&>().empty())
		{
			reason = path + " · 박스 ID 중복 또는 이름 누락";
			return false;
		}

		if (!FindLane(cue) || (!role.empty() && !roles.insert(role).second))
		{
			reason = path + " · 트랙 종류 " + kind + " 또는 중복 역할 " + role;
			return false;
		}

		// 판단 2. 끝 틱에 다음 박스가 시작될 수 있다. 두 박스를 함께 표시하지 않도록 끝은 제외한다.
		const int start = Value(cue, "start");
		const int end = Value(cue, "end");

		if (start < 0 || end > duration || start >= end || !Active(cue, start) || Active(cue, end))
		{
			reason = path + " · 시작과 종료 틱을 액션 길이 안에 지정하세요.";
			return false;
		}

		const int size = Value(cue, "size");

		if (size < 1 || size > 2048)
		{
			reason = path + " · 미리보기 크기는 1~2048입니다.";
			return false;
		}

		// 판단 3. 로직과 콜라이더는 시각과 판정값만 쓴다. 나머지 트랙에는 재생 가능한 자산이 필요하다.
		if (kind == "stage" || kind == "collider")
		{
			continue;
		}

		const Asset* entry = FindAsset(s, asset);

		if (!entry || !Fits(s, kind, *entry))
		{
			reason = path + " · 연결 자원 " + asset;
			return false;
		}
	}

	for (const auto& [id, count] : groups)
	{
		if (count < 2)
		{
			reason = action + " · " + id + " 그룹에는 박스가 두 개 이상 필요합니다.";
			return false;
		}
	}

	return true;
}

bool CheckRaidTracks(const Studio& s, const Json& action, string& reason)
{
	const int duration = Value(action, "duration");

	if (duration < 1 || duration > 12000 || action.at("name").get_ref<const string&>().empty())
	{
		reason = "레이드 액션 이름과 길이를 확인하세요.";
		return false;
	}

	if (!Check_Tracks(s, action, duration, reason))
	{
		return false;
	}

	// 에디터 전용 패턴은 제품 저장 검사를 거치지 않는다. Box Detail과 재생 코드가 읽는 값은
	// 목록에 넣기 전에 확인해야 손상된 초안을 열었을 때 기존 세션을 보존할 수 있다.
	for (const auto& cue : action.at("tracks"))
	{
		if (!cue.at("x").is_number_integer() || !cue.at("y").is_number_integer() ||
			!cue.at("radius").is_number() || !cue.at("damage").is_number_integer() ||
			!cue.at("target").is_string())
		{
			reason = "레이드 박스의 좌표, 반경, 피해량 또는 대상 형식을 확인하세요.";
			return false;
		}
	}

	return true;
}

// Studio::Load가 만든 임시 문서만 확인한다. 실패하면 지금 편집 중인 문서와 선택을 유지한다.
// 시각과 판정의 일치는 Cook에서 다시 확인하므로 Apply 직전의 편집본도 열 수 있다.
bool CheckSequence(Studio& s, string& reason)
{
	try
	{
		const auto& actions = s.actions.at("actions");

		if (s.actions.at("version") != 1 || !actions.is_array() || actions.empty() || actions.size() > 256)
		{
			reason = "액션 문서 버전 또는 개수";
			return false;
		}

		if (s.actions.contains("logicCatalog"))
		{
			const auto& catalog = s.actions.at("logicCatalog");
			if (!catalog.is_array() || catalog.size() > 256)
			{
				reason = "Logic Catalog는 최대 256개 정의를 저장합니다.";
				return false;
			}
			set<string> logicIds;
			for (const auto& logic : catalog)
			{
				if (!Valid_Logic(s, logic) || !logicIds.insert(logic.at("id").get<string>()).second)
				{
					reason = "Logic ID, 이름, 판정 값 또는 RESULT 연결 오류";
					return false;
				}
			}
		}
		if (s.actions.contains("venusActions"))
		{
			const auto& venus = s.actions.at("venusActions");
			if (!venus.is_object())
			{
				reason = "베누스 시퀀서 배치 목록 형식 오류";
				return false;
			}
			for (const auto& [key, action] : venus.items())
			{
				const auto& row = action.at("venus");
				const int gate = Value(row, "gate");
				if (gate < 1 || gate >= int(raidBosses.size()) || action.at("owner") != raidBosses.at(gate).owner ||
					key != format("venus.{}.{}.{}", gate, Value(row, "phase"), row.at("id").get<string>()) ||
					action.at("id") != key || action.at("patternId") != key || !VenusPattern(s.game, action) ||
					Value(action, "duration") > 1200)
				{
					reason = "베누스 시퀀서의 관문, 패턴 ID 또는 길이 오류";
					return false;
				}
				if (!CheckRaidTracks(s, action, reason))
				{
					return false;
				}
			}
		}

		set<string> ids;

		for (const auto& take : actions)
		{
			const auto& id = take.at("id").get_ref<const string&>();

			if (id.empty() || !ids.insert(id).second)
			{
				reason = "액션 ID 누락 또는 중복 · " + id;
				return false;
			}

			if (take.at("owner").get_ref<const string&>().empty() || take.at("name").get_ref<const string&>().empty())
			{
				reason = id + " · 소유자와 이름을 지정하세요.";
				return false;
			}

			const int duration = Value(take, "duration");

			if (duration < 1 || duration > 12000)
			{
				reason = id + " · 액션 길이는 1~12000틱입니다.";
				return false;
			}

			if (!Check_Tracks(s, take, duration, reason))
			{
				return false;
			}
		}
	}
	catch (const exception& error)
	{
		reason = error.what();
		return false;
	}

	return true;
}

NS_END
