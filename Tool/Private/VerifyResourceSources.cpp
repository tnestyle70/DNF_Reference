#include "Cook.h"
#include <iostream>
#include <regex>

namespace Cook
{
namespace
{
    const Json& Field(const Json& object, const string& key)
    {
        static const Json missing;
        const auto it = object.find(key);
        return it == object.end() ? missing : *it;
    }

    const string& Text(const Json& value)
    {
        static const string empty;
        return value.is_string() ? value.get_ref<const string&>() : empty;
    }

    string Name(const Json& object, const string& key)
    {
        return Text(Field(object, key));
    }

    bool Integer(const Json& value)
    {
        return value.is_number() && value.get<double>() == trunc(value.get<double>());
    }

    // JSON은 서로 다른 타입끼리도 순서를 매긴다. 시간과 수량은 숫자인지 확인한 뒤 비교한다.
    bool Positive(const Json& value)
    {
        return value.is_number() && value.get<double>() > 0;
    }

    bool Valid_Span(const Json& start, const Json& end)
    {
        return start.is_number() && end.is_number() && start.get<double>() >= 0 &&
            start.get<double>() < end.get<double>();
    }

    bool Valid_Index(const Json& value, const Json& array)
    {
        return Integer(value) && value >= 0 && array.is_array() && value < array.size();
    }

    bool Hex(const Json& value, size_t length, bool lowercase = false)
    {
        const auto& text = Text(value);
        return text.size() == length && text.find_first_not_of(
            lowercase ? "0123456789abcdef" : "0123456789abcdefABCDEF") == string::npos;
    }

    bool Has_Text(const Json& value)
    {
        return Text(value).find_first_not_of(" \t\n\r\v\f") != string::npos;
    }

    string Relative(const string& file)
    {
        return file.starts_with("Resource/") ? file.substr(9) : file;
    }

    Json Provenance(const string& name)
    {
        return Read_Json(fs::u8path("Assets/" + name + "_출처.json"));
    }

    // 한 번 읽은 설치 파일의 해시를 원본 기록, UI 색인, 매니페스트 검사에 함께 쓴다.
    struct ResourceIndex
    {
        map<string, string> actual;
        set<string> sourced;
        map<string, size_t> domains;

        void Scan()
        {
            vector<string> paths;
            for (const auto& file : fs::recursive_directory_iterator("Resource"))
            {
                if (file.is_regular_file() && !file.is_symlink())
                {
                    paths.push_back(Utf8(file.path()));
                }
            }
            for (const auto& row : Hash_Files(paths, {}))
            {
                const auto id = Relative(Text(row.at("path")));
                actual.emplace(id, Text(row.at("sha256")));
                ++domains[id.substr(0, id.find('/'))];
            }
        }

        void Same(const string& id, const Json& expected)
        {
            const auto it = actual.find(id);
            Require(it != actual.end() && expected.is_string() && expected == it->second,
                "출처 또는 설치 SHA256 불일치: " + id);
            sourced.insert(id);
        }

        void Rows(const Json& table, const string& prefix = "")
        {
            for (const auto& [id, row] : table.items())
            {
                Same(prefix + id, Field(row, "sha256"));
            }
        }

        void Outputs(const Json& outputs, const string& prefix = "")
        {
            for (const auto& [id, hash] : outputs.items())
            {
                Same(prefix + id, hash);
            }
        }
    };

