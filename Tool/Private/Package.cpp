#include "Cook.h"
#include <Windows.h>
#include <iostream>
#include <memory>

namespace Cook
{
    static constexpr const char* Roles[] = {"Server", "Client"};

    static void Check(bool valid, const string& detail)
    {
        Require(valid, "패키지 검사 실패 · " + detail);
    }

    static bool Is_Digest(const string& value)
    {
        return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == string::npos;
    }

    static bool Is_Pattern(const string& path)
    {
        return find(ServerPatterns.begin(), ServerPatterns.end(), path) != ServerPatterns.end();
    }

    static bool Is_Cooked(const string& role, const string& path)
    {
        return path.starts_with("Data/") || (role == "Server" && Is_Pattern(path));
    }

    static vector<string> Required_Files(const string& role)
    {
        if (role == "Server")
        {
            vector<string> paths{"Bin/Server.exe", "Data/runtime.json"};
            paths.insert(paths.end(), ServerPatterns.begin(), ServerPatterns.end());
            return paths;
        }

        vector<string> paths{"Bin/Client.exe", "Bin/Chat.exe", "Bin/Engine.dll", "Bin/ShaderFiles/Shader_VtxTex.cso"};
        for (const auto& file : ClientFiles)
        {
            paths.push_back("Data/" + file);
        }
        return paths;
    }

    // 정션과 심볼릭 링크를 따라가면 제품 목록과 무관한 파일이 섞일 수 있다.
    static DWORD Attributes(const fs::path& path)
    {
        const DWORD flags = GetFileAttributesW(path.c_str());
        Check(flags != INVALID_FILE_ATTRIBUTES && !(flags & FILE_ATTRIBUTE_REPARSE_POINT),
            Utf8(path) + " 링크 또는 특수 파일");
        return flags;
    }

    static fs::path Directory(const fs::path& path)
    {
        Check((Attributes(path) & FILE_ATTRIBUTE_DIRECTORY) != 0, Utf8(path) + " 폴더 또는 링크 확인");
        return fs::canonical(path);
    }

    static string File_Hash(const fs::path& path)
    {
        Check(!(Attributes(path) & FILE_ATTRIBUTE_DIRECTORY), Utf8(path) + " 일반 파일 필요");
        return Hash(Read_Bytes(path));
    }

    static vector<string> Files_Under(const fs::path& root, const string& prefix = {})
    {
        vector<string> files;
        for (const auto& entry : fs::recursive_directory_iterator(root))
        {
            if (!(Attributes(entry.path()) & FILE_ATTRIBUTE_DIRECTORY))
            {
                files.push_back(prefix + Utf8(entry.path().lexically_relative(root)));
            }
        }
        return files;
    }

    static Json Read_Inputs()
    {
        auto resources = Files_Under(Directory("Resource"), "Resource/");
        erase_if(resources, [](const auto& path) { return Is_EditorResource(path) || Is_Pattern(path); });
        Check(!resources.empty(), "빈 Resource");

        auto inputs = Json::object();
        for (const string role : Roles)
        {
            auto paths = Required_Files(role);
            for (const auto& path : paths)
            {
                Check(!(Attributes(path) & FILE_ATTRIBUTE_DIRECTORY), path + " 일반 파일 필요");
            }
            if (role == "Client")
            {
                paths.insert(paths.end(), resources.begin(), resources.end());
            }
            inputs[role] = Hash_Files(paths, {});
        }
        return inputs;
    }

    // 서버 실행본에는 화면용 필드가 빠진다. 서버 외의 역할별 사본은 원본과 일치해야 한다.
    static string Read_Receipt(Json& inputs)
    {
        const auto receipt = Read_Json("Cooked/receipt.json");
        const auto& files = receipt.at("files");
        Check(receipt.at("version") == 1 && files.is_object() &&
            receipt.at("revision") == Hash(Encode(files)), "Cooked/receipt.json");

        size_t count = 0;
        for (const string role : Roles)
        {
            for (auto& file : inputs.at(role))
            {
                const string path = file.at("path");
                if (!Is_Cooked(role, path))
                {
                    continue;
                }

                const auto source = "Cooked/" + role + "/" + path;
                const auto sha = File_Hash(source);
                Check(files.contains(source) && files.at(source) == sha, source + " 영수증과 불일치");
                if (role == "Client" || Is_Pattern(path))
                {
                    Check(file.at("sha256") == sha, source + " 제품 데이터 변경");
                }
                file["sha256"] = sha;
                ++count;
            }
        }
        Check(files.size() == count, "Cooked 파일 목록");
        return receipt.at("revision").get<string>();
    }

