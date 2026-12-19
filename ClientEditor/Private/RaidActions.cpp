#include "RaidActions.h"
#include "Sequence.h"

NS_BEGIN(DnfStudio)

static const fs::path RaidFile = L"Tool/Documents/raidActions.json";
static constexpr size_t MaxPatternsPerBoss = 12;

bool IsRaidDraft(const Json& action)
{
	return action.at("id").get_ref<const string&>().starts_with("raid.");
}

Json* VenusPattern(Json& game, const Json& action)
{
	const auto& source = action.at("venus");
	for (auto& row : game.at("venusPatterns"))
	{
		if (row.at("gate") == source.at("gate") && row.at("phase") == source.at("phase") &&
			row.at("id") == source.at("id"))
		{
			return &row;
		}
	}

	return nullptr;
}

static Json Make_VenusAction(const Json& row, const string& key)
{
	const int gate = row.at("gate"), phase = row.at("phase");
	const int start = row.at("at"), hit = start + row.at("windup").get<int>();
	const int end = hit + row.value("logicDuration", 1), period = row.at("period");
	const int visualEnd = min(period, max(hit + 8, end));
	const string owner = raidBosses.at(gate).owner;
	const string folder = "Raid/" + owner.substr(5) + (phase > 1 ? to_string(phase) : "") + "/";
	const string sheet = folder + "fx-" + row.at("id").get<string>();
	Json tracks = Json::array();
	const auto box = [&](const string& id, const string& kind, const char* label, const string& asset,
						 int first, int last, int x, int y, int size)
	{
		tracks.push_back({{"id", id}, {"kind", kind}, {"role", kind == "actor" ? "" : id}, {"label", label},
			{"asset", asset}, {"start", first}, {"end", last}, {"x", x}, {"y", y}, {"size", size},
			{"radius", row.at("radius")}, {"damage", row.at("damage")}, {"target", row.at("target")}});
	};

	// 게임 문서는 전조 시작, 길이와 판정 길이를 보관한다. 시퀀서는 모든 행을 [시작, 종료)로 읽는다.
	box("actor", "actor", "공격 자세", folder + "attack.png", start, visualEnd, 220, 200, 170);
	box("warning", "effect", "고유 전조", sheet + "-ready.png", start, hit, 390, 220, 110);
	tracks.back()["options"] = row.at("ready");
	box("impact", "effect", "타격 연출", sheet + ".png", hit, visualEnd, 390, 220, 110);
	tracks.back()["options"] = row.at("impact");
	box("hit", "stage", "피해 판정 구간", "", hit, end, 390, 220, 64);
	box("hitbox", "collider", "피격 범위", "", hit, end, 390, 220, 64);

	return Json{{"id", key}, {"patternId", key}, {"owner", owner}, {"name", row.at("name")},
		{"duration", period}, {"tracks", move(tracks)}, {"venus", row}};
}

// 패턴 목록을 펼치기만 해도 기본 시간표가 만들어진다. 사용자가 바꾼 배치만 저장한다.
Json Edited_VenusActions(const Studio& s)
{
	Json Edited = Json::object();
	for (const auto& Row : s.game.at("venusPatterns"))
	{
		const auto Key = format("venus.{}.{}.{}", Row.at("gate").get<int>(),
			Row.at("phase").get<int>(), Row.at("id").get<string>());
		const auto It = s.venusActions.find(Key);
		if (It != s.venusActions.end() && !It->is_null() && It->at("venus") == Row &&
			*It != Make_VenusAction(Row, Key))
		{
			Edited[Key] = *It;
		}
	}
	return Edited;
}

vector<Json*> RaidPatterns(Studio& s, int boss)
{
	vector<Json*> actions;
	const auto& target = raidBosses.at(boss);

	if (boss && s.game.contains("venusPatterns"))
	{
		for (const auto& row : s.game.at("venusPatterns"))
		{
			if (row.at("gate") != boss)
			{
				continue;
			}

			const string key = format("venus.{}.{}.{}", boss, row.at("phase").get<int>(), row.at("id").get<string>());
			auto& action = s.venusActions[key];
			if (action.is_null() || action.at("venus") != row)
			{
				action = Make_VenusAction(row, key);
			}

			actions.push_back(&action);
		}
	}

	// 미카엘라와 별도의 연습용 초안은 기존 파일에 둔다.
	for (auto* document : {&s.actions, &s.raidActions})
	{
		if (!document->contains("actions"))
		{
			continue;
		}

		for (auto& action : document->at("actions"))
		{
			if (action.at("owner") == target.owner && action.at("patternId") != "")
			{
				actions.push_back(&action);
			}
		}
	}

	return actions;
}

static bool HasPattern(const Json& document, const string& id)
{
	if (document.is_null())
	{
		// 최초 로딩 중에는 아직 커밋한 실험용 문서가 없다.
		return false;
	}

	for (const auto& action : document.at("actions"))
	{
		if (action.at("patternId") == id)
		{
			return true;
		}
	}

	return false;
}

