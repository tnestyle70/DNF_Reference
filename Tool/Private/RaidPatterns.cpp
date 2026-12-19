#include "Cook.h"
#include <regex>
#include <iostream>

namespace Cook
{
    namespace
    {
        struct RaidCatalog
        {
            set<string> published;
            set<string> effects;
            int period{};
        };

        static int Tick(const Json& ms)
        {
            Require(ms.is_number_integer() && ms >= 0 && ms <= 600000 && ms.get<int>() % 50 == 0, "50ms 단위가 필요합니다.");
            return ms.get<int>() / 50;
        }

        static bool In_Range(const Json& value, int low, int high)
        {
            return value.is_number_integer() && value >= low && value <= high;
        }

        // 초안의 일곱 박스만 변환한다. 이름과 연결이 다른 편집 문서는 손실 없이 원본에 남긴다.
        static map<string, size_t> Boxes(const Json& action)
        {
            static const map<string, pair<string, string>> layout{
                {"scene",{"scene",""}}, {"actor",{"actor",""}}, {"warning",{"effect","warning"}},
                {"signature",{"effect",""}}, {"impact",{"effect","impact"}}, {"hit",{"stage","hit"}},
                {"hitbox",{"collider","hitbox"}}};
            const auto& tracks = action.at("tracks");
            const int duration = action.at("duration");
            Require(tracks.is_array() && tracks.size() == layout.size(), "지원하지 않는 트랙 수");
            map<string, size_t> index;
            for (size_t i = 0; i < tracks.size(); ++i)
            {
                const auto& row = tracks[i];
                string id = row.at("id");
                Require(layout.contains(id) && index.emplace(id, i).second, "박스 ID · " + id);
                const auto& [kind, role] = layout.at(id);
                Require(row.at("kind") == kind && row.at("role") == role, "박스 종류 또는 역할 · " + id);
                Require(In_Range(row.at("start"), 0, duration - 1) &&
                    In_Range(row.at("end"), row.at("start").get<int>() + 1, duration), "판정 시간 · " + id);
                Require(In_Range(row.at("x"), -4096, 4096) && In_Range(row.at("y"), -4096, 4096) &&
                    In_Range(row.at("size"), 1, 2048), "미리보기 좌표와 크기 · " + id);
            }
            return index;
        }

        static Json Placement(const Json& row, int origin, bool effect)
        {
            const int start = row.at("start");
            Json out = Json::object();
            if (effect)
            {
                out["id"] = row.at("id");
            }
            out["resource"] = row.at("asset");
            out["startMs"] = (start - origin) * 50;
            out["durationMs"] = (row.at("end").get<int>() - start) * 50;
            if (effect)
            {
                out["repeat"] = "once";
                out["anchor"] = "previewCanvas";
                out["follow"] = false;
            }
            out["positionPx"] = Json::array({row.at("x"), row.at("y")});
            if (effect)
            {
                out["rotationDeg"] = 0;
                out["scale"] = Json::array({1, 1});
            }
            out["sizePx"] = row.at("size");
            if (effect)
            {
                out["stop"] = "duration";
            }
            return out;
        }