    void Check_Audio(ResourceIndex& index)
    {
        const auto music = Provenance("장면_배경음악");
        for (const auto& [id, track] : music.items())
        {
            const string label = "녹화 배경음 구간 확인 " + id;
            const auto& segments = Field(track, "segments");
            Require(id.starts_with("Music/") && Field(track, "channels") == 2 &&
                Positive(Field(track, "frames")) && Positive(Field(track, "rate")) && segments.is_array() && !segments.empty(), label);
            for (const auto& segment : segments)
            {
                Require(Name(segment, "recording").ends_with(".mp4") &&
                    Valid_Span(Field(segment, "startMs"), Field(segment, "endMs")) &&
                    Hex(Field(segment, "sourceSHA256"), 64, true), label);
            }
            index.Same(id, Field(track, "sha256"));
        }

        auto audio = Provenance("장면_음원");
        const auto skillAudio = Provenance("스킬_음원");
        audio.update(skillAudio);
        for (const auto& [id, src] : audio.items())
        {
            Require(Positive(Field(src, "frames")) && Positive(Field(src, "rate")) && Positive(Field(src, "channels")) &&
                Name(src, "source").ends_with(".ogg"), "PCM 출처 확인 " + id);
            index.Same(id, Field(src, "sha256"));
        }

        const auto skills = Read_Json("Resource/SkillAudio/tracks.json");
        const auto& tickRate = Field(skills, "tickRate");
        Require(tickRate == 20, "시전음 재생 기준은 초당 20틱입니다.");
        set<string> keys, used;
        for (const auto& action : skills.at("actions"))
        {
            const auto key = Name(action, "id");
            const auto& events = Field(action, "events");
            Require(keys.insert(key).second && Positive(Field(action, "ticks")) && events.is_array() && !events.empty(),
                "시전음 표 확인 " + key);
            const double duration = action.at("ticks").get<double>() * 1000 / tickRate.get<double>();
            for (const auto& event : events)
            {
                const auto id = "SkillAudio/" + Name(event, "file");
                const auto& start = Field(event, "startMs");
                Require(skillAudio.contains(id) && start.is_number() && start >= 0 && start < duration,
                    "시전음 도달 범위 확인 " + key + " " + id);
                used.insert(id);
            }
        }
        Require(keys.size() == 47 && used.size() == skillAudio.size(),
            "시전음 누락 또는 미사용 음원");

        const auto boss = Read_Json("Resource/BossAudio/audio.json");
        for (const auto& track : boss.at("tracks"))
        {
            const auto file = Name(track, "file");
            Require(Valid_Span(Field(track, "startTick"), Field(track, "endTick")),
                "보스 음원 구간 확인 " + file);
            index.Same("BossAudio/" + file, Field(track, "sha256"));
        }

        static const regex roleName(R"((harbor|paradox)\.\w+\.\w+\.(telegraph|impact))");
        static const regex source(R"(Resources/Runtime/Audio/sounds/mon/(diregie|labyrinth_paradox)/\w+\.ogg)");
        const auto encounter = Read_Json("Resource/EncounterAudio/audio.json");
        Require(Field(encounter, "version") == 1 && Field(encounter, "ticksPerSecond") == 20 &&
            Field(encounter, "tracks").size() == 47, "미궁 · 항구의 전조 및 적중 음원 목록 확인");
        for (const auto& [role, track] : encounter.at("tracks").items())
        {
            Require(regex_match(role, roleName) && regex_match(Text(Field(track, "source")), source) &&
                Hex(Field(track, "sourceSHA256"), 64, true) && Field(track, "channels") == 1 && Field(track, "rate") == 44100 &&
                Positive(Field(track, "frames")) && Field(track, "startTick") == 0 &&
                Field(track, "endTick") == ceil(track.at("frames").get<double>() * 20 / 44100),
                "미궁 · 항구의 원음 출처 및 구간 확인 " + role);
            index.Same("EncounterAudio/" + Name(track, "file"), Field(track, "sha256"));
        }

        for (const string look : {"sereina", "ludis", "venus", "venus2", "venus3", "venus4"})
        {
            const auto clip = Read_Json("Resource/Raid/" + look + "/walk.json");
            const auto sheet = "Raid/" + look + "/walk.png";
            Require(Field(clip, "sheet") == sheet && !Field(clip, "frames").empty() &&
                Field(clip, "frames").size() == Field(clip, "sourceFrames").size(), "보스 보행 그림 확인 " + look);
            index.Same(sheet, Field(clip, "sha256"));
        }
    }