static Json Make_Pattern(Studio& s, int boss, const string& name)
{
	// 전조, 타격, Logic, Collider의 연결을 갖춘 템플릿에서 시작한다. 효과는 교체 가능한 예제다.
	// 베누스 게이트에 미카엘라의 대사가 재생되지 않게 기존 음성 트랙은 가져오지 않는다.
	const auto templates = RaidPatterns(s, 0);

	if (templates.empty())
	{
		throw runtime_error("기준이 될 미카엘라 패턴이 없습니다.");
	}

	Json action = *templates.front();
	auto& tracks = action.at("tracks");

	for (auto it = tracks.begin(); it != tracks.end();)
	{
		if (it->at("kind") == "sound")
		{
			it = tracks.erase(it);
			continue;
		}

		++it;
	}

	// 음성을 제외한 뒤 한 박스만 남은 그룹에서는 편집 묶음을 해제한다.
	map<string, size_t> groups;

	for (const auto& box : tracks)
	{
		if (box.contains("group"))
		{
			++groups[box.at("group").get_ref<const string&>()];
		}
	}

	for (auto& box : tracks)
	{
		if (box.contains("group") && groups.at(box.at("group").get_ref<const string&>()) < 2)
		{
			box.erase("group");
		}
	}

	// 삭제로 빈 번호가 생겨도 남아 있는 패턴의 ID는 절대로 다시 매기지 않는다.
	const string owner = raidBosses.at(boss).owner;
	const string prefix = owner.substr(owner.find('/') + 1) + "_";
	string id;
	unsigned number = 1;

	do
	{
		id = prefix + to_string(number++);
	} while (HasPattern(s.actions, id) || HasPattern(s.raidActions, id));

	action["owner"] = owner;
	action["id"] = "raid." + id;
	action["patternId"] = id;
	action["name"] = name;

	return action;
}

bool AddRaidPattern(Studio& s, int boss, const string& name)
{
	const auto list = RaidPatterns(s, boss);
	if (size_t(ranges::count_if(list, [](const Json* take) { return !take->contains("venus"); })) >= MaxPatternsPerBoss)
	{
		s.status = "한 보스의 실행 주기에는 최대 12개 패턴을 등록할 수 있습니다.";
		return false;
	}

	Json next = Make_Pattern(s, boss, name);
	const string id = next.at("id");
	s.raidActions.at("actions").push_back(move(next));
	s.selectedAction = id;
	s.dirtyRaids = true;

	return true;
}

bool DeleteRaidPattern(Studio& s, const string& actionId)
{
	// 제품 패턴은 기존 배포 문서와 연결되어 있다. 이 버튼은 실험용 문서 안의 패턴만 제거한다.
	auto& actions = s.raidActions.at("actions");

	for (auto it = actions.begin(); it != actions.end(); ++it)
	{
		if (it->at("id") == actionId)
		{
			actions.erase(it);
			s.selectedAction.clear();
			s.dirtyRaids = true;
			return true;
		}
	}

	return false;
}

static string Read_RaidBytes()
{
	if (!fs::exists(RaidFile))
	{
		return {};
	}

	const auto length = fs::file_size(RaidFile);

	if (!length || length > 8 * 1024 * 1024)
	{
		throw runtime_error("raidActions.json의 크기를 확인하세요.");
	}

	string bytes(static_cast<size_t>(length), '\0');
	ifstream file(RaidFile, ios::binary);

	if (!file.read(bytes.data(), static_cast<streamsize>(bytes.size())))
	{
		throw runtime_error("raidActions.json 읽기에 실패했습니다.");
	}

	return bytes;
}

void Validate_RaidDocument(const Studio& s, const Json& document)
{
	const auto& actions = document.at("actions");

	if (document.at("version") != 1 || !actions.is_array() ||
		actions.size() > MaxPatternsPerBoss * raidBosses.size())
	{
		throw runtime_error("raidActions.json 버전 또는 패턴 개수가 잘못되었습니다.");
	}

	set<string> ids;
	array<size_t, raidBosses.size()> counts{};

	for (const auto& action : s.actions.at("actions"))
	{
		if (action.at("owner") == raidBosses.front().owner && action.at("patternId") != "")
		{
			++counts.front();
		}
	}

	for (const auto& action : actions)
	{
		size_t boss = 0;

		while (boss < raidBosses.size() && action.at("owner") != raidBosses[boss].owner)
		{
			++boss;
		}

		const auto& id = action.at("patternId").get_ref<const string&>();
		const bool valid = !id.empty() && id.size() <= 32 &&
			id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == string::npos;

		if (boss == raidBosses.size() || ++counts[boss] > MaxPatternsPerBoss || !valid ||
			action.at("id") != "raid." + id || HasPattern(s.actions, id) || !ids.insert(id).second)
		{
			throw runtime_error("게이트, 패턴 수 또는 패턴 ID 오류 · " + id);
		}

		// 타격 시점 조정 중에도 초안을 보관할 수 있다. 저장 시에는 화면에서 읽을 구조를 확인하고
		// 전조와 Logic의 시작·끝 일치 여부는 Server Play와 Complete Play를 누를 때 검증한다.
		string reason;

		if (!CheckRaidTracks(s, action, reason))
		{
			throw runtime_error(reason);
		}
	}
}

void LoadRaidActions(Studio& s)
{
	string bytes = Read_RaidBytes();
	Json draft;

	if (bytes.empty())
	{
		// 판단 1. 첫 실행에만 게이트별 샘플을 한 개씩 제공한다. 사용자가 저장한 빈 목록을 다시 채우지 않는다.
		draft = {{"version", 1}, {"actions", Json::array()}};

		for (int boss = 1; boss < static_cast<int>(raidBosses.size()); ++boss)
		{
			const string name = string("[예제] ") + raidBosses[boss].shortcut + " · 범위 전조";
			draft.at("actions").push_back(Make_Pattern(s, boss, name));
		}
	}
	else
	{
		draft = Json::parse(bytes);
	}

	Validate_RaidDocument(s, draft);
	s.raidActions.swap(draft);
	s.raidRevision.swap(bytes);
	s.dirtyRaids = false;
}

NS_END
