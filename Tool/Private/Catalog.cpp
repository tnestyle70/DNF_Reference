#include "Cook.h"
#include <Windows.h>
#include <regex>

namespace Cook
{
namespace
{
    void Check(bool valid, const string& field)
    {
        if (!valid)
        {
            throw runtime_error("게시 데이터 오류 · " + field);
        }
    }

    // 누락된 필드를 읽을 때 빈 키를 삽입하면 저장본의 해시가 달라진다.
    const Json& Field(const Json& value, const string& key)
    {
        static const Json missing;
        auto pos = value.find(key);
        return pos == value.end() ? missing : *pos;
    }

    const string& Text(const Json& value)
    {
        static const string empty;
        return value.is_string() ? value.get_ref<const string&>() : empty;
    }

    bool Number(const Json& value, double low, double high)
    {
        if (!value.is_number())
        {
            return false;
        }

        const double n = value.get<double>();
        return isfinite(n) && n >= low && n <= high;
    }

    bool Integer(const Json& value, double low = 1, double high = 1000000)
    {
        return Number(value, low, high) && trunc(value.get<double>()) == value.get<double>();
    }

    bool Has_Name(const Json& value, size_t limit = 32)
    {
        // JS 문자열의 length는 UTF-16 단위다. 유니코드 공백만 있는 이름도 거절한다.
        const auto& name = Text(value);
        if (name.empty() || name.size() > INT_MAX)
        {
            return false;
        }

        wstring wide(name.size(), L'\0');
        int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name.data(),
            static_cast<int>(name.size()), wide.data(), static_cast<int>(wide.size()));
        wide.resize(length);
        constexpr auto spaces = L"\t\n\v\f\r \u00A0\u1680\u2000\u2001\u2002\u2003\u2004\u2005"
            L"\u2006\u2007\u2008\u2009\u200A\u2028\u2029\u202F\u205F\u3000\uFEFF";
        return wide.size() <= limit && wide.find_first_not_of(spaces) != wstring::npos;
    }

    bool Valid_ID(const Json& id)
    {
        static const regex rule("[a-z][a-z0-9_.-]{0,63}");
        return regex_match(Text(id), rule);
    }

    void Check_Skill(const Json& skill, const string& path, bool hasLoadouts)
    {
        const auto& range = Field(skill, "range");
        Check(Has_Name(Field(skill, "name")) && Integer(Field(skill, "cooldown")) &&
            Integer(Field(skill, "damage")) && Number(range, 0, 32) && range != 0, path);

        for (const char* key : {"iconId", "effectId"})
        {
            if (hasLoadouts || skill.contains(key))
            {
                Check(Valid_ID(Field(skill, key)), path + ".asset");
            }
        }
    }

    void Check_Classes(const Json& data)
    {
        const Json& jobs = Field(data, "classes");
        Check(Field(data, "version") == 1 && jobs.is_array() && jobs.size() == 3, "version/classes");
        const bool hasLoadouts = jobs[0].contains("additionalSkills") ||
            Field(jobs[1], "skills").size() == 15 || Field(jobs[2], "skills").size() == 15;
        constexpr const char* ids[] = {"pilot", "diver", "keeper"};

        for (size_t slot = 0; slot < jobs.size(); ++slot)
        {
            const auto& job = jobs[slot];
            const auto& skills = Field(job, "skills");
            const size_t count = slot == 0 || !hasLoadouts ? 3 : 15;
            Check(Field(job, "id") == ids[slot] && Integer(Field(job, "hp")) &&
                skills.is_array() && skills.size() == count && (!hasLoadouts || Field(job, "level") == 115), "class");
            for (const auto& skill : skills)
            {
                Check_Skill(skill, string("skills.") + ids[slot], hasLoadouts);
            }

            if (job.contains("additionalSkills") || (hasLoadouts && slot == 0))
            {
                const auto& extra = Field(job, "additionalSkills");
                Check(slot == 0 && extra.is_array() && extra.size() == 3, "additionalSkills");
                for (const auto& skill : extra)
                {
                    Check_Skill(skill, string("additionalSkills.") + ids[slot], hasLoadouts);
                }
            }
        }

        const auto& extra = Field(data, "extraSkills");
        constexpr const char* keys[] = {"w", "e", "r", "a", "s", "d", "f", "g"};
        Check(extra.is_array() && extra.size() == size(keys), "extraSkills");
        for (size_t i = 0; i < extra.size(); ++i)
        {
            const string path = string("extraSkills.") + keys[i];
            Check(Field(extra[i], "id") == keys[i], path);
            Check_Skill(extra[i], path, hasLoadouts);
        }
        for (const string node : {"base", "focus", "surge"})
        {
            Check_Skill(Field(Field(Field(data, "tree"), node), "skill"), "tree." + node, hasLoadouts);
        }
        Check_Skill(Field(data, "neoAwakening"), "neoAwakening", hasLoadouts);
    }