    void Check_UI(ResourceIndex& index)
    {
        const auto ui = Provenance("UI");
        const auto captures = Provenance("화면_캡처_UI");
        for (const auto& [id, capture] : captures.items())
        {
            const auto row = find_if(ui.begin(), ui.end(), [&](const Json& r) { return Field(r, "id") == id; });
            const size_t slash = id.find('/');
            const auto category = id.substr(slash + 1, id.find('/', slash + 1) - slash - 1);
            Require(row != ui.end() && Field(*row, "category") == category &&
                Field(*row, "source") == Field(capture, "source") && Field(*row, "usage") == Field(capture, "usage") &&
                Field(*row, "sha256") == Field(capture, "sha256"), "UI 화면 캡처와 색인 불일치: " + id);
            index.Same(id, Field(capture, "sha256"));
        }

        const auto verifyFrames = [&](const string& category, const string& document)
        {
            const auto frames = Provenance(document);
            size_t count = 0;
            for (const auto& row : ui)
            {
                const auto id = Name(row, "id");
                if (!id.starts_with("UI/" + category + "/") || captures.contains(id))
                {
                    continue;
                }
                ++count;
                const auto& part = Field(frames, id);
                const auto& frame = Field(part, "frame");
                Require(Field(row, "category") == category && Name(part, "img").ends_with(".img") &&
                    Integer(frame) && frame >= 0 && Field(row, "source") == Name(part, "img") + " #" + frame.dump() &&
                    Hex(Field(part, "sourceCRC32"), 8) && Hex(Field(part, "pageSHA256"), 64),
                    "UI 원본 프레임과 색인 불일치: " + id);
                index.Same(id, Field(part, "sha256"));
            }
            Require(count > 0 && count == frames.size(), "UI 원본 수와 색인 불일치: " + category);
        };
        verifyFrames("Chat", "채팅_UI");
        verifyFrames("Market", "거래_UI");

        set<string> ids;
        for (const auto& row : ui)
        {
            const auto id = Name(row, "id");
            Require(Has_Text(Field(row, "source")) && id.starts_with("UI/"), "UI 출처 " + id);
            index.Same(id, Field(row, "sha256"));
            ids.insert(id);
        }
        Require(ids.size() == index.domains["UI"] && ids.size() == ui.size(), "UI 색인과 디렉터리 불일치");
    }

    void Check_ParadoxActor(const Json& cast, const string& key)
    {
        const auto& actor = Field(cast.at("actors"), key);
        const auto& layers = Field(actor, "layers");
        const auto& sources = cast.at("source");
        const auto& outputs = cast.at("outputs");
        const auto dir = "Paradox/Actors/" + key + "/";
        Require(layers.is_array() && !layers.empty() &&
            all_of(layers.begin(), layers.end(), [&](const auto& layer) { return sources.contains(Text(layer)); }) &&
            (key != "disso_nantia" || sources.contains(Name(actor, "companion"))) && outputs.contains(dir + "clips.json"),
            "미궁 배우 합성 원본 확인 " + key);
        const auto clips = Read_Json("Resource/" + dir + "clips.json");
        for (const string action : {"idle", "walk", "attack"})
        {
            const auto& clip = Field(clips, action);
            const auto& order = Field(actor, action);
            const auto sheet = dir + action + ".png";
            Require(Field(clip, "sheet") == sheet && outputs.contains(sheet) &&
                Field(clip, "fps") == Field(cast.at("fps"), action) && order.is_array() && !order.empty() &&
                Field(clip, "frames").size() == order.size() &&
                all_of(order.begin(), order.end(), [](const auto& value) { return Integer(value) && value >= 0; }),
                "미궁 배우 시트 또는 프레임 수 확인 " + sheet);
        }
    }

    void Check_Board(const Json& mapData, const Json& board, const Json& backgrounds)
    {
        const auto& transition = mapData.at("transition");
        const auto& frames = transition.at("frames");
        const auto& delays = transition.at("delaysMs");
        const auto& change = transition.at("switchIndex");
        const string label = "미궁 안개 전환 원본 또는 시간 확인";
        Require(Valid_Index(change, frames) && change >= 1 && frames.size() <= 67 &&
            delays.is_array() && frames.size() == delays.size(), label);
        for (size_t i = 0; i < frames.size(); ++i)
        {
            const auto& mist = Field(board, "Paradox/Board/mist/" + frames[i].dump() + ".png");
            Require(Integer(delays[i]) && delays[i] >= 1 && delays[i] <= 1000 && Field(mist, "frame") == frames[i], label);
        }

        size_t area = 0;
        for (const auto& page : mapData.at("pages"))
        {
            ++area;
            const auto& rows = page.at("rows");
            Require(page.at("area") == area && rows.size() == mapData.at("stages").size() &&
                backgrounds.contains("Paradox/map" + to_string(area) + ".png"), "미궁 구역 배치 및 바탕 확인");
            for (const auto& row : rows)
            {
                const auto& x = row.at("x");
                const auto& y = row.at("y");
                const auto& main = row.at("main");
                Require(Valid_Index(main, x) && x.size() <= 10 && y.is_number() && y >= 50 && y <= 540, "미궁 좌표 확인");
                for (size_t i = 0; i < x.size(); ++i)
                {
                    Require(x[i].is_number() && x[i] >= 40 && x[i] <= 1030 && (!i || x[i] > x[i-1]), "미궁 좌표 확인");
                }
                for (const auto& gold : row.at("gold"))
                {
                    Require(Valid_Index(gold, x) && gold != main, "미궁 좌표 확인");
                }
            }
            for (const auto& link : page.at("links"))
            {
                Require(link.is_array() && link.size() == 4, "미궁 연결선 확인");
                for (size_t i : {0, 2})
                {
                    Require(Valid_Index(link[i], rows) && Valid_Index(link[i+1], rows[link[i].get<size_t>()].at("x")),
                        "미궁 연결선 확인");
                }
            }
        }
    }

