#include "Studio.h"
#include "Resources.h"
#include "Sequence.h"
#include "EffectShowcase.h"
#include "RaidActions.h"
#include "RaidResources.h"
#include "MapData.h"
#include "Texture.h"
#include <windows.h>
#include <bcrypt.h>
#include <wincodec.h>

NS_BEGIN(DnfStudio)

static string ReadBytes(const fs::path& path)
{
	ifstream file(path, ios::binary);

	if (!file)
	{
		throw runtime_error("파일 읽기 실패: " + path.string());
	}

	ostringstream bytes;
	bytes << file.rdbuf();

	if (file.bad())
	{
		throw runtime_error("파일 읽기 중 오류");
	}

	return bytes.str();
}

static string Sha(const string& bytes)
{
	BCRYPT_ALG_HANDLE provider = nullptr;

	if (BCryptOpenAlgorithmProvider(&provider, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
	{
		throw runtime_error("SHA256 초기화 실패");
	}

	unsigned char digest[32]{};
	const auto result = BCryptHash(provider, nullptr, 0, (PUCHAR)bytes.data(), static_cast<ULONG>(bytes.size()),
								   digest, sizeof(digest));

	BCryptCloseAlgorithmProvider(provider, 0);

	if (result < 0)
	{
		throw runtime_error("SHA256 계산 실패");
	}

	ostringstream out;

	for (auto value : digest)
	{
		out << setw(2) << setfill('0') << hex << int(value);
	}

	return out.str();
}

static bool RunStore(Studio&, STORE_COMMAND command);

void Studio::SelectAsset(const string& id)
{
	selectedAsset = id;
}

// 통합 리소스와 Map Tool은 제품 CTexture의 디코더를 함께 사용한다.
// 목록에는 경로만 둔다. 처음 펼칠 때 생성하고 이번 문서가 열린 동안 SRV의 참조 한 개를 보관한다.
ID3D11ShaderResourceView* Studio::Texture(const string& path)
{
	if (!device || path.empty())
	{
		return nullptr;
	}

	const auto cached = textures.find(path);

	if (cached != textures.end())
	{
		return cached->second.Get();
	}

	fs::path file = Path_FromUtf8(path);

	if (file.has_root_path() || file.lexically_normal() != file || *file.begin() == "..")
	{
		return nullptr;
	}

	if (path.starts_with("Source/Dungeon/") || path.starts_with("Source/Town/"))
	{
		file = fs::path("../DNF/Assets") / Path_FromUtf8(path.substr(7));
	}
	else if (!path.starts_with("Assets/EffectParts/"))
	{
		file = fs::path("Resource") / file;
	}

	// WIC 해석과 초기 데이터로 SRV를 만드는 데는 장치만 필요하다. 로비 작업은 즉시 컨텍스트에 접근하지 않는다.
	auto image = Engine::CTexture::Create(device, nullptr, file.wstring(), 1);

	if (!image)
	{
		status = "미리보기 텍스처 로드 실패 · " + path;
		return nullptr;
	}

	ComPtr<ID3D11ShaderResourceView> view = image->Get_ResourceView(0);

	return textures.emplace(path, move(view)).first->second.Get();
}

static fs::path Cook_Executable()
{
	wchar_t path[32768]{};
	const auto length = GetModuleFileNameW(nullptr, path, 32768);
	if (!length || length >= 32768)
	{
		throw runtime_error("편집기의 실행 경로를 확인할 수 없습니다.");
	}

	// Debug와 Release 모두 같은 폴더에 설치한 게시기를 사용한다.
	auto cooker = fs::path(path).parent_path() / L"Cook.exe";
	if (!fs::is_regular_file(cooker))
	{
		throw runtime_error("편집기 옆에 Cook.exe가 없습니다. Cook 프로젝트를 빌드하세요.");
	}
	return cooker;
}

static void WriteDoc(const fs::path& file, const Json& doc)
{
	ofstream out(file, ios::binary | ios::trunc);
	out << doc.dump(2) << '\n';
	out.close();

	if (!out)
	{
		throw runtime_error("저장 후보를 쓸 수 없습니다.");
	}
}

// 실행마다 다른 후보 폴더를 만든다. C++은 화면의 사본을 보관하고 파일 교체와 실패 복구는
// Cook.exe 한 곳에 맡긴다. 저장 도중 다른 편집자가 먼저 쓴 리비전이면 기존 화면과 수정 표시를 남긴다.
static bool RunStore(Studio& studio, STORE_COMMAND command)
{
	const auto work =
		fs::path("Tool/Work") / (to_string(GetCurrentProcessId()) + "-" + to_string(GetTickCount64()));
	bool created = false;

	try
	{
		fs::create_directories("Tool/Work");

		if (!fs::create_directory(work))
		{
			throw runtime_error("저장 작업 폴더가 이미 사용 중입니다.");
		}

		created = true;

		const auto cooker = Cook_Executable();
		wstring args = L"\"" + cooker.wstring() + L"\" ";

		if (command == STORE_COMMAND::RECOVER)
		{
			args += L"recover";
		}
		else if (command == STORE_COMMAND::COOK)
		{
			args += L"publish";
		}
		else
		{
			WriteDoc(work / "game.json", studio.game);
			WriteDoc(work / "actions.json", studio.actions);
			args +=
				L"save \"" + (work / "game.json").wstring() + L"\" \"" + (work / "actions.json").wstring() + L"\"";
		}

		if (command != STORE_COMMAND::RECOVER)
		{
			for (const auto& hash : {studio.gameHash, studio.actionsHash})
			{
				args += L" " + wstring(hash.begin(), hash.end());
			}
		}

		if (command == STORE_COMMAND::SAVE && studio.dirtyRaids)
		{
			// 액션 문서의 Logic 정의와 이 정의를 쓰는 초안을 한 복구 기록에 넣는다.
			Validate_RaidDocument(studio, studio.raidActions);
			WriteDoc(work / "raids.json", studio.raidActions);
			args += L" \"" + (work / "raids.json").wstring() + L"\" " +
				wstring(studio.raidRevision.begin(), studio.raidRevision.end());
		}

		if (command == STORE_COMMAND::COOK)
		{
			for (const auto& hash : {studio.runtimeGameHash, studio.runtimeActionsHash})
			{
				args += L" " + wstring(hash.begin(), hash.end());
			}
		}

		SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
		HANDLE log = CreateFileW((work / "result.txt").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_NEW,
								 FILE_ATTRIBUTE_NORMAL, nullptr);

		if (log == INVALID_HANDLE_VALUE)
		{
			throw runtime_error("작업 결과 파일 열기 실패");
		}

		STARTUPINFOW start{};
		start.cb = sizeof(start);
		start.dwFlags = STARTF_USESTDHANDLES;
		start.hStdOutput = start.hStdError = log;
		start.hStdInput =
			CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
		PROCESS_INFORMATION pi{};
		BOOL started = CreateProcessW(cooker.c_str(), args.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
									  nullptr, &start, &pi);

		CloseHandle(log);

		if (start.hStdInput != INVALID_HANDLE_VALUE)
		{
			CloseHandle(start.hStdInput);
		}

		if (!started)
		{
			throw runtime_error("저장·Cook 프로세스를 시작할 수 없습니다.");
		}

		CloseHandle(pi.hThread);
		WaitForSingleObject(pi.hProcess, INFINITE);
		DWORD code = 1;

		GetExitCodeProcess(pi.hProcess, &code);
		CloseHandle(pi.hProcess);

		const auto bytes = ReadBytes(work / "result.txt");

		if (code)
		{
			throw runtime_error(bytes);
		}

		auto revisions = Json::parse(bytes);
		studio.gameHash = revisions.at("game");
		studio.actionsHash = revisions.at("actions");
		if (command == STORE_COMMAND::SAVE && studio.dirtyRaids)
		{
			studio.raidRevision = revisions.at("raidDrafts");
			studio.dirtyRaids = false;
		}

		// 저작본 저장으로 다른 편집기가 만든 런타임 리비전을 승인하지 않는다.
		if (command != STORE_COMMAND::SAVE)
		{
			studio.runtimeGameHash = revisions.at("runtimeGame");
			studio.runtimeActionsHash = revisions.at("runtimeActions");
		}

		studio.dirtyGame = studio.dirtyActions = false;
		studio.status =
			command == STORE_COMMAND::COOK ? "Cook 완료 · 다음 클라이언트와 서버 시작 시 읽습니다." : "저작 문서를 저장했습니다.";

		for (const auto* name : {"game.json", "actions.json", "raids.json", "result.txt"})
		{
			fs::remove(work / name);
		}

		fs::remove(work);
		return true;
	}
	catch (const exception& e)
	{
		studio.status = e.what();

		if (!created)
		{
			return false;
		}

		for (const auto* name : {"game.json", "actions.json", "raids.json", "result.txt"})
		{
			error_code ec;
			fs::remove(work / name, ec);
		}

		error_code ec;
		fs::remove(work, ec);
		return false;
	}
}

bool Studio::Save()
{
	try
	{
		auto Edited = Edited_VenusActions(*this);
		if (!Edited.empty())
		{
			actions["venusActions"] = move(Edited);
		}
		else
		{
			actions.erase("venusActions");
		}

		string reason;
		if (!CheckSequence(*this, reason))
		{
			status = reason;
			return false;
		}
	}
	catch (const exception& error)
	{
		status = error.what();
		return false;
	}

	return RunStore(*this, STORE_COMMAND::SAVE);
}

bool Studio::Cook()
{
	if ((dirtyActions || dirtyGame || dirtyRaids) && !Save())
	{
		return false;
	}

	return RunStore(*this, STORE_COMMAND::COOK);
}

void Studio::Load()
{
	auto documents = Prepare_Documents();
	Adopt_Documents(*documents);
}

unique_ptr<Studio> Studio::Prepare_Documents()
{
	// 같은 바이트에서 파싱과 리비전 계산을 끝낸 뒤 문서 전체를 교체한다.
	auto documents = make_unique<Studio>();
	auto& staged = *documents;

	if (!RunStore(staged, STORE_COMMAND::RECOVER))
	{
		throw runtime_error(staged.status);
	}

	const auto gameBytes = ReadBytes("Tool/Documents/game.json"),
			   actionBytes = ReadBytes("Tool/Documents/actionSequences.json");

	if (Sha(gameBytes) != staged.gameHash || Sha(actionBytes) != staged.actionsHash)
	{
		throw runtime_error("다른 편집기가 문서를 저장했습니다. 다시 열어주세요.");
	}

	staged.game = Json::parse(gameBytes);
	staged.actions = Json::parse(actionBytes);

	// 편집 화면을 교체하기 전, 제품 Client와 Server가 공유하는 행 길이와 통행 문자 계약을 검사한다.
	(void)Shared::Read_MapRows(staged.game.at("maps"));
	staged.effects = Json::parse(ReadBytes("Data/effectCatalog.json"));

	staged.raids = LoadRaidResources();
	BuildAssets(staged);
	string error;

	if (!CheckResources(staged, error) || !CheckSequence(staged, error))
	{
		throw runtime_error(error);
	}

	LoadRaidActions(staged);
	// 첫 스킬의 클릭 프레임에 전 직업 재생 표를 파싱하지 않도록 문서와 함께 준비한다.
	(void)Prime_Showcase(staged);
	staged.raidRevision = staged.raidRevision.empty() ? "missing" : Sha(staged.raidRevision);
	staged.venusActions = staged.actions.value("venusActions", Json::object());
	return documents;
}

void Studio::Adopt_Documents(Studio& staged)
{
	raids.swap(staged.raids);
	raidActions.swap(staged.raidActions);
	raidRevision.swap(staged.raidRevision);
	dirtyRaids = false;
	game.swap(staged.game);
	venusActions.swap(staged.venusActions);
	actions.swap(staged.actions);
	effects.swap(staged.effects);
	assets.swap(staged.assets);
	resourceIndex.swap(staged.resourceIndex);
	gameHash.swap(staged.gameHash);
	actionsHash.swap(staged.actionsHash);
	runtimeGameHash.swap(staged.runtimeGameHash);
	runtimeActionsHash.swap(staged.runtimeActionsHash);
	textures.swap(staged.textures);
	itemWorkbench.reset();
	dirtyGame = dirtyActions = false;
	status = "저작 문서를 열었습니다.";
}

NS_END