    struct RELEASE
    {
        map<string, string> documents;
        Json current;
    };

    static RELEASE Describe(const string& cookedRevision, const Json& inputs)
    {
        RELEASE release;
        auto manifests = Json::object();
        for (const string role : Roles)
        {
            auto& document = release.documents[role];
            document = Encode({{"version", 1}, {"role", role}, {"cookedRevision", cookedRevision},
                {"files", inputs.at(role)}});
            manifests[role] = Hash(document);
        }

        // 같은 전투 데이터로 빌드한 두 버전도 바이너리나 리소스가 바뀌면 별도로 보관한다.
        release.current = {{"version", 1}, {"cookedRevision", cookedRevision}, {"manifests", manifests}};
        const auto revision = Hash(Encode(release.current));
        release.current["revision"] = revision;
        return release;
    }

    // 보관본 자체로 파일 목록을 다시 만든다. 원래의 Resource나 Cooked가 사라져도 검사가 가능하다.
    static Json Inspect(const fs::path& folder, const string& revision)
    {
        Check(Is_Digest(revision), "버전 번호");
        set<string> entries;
        for (const auto& entry : fs::directory_iterator(folder))
        {
            entries.insert(Utf8(entry.path().filename()));
        }
        Check(entries == set<string>{"Client", "Server"}, "역할 폴더");
        auto inputs = Json::object();
        string cookedRevision;
        bool legacyServer = false;
        for (const string role : Roles)
        {
            const auto root = Directory(folder / role);
            auto files = Files_Under(root);
            erase(files, "Manifest.json");
            const set<string> names(files.begin(), files.end());

            auto required = Required_Files(role);
            if (role == "Server" && none_of(files.begin(), files.end(), Is_Pattern))
            {
                legacyServer = true;
                erase_if(required, Is_Pattern);
            }
            if (role == "Client" && legacyServer && !names.contains("Data/weaponLooks.json") &&
                !names.contains("Data/venusStages.json"))
            {
                erase(required, "Data/weaponLooks.json");
                erase(required, "Data/venusStages.json");
            }

            for (const auto& path : required)
            {
                Check(names.contains(path), role + " 필수 파일 누락");
            }
            for (const auto& path : files)
            {
                Check(find(required.begin(), required.end(), path) != required.end() ||
                    (role == "Client" && path.starts_with("Resource/") && !Is_EditorResource(path) && !Is_Pattern(path)),
                    role + " 배포 대상 외 파일");
            }
            Check(role != "Client" || files.size() > required.size(), "빈 Resource");
            inputs[role] = Hash_Files(files, {}, root);

            const auto document = Read_Json(root / "Manifest.json");
            if (role == "Server")
            {
                cookedRevision = document.at("cookedRevision").get<string>();
            }
            Check(Is_Digest(cookedRevision) && document.at("cookedRevision") == cookedRevision, role + " Cook 버전");
        }

        const auto release = Describe(cookedRevision, inputs);
        for (const string role : Roles)
        {
            Check(File_Hash(folder / role / "Manifest.json") == Hash(release.documents.at(role)), role + " Manifest.json");
        }
        Check(release.current.at("revision") == revision, "제품 버전 불일치");
        return release.current;
    }

    static void Check_Server(const fs::path& folder)
    {
        // --data를 생략해 설치본의 기본 위치에서 서버가 직접 카탈로그를 읽도록 한다.
        const auto root = folder / "Server";
        const auto server = root / "Bin/Server.exe";
        auto command = L"\"" + server.wstring() + L"\" --check-catalog";

        SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        HANDLE readPipe{}, writePipe{};
        Check(CreatePipe(&readPipe, &writePipe, &sa, 65536) != FALSE, "서버 검사 출력 준비");
        using Handle = unique_ptr<void, decltype(&CloseHandle)>;
        Handle input(readPipe, CloseHandle);
        Handle output(writePipe, CloseHandle);
        Check(SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0) != FALSE, "출력 읽기 설정");

        const HANDLE nullFile = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        Check(nullFile != INVALID_HANDLE_VALUE, "표준 입력 설정");
        Handle empty(nullFile, CloseHandle);
        STARTUPINFOW start{};
        start.cb = sizeof(start);
        start.dwFlags = STARTF_USESTDHANDLES;
        start.hStdInput = nullFile;
        start.hStdOutput = writePipe;
        start.hStdError = nullFile;
        PROCESS_INFORMATION process{};
        Check(CreateProcessW(server.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
            nullptr, root.c_str(), &start, &process) != FALSE, "Server.exe 실행");
        Handle worker(process.hProcess, CloseHandle);
        CloseHandle(process.hThread);
        output.reset();