    void Check_Stages(const Json& table, const Json& board, const Json& backgrounds,
        const Json& rewards, const Json& portraits, const Json& cast)
    {
        // 1층은 전용 초상, 3층은 체력을 공유하는 두 배우를 순서대로 확인한다.
        static const vector<vector<pair<int, string>>> faces{
            {{2665, ""}}, {{2664, "florian"}}, {{2662, "disso_nantia"}, {2663, "nantia"}},
            {{2661, "pius"}}, {{2660, "vagus"}}
        };
        static const set<string> environments{"stillplaza", "glasssepulchre", "hushedtheater", "hallofregret"};
        const auto& stages = table.at("stages");
        Require(stages.size() == faces.size(), "미궁 층 수 확인");
        for (size_t i = 0; i < stages.size(); ++i)
        {
            const auto& row = stages[i];
            const auto key = Name(row, "environment");
            const auto floor = row.at("floor").dump();
            const auto& category = Field(table.at("categories"), Name(row, "category"));
            const auto& icon = Field(row, "icon");
            Require(!Name(category, "name").empty() && Has_Text(Field(row, "title")) &&
                (icon == 0 || icon == 4) && environments.contains(key), "미궁 층 표시값 확인 " + floor);
            for (int j = 0; j < 4; ++j)
            {
                const int number = icon.get<int>() + j;
                const auto& door = Field(board, "Paradox/Board/door/" + to_string(number) + ".png");
                Require(Field(door, "frame") == number, "미궁 관문 상태 누락");
            }
            const auto& bosses = row.at("bosses");
            Require(bosses.size() == faces[i].size(), "미궁 층과 배우 연결 확인 " + floor);
            for (size_t j = 0; j < bosses.size(); ++j)
            {
                const auto& boss = bosses[j];
                const auto& [frame, actor] = faces[i][j];
                const auto path = "Paradox/" + Name(boss, "portrait");
                Require(actor.empty() ? !boss.contains("actor") : Field(boss, "actor") == actor, "미궁 층과 배우 연결 확인 " + path);
                if (!actor.empty())
                {
                    Check_ParadoxActor(cast, actor);
                }
                if (i < 3)
                {
                    Require(Integer(Field(row, "referenceMs")) && Integer(Field(boss, "referenceMs")) &&
                        boss.at("referenceMs") >= row.at("referenceMs") && Field(Field(portraits, path), "frame") == frame,
                        "미궁 녹화 시각 또는 초상 확인 " + path);
                }
                else
                {
                    Require(path == "Paradox/Actors/" + actor + "/portrait.png" && cast.at("outputs").contains(path) &&
                        cast.at("source").contains("portrait") && Field(cast.at("actors").at(actor), "portrait") == frame,
                        "미궁 4·5층 초상 확인 " + path);
                }
            }

            for (const string name : {"rewardIcon", "statusIcon"})
            {
                if (row.contains(name))
                {
                    const auto& value = row.at(name);
                    const auto& entry = Field(rewards, "Paradox/Rewards/" + value.dump() + ".png");
                    Require(Integer(value) && Field(entry, "frame") == value, "관문 보상 또는 던전 정보 그림 확인 " + floor);
                }
            }

            const auto checkBackground = [&](const string& file)
            {
                Require(backgrounds.contains(file), "미궁 관문에 필요한 그림 누락 " + file);
            };
            checkBackground("Map/paradox-" + key + ".png");
            const string dir = "Paradox/" + key + "/";
            const int tiles = key == "glasssepulchre" ? 7 : 6;
            for (int tile = 0; tile < tiles; ++tile)
            {
                checkBackground(dir + to_string(tile) + ".png");
            }
            if (key == "glasssepulchre" || key == "stillplaza")
            {
                checkBackground(dir + "middle.png");
            }
        }
    }

