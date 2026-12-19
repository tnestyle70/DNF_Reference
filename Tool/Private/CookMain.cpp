#include "Cook.h"

#include <iostream>

namespace Cook
{
    static void Run(const string& command, const vector<string>& args)
    {
        if (command == "package")
        {
            Package(args);
        }
        else if (command == "paradox")
        {
            Check_Paradox(args);
        }
        else if (command == "venus")
        {
            Venus_Patterns(args);
        }
        else if (command == "raid")
        {
            Raid_Patterns(args);
        }
        else if (command == "verify")
        {
            Verify_ResourceSources(args);
        }
        else if (command == "add-skills")
        {
            Add_SkillActions(args);
        }
        else if (command == "review")
        {
            Review_SkillFrames(args);
        }
        else if (command == "compare")
        {
            Require(args.size() == 2, "compare <편집 후보> <원본>");
            const auto a = Validate(fs::u8path(args[0]));
            const auto b = Validate(fs::u8path(args[1]));
            Require(nlohmann::json(a) == nlohmann::json(b), "게임 문서의 값이 달라졌습니다.");
        }
        else
        {
            // 편집기가 표준 출력 한 건을 읽어 다음 저장에 쓸 리비전을 갱신한다.
            cout << Studio_Store(command == "publish" ? "cook" : command, args).dump() << '\n';
        }
    }
}

int wmain(int argc, wchar_t** argv)
{
    using namespace Cook;
    try
    {
        Require(argc >= 2, "Cook.exe recover | save | publish | check | manifest | stage-release | package | paradox | venus | raid | verify | add-skills | review | compare");
        vector<string> args;
        for (int i = 2; i < argc; ++i)
        {
            args.push_back(Utf8(fs::path(argv[i])));
        }
        Run(Utf8(fs::path(argv[1])), args);
        return EXIT_SUCCESS;
    }
    catch (const exception& error)
    {
        cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