        if (WaitForSingleObject(worker.get(), 30000) != WAIT_OBJECT_0)
        {
            TerminateProcess(worker.get(), EXIT_FAILURE);
            WaitForSingleObject(worker.get(), 5000);
            throw runtime_error("패키지 검사 실패 · 서버 검사 시간 초과");
        }

        DWORD code = 1, count = 0;
        char line[128]{};
        Check(GetExitCodeProcess(worker.get(), &code) && code == 0 &&
            ReadFile(input.get(), line, sizeof(line), &count, nullptr) &&
            string_view(line, count).starts_with("CATALOG OK "), "Server.exe --check-catalog");
    }

    static Json Verify_Package(const vector<string>& args)
    {
        const auto root = Directory("Packages");
        const auto pointer = root / "current.json";
        const bool current = args.size() == 1;
        const auto id = current ? Read_Json(pointer).at("revision").get<string>() : args[1];
        Check(Is_Digest(id), "버전 번호");
        const auto folder = Directory(root / id);
        const auto description = Inspect(folder, id);
        if (current)
        {
            Check(File_Hash(pointer) == Hash(Encode(description)), "current.json");
        }
        Check_Server(folder);
        return description;
    }

    static void Write_Stage(const fs::path& stage, const Json& inputs, const RELEASE& release)
    {
        for (const string role : Roles)
        {
            for (const auto& file : inputs.at(role))
            {
                const string path = file.at("path");
                const auto relative = fs::u8path(path);
                const auto source = Is_Cooked(role, path) ? fs::path("Cooked") / role / relative : relative;
                const auto target = stage / role / relative;
                fs::create_directories(target.parent_path());
                fs::copy_file(source, target, fs::copy_options::none);
            }
            Write_Bytes(stage / role / "Manifest.json", release.documents.at(role));
        }
    }

    static Json Package_Release()
    {
        fs::create_directories("Packages");
        const auto root = Directory("Packages");
        const auto pointer = root / "current.json";
        const auto previous = Disk_Hash(pointer);
        auto inputs = Read_Inputs();
        const auto initial = Hash(Encode(inputs));

        Studio_Store("stage-release", {});
        const auto receiptHash = File_Hash("Cooked/receipt.json");
        const auto cookedRevision = Read_Receipt(inputs);
        const auto release = Describe(cookedRevision, inputs);
        const string revision = release.current.at("revision");
        const auto target = root / revision;
        const auto stage = root / (".staging-" + Unique_Id());
        bool created = false;

        try
        {
            const bool reuse = fs::exists(target);
            if (!reuse)
            {
                Check(fs::create_directory(stage), "임시 폴더 생성");
                created = true;
                Write_Stage(stage, inputs, release);
            }

            const auto candidate = Directory(reuse ? target : stage);
            Inspect(candidate, revision);
            Check_Server(candidate);
            Check(Hash(Encode(Read_Inputs())) == initial, "패키지 작성 중 원본 변경");
            Check(Read_Receipt(inputs) == cookedRevision && File_Hash("Cooked/receipt.json") == receiptHash,
                "패키지 작성 중 Cook 변경");
            Check(Disk_Hash(pointer) == previous, "다른 패키지가 먼저 배포되었습니다.");

            if (!reuse)
            {
                Check(candidate.parent_path() == root && candidate == stage && target.parent_path() == root, "게시 경로");
                Check(MoveFileW(candidate.c_str(), target.c_str()) != FALSE, "새 패키지 게시");
                created = false;
            }

            // 완성된 버전 폴더를 덮어쓰지 않고 현재 버전을 가리키는 파일만 마지막에 교체한다.
            const auto bytes = Encode(release.current);
            if (previous != Hash(bytes))
            {
                Atomic(pointer, bytes, previous);
            }
            return release.current;
        }
        catch (...)
        {
            if (created && fs::exists(stage))
            {
                const auto path = Directory(stage);
                Check(path.parent_path() == root && path == stage && Utf8(path.filename()).starts_with(".staging-"),
                    "임시 폴더 정리 경로");
                // 정션이 생긴 폴더라면 정리를 멈추고 보존한다.
                Files_Under(path);
                fs::remove_all(path);
            }
            throw;
        }
    }

    void Package(const vector<string>& args)
    {
        Check(args.empty() || (args.front() == "--verify" && args.size() <= 2),
            "Cook.exe package [--verify [revision]]");
        const auto release = args.empty() ? Package_Release() : Verify_Package(args);
        Json result{{"ok", true}};
        result.update(release);
        cout << result.dump() << '\n';
    }
}
