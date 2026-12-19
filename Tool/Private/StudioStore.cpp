#include "Cook.h"
#include <chrono>
#include <memory>
#include <regex>
#include <winsqlite/winsqlite3.h>

namespace Cook
{
static constexpr auto Game = "Tool/Documents/game.json";
static constexpr auto Actions = "Tool/Documents/actionSequences.json";
static constexpr auto RaidDrafts = "Tool/Documents/raidActions.json";
static constexpr auto RuntimeGame = "Data/runtime.json";
static constexpr auto RuntimeActions = "Data/actionSequences.json";
static constexpr auto ServerCatalog = "Cooked/Server/Data/runtime.json";
static constexpr auto Receipt = "Cooked/receipt.json";
static constexpr auto Manifest = "Manifest.json";
static constexpr auto Journal = "Tool/.local/pending.json";

static Json Revisions()
{
    return {
        {"ok", true},
        {"game", Disk_Hash(Game)},
        {"actions", Disk_Hash(Actions)},
        {"raidDrafts", Disk_Hash(RaidDrafts)},
        {"runtimeGame", Disk_Hash(RuntimeGame)},
        {"runtimeActions", Disk_Hash(RuntimeActions)}
    };
}

static void Unchanged(const string& file, const string& expected)
{
    Require(expected == "missing" ||
        (expected.size() == 64 && expected.find_first_not_of("0123456789abcdef") == string::npos),
        file + " 기준 SHA-256 누락");
    Require(Disk_Hash(fs::u8path(file)) == expected, file + " 변경 감지. 최신 디스크 저장본을 다시 여세요.");
}

// 교체를 시작하기 전에 작성한 기록이다. 모든 백업과 현재 파일을 먼저 대조해야
// 복구 도중 다른 편집자의 변경을 덮어쓰거나 관계없는 파일을 지우지 않는다.
static void Recover()
{
    if (!fs::exists(Journal))
    {
        return;
    }

    set<string> targets{Game, Actions, RaidDrafts, RuntimeGame, RuntimeActions, Manifest, ServerCatalog, Receipt};
    for (const auto& file : ServerPatterns)
    {
        targets.insert("Cooked/Server/" + file);
    }
    for (const auto& file : ClientFiles)
    {
        targets.insert("Cooked/Client/Data/" + file);
    }

    const auto record = Read_Json(Journal);
    const auto& entries = record.at("entries");
    const string backup = record.at("backup");
    Require(entries.is_array() && regex_match(backup, regex(R"((Tool|Data)/Backups/[a-zA-Z0-9-]+)")),
        "복구 기록 경로 확인 필요");

    const regex nameRule(R"(\d+-[\w.-]+)");
    for (const auto& row : entries)
    {
        const string file = row.at("file");
        const string name = row.at("name");
        Require(targets.erase(file) == 1 && regex_match(name, nameRule), "복구 대상 경로 오류");
        const auto current = Disk_Hash(file);
        Require(row.at("before") == current || row.at("after") == current,
            "복구 충돌: " + file + "의 외부 변경과 백업 " + backup + "을 확인하세요.");

        if (row.at("before") != "missing")
        {
            Require(row.at("before") == Disk_Hash(backup + "/" + name), "복구 백업 오류: " + file);
        }
    }

    for (auto it = entries.rbegin(); it != entries.rend(); ++it)
    {
        const string file = it->at("file");
        const string before = it->at("before");
        const string after = it->at("after");
        if (Disk_Hash(file) == before)
        {
            continue;
        }

        if (before == "missing")
        {
            Unchanged(file, after);
            fs::remove(file);
        }
        else
        {
            const auto bytes = Read_Bytes(backup + "/" + it->at("name").get<string>());
            Require(Hash(bytes) == before, "복구 백업 오류: " + file);
            Atomic(file, bytes, after);
        }
    }
    fs::remove(Journal);
}

struct CHANGE
{
    string file;
    string bytes;
    string before;
};

static void Replace_Set(const vector<CHANGE>& changes, const string& root)
{
    const auto now = chrono::system_clock::now().time_since_epoch();
    const auto backup = root + "/Backups/" + to_string(chrono::duration_cast<chrono::milliseconds>(now).count())
        + "-" + Unique_Id();
    auto entries = Json::array();
    vector<const CHANGE*> pending;

    for (const auto& change : changes)
    {
        const auto& [file, bytes, before] = change;
        Unchanged(file, before);
        const auto after = Hash(bytes);
        if (before == after)
        {
            continue;
        }

        const string name = to_string(entries.size()) + "-" + fs::path(file).filename().string();
        fs::create_directories(backup);
        if (before != "missing")
        {
            const auto old = Read_Bytes(file);
            Require(Hash(old) == before, file + " 백업 도중 변경");
            Write_Bytes(backup + "/" + name, old);
        }
        entries.push_back({{"file", file}, {"before", before}, {"after", after}, {"name", name}});
        pending.push_back(&change);
    }

    if (pending.empty())
    {
        return;
    }

    const auto record = Encode({{"entries", entries}, {"backup", backup}});
    Write_Bytes(backup + "/changes.json", record);
    Atomic(Journal, record, "missing");
    try
    {
        for (const auto* change : pending)
        {
            Atomic(change->file, change->bytes, change->before);
        }
        fs::remove(Journal);
    }
    catch (...)
    {
        Recover();
        throw;
    }
}

struct DOCUMENTS
{
    Json catalog;
    Json sequences;
    Json playerHits;
};

static DOCUMENTS Read_Pair(const string& gameFile, const string& actionFile, bool strict = false)
{
    auto catalog = Validate(fs::u8path(gameFile));
    Require(!catalog.contains("actionSequences"), "게임 문서에 중복된 액션 문서가 있습니다.");
    auto sequences = Read_Json(fs::u8path(actionFile));
    auto hits = Validate_AndBakeActions(sequences, catalog, strict);

    if (gameFile == RuntimeGame)
    {
        // 각 타격의 필드 순서는 무관하지만 배열의 순서와 값은 같아야 한다.
        const nlohmann::json saved = catalog.contains("playerHits") ? catalog.at("playerHits") : Json::array();
        Require(saved == nlohmann::json(hits), "playerHits와 실행 액션이 다릅니다. 저장본으로 다시 Cook하세요.");
    }
    else
    {
        catalog.erase("playerHits");
    }
    return {move(catalog), move(sequences), move(hits)};
}

static void Save(const vector<string>& args)
{
    Require(args.size() == 4 || args.size() == 6, "save <game 후보> <액션 후보> <game SHA> <액션 SHA> [관문 후보 SHA]");
    Unchanged(Game, args[2]);
    Unchanged(Actions, args[3]);

    const auto gameRevision = Disk_Hash(fs::u8path(args[0]));
    const auto actionRevision = Disk_Hash(fs::u8path(args[1]));
    const auto documents = Read_Pair(args[0], args[1]);
    Unchanged(args[0], gameRevision);
    Unchanged(args[1], actionRevision);

    vector<CHANGE> next{
        {Game, Encode(documents.catalog), args[2]},
        {Actions, Encode(documents.sequences), args[3]}
    };

    // 관문 초안이 공용 Logic을 참조하면 액션 문서와 함께 확인하고 같은 기록으로 복구한다.
    if (args.size() == 6)
    {
        Unchanged(RaidDrafts, args[5]);
        const auto draftRevision = Disk_Hash(fs::u8path(args[4]));
        const auto draft = Read_Json(fs::u8path(args[4]));
        Validate_Logic(documents.sequences, documents.catalog, &draft);
        Unchanged(args[4], draftRevision);

        auto bytes = Encode(draft);
        Require(bytes.size() <= 8 * 1024 * 1024, "raidActions.json 크기 초과");
        next.push_back({RaidDrafts, move(bytes), args[5]});
    }
    else if (fs::exists(RaidDrafts))
    {
        const auto draft = Read_Json(RaidDrafts);
        Validate_Logic(documents.sequences, documents.catalog, &draft);
    }
    Replace_Set(next, "Tool");
}

struct PATTERN_TIME
{
    int period;
    int start;
    int end;
};

static PATTERN_TIME Validate_Vanitas(const string& source, const Json& pattern)
{
    const auto integer = [](const Json& row, const string& key, int low, int high)
    {
        if (!row.contains(key) || !row.at(key).is_number())
        {
            return false;
        }
        const auto value = row.at(key).get<double>();
        return value >= low && value <= high && trunc(value) == value;
    };
    Require(pattern.contains("id") && pattern.at("id") == "vanitas." + fs::path(source).stem().string() &&
        pattern.contains("name") && pattern.at("name").is_string() &&
        pattern.at("name").get_ref<const string&>().find_first_not_of(" \t\n\r\v\f") != string::npos,
        source + " 이름 확인");

    const auto error = source + " 주기, 발생 시간, 피해 확인";
    Require(integer(pattern, "periodTicks", 1, 1200), error);
    const int period = pattern.at("periodTicks");
    Require(integer(pattern, "startTick", 0, period - 1) && integer(pattern, "windupTicks", 1, period) &&
        integer(pattern, "afterglowTicks", 1, 80) && integer(pattern, "damage", 1, 10000), error);

    const bool scatter = pattern.at("id") == "vanitas.scatter";
    const auto radius = scatter ? "radiusCells" : "halfWidthCells";
    Require(pattern.contains(radius) && pattern.at(radius).is_number() &&
        pattern.at(radius) > 0 && pattern.at(radius) <= 32, source + " 판정 폭 확인");

    int delay = 0;
    if (scatter)
    {
        Require(pattern.contains("landings") && pattern.at("landings").is_array() &&
            !pattern.at("landings").empty() && pattern.at("landings").size() <= 16, source + " 착탄 수 확인");
        set<pair<int, int>> centers;
        for (const auto& point : pattern.at("landings"))
        {
            Require(integer(point, "dx", -11, 11) && integer(point, "dy", -5, 5) &&
                integer(point, "delayTicks", 0, 40), source + " 착탄 위치와 지연 확인");
            Require(centers.emplace(point.at("dx").get<int>(), point.at("dy").get<int>()).second,
                source + " 중복 착탄 위치");
            delay = max(delay, point.at("delayTicks").get<int>());
        }
    }

    const int start = pattern.at("startTick");
    return {period, start, start + pattern.at("windupTicks").get<int>() + delay + pattern.at("afterglowTicks").get<int>()};
}

// 서버가 읽는 게임 규칙과 네트워크로 전달할 이펙트 ID를 남긴다.
// 스프라이트 시트의 배치와 채팅 창의 모양은 클라이언트 문서에만 둔다.
static Json Server_Data(const Json& game)
{
    auto server = Json::object();
    for (const auto* key : {"version", "classes", "items", "enhancement", "bossRewards", "market", "maps",
        "monsters", "patterns", "period", "skillEffects", "tree", "extraSkills", "neoAwakening"})
    {
        if (game.contains(key))
        {
            server[key] = game.at(key);
        }
    }

    if (game.contains("playerHits") && !game.at("playerHits").empty())
    {
        server["playerHits"] = game.at("playerHits");
    }
    if (game.contains("harborPatterns") && !game.at("harborPatterns").is_null())
    {
        server["harborPatterns"] = game.at("harborPatterns");
    }
    if (game.contains("venusPatterns") && !game.at("venusPatterns").is_null())
    {
        auto& rules = server["venusPatterns"] = game.at("venusPatterns");
        for (auto& rule : rules)
        {
            for (const auto* key : {"ready", "impact", "source", "boss", "targetName"})
            {
                rule.erase(key);
            }
        }
    }

    const auto& chat = game.at("chat");
    server["chat"] = {{"maxCharacters", chat.at("maxCharacters")}, {"cooldownTicks", chat.at("cooldownTicks")}};
    return server;
}

static void Stage_Cooked(const Json& game, const map<string, string>& published, vector<CHANGE>& changes)
{
    // 영수증은 서버와 클라이언트 양쪽 파일을 이 순서로 해시한다.
    auto files = Json::object();
    const auto add = [&](const string& file, string bytes)
    {
        fs::create_directories(fs::path(file).parent_path());
        files[file] = Hash(bytes);
        changes.push_back({file, move(bytes), Disk_Hash(file)});
    };

    add(ServerCatalog, Encode(Server_Data(game)));
    map<string, string> inputs;
    map<string, PATTERN_TIME> timeline;
    for (const auto& source : ServerPatterns)
    {
        auto bytes = Read_Bytes(source);
        const auto pattern = Json::parse(bytes);
        const auto time = Validate_Vanitas(source, pattern);
        timeline.emplace(pattern.at("id").get<string>(), time);
        inputs.emplace(source, Hash(bytes));
        add("Cooked/Server/" + source, move(bytes));
    }

    const auto& front = timeline.at("vanitas.front");
    const auto& scatter = timeline.at("vanitas.scatter");
    Require(scatter.period == front.period && scatter.end <= front.start && front.end <= front.period,
        "바니타스 전조·착탄·잔상이 겹치거나 주기를 벗어납니다.");

    for (const auto& name : ClientFiles)
    {
        const auto source = "Data/" + name;
        const auto candidate = published.find(source);
        if (candidate != published.end())
        {
            add("Cooked/Client/" + source, candidate->second);
        }
        else
        {
            auto bytes = Read_Bytes(source);
            inputs.emplace(source, Hash(bytes));
            add("Cooked/Client/" + source, move(bytes));
        }
    }

    const auto revision = Hash(Encode(files));
    const auto receipt = Encode({{"version", 1}, {"revision", revision}, {"files", files}});
    changes.push_back({Receipt, receipt, Disk_Hash(Receipt)});
    for (const auto& [file, digest] : inputs)
    {
        Unchanged(file, digest);
    }
}

// 배포 시점에는 편집자가 저장만 해 둔 문서를 섞지 않고 마지막 실행본에서 사본을 만든다.
static void Stage_Release()
{
    const auto runtime = Disk_Hash(RuntimeGame);
    const auto timeline = Disk_Hash(RuntimeActions);
    const auto documents = Read_Pair(RuntimeGame, RuntimeActions, true);
    vector<CHANGE> staged;
    Stage_Cooked(documents.catalog, {}, staged);
    Unchanged(RuntimeGame, runtime);
    Unchanged(RuntimeActions, timeline);
    Replace_Set(staged, "Data");
}

static void Publish(const vector<string>& args)
{
    Require(args.size() == 4, "cook <game SHA> <액션 SHA> <runtime SHA> <runtime 액션 SHA>");
    const auto checkInputs = [&]
    {
        Unchanged(Game, args[0]);
        Unchanged(Actions, args[1]);
        Unchanged(RuntimeGame, args[2]);
        Unchanged(RuntimeActions, args[3]);
    };

    checkInputs();
    auto documents = Read_Pair(Game, Actions, true);
    if (!documents.playerHits.empty())
    {
        documents.catalog["playerHits"] = move(documents.playerHits);
    }

    // 디스크에는 이전 실행본이 남아 있다. 목록과 역할별 사본에는 같은 후보 바이트를 사용한다.
    const auto manifestRevision = Disk_Hash(Manifest);
    map<string, string> published{
        {RuntimeGame, Encode(documents.catalog)},
        {RuntimeActions, Encode(documents.sequences)}
    };
    const auto manifest = Build_Manifest(published);
    checkInputs();

    vector<CHANGE> changes{
        {RuntimeGame, published.at(RuntimeGame), args[2]},
        {RuntimeActions, published.at(RuntimeActions), args[3]},
        {Manifest, manifest, manifestRevision}
    };
    Stage_Cooked(documents.catalog, published, changes);
    Unchanged(Game, args[0]);
    Unchanged(Actions, args[1]);
    Replace_Set(changes, "Data");
}

static void Apply_Command(const string& mode, const vector<string>& args)
{
    if (mode == "save")
    {
        Save(args);
    }
    else if (mode == "cook")
    {
        Publish(args);
    }
    else if (mode == "legacy-save")
    {
        Require(args.size() == 2, "기존 저장 인수 확인");
        Save({args[0], Actions, args[1], Disk_Hash(Actions)});
    }
    else if (mode == "legacy-cook")
    {
        Require(args.size() == 2, "기존 게시 인수 확인");
        Publish({args[0], Disk_Hash(Actions), args[1], Disk_Hash(RuntimeActions)});
    }
    else if (mode == "check")
    {
        Read_Pair(Game, Actions);
        Read_Pair(RuntimeGame, RuntimeActions, true);
    }
    else if (mode == "manifest")
    {
        Read_Pair(RuntimeGame, RuntimeActions, true);
        const auto before = Disk_Hash(Manifest);
        Atomic(Manifest, Build_Manifest(), before);
    }
    else if (mode == "stage-release")
    {
        Stage_Release();
    }
    else if (mode != "recover")
    {
        throw runtime_error("save | cook | check | recover | manifest | stage-release");
    }
}

// 쓰기 잠금은 기존 저장기와 같은 파일을 사용한다. 예외로 접속을 닫으면
// SQLite가 잠금을 해제하고, 미완료된 파일 교체는 다음 실행에서 복구한다.
Json Studio_Store(const string& mode, const vector<string>& args)
{
    fs::create_directories("Tool/.local");
    sqlite3* raw = nullptr;
    const auto result = sqlite3_open("Tool/.local/writer.sqlite", &raw);
    const unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    Require(result == SQLITE_OK && db, "저장 잠금 데이터베이스 열기 실패");

    const auto execute = [&](const char* sql)
    {
        if (sqlite3_exec(db.get(), sql, nullptr, nullptr, nullptr) != SQLITE_OK)
        {
            throw runtime_error(string("저장 잠금 오류 · ") + sqlite3_errmsg(db.get()));
        }
    };

    execute("PRAGMA busy_timeout=8000; BEGIN IMMEDIATE");
    Recover();
    Apply_Command(mode, args);
    auto revisions = Revisions();
    execute("COMMIT");
    return revisions;
}
}