    void Check_PatternEffect(Json& pattern, const string& key, const string& fallback, const string& path)
    {
        if (!pattern.contains(key))
        {
            pattern[key] = fallback;
            return;
        }

        Check(Valid_ID(pattern.at(key)), path + "." + key + " 보스 효과 ID");
    }

    void Check_Pattern(Json& pattern, int period, const string& path, set<string>& ids)
    {
        static const regex idRule("[a-z0-9_-]{1,32}");
        const auto id = Text(Field(pattern, "id"));
        Check(regex_match(id, idRule), path + ".id 패턴 ID");
        Check(ids.insert(id).second, path + ".id 중복 패턴 " + id);
        Check_PatternEffect(pattern, "telegraphEffect", "boss.warning", path);
        Check_PatternEffect(pattern, "impactEffect", "boss.impact", path);

        Check(Integer(Field(pattern, "at"), 0, period - 1), path + ".at 전조가 주기를 벗어났습니다.");
        Check(Integer(Field(pattern, "windup"), 1, period), path + ".windup 전조 길이는 1틱 이상이어야 합니다.");
        const int hit = pattern.at("at").get<int>() + pattern.at("windup").get<int>();
        Check(hit < period, path + ".windup 타격 " + to_string(hit) + "틱이 주기 " +
            to_string(period) + "틱을 벗어났습니다.");
        Read_LogicDuration(pattern, period, path);

        Check(Integer(Field(pattern, "damage")), path + ".damage 피해량은 1~1000000 사이의 정수입니다.");
        const auto& radius = Field(pattern, "radius");
        Check(Number(radius, 0, 32) && radius != 0, path + ".radius 반경은 0 초과 32칸 이하입니다.");
        const auto& target = Field(pattern, "target");
        Check(target == "all" || target == "first", path + ".target 전조의 대상은 all 또는 first입니다.");
    }

    void Check_HarborPatterns(const Json& rows)
    {
        Check(rows.is_array() && rows.size() == 12, "항구 레이드 패턴 수");
        const auto checkActor = [&](const string& actor, initializer_list<string> actions)
        {
            int end = 0;
            for (const string& key : actions)
            {
                const string id = "harbor." + actor + "." + key;
                auto row = find_if(rows.begin(), rows.end(), [&](const auto& value) { return Field(value, "id") == id; });
                Check(row != rows.end() && Integer(Field(*row, "start"), end, 719) &&
                    Integer(Field(*row, "windup"), 12, 120) && Integer(Field(*row, "tail"), 4, 60) &&
                    Integer(Field(*row, "damage"), 1, 200) && Number(Field(*row, "radius"), .5, 8),
                    id + " 패턴 구간 또는 수치");

                // 다단 패턴은 마지막 착탄까지 예약한 뒤 다음 전조의 시작 시각을 검사한다.
                const int extra = key == "donut" || key == "abyss" ? 36 : key == "rain" ? 24 : 0;
                const Json& entry = *row;
                end = entry.at("start").get<int>() + entry.at("windup").get<int>() + entry.at("tail").get<int>() + extra;
                Check(end <= 720, id + " 주기 초과");
            }
        };
        checkActor("rubra", {"lanes", "cross", "donut", "tether", "rain", "dive"});
        checkActor("selgeiper", {"phantom", "whirlpool", "sweep", "abyss", "cage", "wall"});
    }

