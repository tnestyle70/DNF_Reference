#include "Effect.h"
#include "PlayerJob.h"
#include "Sprite.h"

NS_BEGIN(Client)

// 수련장 세 직업이 공통으로 쓰는 일반기다. 각성기와 H는 직업별로 별도 등록한다.
static constexpr const char* g_PracticeKeys[]{"q", "w", "e", "r", "t", "y", "a", "s", "d", "f", "g"};

static json Read_CombatData(const filesystem::path& File)
{
	ifstream Input(File, ios::binary);

	if (!Input)
	{
		throw runtime_error("이펙트 자료 열기 실패 " + File.filename().string());
	}

	return json::parse(Input);
}

// PNG의 IHDR에는 큰 자리 바이트부터 폭과 높이가 저장된다. 픽셀 디코딩은 Prepare에서
// 사용할 텍스처 형식이 정해진 뒤에 하므로, 여기서는 원본의 첫 24바이트만 읽는다.
static unsigned Read_PngDimension(const uint8_t* pBytes)
{
	const unsigned iValue =
		(unsigned(pBytes[0]) << 24) | (unsigned(pBytes[1]) << 16) | (unsigned(pBytes[2]) << 8) | unsigned(pBytes[3]);

	if (iValue == 0 || iValue > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
	{
		throw runtime_error("이펙트 PNG 크기 범위 초과");
	}

	return iValue;
}

static Engine::float2_t Atlas_Size(const filesystem::path& File)
{
	ifstream Input(File, ios::binary);
	array<uint8_t, 24> Header{};
	constexpr array<uint8_t, 8> Signature{137, 80, 78, 71, 13, 10, 26, 10};

	if (!Input.read(reinterpret_cast<char*>(Header.data()), Header.size()) ||
		!equal(Signature.begin(), Signature.end(), Header.begin()) ||
		string_view(reinterpret_cast<const char*>(Header.data() + 12), 4) != "IHDR")
	{
		throw runtime_error("이펙트 PNG 헤더 오류 " + File.filename().string());
	}

	const unsigned iWidth = Read_PngDimension(Header.data() + 16);
	const unsigned iHeight = Read_PngDimension(Header.data() + 20);

	return {f32_t(iWidth), f32_t(iHeight)};
}

// rect와 nativeExtent를 정수로 변환하기 전에 검사한다. 소수점이 잘리거나 큰 정수가
// 작은 값으로 바뀌면 원래 지정하지 않은 이웃 프레임을 읽을 수 있다.
static void Check_Pixels(const json& Values, size_t iCount, int iMin, int iMax)
{
	if (!Values.is_array() || Values.size() != iCount)
	{
		throw runtime_error("이펙트 픽셀 좌표 개수 오류");
	}

	for (const auto& Value : Values)
	{
		if (!Value.is_number_integer() || Value < iMin || Value > iMax)
		{
			throw runtime_error("이펙트 픽셀 좌표 범위 오류");
		}
	}
}

static EFFECT_FRAME Read_Frame(const json& Frame, Engine::float2_t vSheetSize)
{
	const auto& Rect = Frame.at("rect");

	Check_Pixels(Rect, 4, 0, D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION);

	const auto [x, y, w, h] = Rect.get<array<f32_t, 4>>();

	if (w < 1 || h < 1 || x + w > vSheetSize.x || y + h > vSheetSize.y)
	{
		throw runtime_error("이펙트 프레임이 PNG 범위를 벗어났습니다.");
	}

	// 반전 시작점도 원본 픽셀에서 계산한다. 정규화한 두 값을 더하면 반올림 차이로
	// 이웃 칸을 읽을 수 있어 캐릭터와 동일한 Atlas_UV를 사용한다.
	const Engine::SPRITE_RECT Source{x, y, w, h};
	EFFECT_FRAME Result{};
	Result.vNormal = CSprite::Atlas_UV(Source, vSheetSize, false);
	Result.vMirrored = CSprite::Atlas_UV(Source, vSheetSize, true);

	return Result;
}

static void Read_ClipOptions(const json& Row, const string& strID, EFFECT_CLIP& Clip)
{
	// 이전 카탈로그에 blend가 없으면 일반 알파 합성이다. 알려지지 않은 이름은 오타일 수 있다.
	const auto strBlend = Row.value("blend", "alpha");

	if (strBlend == "additive")
	{
		Clip.ePass = Engine::VTXTEX_PASS::ADDITIVE;
	}
	else if (strBlend != "alpha")
	{
		throw runtime_error("지원하지 않는 이펙트 합성 방식 " + strID);
	}

	// 원본 크기가 없는 클립은 0을 유지한다. Combat_Clip이 기본 140픽셀을 적용한다.
	if (Row.contains("nativeExtent"))
	{
		const auto& Extent = Row.at("nativeExtent");

		Check_Pixels(Extent, 2, 1, 8192);

		const auto [fWidth, fHeight] = Extent.get<array<f32_t, 2>>();
		Clip.vNativeExtent = {fWidth, fHeight};
	}

	// 압축본은 두 컷인에서만 같은 프레임 배치를 보장한다. 경로와 형식이 다르면 문서 오류다.
	// 유효한 압축본을 장치가 읽지 못하는 경우는 Prepare에서 PNG로 대체한다.
	if (!Row.contains("bc7"))
	{
		return;
	}

	const auto& Compressed = Row.at("bc7");
	const string strPath = "BC7/" + strID + ".dds";
	const bool_t bCutIn = strID == "neo" || strID == "awakening";
	const bool_t bFormat = Compressed.at("format") == "BC7_UNORM" && Compressed.at("mipLevels") == 1;

	if (!bCutIn || !bFormat || Compressed.at("atlas") != strPath)
	{
		throw runtime_error("이펙트 BC7 표기 오류 " + strID);
	}

	Clip.CompressedAtlas = strPath;
}

static optional<CUE_KIND> Read_CueKind(const string& strAction, const json& Track)
{
	// 일반 전투의 그림은 서버가 보낸 시전·패턴으로 정한다. 모든 액션에서 소리만 읽고,
	// 로컬 진 각성의 고정 화면에 한해 시퀀서의 그림 트랙도 사용한다.
	const auto& strKind = Track.at("kind").get_ref<const string&>();

	if (strKind == "sound")
	{
		return CUE_KIND::SOUND;
	}

	if (strAction != "breaker.neo")
	{
		return nullopt;
	}

	if (strKind == "scene" && Track.value("role", "") == "backdrop")
	{
		return CUE_KIND::BACKDROP;
	}

	if (strKind == "effect")
	{
		return CUE_KIND::EFFECT;
	}

	if (strKind == "cinematic")
	{
		return CUE_KIND::CINEMATIC;
	}

	return nullopt;
}

static bool_t Is_CueFile(const string& strAsset, string_view Folder, string_view Extension)
{
	// 파일 이름 하나만 허용한다. 하위 폴더, 상위 경로, 드라이브 이름은 저작 형식에 없다.
	if (!strAsset.starts_with(Folder) || !strAsset.ends_with(Extension))
	{
		return false;
	}

	const auto Name = string_view(strAsset).substr(Folder.size());

	return Name.size() > Extension.size() && Name.find_first_of("/\\:") == string_view::npos &&
		   Name.find("..") == string_view::npos;
}

static ACTION_CUE Read_Cue(const json& Track, CUE_KIND eKind)
{
	ACTION_CUE Cue{};
	Cue.eKind = eKind;
	Track.at("id").get_to(Cue.strID);
	Track.at("asset").get_to(Cue.strAsset);
	Track.at("start").get_to(Cue.fStartTick);
	Track.at("end").get_to(Cue.fEndTick);

	const f32_t fSize = Track.at("size").get<f32_t>();
	const f32_t fX = Track.at("x").get<f32_t>();
	const f32_t fY = Track.at("y").get<f32_t>();

	if (!(Cue.fStartTick >= 0 && Cue.fEndTick > Cue.fStartTick && fSize > 0))
	{
		throw runtime_error("이펙트 트랙 시각 또는 크기 오류 " + Cue.strID);
	}

	// 편집기 640×360의 중심점을 1280×720 캔버스의 왼쪽 위로 옮긴다.
	// 스킬은 정사각형, 배경과 컷인은 16:9다. 소리도 같은 문서 형식이지만 위치는 재생에 쓰지 않는다.
	constexpr f32_t fScale = g_iCanvasSizeX / 640.f;
	const f32_t fWidth = fSize * fScale;
	const f32_t fHeight = eKind == CUE_KIND::EFFECT ? fWidth : fWidth * 9 / 16;
	Cue.CanvasRect = {fX * fScale - fWidth * .5f, fY * fScale - fHeight * .5f, fWidth, fHeight};

	return Cue;
}

HRESULT CEffect::Load(const filesystem::path& root, bool_t bSound)
{
	try
	{
		const auto File = root / L"Data/actionSequences.json";
		const auto Runtime = Read_CombatData(root / L"Data/runtime.json");

		// 파일이 없는 구형 게시본에서만 빈 목록을 쓴다. 파일 내용이 null인 경우는 읽기 실패다.
		const auto Actions = filesystem::is_regular_file(File) ? Read_CombatData(File) :
							 json{{"version", 1}, {"actions", json::array()}};

		return Load(root, bSound, Runtime, Actions);
	}
	catch (const exception& Error)
	{
		OutputDebugStringA(Error.what());
		return E_INVALIDARG;
	}
}

HRESULT CEffect::Load(const filesystem::path& root, bool_t bSound, const json& Runtime, const json& Actions)
{
	// Ready_World에서 레벨 진입 시 호출한다. 액션은 앞에서 읽은 클립 ID를 참조한다.
	// 새 문서 중 하나라도 실패하면 지역 객체만 폐기하고 이전 표와 재생 중인 소리는 유지한다.
	try
	{
		CEffect Next;
		Next.m_Root = root;
		Next.m_bSound = bSound;
		Next.Read_Clips();
		Next.Read_CombatSettings(Runtime);
		Next.Read_SkillSounds("tracks.json");

		for (const string strJob : {"breaker", "ghostblade", "weaponmaster"})
		{
			set<string> IDs;

			for (const auto* pKey : g_PracticeKeys)
			{
				IDs.emplace(strJob + ".practice." + pKey);
			}

			IDs.emplace(strJob + ".practice.ctrl");

			if (strJob == "breaker")
			{
				IDs.emplace("breaker.practice.alt");
			}

			Next.Read_SkillSounds(strJob + ".practice.json", IDs);
		}

		Next.Read_Actions(Actions);
		Next.Read_Replays();
		Next.Read_BossSounds();
		Stop();
		*this = move(Next);
		return S_OK;
	}
	catch (const exception& Error)
	{
		OutputDebugStringA(Error.what());
		return E_INVALIDARG;
	}
}

HRESULT CEffect::Prepare(CSpriteAsset& assets, bool_t bUseCompressed, const Shared::S2C_STATE& State) const
{
	const bool_t bDuel = State.map == "arena";
	// 베누스는 입장 전에 파티 구성이 확정된다. 파티에 없는 직업의 대형 시트를 풀면
	// 첫 전투 표본을 처리하는 동안 다른 클라이언트까지 오래 기다리게 된다.
	const auto HasJob = [&](PLAYER_JOB eJob)
	{
		const auto iJob = static_cast<uint8_t>(eJob);
		return !State.venus.gate || State.job == iJob || State.players.empty() ||
			any_of(State.players.begin(), State.players.end(), [iJob](const auto& Actor)
			{
				return !Actor.slot || *Actor.slot == iJob;
			});
	};

	if (!bDuel && HasJob(PLAYER_JOB::WEAPON_MASTER) && m_bHandlingAtlas && FAILED(assets.Load_Texture("effect/weaponmaster/handling", "Effect/WeaponMaster/handling.png")))
	{
		return E_FAIL;
	}

	for (const auto* pTable : {&m_Clips, &m_SwordCutins})
	{
		for (const auto& [id, clip] : *pTable)
		{
			// BC7과 PNG가 같은 키로 등록되어야 재생 쪽에서 포맷에 관계없이 같은 UV를 쓸 수 있다.
			const auto& key = clip.strTexture;

			if (bUseCompressed && !clip.CompressedAtlas.empty() && SUCCEEDED(assets.Load_Texture(key, clip.CompressedAtlas)))
			{
				continue;
			}

			if (FAILED(assets.Load_Texture(key, clip.Atlas)))
			{
				return E_FAIL;
			}
		}
	}

	// 결투는 60Hz 판정용 기본 클립만 쓴다. 상대방과 준비를 맞추는 동안 PvE 전용 시트를 풀지 않는다.
	if (!bDuel)
	{
		for (const auto& [strID, Replay] : m_Replays)
		{
			if ((strID.starts_with("weaponmaster.") && !HasJob(PLAYER_JOB::WEAPON_MASTER)) ||
				(strID.starts_with("ghostblade.") && !HasJob(PLAYER_JOB::GHOST_BLADE)) ||
				((strID == "neo" || strID.starts_with("breaker.")) && !HasJob(PLAYER_JOB::BREAKER)))
			{
				continue;
			}

			for (size_t i = 0; i < Replay.iPages; ++i)
			{
				const auto strPage = to_string(i);

				if (FAILED(assets.Load_Texture(Replay.strTexture + strPage, Replay.strPath + strPage + ".png")))
				{
					return E_FAIL;
				}
			}
		}
	}

	const auto neo = m_Actions.find("breaker.neo");

	if (neo != m_Actions.end())
	{
		for (const auto& cue : neo->second)
		{
			if (cue.eKind == CUE_KIND::BACKDROP && FAILED(assets.Load_Texture(cue.strAsset, cue.strAsset)))
			{
				return E_FAIL;
			}
		}
	}

	return S_OK;
}

static void Read_SwordSamples(const json& Frames, const json& Runs, const string& strID, EFFECT_CLIP& Clip,
							  bool_t bCutin)
{
	map<uint32_t, size_t> Sheet;

	for (const auto& Frame : Frames)
	{
		const auto& Number = Frame.at("sourceFrame");

		if (!Number.is_number_unsigned() || Number > UINT32_MAX ||
			!Sheet.emplace(Number.get<uint32_t>(), Sheet.size()).second)
		{
			throw runtime_error("귀검사 원본 그림 번호 오류 " + strID);
		}
	}

	if (!Runs.is_array() || Runs.empty())
	{
		throw runtime_error("귀검사 시연 구간 누락 " + strID);
	}

	for (const auto& Entry : Runs)
	{
		if (!Entry.is_array() || Entry.size() != 3 || !Entry[0].is_number_unsigned() ||
			!Entry[1].is_number_unsigned() || Entry[0] >= Entry[1] || Entry[1] > UINT32_MAX ||
			!Entry[2].is_array() || Entry[2].empty() || (bCutin && Entry[2].size() != 1))
		{
			throw runtime_error("귀검사 시연 구간 오류 " + strID);
		}

		SKILL_FRAME_RUN Run{Entry[0].get<uint32_t>(), Entry[1].get<uint32_t>(), {}};

		if (Clip.SourceRuns.empty() ? (!bCutin && Run.iStart != 0) : Run.iStart < Clip.SourceRuns.back().iEnd)
		{
			throw runtime_error("귀검사 시연 구간 중첩 " + strID);
		}

		for (const auto& Number : Entry[2])
		{
			if (!Number.is_number_unsigned() || Number > UINT32_MAX || !Sheet.contains(Number.get<uint32_t>()))
			{
				throw runtime_error("귀검사 시연 그림 누락 " + strID);
			}

			// 같은 번호의 여러 발사체는 좌표가 검증되지 않았다. 같은 위치에 중복 합성하지 않는다.
			const auto iFrame = Sheet.at(Number.get<uint32_t>());

			if (find(Run.Frames.begin(), Run.Frames.end(), iFrame) == Run.Frames.end())
			{
				Run.Frames.push_back(iFrame);
			}
		}

		Clip.SourceRuns.push_back(move(Run));
	}
}

static void Read_SwordRuns(const json& Tracks, const json& Row, const string& strID, EFFECT_CLIP& Clip)
{
	if ((!strID.starts_with("weaponmaster.") && !strID.starts_with("ghostblade.")) || !Tracks.contains(strID))
	{
		return;
	}

	const auto& Track = Tracks.at(strID);

	// 시트를 교체하거나 순서·재생 속도·합성 방식을 바꾼 클립에는 예전 시연의 번호를 적용하지 않는다.
	for (const auto* pField : {"sourceImg", "sourceCRC32", "sha256", "frames", "fps", "blend"})
	{
		if (!Row.contains(pField) || Row.at(pField) != Track.at(pField))
		{
			return;
		}
	}

	Read_SwordSamples(Row.at("frames"), Track.at("runs"), strID, Clip, false);
}

static void Read_SwordExtras(const filesystem::path& Resource, const json& Tracks,
							 const map<string, EFFECT_CLIP>& Clips, map<string, EFFECT_CLIP>& Extras, bool_t bCanvas)
{
	const string Folder = bCanvas ? "Effect/SwordCutins/" : "Effect/SwordLayers/";
	const auto File = Resource / Folder / "tracks.json";

	if (!filesystem::exists(File))
	{
		return;
	}

	const auto Book = Read_CombatData(File);
	const auto& Rows = Book.at("tracks");

	if (Book.at("version") != 1 || (bCanvas && Book.at("tickRate") != Shared::TICKS_PER_SECOND) ||
		!Rows.is_object() || Rows.size() != 4)
	{
		throw runtime_error("귀검사 보조 시트 목록 오류");
	}

	constexpr array<const char*, 4> Cutins{"weaponmaster.ctrl", "weaponmaster.alt", "ghostblade.ctrl", "ghostblade.alt"};
	constexpr array<const char*, 4> Layers{"weaponmaster.h", "weaponmaster.y", "weaponmaster.alt", "ghostblade.alt"};

	for (const string ID : (bCanvas ? Cutins : Layers))
	{
		const auto& Row = Rows.at(ID);
		const auto Body = Clips.find(ID);

		// 이전 시트나 사용자가 교체한 시트에는 다른 시연의 컷인을 붙이지 않는다.
		if (Body == Clips.end() || Body->second.SourceRuns.empty() ||
			Row.at("replaySHA256") != Tracks.at(ID).at("replaySHA256"))
		{
			continue;
		}

		const string Path = Folder + ID;
		const auto& Frames = Row.at("frames");

		if (Row.at("atlas") != Path + ".png" || !Frames.is_array() || Frames.empty())
		{
			throw runtime_error("귀검사 보조 시트 오류 " + ID);
		}

		auto& Clip = Extras[bCanvas ? ID : ID + ".layers"];
		Clip.strTexture = (bCanvas ? "effect/cutin/" : "effect/layers/") + ID;
		Clip.Atlas = Path + ".png";

		const auto vSize = Atlas_Size(Resource / Clip.Atlas);

		// 1067×260 원본은 가로 띠다. 세로를 늘리지 않고 화면 가운데에 놓는다.
		const int iHeight = ID == "weaponmaster.alt" ? 156 : 360;

		for (const auto& Frame : Frames)
		{
			Clip.Frames.push_back(Read_Frame(Frame, vSize));

			if (bCanvas && (Frame.at("rect")[2] != 640 || Frame.at("rect")[3] != iHeight))
			{
				throw runtime_error("귀검사 컷인 프레임 크기 오류 " + ID);
			}
		}

		Read_SwordSamples(Frames, Row.at("runs"), ID, Clip, true);

		if (!bCanvas)
		{
			if (Row.at("sourceStart") != Tracks.at(ID).at("sourceStart") ||
				Clip.SourceRuns.back().iEnd > Body->second.SourceRuns.back().iEnd)
			{
				throw runtime_error("귀검사 보조 시트 시간 오류 " + ID);
			}

			Check_Pixels(Row.at("nativeExtent"), 2, 1, 8192);
			Read_ClipOptions(Row, ID, Clip);
			continue;
		}

		Clip.vNativeExtent = {1280.f, 2.f * iHeight};
		Clip.CompressedAtlas = Path + ".dds";

		const auto& BC7 = Row.at("bc7");
		const uint32_t iTicks = ID.ends_with(".alt") ? 64 : 30;

		if (BC7.at("atlas") != Path + ".dds" || BC7.at("format") != "BC7_UNORM" || BC7.at("mipLevels") != 1 ||
			Row.at("ticks") != iTicks || Clip.SourceRuns.back().iEnd > iTicks * 1000 / Shared::TICKS_PER_SECOND)
		{
			throw runtime_error("귀검사 컷인 시전 시간 초과 " + ID);
		}

		// 같은 원화에서 30틱용 구간과 긴 PvE 시연의 원본 시각을 각각 유지한다.
		// 원본 구간의 세 번째 값은 단일 IMG 번호다. 일반 구간과 같은 배열로 변환해 검증한다.
		if (ID.ends_with(".ctrl") && Row.contains("sourceRuns"))
		{
			auto Runs = Row.at("sourceRuns");
			for (auto& Run : Runs)
			{
				Run.at(2) = json::array({Run.at(2)});
			}

			auto& Original = Extras[ID + ".pve"];
			Original = Clip;
			Original.SourceRuns.clear();
			Read_SwordSamples(Frames, Runs, ID, Original, true);
		}
	}
}

void CEffect::Read_Clips()
{
	const auto Catalog = Read_CombatData(m_Root / L"Data/effectCatalog.json");
	const auto SwordFile = m_Root / L"Resource/Effect/sword-timelines.json";
	json SwordTracks = json::object();

	// 구버전 설치본은 균등 재생을 유지한다. 파일이 있는데 읽지 못하면 Load가 이전 카탈로그를 유지한다.
	if (filesystem::exists(SwordFile))
	{
		const auto Document = Read_CombatData(SwordFile);

		if (Document.at("version") != 1 || !Document.at("tracks").is_object())
		{
			throw runtime_error("귀검사 시연 표 형식 오류");
		}

		SwordTracks = Document.at("tracks");
	}

	const auto& Effects = Catalog.at("effects");

	if (Catalog.at("version") != 1 || !Effects.is_array() || Effects.empty())
	{
		throw runtime_error("이펙트 카탈로그 버전 또는 목록 오류");
	}

	for (const auto& Row : Effects)
	{
		// ID는 시전 패킷과 텍스처 키가 공유한다. 진 각성만 기존 수련장 시트를 재사용한다.
		const auto& strID = Row.at("id").get_ref<const string&>();
		const auto strPath = strID == "neo" ? "Trial/NeoBreaker.png" : "Effect/Atlas/" + strID + ".png";
		const bool_t bValidName = strID.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.") == string::npos;

		if (strID.empty() || !bValidName || Row.at("atlas") != strPath)
		{
			throw runtime_error("이펙트 식별자 또는 경로 오류 " + strID);
		}

		EFFECT_CLIP Clip{};
		Clip.strTexture = "effect/" + strID;
		Clip.Atlas = strPath;
		Row.at("fps").get_to(Clip.fFramesPerSecond);

		if (!(Clip.fFramesPerSecond > 0 && Clip.fFramesPerSecond <= 120))
		{
			throw runtime_error("이펙트 재생 속도 오류 " + strID);
		}

		Read_ClipOptions(Row, strID, Clip);

		// frames의 배열 순서가 재생 순서다. 원본 IMG의 sourceFrame은 편집기의 출처 정보다.
		const auto& Frames = Row.at("frames");

		if (!Frames.is_array() || Frames.empty())
		{
			throw runtime_error("이펙트 프레임 목록 오류 " + strID);
		}

		const auto vSheetSize = Atlas_Size(m_Root / "Resource" / Clip.Atlas);
		Clip.fDuration = static_cast<f32_t>(Frames.size()) / Clip.fFramesPerSecond;
		Clip.Frames.reserve(Frames.size());

		for (const auto& Frame : Frames)
		{
			Clip.Frames.push_back(Read_Frame(Frame, vSheetSize));
		}

		// 검귀의 기본 베기는 귀연참 첫 검격이다. 전용 시연이 설치된 경우에만 같은 원본
		// 시트인지 검사한다. 기본 그림을 교체했거나 구형 게시본이면 기존 재생을 유지한다.
		const bool_t bFirstSlash = strID == "ghostblade.basic" &&
			filesystem::is_regular_file(m_Root / "Resource/Effect/GhostBlade/basic.json") &&
			filesystem::is_regular_file(m_Root / "Resource/Effect/GhostBlade/basic0.png");

		Read_SwordRuns(SwordTracks, Row, bFirstSlash ? "ghostblade.s" : strID, Clip);

		if (!m_Clips.emplace(strID, move(Clip)).second)
		{
			throw runtime_error("중복 이펙트 식별자 " + strID);
		}
	}

	Read_SwordExtras(m_Root / "Resource", SwordTracks, m_Clips, m_SwordCutins, true);
	Read_SwordExtras(m_Root / "Resource", SwordTracks, m_Clips, m_SwordCutins, false);
}

void CEffect::Read_CombatSettings(const json& Runtime)
{
	// 카탈로그의 클립 ID로 한 번만 연결한다. 스킬 슬롯별 크기·불투명도와 달리 같은 시트를 쓰는 모든 발생에 공통이다.
	// 판단 1. inherit는 카탈로그의 blend를 유지한다. 명시한 패스만 바꾸고, 잘못된 설정은 Load가 임시 표와 함께 폐기한다.
	DnfTools::CheckEffectStyleIds(Runtime, m_Clips);

	for (auto& [strID, Clip] : m_Clips)
	{
		Clip.Style = DnfTools::ReadEffectStyle(Runtime, strID);
		Clip.bCustomStyle = Runtime.contains("effectStyles") && Runtime.at("effectStyles").contains(strID);

		if (Clip.Style.pass == "alpha")
		{
			Clip.ePass = Engine::VTXTEX_PASS::ALPHA_BLEND;
		}
		else if (Clip.Style.pass == "additive")
		{
			Clip.ePass = Engine::VTXTEX_PASS::ADDITIVE;
		}
	}

	for (const auto& Pattern : Runtime.at("patterns"))
	{
		// 패킷의 startTick은 전조가 뜬 시각이다. 시퀀서의 at만큼 앞서 시작한 소리와 맞추기 위해
		// Evaluate에서 전조 이후의 경과 틱에 이 값을 더한다.
		const auto strSequence = "michaela." + Pattern.at("id").get<string>();
		const f32_t fStartTick = Pattern.at("at").get<f32_t>();

		m_PatternStart.emplace(strSequence, fStartTick);
	}

	// 서버 Read_Pilot와 같이 W부터 G까지 extraSkills 순서를 유지한다.
	// 개별 설정이 빠진 칸도 기본값을 넣어야 다음 기술에 앞 기술의 배율이 적용되지 않는다.
	const auto Styles = Runtime.find("skillEffects");

	for (const auto& Skill : Runtime.at("extraSkills"))
	{
		const auto& strID = Skill.at("id").get_ref<const string&>();
		SKILL_EFFECT_STYLE Style{};

		if (Styles != Runtime.end() && Styles->contains(strID))
		{
			const auto& Setting = Styles->at(strID);
			Setting.at("size").get_to(Style.fSize);
			Setting.at("opacity").get_to(Style.fOpacity);
		}

		m_SkillStyle.push_back(Style);
	}
}

void CEffect::Read_SkillSounds(const string& strFile, const std::set<string>& PracticeIDs)
{
	const auto Folder = m_Root / "Resource" / "SkillAudio";
	const auto File = Folder / strFile;
	const bool_t bPractice = !PracticeIDs.empty();

	// 시연 음원 표가 없는 설치본에서도 기존 직업 시전음은 그대로 읽는다.
	if (!filesystem::exists(File))
	{
		return;
	}

	const auto Book = Read_CombatData(File);
	const auto& Actions = Book.at("actions");

	if (Book.at("version") != 1 || Book.at("tickRate") != Shared::TICKS_PER_SECOND ||
		!Actions.is_array() || Actions.size() != (bPractice ? PracticeIDs.size() : 47u))
	{
		throw runtime_error("직업 음원 목록 오류");
	}

	for (const auto& Action : Actions)
	{
		const auto ID = Action.at("id").get<string>();
		const auto& Events = Action.at("events");
		const auto iTicks = Action.at("ticks").get<int>();
		const int iExpected = ID == "breaker.awakening" || ID.ends_with(".ctrl") ? 30 :
							  ID == "breaker.neo" || ID.ends_with(".alt") ? 64 : 8;
		const string Clip = ID.starts_with("breaker.") ? ID.substr(8) : ID;

		// 시연 음원은 원본 구간을 20Hz 시전 길이에 맞춰 재생한다.
		const auto fCastMs = 1000.f * iTicks / Shared::TICKS_PER_SECOND;
		const bool_t bValid = bPractice
			? PracticeIDs.contains(ID) && iTicks > 0 &&
				  (ID != "breaker.practice.ctrl" || iTicks == Shared::BREAKER_CTRL_TICKS) &&
				  (ID != "breaker.practice.alt" || iTicks == Shared::BREAKER_ALT_TICKS) &&
				  (ID != "weaponmaster.practice.ctrl" || iTicks == Shared::WEAPON_MASTER_CTRL_TICKS) &&
				  (ID != "ghostblade.practice.ctrl" || iTicks == Shared::GHOST_BLADE_CTRL_TICKS) &&
				  Action.at("endMs").get<f32_t>() - Action.at("beginMs").get<f32_t>() == fCastMs
			: m_Clips.contains(Clip) && iTicks == iExpected;

		if (!bValid || m_SkillSounds.contains(ID) ||
			!Events.is_array() || Events.empty())
		{
			throw runtime_error("직업 음원 시전 오류 " + ID);
		}

		set<pair<string, f32_t>> Starts;
		auto& SoundList = m_SkillSounds[ID];

		for (const auto& Event : Events)
		{
			const auto Name = Event.at("file").get<string>();
			const auto fStart = Event.at("startMs").get<f32_t>();
			const auto fLength = Event.at("durationMs").get<f32_t>();

			// 교룡아의 세 타격은 같은 바닥 충격음을 다른 시각에 다시 시작한다.
			if (!Name.ends_with(".wav") || Name.size() <= 4 || Name.find('.') != Name.size() - 4 ||
				Name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.") != string::npos ||
				!(fStart >= 0 && fStart < fCastMs && fLength > 0 && isfinite(fLength)) ||
				!Starts.emplace(Name, bPractice ? fStart : 0.f).second || !filesystem::is_regular_file(Folder / Name))
			{
				throw runtime_error("직업 음원 구간 또는 파일 오류 " + ID);
			}

			SoundList.push_back({(Folder / Name).wstring(), fStart / fCastMs, fLength});
		}
	}
}

void CEffect::Read_Actions(const json& Sequences)
{
	if (Sequences.at("version") != 1 || !Sequences.at("actions").is_array())
	{
		throw runtime_error("액션 시퀀스 버전 오류");
	}

	for (const auto& Action : Sequences.at("actions"))
	{
		const auto& strAction = Action.at("id").get_ref<const string&>();
		auto& Cues = m_Actions[strAction];

		for (const auto& Track : Action.at("tracks"))
		{
			const auto Kind = Read_CueKind(strAction, Track);

			if (!Kind)
			{
				continue;
			}

			auto Cue = Read_Cue(Track, *Kind);
			const bool_t bSound = *Kind == CUE_KIND::SOUND;

			if (bSound || *Kind == CUE_KIND::BACKDROP)
			{
				const bool_t bValidPath = bSound ?
					(Is_CueFile(Cue.strAsset, "Audio/", ".wav") ||
					 Is_CueFile(Cue.strAsset, "SkillAudio/", ".wav") ||
					 Is_CueFile(Cue.strAsset, "BossAudio/", ".wav") ||
					 Is_CueFile(Cue.strAsset, "EncounterAudio/", ".wav") ||
					 Is_CueFile(Cue.strAsset, "Paradox/Vanitas/", ".wav") ||
					 Is_CueFile(Cue.strAsset, "SceneAudio/", ".wav") ||
					 Is_CueFile(Cue.strAsset, "Music/", ".wav")) :
					Is_CueFile(Cue.strAsset, "Map/", ".png");

				if (!bValidPath || !filesystem::is_regular_file(m_Root / "Resource" / Cue.strAsset))
				{
					throw runtime_error("액션 트랙 파일 오류 " + Cue.strAsset);
				}
			}
			else if (!m_Clips.contains(Cue.strAsset))
			{
				throw runtime_error("액션 트랙 이펙트 누락 " + Cue.strAsset);
			}

			Cues.push_back(move(Cue));
		}
	}
}

// 기본 컷인 한 트랙일 때만 원본 명령을 사용한다. 별도로 편집한 시각·배치·패스는 보존한다.
static bool_t Is_DefaultNeo(const vector<ACTION_CUE>& Cues)
{
	size_t iCount = 0;

	for (const auto& Cue : Cues)
	{
		if (Cue.eKind == CUE_KIND::SOUND)
		{
			continue;
		}

		const auto& Rect = Cue.CanvasRect;
		// 구형 컷인은 64틱, 현재 문서는 실제 시전 전체를 사용한다. 두 기본 길이에서만 원본 시연을 읽는다.
		const bool_t bFullLength = Cue.fEndTick == 64.f || Cue.fEndTick == Shared::BREAKER_ALT_TICKS;

		if (Cue.eKind != CUE_KIND::CINEMATIC || Cue.strAsset != "neo" || Cue.fStartTick != 0 || !bFullLength ||
			Rect.x != 0 || Rect.y != 0 || Rect.w != 1280 || Rect.h != 720)
		{
			return false;
		}

		++iCount;
	}

	return iCount == 1;
}

static FIELD_VISUAL Read_ReplayDraw(const json& Values, const vector<FIELD_VISUAL>& Cells)
{
	if (!Values.is_array() || Values.size() != 10 || !Values[0].is_number_unsigned() ||
		Values[0] >= Cells.size() || !Values[6].is_number_unsigned() || Values[6] > UINT32_MAX)
	{
		throw runtime_error("스킬 시연 명령 오류");
	}

	FIELD_VISUAL Draw = Cells.at(Values[0].get<size_t>());

	for (size_t i = 1; i <= 5; ++i)
	{
		if (!Values[i].is_number() || !(abs(Values[i].get<f32_t>()) < 100000.f))
		{
			throw runtime_error("스킬 시연 변환 범위 오류");
		}
	}

	Draw.rect = {Values[1].get<f32_t>(), Values[2].get<f32_t>(), Values[3].get<f32_t>(), Values[4].get<f32_t>()};

	if (Draw.rect.w <= 0 || Draw.rect.h <= 0)
	{
		throw runtime_error("스킬 시연 그림 크기 오류");
	}

	Draw.rotation = Values[5].get<f32_t>();

	const uint32_t iColor = Values[6].get<uint32_t>();
	const auto Channel = [iColor](int iShift) { return ((iColor >> iShift) & 255u) / 255.f; };
	Draw.color = {Channel(16), Channel(8), Channel(0), Channel(24)};
	Draw.pass = Values[7].get<bool_t>() ? VTXTEX_PASS::REPLAY_LIGHT : VTXTEX_PASS::REPLAY_ALPHA;

	if (Values[8].get<bool_t>())
	{
		Draw.uv.x += Draw.uv.z;
		Draw.uv.z = -Draw.uv.z;
	}

	if (Values[9].get<bool_t>())
	{
		Draw.uv.y += Draw.uv.w;
		Draw.uv.w = -Draw.uv.w;
	}

	return Draw;
}

void CEffect::Read_Replays()
{
	const auto Action = m_Actions.find("breaker.neo");
	const auto Clip = m_Clips.find("neo");

	if (Action != m_Actions.end() && Is_DefaultNeo(Action->second) && Clip != m_Clips.end() &&
		!Clip->second.bCustomStyle && Clip->second.Atlas == "Trial/NeoBreaker.png")
	{
		Read_Replay("neo", "Effect/Breaker/Neo", "effect/rep/neo", true);
	}

	const auto SeaBane = m_Clips.find("awakening");

	if (SeaBane != m_Clips.end() && !SeaBane->second.bCustomStyle)
	{
		Read_Replay("breaker.practice.ctrl", "Effect/Breaker/ctrl", "effect/rep/breaker.practice.ctrl.", true);
	}

	for (const auto& Practice : Shared::g_BreakerPractice)
	{
		const auto Original = m_Clips.find(Practice.pKey);

		if (Original != m_Clips.end() && !Original->second.bCustomStyle)
		{
			const string strID = string("breaker.practice.") + Practice.pKey;

			Read_Replay(strID, string("Effect/Breaker/") + Practice.pKey, "effect/rep/" + strID + ".", false);
		}
	}

	const auto Read_Sword = [&](const string& strID, const string& strPath)
	{
		const auto Original = m_Clips.find(strID);

		if (Original != m_Clips.end() && !Original->second.bCustomStyle && !Original->second.SourceRuns.empty())
		{
			Read_Replay(strID, strPath, "effect/rep/" + strID + ".", false);
		}
	};

	for (const string strSlot : {"basic", "q", "w", "e", "r", "t", "y", "ctrl", "a", "s", "d", "f", "g", "h", "alt"})
	{
		Read_Sword("ghostblade." + strSlot, "Effect/GhostBlade/" + strSlot);
	}

	for (const string strSlot : g_PracticeKeys)
	{
		Read_Sword("weaponmaster." + strSlot, "Effect/WeaponMaster/" + strSlot);
	}
	Read_Sword("weaponmaster.ctrl", "Effect/WeaponMaster/ctrl");

	const auto Alt = m_Clips.find("weaponmaster.alt");

	m_bHandlingAtlas = Alt != m_Clips.end() && !Alt->second.bCustomStyle && !Alt->second.SourceRuns.empty() &&
					   filesystem::is_regular_file(m_Root / "Resource/Effect/WeaponMaster/handling.png");
}

void CEffect::Read_Replay(const string& strID, const string& strPath, const string& strTexture, bool_t bCanvas)
{
	const auto Folder = m_Root / "Resource";
	const auto File = Folder / (strPath + ".json");

	if (!filesystem::is_regular_file(File))
	{
		return;
	}

	const auto Book = Read_CombatData(File);
	const auto& Pages = Book.at("pages");
	const auto& Begin = Book.at("beginMs");
	const auto& End = Book.at("endMs");

	if (Book.at("version") != 1 || Book.at("encoding") != "premultiplied" || !Pages.is_number_unsigned() ||
		Pages < 1 || Pages > 16 || !Begin.is_number_unsigned() || !End.is_number_unsigned() || Begin >= End ||
		End > UINT32_MAX || !Book.at("samples").is_array() || Book.at("samples").empty() ||
		!Book.at("cells").is_array() || Book.at("cells").empty())
	{
		throw runtime_error("스킬 시연 자료 오류 " + strID);
	}

	auto& Replay = m_Replays[strID];
	Replay.strPath = strPath;
	Replay.strTexture = strTexture;
	Replay.iPages = Pages.get<size_t>();
	Replay.iEndMs = End.get<uint32_t>();
	vector<float2_t> Sizes;

	for (size_t i = 0; i < Replay.iPages; ++i)
	{
		Sizes.push_back(Atlas_Size(Folder / (strPath + to_string(i) + ".png")));
	}

	vector<FIELD_VISUAL> Cells;

	for (const auto& Cell : Book.at("cells"))
	{
		const auto& Region = Cell.at("region");

		Check_Pixels(Region, 5, 0, D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION);

		const auto [iPage, x, y, w, h] = Region.get<array<int, 5>>();
		const auto vSize = Sizes.at(iPage);

		if (w == 0 || h == 0 || x + w > vSize.x || y + h > vSize.y)
		{
			throw runtime_error("스킬 시연 원본 셀 범위 오류 " + strID);
		}

		auto& Draw = Cells.emplace_back();
		Draw.canvas = Cell.value("canvas", bCanvas);
		Draw.ground = Cell.value("ground", false);
		Draw.key = strTexture + to_string(iPage);
		Draw.uv = CSprite::Atlas_UV({f32_t(x), f32_t(y), f32_t(w), f32_t(h)}, vSize, false);
	}

	for (const auto& Entry : Book.at("samples"))
	{
		const auto& Time = Entry.at("ms");
		const auto& Draws = Entry.at("draws");

		if (!Time.is_number_unsigned() || Time >= End || !Draws.is_array() ||
			(Replay.Samples.empty() ? Time != Begin : Time <= Replay.Samples.back().iTimeMs))
		{
			throw runtime_error("스킬 시연 표본 순서 오류 " + strID);
		}

		auto& Sample = Replay.Samples.emplace_back();
		Sample.iTimeMs = Time.get<uint32_t>();
		Sample.bAtTarget = !bCanvas && Entry.at("target").get<bool_t>();

		for (const auto& Values : Draws)
		{
			auto Draw = Read_ReplayDraw(Values, Cells);

			// 한 페이지에 배경도 함께 있으므로 텍스처 번호 대신 검증한 셀의 원본 IMG를 구분한다.
			const bool_t bPortrait = strID == "neo" &&
				Book.at("cells").at(Values[0].get<size_t>()).at("img") == "cutin/imperialknight_breaker_neo";
			auto& Layers = bPortrait ? Sample.Portrait : Sample.Draws;
			Layers.push_back(move(Draw));
		}

		if (Entry.contains("travel"))
		{
			const auto& Travel = Entry.at("travel");

			if (!Travel.is_array() || Travel.size() != Draws.size() || bCanvas || Sample.bAtTarget)
			{
				throw runtime_error("시연 이동 표본 오류 " + strID);
			}

			for (const auto& Value : Travel)
			{
				if (!Value.is_number() || Value < 0 || Value > 1)
				{
					throw runtime_error("시연 이동 비율 오류 " + strID);
				}

				Sample.Travel.push_back(Value.get<f32_t>());
			}
		}
	}
}

void CEffect::Read_BossSounds()
{
	// 게시된 일반 시퀀서와 키를 분리한다. 기존 미카엘라 전조만 actionSequences에 남긴다.
	const auto Folder = m_Root / "Resource/BossAudio";

	if (!filesystem::exists(Folder))
	{
		// 보스 음원이 없는 이전 게시본에서도 관문에 미카엘라 소리를 대신 틀지 않는다.
		return;
	}

	const auto Audio = Read_CombatData(Folder / "audio.json");
	const auto& Tracks = Audio.at("tracks");

	if (Audio.at("version") != 1 || Audio.at("ticksPerSecond") != Shared::TICKS_PER_SECOND ||
		!Tracks.is_object() || Tracks.size() != 36)
	{
		throw runtime_error("보스 음원 목록 오류");
	}

	set<string> Files;
	const auto Read = [&](const string& strRole, const json& Row, string_view strFolder)
	{
		ACTION_CUE Cue{};
		Cue.eKind = CUE_KIND::SOUND;
		Cue.strID = "boss." + strRole;

		const auto File = Row.at("file").get<string>();
		Cue.strAsset = string(strFolder) + File;
		Row.at("startTick").get_to(Cue.fStartTick);
		Row.at("endTick").get_to(Cue.fEndTick);

		if (!Is_CueFile(Cue.strAsset, strFolder, ".wav") ||
			File.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.") != string::npos ||
			!Files.insert(File).second ||
			!filesystem::is_regular_file(m_Root / "Resource" / Cue.strAsset) || m_Actions.contains(Cue.strID) ||
			!Row.at("startTick").is_number_unsigned() || !Row.at("endTick").is_number_unsigned() ||
			!(Cue.fStartTick < Cue.fEndTick && Cue.fEndTick <= 120))
		{
			throw runtime_error("보스 음원 경로 또는 시각 오류 " + strRole);
		}

		m_Actions[Cue.strID].push_back(move(Cue));
	};

	const auto ReadBoss = [&](const string& strRole)
	{
		Read(strRole, Tracks.at(strRole), "BossAudio/");
	};

	for (const string strLook : {"sereina", "ludis", "venus1", "venus2", "venus3", "venus4"})
	{
		for (const auto* pRole : {"tide.telegraph", "tide.impact", "sink.telegraph", "sink.impact", "strike"})
		{
			ReadBoss(strLook + "." + pRole);
		}
	}

	ReadBoss("venus2.step");
	ReadBoss("michaela.tide.impact");
	ReadBoss("michaela.sink.impact");
	ReadBoss("michaela.strike");
	ReadBoss("vanitas.scatter.prepare");
	ReadBoss("vanitas.scatter.cast");

	// 기존 게시본에는 미궁 상층과 항구 음원이 없다. 새 표가 있으면 역할과 원음을 함께 검증한다.
	const auto EncounterFile = m_Root / "Resource/EncounterAudio/audio.json";
	if (filesystem::exists(EncounterFile))
	{
		const auto Encounter = Read_CombatData(EncounterFile);
		if (Encounter.at("version") != 1 || Encounter.at("ticksPerSecond") != Shared::TICKS_PER_SECOND ||
			!Encounter.at("tracks").is_object())
		{
			throw runtime_error("미궁 · 항구 음원 목록 오류");
		}

		for (const auto& [Role, Row] : Encounter.at("tracks").items())
		{
			if ((!Role.starts_with("paradox.") && !Role.starts_with("harbor.")) ||
				(!Role.ends_with(".telegraph") && !Role.ends_with(".impact")))
			{
				throw runtime_error("미궁 · 항구 음원 단계 오류 " + Role);
			}

			Read(Role, Row, "EncounterAudio/");
		}
	}
}

NS_END