        static Json Split(const Json& action, const RaidCatalog& catalog)
        {
            const string id = action.at("patternId"), owner = action.at("owner");
            static const regex PatternID("[a-z0-9_-]{1,32}");
            Require((owner == "boss/venus" || owner == "boss/ludis" || owner == "boss/sereina")
                && regex_match(id, PatternID) && action.at("id") == "raid." + id
                && !catalog.published.contains(id), "실험용 패턴 ID · " + id);
            Require(In_Range(action.at("duration"), 1, 12000), "전체 길이");
            const auto rows = Boxes(action);
            auto box = [&](const string& key) -> const Json& { return action.at("tracks").at(rows.at(key)); };
            const auto& scene = box("scene");
            const auto& actor = box("actor");
            const auto& hitbox = box("hitbox");
            const auto& hit = box("hit");
            const int start = hit.at("start"), end = hit.at("end"), duration = action.at("duration");
            Require(scene.at("start") == 0 && scene.at("end") == duration && scene.at("asset") == "Map/vault.png"
                && actor.at("asset") == "motion/warden" && box("signature").at("asset") == "Raid/" + owner.substr(5) + "/effect.png"
                && catalog.effects.contains(box("warning").at("asset").get<string>()) &&
                catalog.effects.contains(box("impact").at("asset").get<string>()), "원본 리소스");
            Require(box("warning").at("end") == start && box("impact").at("start") == start &&
                hitbox.at("start") == start && hitbox.at("end") == end && end <= catalog.period && end < duration,
                "전조와 판정 경계");
            const auto& radius = hitbox.at("radius");
            Require(radius.is_number() && radius > 0 && radius <= 32 && In_Range(hitbox.at("damage"), 1, 1000000)
                && (hitbox.at("target") == "all" || hitbox.at("target") == "first"), "판정값");
            Require(actor.at("label").get<string>().find_first_not_of(" \n\t\r") != string::npos, "표시 이름");
            const int span = (end - start) * 50;
            Json prepare{{"id","prepare"}, {"motion",Placement(actor,0,false)}, {"durationMs",start * 50},
                {"effects",Json::array({Placement(box("warning"),0,true),Placement(box("signature"),0,true)})}, {"next","attack"}};
            Json collider{{"id","hitbox"}, {"shape","circle"}, {"radiusCells",radius}, {"target",hitbox.at("target")},
                {"previewPx",Json::array({hitbox.at("x"),hitbox.at("y")})}};
            Json logic{{"id","hit"}, {"kind","damage"}, {"colliderId","hitbox"}, {"damage",hitbox.at("damage")},
                {"startMs",0}, {"endMs",span}};
            Json attack{{"id","attack"}, {"durationMs",span}, {"effects",Json::array({Placement(box("impact"),start,true)})},
                {"colliders",Json::array({collider})}, {"logic",Json::array({logic})},
                {"branches",Json::array({Json{{"outcome","timeout"},{"next","recover"}}})}};
            Json recover{{"id","recover"}, {"durationMs",(duration - end) * 50}, {"next","end"}};
            return {{"schemaVersion",1}, {"patternId",id}, {"owner",owner}, {"displayName",actor.at("label")},
                {"sourceActionId",action.at("id")}, {"preview",{{"scene",scene.at("asset")},{"canvasPx",Json::array({640,360})}}},
                {"stages",Json::array({prepare,attack,recover})}};
        }

        static void Apply(Json& action, const Json& doc, const RaidCatalog& catalog)
        {
            const Json previous = Split(action, catalog);
            const auto rows = Boxes(action);
            auto box = [&](const string& key) -> Json& { return action.at("tracks").at(rows.at(key)); };
            const Json& stages = doc.at("stages");
            const auto& prepare = stages.at(0);
            const auto& attack = stages.at(1);
            const int start = Tick(prepare.at("durationMs"));
            const int end = start + Tick(attack.at("durationMs"));
            action["duration"] = end + Tick(stages.at(2).at("durationMs"));
            box("scene")["end"] = action["duration"];
            if (doc.at("displayName") != previous.at("displayName"))
            {
                const string name = action.at("name"), suffix = previous.at("displayName");
                Require(name.ends_with(suffix), "사용자 지정 액션 이름은 편집기에서 변경하세요.");
                action["name"] = name.substr(0, name.size() - suffix.size()) + doc.at("displayName").get<string>();
                box("actor")["label"] = doc.at("displayName");
            }

            auto place = [&](Json& row, const Json& value, int origin)
            {
                const int first = origin + Tick(value.at("startMs"));
                row["start"] = first;
                row["end"] = first + Tick(value.at("durationMs"));
                row["x"] = value.at("positionPx").at(0);
                row["y"] = value.at("positionPx").at(1);
                row["size"] = value.at("sizePx");
                row["asset"] = value.at("resource");
            };
            place(box("actor"), prepare.at("motion"), 0);
            place(box("warning"), prepare.at("effects").at(0), 0);
            place(box("signature"), prepare.at("effects").at(1), 0);
            place(box("impact"), attack.at("effects").at(0), start);
            const auto& collider = attack.at("colliders").at(0);
            auto& area = box("hitbox");
            box("hit")["start"] = area["start"] = start;
            box("hit")["end"] = area["end"] = end;
            area["radius"] = collider.at("radiusCells");
            area["target"] = collider.at("target");
            area["x"] = collider.at("previewPx").at(0);
            area["y"] = collider.at("previewPx").at(1);
            area["damage"] = attack.at("logic").at(0).at("damage");
            Require(nlohmann::json(Split(action, catalog)) == nlohmann::json(doc),
                "단계, 배치, Logic 또는 참조를 기존 형식으로 보존할 수 없습니다.");
        }
    }

