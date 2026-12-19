#pragma once

#include <nlohmann/json.hpp>
#include <filesystem>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

// 편집 문서와 실행 데이터를 연결하는 오프라인 도구다. 게임과 서버는 Cook을 링크하지 않는다.
namespace Cook
{
    using namespace std;
    namespace fs = std::filesystem;
    using Json = nlohmann::ordered_json;
    inline const vector<string> ClientFiles{
        "runtime.json", "actionSequences.json", "actorMotions.json", "weaponLooks.json", "venusStages.json",
        "effectCatalog.json", "lobby.json", "soundCatalog.json", "uiImages.json", "winterActors.json"};
    inline const vector<string> ServerPatterns{
        "Resource/Paradox/Vanitas/front.json", "Resource/Paradox/Vanitas/scatter.json"};

    void Require(bool ok, const string& message);
    string Read_Bytes(const fs::path& path);
    void Write_Bytes(const fs::path& path, const string& bytes);
    Json Read_Json(const fs::path& path);
    string Encode(const Json& document);
    string Hash(const string& bytes);
    string Disk_Hash(const fs::path& path);
    string Unique_Id();
    void Atomic(const fs::path& path, const string& bytes, const string& expected = {});
    string Utf8(const fs::path& path);

    Json Cast_Timing(int slot);
    int Read_LogicDuration(const Json& pattern, int period, const string& label);
    map<string, Json> Read_EffectCatalog(const fs::path& resourceRoot);
    void Validate_Bindings(const Json& game, const fs::path& resourceRoot);
    Json Load_Catalog(const fs::path& file);
    Json Validate(const fs::path& file, const fs::path& effectDir = "Resource/Effect");
    void Validate_Logic(const Json& book, const Json& game, const Json* drafts = nullptr);
    Json Validate_AndBakeActions(const Json& book, const Json& game, bool strictCook);

    bool Is_EditorResource(const string& path);
    Json Hash_Files(vector<string>& paths, const map<string,string>& overrides, const fs::path& root = {});
    string Build_Manifest(const map<string, string>& overrides = {});
    Json Studio_Store(const string& mode, const vector<string>& args);
    void Package(const vector<string>& args);
    void Verify_ResourceSources(const vector<string>& args);
    void Add_SkillActions(const vector<string>& args);
    void Check_Paradox(const vector<string>& args);
    void Verify_Balance(const Json& table);
    void Raid_Patterns(const vector<string>& args);
    void Venus_Patterns(const vector<string>& args);
    void Review_SkillFrames(const vector<string>& args);
}