    void Check_ParadoxResources(ResourceIndex& index)
    {
        const auto paradox = Provenance("미궁");
        for (const auto& [path, row] : paradox.items())
        {
            Require(Name(row, "img").starts_with("sprite/contents/2026/labyrinthofparadox/") &&
                Integer(Field(row, "frame")) && row.at("frame") >= 0 && Hex(Field(row, "sourceCRC32"), 8),
                "미궁 원본 확인 실패 " + path);
            index.Same(path, Field(row, "sha256"));
        }
        const auto board = Provenance("미궁_지도");
        const auto battle = Provenance("미궁_전투");
        auto portraits = Provenance("미궁_초상");
        portraits.update(Provenance("미궁_관문초상"));
        const auto rewards = Provenance("미궁_보상");
        const auto cards = Provenance("미궁_결과");
        const vector<pair<string, int>> numbers{{"background", 0}, {"prompt", 1}, {"player", 8}, {"column", 12},
            {"card", 13}, {"player-glow", 15}, {"gold", 27}, {"card-glow", 30}, {"seal", 34}, {"highlight", 45},
            {"slot-1", 1}, {"slot-2", 2}, {"slot-3", 3}, {"slot-4", 4}, {"timer-1", 1}, {"timer-2", 2}};
        for (const auto& [key, frame] : numbers)
        {
            const auto& row = Field(cards, "Paradox/Result/" + key + ".png");
            const string stem = key == "highlight" ? "result_ver2.0/result_ver2.0" : string("reward_ver3.0/") +
                (key.starts_with("slot-") ? "num_slot" : key.starts_with("timer-") ? "num_countdown" : "reward");
            Require(Field(row, "frame") == frame && Field(row, "img") == "sprite/interface2/" + stem + ".img",
                "미궁 결과 카드 원본 연결 확인 " + key);
        }
        for (int i = 0; i < 6; ++i)
        {
            const auto& tile = Field(battle, "Paradox/Board/floor/" + to_string(i) + ".png");
            Require(Field(tile, "frame") == i && Field(tile, "size") == Json::array({224, 120}), "미궁 바닥 연결 확인 " + to_string(i));
        }
        Require(Field(Field(battle, "Paradox/Board/hp/17.png"), "size") == Json::array({489, 20}) &&
            Field(Field(portraits, "Paradox/Vanitas/portrait.png"), "frame") == 2665, "미궁 전투 HUD 확인");

        const auto entry = Provenance("미궁_입구");
        const auto vanitas = Provenance("바니타스");
        const Json* sources[]{&board, &battle, &portraits, &entry, &rewards, &cards, &vanitas};
        for (const Json* source : sources)
        {
            for (const auto& [path, row] : source->items())
            {
                const auto& frame = Field(row, "frame");
                const auto& frames = Field(row, "frames");
                Require(Name(row, "img").ends_with(".img") && Hex(Field(row, "sourceCRC32"), 8) &&
                    (Integer(frame) ? frame >= 0 : Integer(frames) && frames > 0), "미궁 원본 IMG와 번호 확인 " + path);
                index.Same(path, Field(row, "sha256"));
            }
        }

        const auto audio = Provenance("바니타스_음원");
        for (const auto& [path, row] : audio.items())
        {
            Require(Name(row, "source").ends_with(".ogg") && Hex(Field(row, "sourceSHA256"), 64) && Positive(Field(row, "frames")),
                "바니타스 음원 확인 " + path);
            index.Same(path, Field(row, "sha256"));
        }

        const auto table = Read_Json("Resource/Paradox/stages.json");
        Verify_Balance(table);
        Require(Field(table, "canvas") == Json::array({1070, 600}), "미궁 표시 표 형식");
        const auto cast = Provenance("미궁_배우");
        for (const auto& [path, digest] : cast.at("outputs").items())
        {
            Require(path.starts_with("Paradox/Actors/"), "미궁 배우 출력 경로 확인 " + path);
            index.Same(path, digest);
        }
        for (const auto& [key, source] : cast.at("source").items())
        {
            const auto img = key == "portrait" ? "sprite/monster/monsterface.img" :
                "sprite/contents/2026/labyrinthofparadox/monster/" + key + ".img";
            Require(Field(source, "img") == img && Hex(Field(source, "sourceCRC32"), 8), "미궁 배우 IMG 경로 또는 CRC 확인 " + key);
        }
        Check_Board(table, board, paradox);
        Check_Stages(table, board, paradox, rewards, portraits, cast);
    }

