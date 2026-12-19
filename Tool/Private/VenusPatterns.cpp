#include "Cook.h"
#include <sstream>

namespace Cook
{
    static string Quote(const Json& text)
    {
        const string name = text.get<string>();
        Require(name.find_first_not_of(' ') != string::npos &&
            none_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; }), "베누스 표시 이름");
        return text.dump();
    }

    static string Float_Literal(const Json& value)
    {
        const double number = value.get<double>();
        Require(isfinite(number) && abs(number) <= 10000, "베누스 배치 수치");
        string result = Encode(number);
        result.pop_back();
        return result + (result.find_first_of(".e") == string::npos ? ".f" : "f");
    }

    static string Build_Gems()
    {
        auto formation = Read_Json("Assets/Bosses/Venus/Patterns/Tide.json").at("formation");
        const auto& cells = formation.at("cells");
        Require(formation.at("map") == "vault" && cells.is_array() && !cells.empty() && cells.size() <= 16, "보석 원고");
        set<pair<int, int>> taken;
        ostringstream output;
        output << "#pragma once\n#include \"Navigation.h\"\n\n"
            << "// Assets/Bosses/Venus/Patterns/Tide.json의 배치다. 실제 방에서는 보행 가능한 칸만 쓴다.\n"
            << "namespace Server\n{\ninline constexpr MapCell VenusGems[] = {\n";
        for (const auto& cell : cells)
        {
            Require(cell.is_array() && cell.size() == 2 && cell[0].is_number_integer() && cell[1].is_number_integer() &&
                cell[0] >= 0 && cell[0] < 24 && cell[1] >= 0 && cell[1] < 12 &&
                taken.emplace(cell[0].get<int>(), cell[1].get<int>()).second, "보석 위치 범위 또는 중복");
            output << "\t{" << cell[0] << ", " << cell[1] << "},\n";
        }
        return output.str() + "};\n}\n";
    }

    static void Write_Stage(ostringstream& out, const Json& stage, bool hit, int windup,
        const Json& banks, const Json& audio, const string& id)
    {
        const auto sound = id + (hit ? ".impact" : ".telegraph");
        Require(stage.at("id") == (hit ? "impact" : "telegraph") && stage.at("next") == (hit ? "end" : "impact")
            && stage.at("sound") == sound, "단계 순서와 음원");
        for (const auto& bank : banks)
        {
            Require(audio.at("tracks").contains(bank.get<string>() + "." + sound), "음원 누락 · " + sound);
        }
        const nlohmann::json logic = stage.at("logic");
        if (hit)
        {
            Require(stage.at("durationMs") == 400 && logic == nlohmann::json::parse(R"([{"kind":"SERVER_HIT","oncePerActor":true}])")
                && nlohmann::json(stage.at("colliders")) == nlohmann::json::parse(R"([{"shape":"CIRCLE","source":"bossCues"}])"),
                "타격 단계 충돌체와 판정");
        }
        else
        {
            Require(logic == nlohmann::json::parse(R"([{"kind":"LOCK_CENTERS","source":"bossCues"}])"), "전조 위치 고정");
        }

        static const set<string> allowed{"MIRROR","RIBBON","JEWEL","SPARKS","WAVE","DOME","RIFT","BURST","VENUS_GEM"};
        const auto& effects = stage.at("effects");
        Require(effects.is_array() && !effects.empty(), "단계 이펙트 누락");
        for (const auto& effect : effects)
        {
            const auto& offset = effect.at("offset");
            const auto& start = effect.at("startMs");
            const auto& duration = effect.at("durationMs");
            const auto& scale = effect.at("scale");
            string resource = effect.at("resource"), anchor = effect.at("anchor");
            Require(allowed.contains(resource) && (anchor == "BOSS" || anchor == "TARGET") &&
                offset.is_array() && offset.size() == 2 && scale.is_number() && scale > 0 && scale <= 8 &&
                effect.at("once").is_boolean(), "이펙트 배치");
            Require(start.is_number_integer() && start >= 0 && start < stage.at("durationMs") &&
                duration.is_number_integer() && duration > 0 && duration <= windup + 400, "이펙트 재생 시간");
            const auto beginMs = (hit ? windup : 0) + start.get<int>();
            Require(beginMs + duration.get<int>() <= windup + 400, "단계 종료 초과");
            out << "\t{Kind::" << resource << ", " << Quote(effect.at("displayName")) << ", Anchor::" << anchor
                << ", " << Float_Literal(offset[0]) << ", " << Float_Literal(offset[1]) << ", " << Float_Literal(beginMs / 50.)
                << ", " << Float_Literal(duration.get<int>() / 50.) << ", " << Float_Literal(scale) << ", " << effect.at("once") << "},\n";
        }
    }

    void Venus_Patterns(const vector<string>& args)
    {
        const auto audio = Read_Json("Resource/BossAudio/audio.json");
        const auto gates = Read_Json("Data/venusStages.json").at("gates");
        Require(audio.at("ticksPerSecond") == 20, "시퀀스는 초당 20틱");
        const auto gems = Build_Gems();
        ostringstream out;
        out << "#pragma once\n#include \"Effect_Venus.h\"\n\n"
            << "// Assets/Bosses의 관문별 연출 원고에서 생성한다. 갱신 명령은 Bin/Cook.exe venus --write\n"
            << "namespace Client::VenusPatterns\n{\nusing Cue = CEffect_Venus::CUE;\nusing Kind = CEffect_Venus::KIND;\n"
            << "using Anchor = CEffect_Venus::ANCHOR;\nstruct PATTERN final\n{\n\tconst wchar_t* pName;\n"
            << "\tfloat fWindup;\n\tstd::span<const Cue> Cues;\n};\n";
        int index = 0;
        for (const string boss : {"Sereina","Ludis","Venus"})
        {
            string folder = boss;
            folder[0] = static_cast<char>(tolower(folder[0]));
            for (const string action : {"Tide","Sink"})
            {
                const string key = boss + action;
                const string id = action == "Tide" ? "tide" : "sink";
                const Json row = Read_Json("Assets/Bosses/" + boss + "/Patterns/" + action + ".json");
                const auto& stages = row.at("stages");
                const Json banks = index == 2 ? Json::array({"venus1","venus2","venus3","venus4"}) : Json::array({folder});
                Require(row.at("gate") == index + 1 && row.at("boss") == gates.at(index).at("title")
                    && row.at("patternId") == folder + "." + id && row.at("serverPattern") == id
                    && row.at("clock") == "SERVER_STAGE" && row.at("cutIn") == "Raid/" + folder + "/cutin.png"
                    && row.at("soundBanks") == banks && stages.is_array() && stages.size() == 2, key + " 원고 연결");
                const auto& windup = stages.at(0).at("durationMs");
                Require(windup.is_number_integer() && windup > 0 && windup <= 500000 && windup.get<int>() % 50 == 0, "전조 시간");
                out << "\ninline constexpr Cue " << key << "Layers[] = {\n";
                Write_Stage(out, stages[0], false, windup.get<int>(), banks, audio, id);
                Write_Stage(out, stages[1], true, windup.get<int>(), banks, audio, id);
                out << "};\ninline constexpr PATTERN " << key << "{L" << Quote(row.at("displayName"))
                    << ", " << Float_Literal(windup.get<int>() / 50.) << ", " << key << "Layers};\n";
            }
            ++index;
        }
        out << "}\n";
        Require(args.empty() || args == vector<string>{"--write"}, "venus [--write]");
        for (auto& [file, bytes] : map<string,string>{{"Client/Private/VenusPatterns.h", out.str()}, {"Server/Private/VenusGems.h", gems}})
        {
            if (!args.empty())
            {
                Atomic(file, bytes, Disk_Hash(file));
            }
            else
            {
                auto old = Read_Bytes(file);
                erase(old, '\r');
                Require(old == bytes, "베누스 원고와 빌드 입력이 다릅니다 · " + file);
            }
        }
    }
}
