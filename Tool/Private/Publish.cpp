#include "Cook.h"

#include <atomic>
#include <future>
#include <regex>
#include <thread>

namespace Cook
{
    bool Is_EditorResource(const string& path)
    {
        static const regex shipped(R"(^resource/raid/((sereina|ludis|venus[234]?)/.*|michaela/portrait\.png|hud/[a-z0-9]+\.png)$)", regex::icase);
        string key = path;
        transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) { return static_cast<char>(tolower(ch)); });
        return key.starts_with("resource/raid/") && !regex_match(key, shipped);
    }

    // 파일을 읽는 순서와 목록에 넣는 순서를 분리한다. 앞에서 정한 슬롯 하나는 작업자 한 명만 쓴다.
    Json Hash_Files(vector<string>& paths, const map<string, string>& overrides, const fs::path& root)
    {
        sort(paths.begin(), paths.end());
        vector<string> hashes(paths.size());
        atomic_size_t index{0};
        const auto workers = clamp(thread::hardware_concurrency(), 1u, 4u);
        vector<future<void>> tasks;
        for (unsigned i = 0; i < workers; ++i)
        {
            tasks.push_back(async(launch::async, [&]
            {
                for (;;)
                {
                    const size_t j = index.fetch_add(1, memory_order_relaxed);
                    if (j >= paths.size())
                    {
                        return;
                    }
                    auto value = overrides.find(paths[j]);
                    hashes[j] = value == overrides.end()
                        ? Hash(Read_Bytes(root / fs::u8path(paths[j])))
                        : Hash(value->second);
                }
            }));
        }
        for (auto& task : tasks)
        {
            task.get();
        }
        Json files = Json::array();
        for (size_t i = 0; i < paths.size(); ++i)
        {
            files.push_back({{"path", paths[i]}, {"sha256", hashes[i]}});
        }
        return files;
    }

    string Build_Manifest(const map<string, string>& overrides)
    {
        vector<string> files{
            "Bin/Server.exe", "Data/runtime.json", "Data/effectCatalog.json", "Data/lobby.json",
            "Data/winterActors.json", "Data/uiImages.json", "Bin/Client.exe", "Bin/Chat.exe",
            "Bin/Engine.dll", "Bin/ShaderFiles/Shader_VtxTex.cso", "Bin/Launcher.exe"};
        vector<string> studio{"Bin/ClientEditor.exe", "Bin/Cook.exe"};
        for (const auto& entry : fs::recursive_directory_iterator("Resource"))
        {
            if (entry.is_regular_file())
            {
                const string path = Utf8(entry.path());
                (Is_EditorResource(path) ? studio : files).push_back(path);
            }
        }
        for (const string file : {"Data/soundCatalog.json", "Data/actionSequences.json",
            "Data/actorMotions.json", "Data/weaponLooks.json", "Data/venusStages.json"})
        {
            if (overrides.contains(file) || fs::is_regular_file(file))
            {
                files.push_back(file);
            }
        }

        // 편집 문서는 저장할 때마다 달라지므로 경로만 기록한다. 설치 검사에서는 실행 파일만 고정한다.
        vector<string> documents;
        if (fs::is_regular_file("Tool/Documents/game.json"))
        {
            for (const auto& entry : fs::directory_iterator("Assets"))
            {
                if (entry.path().extension() == ".json" && entry.is_regular_file())
                {
                    studio.push_back(Utf8(entry.path()));
                }
            }
            for (const auto& entry : fs::recursive_directory_iterator("Assets/EffectParts"))
            {
                if (entry.is_regular_file())
                {
                    studio.push_back(Utf8(entry.path()));
                }
            }
            documents = {"Tool/Documents/game.json", "Tool/Documents/actionSequences.json"};
            if (fs::is_regular_file("Tool/Documents/raidActions.json"))
            {
                documents.push_back("Tool/Documents/raidActions.json");
            }
        }
        return Encode({{"version", 1}, {"files", Hash_Files(files, overrides)},
            {"studio", {{"files", Hash_Files(studio, {})}, {"documents", documents}}}});
    }
}