    void Check_Clips(ResourceIndex& index)
    {
        const auto bosses = Provenance("레이드_클립");
        for (const auto& boss : bosses)
        {
            index.Outputs(boss.at("outputs"));
        }
        const auto actors = Provenance("눈꽃마을_NPC");
        for (const auto& actor : actors.at("actors"))
        {
            index.Same("Actor/Winter/" + Name(actor, "id") + ".png", Field(actor, "sha256"));
        }
        index.Rows(actors.at("signs"));
        index.Rows(Provenance("메뉴"), "UI/Menu/");
        index.Rows(Provenance("눈꽃_UI"), "UI/");

        const auto audio = Read_Json("Data/soundCatalog.json");
        const auto sources = Provenance("시퀀서_음원");
        for (const auto& sound : audio.at("sounds"))
        {
            const auto id = Name(sound, "id");
            const auto& source = Field(sources, id);
            Require(Field(sound, "file") == id && !source.is_null() && Field(source, "sha256") == Field(sound, "sha256") &&
                Positive(Field(source, "rate")) && Field(source, "rate") == Field(sound, "sampleRate") &&
                Positive(Field(source, "frames")) && Field(source, "frames") == Field(sound, "frames"),
                "음원 카탈로그와 원본 메타 불일치: " + id);
            index.Same(id, Field(sound, "sha256"));
        }

        const auto neo = Provenance("해신낙연");
        const auto replay = Read_Json("Resource/Effect/Breaker/Neo.json");
        const auto& outputs = neo.at("outputs");
        const auto& samples = replay.at("samples");
        Require(Field(replay, "version") == 1 && Field(replay, "source") == Field(neo, "source") &&
            Field(replay, "sha256") == Field(neo, "sha256") && Field(replay, "encoding") == "premultiplied" &&
            !outputs.empty() && Field(replay, "pages") == outputs.size() - 1 && samples.is_array() && !samples.empty() &&
            Valid_Span(Field(replay, "beginMs"), Field(replay, "endMs")) &&
            samples.front().at("ms") == replay.at("beginMs") &&
            Valid_Span(samples.back().at("ms"), replay.at("endMs")),
            "해신낙연 시연 출처 또는 시각 오류");
        index.Same("Effect/Breaker/Neo.json", Field(outputs, "Effect/Breaker/Neo.json"));
        for (size_t i = 0; i + 1 < outputs.size(); ++i)
        {
            const auto key = "Effect/Breaker/Neo" + to_string(i) + ".png";
            index.Same(key, Field(outputs, key));
        }
    }

