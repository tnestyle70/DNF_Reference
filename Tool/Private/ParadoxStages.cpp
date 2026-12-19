#include "Cook.h"
#include <regex>
#include <sstream>

namespace Cook
{
    static const fs::path BalanceFile = "Server/Private/ParadoxBalance.h";

    static string Compile_Balance(const Json& table)
    {
        const auto& campaign = table.at("campaign");
        const auto& pages = table.at("pages");
        const auto& stages = table.at("stages");
        Require(table.at("version") == 3 && campaign.at("pageCount") == 50 &&
            stages.is_array() && stages.size() == 5 && pages.is_array() && pages.size() == 2, "미궁 형식과 층 수");
        for (const string key : {"firstLayout", "repeatLayout"})
        {
            const auto& id = campaign.at(key);
            Require(id.is_number_integer() && id >= 1 && id <= 2, "구역 번호");
            const auto& page = pages.at(id.get<size_t>() - 1);
            Require(page.at("area") == id && page.at("rows").size() == stages.size(), "구역별 층 배치");
        }
        const auto& growth = campaign.at("growthPercentPerPage");
        for (const string key : {"hp", "attack", "gold"})
        {
            const auto& value = growth.at(key);
            Require(value.is_number_integer() && value >= 1 && value <= 100, "구역별 증가율 범위");
        }

        string scale, names;
        for (size_t i = 0; i < stages.size(); ++i)
        {
            const auto& stage = stages.at(i);
            const auto& hp = stage.at("hpPercent");
            const auto& bosses = stage.at("bosses");
            Require(stage.at("floor") == i + 1 && hp.is_number_integer() && hp >= 1 && hp <= 500 &&
                stage.at("category") == "main" && bosses.is_array() && bosses.size() == (i == 2 ? 2 : 1), "층별 보스 구성");
            for (size_t j = 0; j < bosses.size(); ++j)
            {
                const auto& boss = bosses.at(j);
                Require(boss.at("displayName").get<string>().find_first_not_of(" \t\n\r") != string::npos, "보스 이름");
                if (i != 0)
                {
                    static const regex ActorID("[a-z_]+");
                    Require(regex_match(boss.at("actor").get<string>(), ActorID), "보스 번호");
                }
                if (j != 0)
                {
                    const auto& threshold = boss.at("atHpPercent");
                    Require(threshold.is_number_integer() && threshold > 0 && threshold < 100, "보스 전환 체력");
                }
            }
            scale += (i ? ", " : "") + hp.dump();
            names += (i ? ", " : "") + bosses.at(0).at("displayName").dump();
        }
        ostringstream text;
        text << "#pragma once\n\n// Resource/Paradox/stages.json에서 Cook.exe paradox --write로 생성한다.\n"
            << "// 첫 구역은 층별 기본값이다. 다음 구역부터 증가분을 원래 값에 더한다.\nnamespace Server\n{\n"
            << "    inline constexpr int PARADOX_HP_PER_PAGE = " << growth.at("hp") << ";\n"
            << "    inline constexpr int PARADOX_DAMAGE_PER_PAGE = " << growth.at("attack") << ";\n"
            << "    inline constexpr int PARADOX_GOLD_PER_PAGE = " << growth.at("gold") << ";\n"
            << "    inline constexpr int PARADOX_FLOOR_HP[] = {" << scale << "};\n"
            << "    inline constexpr const char* PARADOX_FLOOR_BOSS[] = {" << names << "};\n}\n";
        return text.str();
    }

    void Verify_Balance(const Json& table)
    {
        auto bytes = Read_Bytes(BalanceFile);
        erase(bytes, '\r');
        Require(bytes == Compile_Balance(table), "구역 배율 변경 후 Bin/Cook.exe paradox --write 및 서버 재빌드 필요");
    }

    void Check_Paradox(const vector<string>& args)
    {
        const auto table = Read_Json("Resource/Paradox/stages.json");
        if (args == vector<string>{"--write"})
        {
            Atomic(BalanceFile, Compile_Balance(table), Disk_Hash(BalanceFile));
        }
        else
        {
            Require(args.empty(), "paradox [--write]");
        }
        Verify_Balance(table);
    }
}