    void Raid_Patterns(const vector<string>& args)
    {
        Require(args == vector<string>{"check"} || (args.size() == 2 && args[0] == "split") ||
            (args.size() == 3 && args[0] == "stage"), "raid check | split <폴더> | stage <폴더> <새 파일>");
        const fs::path original = "Tool/Documents/raidActions.json";
        const auto bytes = Read_Bytes(original);
        const string revision = Hash(bytes);
        Json source = Json::parse(bytes);
        const auto game = Read_Json("Data/runtime.json"), effects = Read_Json("Data/effectCatalog.json");
        RaidCatalog catalog;
        Require(In_Range(game.at("period"), 1, 1200), "보스 패턴 주기");
        catalog.period = game.at("period").get<int>();
        for (const auto& row : game.at("patterns")) catalog.published.insert(row.at("id").get<string>());
        for (const auto& row : effects.at("effects")) catalog.effects.insert(row.at("id").get<string>());
        Require(source.at("version") == 1 && source.at("actions").is_array(), "raidActions 버전과 목록");
        map<string, Json> patterns;
        for (auto& action : source.at("actions"))
        {
            const Json doc = Split(action, catalog);
            Json copy = action;
            Apply(copy, doc, catalog);
            Require(copy == action && patterns.emplace(doc.at("patternId").get<string>(), doc).second, "패턴 중복 또는 왕복 불일치");
        }
        if (args[0] == "check")
        {
            return;
        }
        const fs::path folder = fs::u8path(args[1]);
        if (args[0] == "split")
        {
            Require(fs::create_directory(folder), "새 폴더가 필요합니다.");
            for (auto& [key, doc] : patterns)
            {
                Write_Bytes(folder / (key + ".json"), Encode(doc));
            }
            Write_Bytes(folder / "source.sha256", revision);
            return;
        }

        Require(Read_Bytes(folder / "source.sha256") == revision, "기존 raidActions.json이 변경되었습니다.");
        size_t count = 0;
        for (const auto& entry : fs::directory_iterator(folder))
        {
            if (entry.path().extension() != ".json") continue;
            const string key = Utf8(entry.path().stem());
            auto doc = Read_Json(entry.path());
            Require(patterns.contains(key) && doc.at("patternId") == key, "파일명과 패턴 ID 불일치 · " + key);
            patterns.at(key) = move(doc);
            ++count;
        }
        Require(count == patterns.size(), "패턴 누락 또는 중복");
        for (auto& action : source.at("actions"))
        {
            Apply(action, patterns.at(action.at("patternId").get<string>()), catalog);
        }
        const string candidate = Encode(source);
        Require(candidate.size() <= 8 * 1024 * 1024 && Disk_Hash(original) == revision, "문서 크기 초과 또는 검사 중 원본 변경");
        Write_Bytes(fs::u8path(args[2]), candidate);
    }
}