    size_t Check_EffectParts(ResourceIndex& index, const Json& selected)
    {
        const auto clips = Read_EffectCatalog("Resource");
        for (const auto& [id, clip] : clips)
        {
            index.Same(Name(clip, "atlas"), Field(clip, "sha256"));
            const auto& gpu = Field(clip, "bc7");
            if (gpu.is_object())
            {
                index.Same(Name(gpu, "atlas"), Field(gpu, "sha256"));
            }
        }

        map<string, string> icons;
        for (const auto& row : selected)
        {
            icons[Relative(Name(row, "file"))] = Name(row, "selection");
        }

        // 슬롯 순서와 원본 프레임 번호는 귀검사의 두 전직이 서로 다르다.
        const array<string, 15> slots{"basic", "q", "ctrl", "w", "e", "r", "a", "s", "d", "f", "g", "alt", "t", "y", "h"};
        const auto checkSword = [&](const string& job, const string& owner, const array<int, 15>& frames)
        {
            for (size_t i = 0; i < slots.size(); ++i)
            {
                const auto id = job + "." + slots[i];
                const auto label = "귀검사 슬롯과 원본 프레임 또는 시전 길이 불일치: " + id;
                const int ticks = slots[i] == "ctrl" ? 30 : slots[i] == "alt" ? 64 : 8;
                const auto it = clips.find(id);
                Require(it != clips.end(), label);
                const auto& clip = it->second;
                Require(Field(clip, "owner") == owner && Name(clip, "sourceImg").starts_with("sprite/character/swordman/effect/") &&
                    Hex(Field(clip, "sourceCRC32"), 8) && Field(clip, "timing") == "project" &&
                    abs(clip.at("frames").size() * 20.0 / clip.at("fps").get<double>() - ticks) <= 1e-6 &&
                    icons["Skill/" + id + ".png"] == Name(clip, "name") + " · 귀검사 skillicon.img #" + to_string(frames[i]), label);
            }
        };
        checkSword("weaponmaster", "character/diver", {148, 150, 687, 416, 156, 424, 250, 148, 18, 8, 212, 444, 522, 685, 162});
        checkSword("ghostblade", "character/keeper", {574, 604, 642, 586, 580, 640, 578, 576, 588, 598, 600, 675, 638, 672, 634});

        static const regex png(R"(Assets/EffectParts/[\w.-]+\.png)");
        const auto parts = Read_Json("Assets/EffectParts/parts.json");
        set<string> ids;
        for (const auto& part : parts)
        {
            const auto id = Name(part, "id");
            const auto path = Name(part, "asset");
            Require(clips.contains(Name(part, "parent")) && ids.insert(id).second && regex_match(path, png) &&
                Name(part, "sourceImg").ends_with(".img") && Hex(Field(part, "sourceCRC32"), 8) &&
                Field(part, "sha256") == Hash(Read_Bytes(fs::u8path(path))), "이펙트 요소 출처 검증 실패: " + id);
        }
        return parts.size();
    }

    void Check_Installation(const ResourceIndex& index)
    {
        const auto installed = Read_Json("Manifest.json");
        const auto& studio = installed.at("studio");
        map<string, string> manifest;
        for (bool editor : {false, true})
        {
            for (const auto& file : (editor ? studio : installed).at("files"))
            {
                const auto path = Name(file, "path");
                if (!path.starts_with("Resource/"))
                {
                    continue;
                }
                const auto id = Relative(path);
                Require(Is_EditorResource(path) == editor && manifest.emplace(id, Name(file, "sha256")).second,
                    "리소스의 설치 대상 오류 또는 중복 등록: " + id);
            }
        }
        Require(manifest.size() == index.actual.size(), "매니페스트와 리소스 파일 수 불일치");
        for (const auto& [id, digest] : index.actual)
        {
            Require(manifest.contains(id) && manifest.at(id) == digest, "매니페스트 SHA256 불일치: " + id);
        }
        for (const auto& entry : studio.at("files"))
        {
            const auto path = Name(entry, "path");
            Require(Field(entry, "sha256") == Hash(Read_Bytes(fs::u8path(path))), "작업실 설치 해시 불일치: " + path);
        }
        for (const auto& document : studio.at("documents"))
        {
            Read_Json(fs::u8path(Text(document)));
        }
    }
}

void Verify_ResourceSources(const vector<string>& args)
{
    const bool sourceOnly = args == vector<string>{"--source-only"};
    Require(sourceOnly || args.empty(), "verify [--source-only]");
    ResourceIndex index;
    index.Scan();
    Check_Audio(index);
    Check_UI(index);

    const auto selected = Provenance("선별");
    const auto winter = Provenance("눈꽃마을");
    const auto promotion = Provenance("브레이커_전직");
    const Json* collections[]{&selected, &promotion, &winter.at("resources")};
    for (const Json* group : collections)
    {
        for (const auto& row : *group)
        {
            index.Same(Relative(Name(row, "file")), Field(row, "sha256"));
        }
    }
    index.Outputs(Provenance("브레이커_장비").at("outputs"));
    index.Rows(Provenance("무기"));
    index.Rows(Provenance("배우_액션"));
    index.Outputs(Provenance("수련장").at("outputs"), "Trial/");
    index.Rows(Provenance("레이드_HUD"));
    index.Rows(Provenance("베누스"));
    index.Rows(Provenance("베누스_보석"));
    Check_ParadoxResources(index);
    Check_Clips(index);
    const size_t count = Check_EffectParts(index, selected);
    if (!sourceOnly)
    {
        Check_Installation(index);
    }
    const Json summary{{"sourceHashes", index.sourced.size()}, {"effectParts", count}, {"installed", index.actual.size()},
        {"domains", index.domains}, {"manifest", !sourceOnly}};
    cout << summary.dump() << '\n';
}
}