    void Check_VenusPatterns(Json& rows)
    {
        Check(rows.is_array() && rows.size() == 12, "venusPatterns 6개 외형 × 두 패턴");
        constexpr const char* layouts[][2] = {
            {"hearts", "prison"}, {"threads", "corridor"}, {"gemArc", "spotlight"},
            {"gemArc", "mirror"}, {"constellation", "gemini"}, {"vortex", "stomp"}
        };
        set<string> ids;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            auto& row = rows[i];
            const string path = "venusPatterns[" + to_string(i) + "]";
            Check(Integer(Field(row, "gate"), 1, 3) && Integer(Field(row, "phase"), 1,
                row.at("gate") == 3 ? 4 : 1), path + " 관문과 외형");
            const int gate = row.at("gate").get<int>();
            const int phase = row.at("phase").get<int>();
            const string name = Text(Field(row, "id"));
            const string id = to_string(gate) + "." + to_string(phase) + "." + name;
            Check((name == "tide" || name == "sink") && ids.insert(id).second,
                path + " 잘못되거나 중복된 분기 " + id);

            for (const string key : {"name", "boss"})
            {
                const auto& label = Field(row, key);
                Check(Has_Name(label, 128) && Text(label).size() <= 128, path + "." + key);
            }
            Check(Field(row, "source") == "recorded" || Field(row, "source") == "description", path + " 명칭 출처");
            const auto formation = Text(Field(row, "formation"));
            Check(formation == layouts[gate + phase - 2][name == "sink"], path + " 배치");
            const auto& target = Field(row, "targetName");
            Check(!row.contains("targetName") || (Has_Name(target, 128) && Text(target).size() <= 128), path + " 보조 표적");

            const int minimum = formation == "prison" ? 19 : formation == "spotlight" ? 15 : 1;
            const auto& period = Field(row, "period");
            Check(period.is_number() && Integer(Field(row, "logicDuration"), minimum, period.get<double>()),
                path + ".logicDuration 판정 길이");
            Check(Integer(period, 10, 1200) && Number(Field(row, "radius"), .1, DBL_MAX), path + " 주기와 반경");
            // 한 외형의 같은 ID라도 각 행은 자기 주기를 가진다. 일반 패턴 한 행과 같은 경계 검사를 쓴다.
            set<string> one;
            Check_Pattern(row, period.get<int>(), "patterns[0]", one);
            for (const string kind : {"ready", "impact"})
            {
                const auto& layer = Field(row, kind);
                const auto& anchor = Field(layer, "anchor");
                Check((anchor == "target" || anchor == "boss") && Field(layer, "once").is_boolean(),
                    path + "." + kind + " 기준점");
                Check(Number(Field(layer, "x"), -1280, 1280) && Number(Field(layer, "y"), -1280, 1280) &&
                    Number(Field(layer, "size"), 8, 1024) && Number(Field(layer, "alpha"), 0, 1),
                    path + "." + kind + " 좌표와 크기, 불투명도");
            }
        }
    }

    void Check_Chat(const Json& chat)
    {
        Check(Integer(Field(chat, "maxCharacters"), 1, 96), "chat.maxCharacters");
        Check(Integer(Field(chat, "cooldownTicks"), 0, 200), "chat.cooldownTicks");
        Check(Integer(Field(chat, "width"), 280, 500), "chat.width");
        Check(Integer(Field(chat, "fontSize"), 14, 22), "chat.fontSize");
        Check(Integer(Field(chat, "historyLimit"), 10, 200), "chat.historyLimit");
        Check(Field(chat, "showOnLogin").is_boolean(), "chat.showOnLogin");
        Check(Field(chat, "theme") == "temple" || Field(chat, "theme") == "forest", "chat.theme");
    }

    void Check_Market(const Json& market)
    {
        Check(Integer(Field(market, "maxPrice"), 1, 100000000), "market.maxPrice");
        Check(Integer(Field(market, "feePercent"), 0, 20), "market.feePercent");
        Check(Integer(Field(market, "listingLimit"), 1, 100), "market.listingLimit");
        Check(Integer(Field(market, "tradeTimeoutTicks"), 100, 12000), "market.tradeTimeoutTicks");
    }

    void Check_WeaponTables(const Json& data)
    {
        map<string, int> weapons;
        for (const auto& item : data.at("items"))
        {
            if (Field(item, "kind") != "weapon")
            {
                continue;
            }

            const auto& id = Text(item.at("id"));
            Check(Integer(Field(item, "job"), 0, 2), "items." + id + ".job");
            const bool purchasable = Field(item, "shop") == "arms" && item.at("price") > 0;
            const bool dropOnly = Field(item, "shop") == "loot" && item.at("price") == 0;
            Check(purchasable || dropOnly, "items." + id + ".shop");
            weapons.emplace(id, item.at("job").get<int>());
        }

        const auto& steps = Field(data, "enhancement");
        Check(steps.is_array() && !steps.empty() && steps.size() <= 255, "enhancement");
        int previousPower = 0;
        for (size_t index = 0; index < steps.size(); ++index)
        {
            const auto& step = steps[index];
            const string path = "enhancement[" + to_string(index) + "]";
            Check(Integer(Field(step, "cost")), path + ".cost");
            Check(Integer(Field(step, "chance"), 0, 10000), path + ".chance");
            Check(Integer(Field(step, "power"), previousPower), path + ".power");
            previousPower = step.at("power").get<int>();
        }

        // 직업별로 추첨하기 때문에 모든 직업에 적어도 하나의 유효한 후보가 있어야 한다.
        for (const string boss : {"michaela", "venus"})
        {
            const string path = "bossRewards." + boss;
            const auto& rows = Field(Field(data, "bossRewards"), boss);
            Check(rows.is_array(), path);
            set<string> seen;
            set<int> jobs;
            for (size_t index = 0; index < rows.size(); ++index)
            {
                const auto& row = rows[index];
                const string key = path + "[" + to_string(index) + "]";
                const auto& id = Text(Field(row, "item"));
                Check(weapons.contains(id) && seen.insert(id).second, key + ".item");
                Check(Integer(Field(row, "weight")), key + ".weight");
                jobs.insert(weapons.at(id));
            }
            Check(jobs.size() == data.at("classes").size(), path + " 직업별 무기");
        }
    }

    bool Valid_Currency(const Json& item)
    {
        const auto& currency = Field(item, "currency");
        return Field(item, "kind") == "hair" ? currency == "sera" : currency.is_null() || currency == "gold";
    }

    set<string> Check_Items(Json& data)
    {
        static const regex rule("[a-z][a-z0-9_]{0,31}");
        Check(Field(data, "items").is_array(), "items");
        set<string> ids;
        for (auto& item : data.at("items"))
        {
            if (Field(item, "kind") == "hair" && !item.contains("currency"))
            {
                item["currency"] = "sera";
                item["price"] = 6200;
            }

            const auto& id = Text(Field(item, "id"));
            Check(regex_match(id, rule) && ids.insert(id).second && Integer(Field(item, "price"), 0) &&
                Integer(Field(item, "power"), 0) && Field(item, "name").is_string() && Valid_Currency(item), "items");
        }
        return ids;
    }

    constexpr int width = 24;
    constexpr int height = 12;
    using Grid = array<bool, width * height>;

    // 한 맵에서 출발점부터 한 번만 탐색하고 모든 배치의 도달 가능 여부를 같은 배열에서 조회한다.
    Grid Reachable_Cells(const Json& rows)
    {
        Grid visited{};
        vector<pair<int, int>> queue;
        const auto visit = [&](int x, int y)
        {
            if (x < 0 || y < 0 || x >= width || y >= height ||
                Text(rows[y])[x] != '.' || visited[y * width + x])
            {
                return;
            }
            visited[y * width + x] = true;
            queue.emplace_back(x, y);
        };
        visit(3, 6);
        for (size_t next = 0; next < queue.size(); ++next)
        {
            const auto [x, y] = queue[next];
            visit(x - 1, y);
            visit(x + 1, y);
            visit(x, y - 1);
            visit(x, y + 1);
        }
        return visited;
    }

    void Check_Map(const string& key, const Json& mapData)
    {
        const auto& rows = Field(mapData, "rows");
        Check(rows.is_array() && rows.size() == height, key + ".rows");
        for (const auto& row : rows)
        {
            Check(Text(row).size() == width && Text(row).find_first_not_of(".#") == string::npos, key + ".rows");
        }

        const Grid reachable = Reachable_Cells(rows);
        Check(reachable[6 * width + 3], key + ".start");
        const auto& spawns = Field(mapData, "spawns");
        Check(spawns.is_array() && spawns.size() <= 64 && (spawns.empty() == (key == "dock")), key + ".spawns");
        Grid occupied{};
        int wardens = 0;
        for (const auto& spawn : spawns)
        {
            const auto& x = Field(spawn, "x");
            const auto& y = Field(spawn, "y");
            const auto& kind = Field(spawn, "kind");
            const string path = key + ".spawn " + x.dump() + "," + y.dump();
            Check((kind == "crab" || kind == "wisp" || kind == "warden") &&
                Integer(x, 0, width - 1) && Integer(y, 0, height - 1), path);
            const int pos = y.get<int>() * width + x.get<int>();
            Check(!occupied[pos] && reachable[pos], path);
            occupied[pos] = true;
            wardens += kind == "warden";
        }
        Check(key != "vault" || wardens == 1, "vault.warden");
    }

    void Publish_Check(bool valid, const string& label)
    {
        if (!valid)
        {
            throw runtime_error("검증 실패 · " + label);
        }
    }

    void Check_UI(Json& data)
    {
        const auto paths = Read_Json("Data/uiImages.json");
        static const regex oldImage("UI/([a-zA-Z0-9_-]+)\\.png");
        Publish_Check(Field(data, "ui").is_object(), "ui");
        for (auto& widget : data.at("ui"))
        {
            const auto& image = Text(Field(widget, "image"));
            smatch match;
            if (regex_match(image, match, oldImage) && paths.contains(match[1].str()))
            {
                widget["image"] = paths.at(match[1].str());
            }
        }

        const auto checkLabel = [](const Json& entry)
        {
            Publish_Check(Has_Name(Field(entry, "name")), "빈 이름 또는 길이 초과");
        };
        for (const char* key : {"extraSkills", "items", "classes", "patterns", "maps", "monsters", "tree"})
        {
            for (const auto& entry : data.at(key))
            {
                checkLabel(entry);
            }
        }
        for (const auto& job : data.at("classes"))
        {
            for (const auto& skill : job.at("skills"))
            {
                checkLabel(skill);
            }
        }
        for (const auto& node : data.at("tree"))
        {
            checkLabel(Field(node, "skill"));
        }

        const auto checkScreen = [&](initializer_list<string> names)
        {
            struct Rect { int x, y, w, h; };
            vector<Rect> rects;
            for (const auto& key : names)
            {
                const auto& r = Field(data.at("ui"), key);
                Publish_Check(Integer(Field(r, "x"), 0, 1280) && Integer(Field(r, "y"), 0, 720) &&
                    Integer(Field(r, "w"), 12, 1280) && Integer(Field(r, "h"), 12, 720), key + " 버튼 영역");
                const Rect rect{r.at("x").get<int>(), r.at("y").get<int>(), r.at("w").get<int>(), r.at("h").get<int>()};
                Publish_Check(rect.x + rect.w <= 1280 && rect.y + rect.h <= 720, key + " 버튼 영역");
                for (const auto& p : rects)
                {
                    Publish_Check(p.x + p.w <= rect.x || rect.x + rect.w <= p.x ||
                        p.y + p.h <= rect.y || rect.y + rect.h <= p.y, key + " 버튼 겹침");
                }
                rects.push_back(rect);
            }
        };
        checkScreen({"inventory", "shop", "armory"});
        checkScreen({"dungeon", "raid", "match"});
    }

    void Check_Effects(Json& data, const fs::path& effectDir)
    {
        const auto& e = Field(data, "effect");
        static const regex color("#[0-9a-fA-F]{6}");
        Publish_Check(regex_match(Text(Field(e, "color")), color) && Number(Field(e, "size"), .25, 3) &&
            Integer(Field(e, "duration"), 1, 80), "이펙트");
        vector<string> keys;
        for (const auto& skill : data.at("extraSkills"))
        {
            keys.push_back(Text(skill.at("id")));
        }
        if (!data.contains("skillEffects"))
        {
            auto& effects = data["skillEffects"] = Json::object();
            for (const auto& id : keys)
            {
                effects[id] = {{"asset", id}, {"size", 1}, {"opacity", 1}};
            }
        }

        const auto& effects = data.at("skillEffects");
        Publish_Check(effects.is_object() && effects.size() == keys.size(), "스킬 이펙트 목록");
        for (const auto& id : keys)
        {
            const auto& value = Field(effects, id);
            const string label = "스킬 이펙트 " + id;
            const auto& asset = Text(Field(value, "asset"));
            Publish_Check(value.is_object() && value.size() == 3 && find(keys.begin(), keys.end(), asset) != keys.end(),
                label + " 자산");
            Publish_Check(fs::is_regular_file(effectDir / (id + ".png")), label + " PNG 누락");
            Publish_Check(Number(Field(value, "size"), .25, 3), label + " 크기");
            Publish_Check(Number(Field(value, "opacity"), 0, 1), label + " 불투명도");
        }
    }

    void Check_Shop(const Json& items, const fs::path& root)
    {
        constexpr const char* ids[] = {"lens", "coil", "shell", "prism", "charm", "cog",
            "anchor", "odyssey", "potion", "pony_a", "pony_b", "pony_c", "pony_d", "layer_a", "layer_b", "layer_c", "layer_d"};
        constexpr const char* shops[] = {"optics", "machine", "loot", "loot", "optics", "machine"};
        Publish_Check(items.size() >= size(ids), "리소스와 아이템 ID");
        for (size_t i = 0; i < size(shops); ++i)
        {
            const auto& item = items[i];
            Publish_Check(item.at("id") == ids[i] && Field(item, "shop") == shops[i] &&
                ((item.at("price") == 0) == (Field(item, "shop") == "loot")), "리소스와 아이템 ID");
        }
        for (size_t i = 6; i < size(ids); ++i)
        {
            Publish_Check(items[i].at("id") == ids[i], "무기·포션·아바타 ID");
        }
        for (size_t i = 6; i < size(ids); ++i)
        {
            const auto& item = items[i];
            Publish_Check(Field(item, "kind") == (i < 8 ? "weapon" : i == 8 ? "potion" : "hair") &&
                Field(item, "shop") == (i < 9 ? "arms" : "avatar") && item.at("price") > 0, "무기·포션·아바타 분류");
        }
        for (size_t i = size(ids); i < items.size(); ++i)
        {
            Publish_Check(Field(items[i], "kind") == "weapon", "확장 무기 분류");
        }
        for (const auto& item : items)
        {
            if (Field(item, "kind") == "weapon")
            {
                const auto& id = Text(item.at("id"));
                Publish_Check(fs::is_regular_file(root / "Item" / (id + ".png")), "무기 아이콘 누락 · " + id);
            }
            Publish_Check(Integer(item.at("price"), 0) && Valid_Currency(item), "아이템 가격과 통화");
        }
    }
}

Json Cast_Timing(int slot)
{
    if (slot == 2)
    {
        return {{"hitDelay", 18}, {"total", 30}};
    }
    if (slot == 11)
    {
        return {{"hitDelay", 44}, {"total", 64}};
    }
    return {{"hitDelay", 0}, {"total", 8}};
}

int Read_LogicDuration(const Json& pattern, int period, const string& label)
{
    // 종료는 제외한다. 길이를 생략한 예전 패턴은 원본에 키를 추가하지 않고 한 틱으로 읽는다.
    const Json duration = pattern.contains("logicDuration") ? pattern.at("logicDuration") : Json(1);
    Check(Integer(duration, 1, period), label + ".logicDuration 판정 길이는 1틱 이상의 정수여야 합니다.");
    const int ticks = duration.get<int>();
    const int end = pattern.at("at").get<int>() + pattern.at("windup").get<int>() + ticks;
    Check(end <= period, label + ".logicDuration 판정 종료 " + to_string(end) + "틱이 주기 " +
        to_string(period) + "틱을 벗어났습니다.");
    return ticks;
}

Json Load_Catalog(const fs::path& file)
{
    auto data = Read_Json(file);
    Check_Classes(data);
    const auto ids = Check_Items(data);
    Check_Chat(Field(data, "chat"));
    Check_Market(Field(data, "market"));
    Check_WeaponTables(data);

    for (const string id : {"crab", "wisp", "warden"})
    {
        const auto& npc = Field(Field(data, "monsters"), id);
        Check(Integer(Field(npc, "hp")) && Integer(Field(npc, "damage")) &&
            Integer(Field(npc, "reward"), 0) && ids.contains(Text(Field(npc, "drop"))), id);
    }
    for (const string key : {"dock", "reef", "ruins", "vault"})
    {
        Check_Map(key, Field(Field(data, "maps"), key));
    }

    Check(Integer(Field(data, "period"), 1, 1200), "period 패턴 주기는 1~1200틱입니다.");
    const int period = data.at("period").get<int>();
    Check(Field(data, "patterns").is_array() && !data.at("patterns").empty() &&
        data.at("patterns").size() <= 12, "patterns 패턴 1~12개가 필요합니다.");
    set<string> patterns;
    size_t index = 0;
    for (auto& row : data.at("patterns"))
    {
        Check_Pattern(row, period, "patterns[" + to_string(index++) + "]", patterns);
    }
    if (data.contains("venusPatterns"))
    {
        Check_VenusPatterns(data.at("venusPatterns"));
    }
    const auto& harbor = Field(data, "harborPatterns");
    if (!harbor.is_null() && harbor != false && harbor != 0 && harbor != "")
    {
        Check_HarborPatterns(harbor);
    }
    return data;
}

Json Validate(const fs::path& file, const fs::path& effectDir)
{
    auto data = Load_Catalog(file);
    const auto root = fs::absolute(effectDir / "..").lexically_normal();
    Check_UI(data);
    Check_Effects(data, effectDir);
    Check_Shop(data.at("items"), root);
    Publish_Check(Field(data.at("classes")[0], "level") == 115, "전직 레벨");
    for (const string key : {"reef", "ruins", "vault"})
    {
        for (const auto& spawn : data.at("maps").at(key).at("spawns"))
        {
            const auto& y = spawn.at("y");
            const bool blocked = spawn.at("x") == 3 && (y == 4 || y == 5 || y == 6 || y == 8);
            Publish_Check(!blocked && (key == "vault" || spawn.at("kind") != "warden"), "시작 칸 또는 보스 방");
        }
    }
    Validate_Bindings(data, root);
    return data;
}
}
