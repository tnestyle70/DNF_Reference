#include "Resources.h"
#include "FieldPreview.h"
#include "EffectShowcase.h"
#include "Effect.h"
#include "Effect_Vanitas.h"
#include "PlayerJob.h"
#include "Sprite.h"
#include "SpriteAsset.h"
#include "../../Shared/Public/ParadoxAreas.h"
#include "SpriteAnimation.h"
#include "RaidResources.h"
#include "RaidActions.h"
#include "ToolWindows.h"
#include "ToolLayout.h"
#include "EffectStyle.h"
#include "Sequence.h"
#include "StudioMain.h"
#include "Composition.h"
#include "../../Shared/Public/Shared_Defines.h"
#include "imgui.h"
#include "backends/imgui_impl_dx11.h"

NS_BEGIN(DnfStudio)

static string PathText(const fs::path& path)
{
	const auto utf8 = path.generic_u8string();

	return string(utf8.begin(), utf8.end());
}

static Json ReadResourceDoc(const fs::path& path)
{
	ifstream file(path, ios::binary);

	if (!file)
	{
		throw runtime_error("자료 열기 실패 " + PathText(path));
	}

	return Json::parse(file);
}

static void Record(Studio& s, const string& id, const string& path, const string& name, const string& group,
				   const string& source)
{
	if (!s.resourceIndex->positions.emplace(id, s.assets.size()).second)
	{
		throw runtime_error("중복 리소스 ID " + id);
	}

	Asset row;
	row.id = id;
	row.path = path;
	row.name = name;
	row.group = group;
	row.source = source;
	s.assets.push_back(move(row));
}

// 원본 스킬 팩과 카탈로그가 쓰는 직업 접두어는 효과와 아이콘이 공유한다.
// 미카엘라와 패턴의 분류는 별도로 자료의 category 필드를 읽는다.
static string SkillGroup(const string& id)
{
	if (id.starts_with("weaponmaster."))
	{
		return "귀검사/웨펀마스터";
	}

	if (id.starts_with("ghostblade."))
	{
		return "귀검사/검귀";
	}

	return "제국기사/브레이커";
}

static string EffectGroup(const string& owner)
{
	if (owner == "character/breaker")
	{
		return "이펙트/제국기사/브레이커";
	}

	if (owner == "character/diver")
	{
		return "이펙트/귀검사/웨펀마스터";
	}

	if (owner == "character/keeper")
	{
		return "이펙트/귀검사/검귀";
	}

	if (owner == "boss/warden")
	{
		return "이펙트/보스/미카엘라";
	}

	return "이펙트/기타";
}

// 이전 카탈로그에는 소유자가 없었다. 새 파일은 스킬의 안정적인 소유 ID를 직접 제공한다.
static string EffectOwner(const Json& row, const string& id)
{
	if (row.contains("owner"))
	{
		return row.at("owner").get<string>();
	}

	if (row.at("category") == "boss")
	{
		return "boss/warden";
	}

	if (id.starts_with("weaponmaster."))
	{
		return "character/diver";
	}

	if (id.starts_with("ghostblade."))
	{
		return "character/keeper";
	}

	return "character/breaker";
}

static string Domain(const string& id)
{
	const auto slash = id.find('/');
	const string root = id.substr(0, slash);

	if (root == "UI")
	{
		const string screen = id.substr(3, id.find('/', 3) - 3);
		static const map<string, string> screens = {{"Lobby", "로비"},
														 {"Selection", "캐릭터 선택"},
														 {"Classes", "직업"},
														 {"Advancement", "전직"},
														 {"Training", "전직 체험"},
														 {"Inventory", "인벤토리"},
														 {"Town", "눈꽃 마을"},
														 {"Shop", "상점"},
														 {"HUD", "HUD"},
														 {"Menu", "메뉴 선택"}};
		auto it = screens.find(screen);

		return "UI/" + (it == screens.end() ? screen : it->second);
	}

	if (root == "Skill")
	{
		return "스킬 아이콘/" + SkillGroup(id.substr(slash + 1));
	}

	if (id.starts_with("Actor/Winter/"))
	{
		return "월드 오브젝트/눈꽃 마을";
	}

	if (id.starts_with("Paradox/Vanitas/") && Is_SequenceSound(id))
	{
		return "사운드/보스/바니타스";
	}

	static const map<string, string> groups = {{"Actor", "캐릭터·몬스터/원본 프레임"},
													{"Appearance", "캐릭터·몬스터/브레이커 외형 원본"},
													{"Map", "스테이지/배경"},
													{"Trial", "스테이지/깨달음의 시간"},
													{"Audio", "사운드"},
													{"SkillAudio", "사운드/직업"},
													{"BossAudio", "사운드/보스"},
													{"EncounterAudio", "사운드/보스/미궁 · 항구"},
													{"SceneAudio", "사운드/장면"},
													{"Music", "사운드/배경 음악"},
													{"Tile", "스테이지/타일"},
													{"Item", "아이템"},
													{"BC7", "텍스처/BC7"},
													{"Shader", "셰이더"},
													{"Video", "영상"}};
	auto it = groups.find(root);

	return it == groups.end() ? root : it->second;
}

// 한 행은 배포된 합성본 한 장이다. frames의 순서는 재생 순서이며 sourceFrame은
// 원본 IMG를 추적하는 번호다. 같은 원화를 여러 번 사용하므로 두 번호가 다를 수 있다.
static SpriteClip Read_EffectClip(const Json& Row, const string& strID)
{
	SpriteClip Clip{};
	Clip.bCatalogEffect = true;
	Clip.owner = EffectOwner(Row, strID);
	Row.at("fps").get_to(Clip.fps);
	Row.at("sourceImg").get_to(Clip.original);
	Row.at("sourceFrameCount").get_to(Clip.originalCount);

	// 초기 카탈로그는 일반 알파 합성과 원본 프레임 번호를 사용했다.
	// CRC와 압축본 경로가 없을 때에도 PNG를 기준으로 미리 볼 수 있다.
	Clip.blend = Row.value("blend", "alpha");
	Clip.domain = Row.value("frameDomain", "source");
	Clip.checksum = Row.value("sourceCRC32", "");

	if (Row.contains("bc7"))
	{
		Row.at("bc7").at("atlas").get_to(Clip.bc7);
	}

	const auto& Frames = Row.at("frames");
	Clip.frames.reserve(Frames.size());

	for (const auto& Frame : Frames)
	{
		SpriteFrame Entry{};
		Frame.at("rect").get_to(Entry.rect);
		Frame.at("sourceFrame").get_to(Entry.source);
		Clip.frames.push_back(move(Entry));
	}

	return Clip;
}

// 요소 시트는 합성본과 달리 같은 크기의 칸을 왼쪽부터 채운다. 부분 재생에서도
// 부모와 같은 시간에 같은 프레임을 선택해야 하므로 비어 있는 칸까지 보관한다.
static void Read_PartFrames(const Json& Part, SpriteClip& Clip)
{
	const auto [iWidth, iHeight] = Part.at("cell").get<array<int, 2>>();
	const int iColumns = Part.at("columns").get<int>();

	if (iColumns < 1 || iWidth < 1 || iHeight < 1)
	{
		throw runtime_error("잘못된 요소 시트 크기 " + Clip.parent);
	}

	const auto& Frames = Part.at("frames");
	Clip.frames.reserve(Frames.size());

	for (const auto& Source : Frames)
	{
		const size_t iFrame = Clip.frames.size();
		const size_t iColumn = iFrame % iColumns;
		const size_t iRow = iFrame / iColumns;

		if (iColumn > INT_MAX / iWidth || iRow > INT_MAX / iHeight)
		{
			throw runtime_error("요소 시트 좌표 범위 초과 " + Clip.parent);
		}

		SpriteFrame Entry{};
		Entry.rect = {int(iColumn) * iWidth, int(iRow) * iHeight, iWidth, iHeight};

		// null은 부모의 이 시각에 그릴 요소가 없다는 뜻이다. 기본 source = -1을 유지한다.
		if (!Source.is_null())
		{
			Source.get_to(Entry.source);
		}

		Clip.frames.push_back(move(Entry));
	}
}

static void Read_EffectPart(Studio& s, const Json& Part)
{
	const string strParent = Part.at("parent");
	const string strID = Part.at("id");
	const string strPath = Part.at("asset");

	if (!strPath.starts_with("Assets/EffectParts/") || strPath.find("..") != string::npos)
	{
		throw runtime_error("잘못된 요소 시트 경로 " + strID);
	}

	// 소유자는 합성본에서 이어받는다. 직업별 필터와 Solo가 같은 부모를 찾아야 한다.
	auto& Index = *s.resourceIndex;
	auto& Parent = Index.clips.at(strParent);
	const auto& Owner = s.assets.at(Index.positions.at(strParent));
	const string strGroup = Owner.group + "/" + Owner.name;
	SpriteClip Clip{};
	Clip.owner = Parent.owner;
	Clip.parent = strParent;
	Clip.domain = "layer";
	Part.at("sourceImg").get_to(Clip.original);
	Part.at("sourceFrameCount").get_to(Clip.originalCount);
	Part.at("blend").get_to(Clip.blend);
	Part.at("fps").get_to(Clip.fps);
	Part.at("sourceCRC32").get_to(Clip.checksum);
	Clip.selection = Part.value("selection", "");
	Read_PartFrames(Part, Clip);

	const string strName = Part.value("name", PathText(Path_FromUtf8(Clip.original).stem()));

	Record(s, strID, strPath, strName, strGroup, Part.at("source"));
	Parent.parts.push_back(strID);
	Index.clips.emplace(strID, move(Clip));
}

static array<unsigned, 2> PngSize(const fs::path& path);

static void ReadEffects(Studio& s, set<string>& packed)
{
	// Studio::Load의 임시 인덱스다. 합성본을 먼저 등록하고, CheckResources까지
	// 통과한 자료만 열린 문서와 교체한다. 요소는 편집 전용이므로 제품 경로로 게시하지 않는다.
	for (const auto& Row : s.effects.at("effects"))
	{
		const string strID = Row.at("id");
		const string strPath = Row.at("atlas");
		auto Clip = Read_EffectClip(Row, strID);
		const auto [w, h] = PngSize(fs::path("Resource") / strPath);
		Clip.vPageSize = {int(w), int(h)};
		Clip.Style = DnfTools::ReadEffectStyle(s.game, strID);
		Record(s, strID, strPath, Row.at("name"), EffectGroup(Clip.owner), Row.at("source"));
		s.resourceIndex->clips.emplace(strID, move(Clip));

		// 뒤에서 Resource를 순회할 때 같은 PNG를 별도 일반 이미지로 중복 등록하지 않는다.
		packed.insert(strPath);
	}

	DnfTools::CheckEffectStyleIds(s.game, s.resourceIndex->clips);

	const auto Parts = ReadResourceDoc(Path_FromUtf8("Assets/EffectParts/parts.json"));

	for (const auto& Part : Parts)
	{
		Read_EffectPart(s, Part);
	}
}

static void RecordMotion(Studio& s, const string& id, const string& name, const string& group,
						 const vector<vector<string>>& poses, double fps, const string& source)
{
	auto& clip = s.resourceIndex->clips[id];
	clip.domain = "pose";
	clip.fps = fps;
	clip.originalCount = static_cast<int>(poses.size());

	for (size_t i = 0; i < poses.size(); ++i)
	{
		clip.frames.push_back({{}, static_cast<int>(i), poses[i]});
	}

	Record(s, id, poses.at(0).at(0), name, "애니메이션/" + group, source);
}

// CSpriteAsset이 프레임을 검증하고 도구는 미리보기에 필요한 부위만 선택한다.
// 특히 몬스터의 _1~_3.png는 보행 순서가 아니므로 파일 이름으로 재생 목록을 추정하지 않는다.
static void RecordSpriteClip(Studio& s, const Client::SPRITE_MOTION& Motion, const string& name,
	const string& id, const string& label, const string& group, const string& weapon = "anchor")
{
	const auto& actor = Motion.strActorID;
	const vector<string> parts = actor == "pilot" ? vector<string>{"base", "default", weapon}
		: vector<string>{weapon == "anchor" ? "body" : weapon};
	SpriteClip clip;
	clip.bounds = Motion.Bounds;
	clip.domain = "pose";
	clip.fps = Client::SPRITE_MOTION::Get_FrameRate(name);
	clip.originalCount = static_cast<int>(Motion.SourceFrames.size());

	for (const uint32_t index : Motion.Clips.at(name))
	{
		auto& frame = clip.frames.emplace_back();
		frame.source = int(Motion.SourceFrames.at(index));

		for (const auto& part : parts)
		{
			const auto& sheet = Motion.Parts.at(part);
			const auto& pose = sheet.Frames.at(index);
			const auto& r = pose.Source;
			frame.images.push_back(sheet.strTexture);
			frame.regions.push_back({int(r.x), int(r.y), int(r.w), int(r.h), int(pose.fLeft), int(pose.fTop)});
		}
	}

	Record(s, id, clip.frames.front().images.front(), label, group, "Data/actorMotions.json · " + actor + "/" + name);
	s.resourceIndex->clips.emplace(id, move(clip));
}

// 표본 경로는 소문자로, 검색용 이름은 실제 키에 적힌 대문자로 유지한다.
static string ReplayKey(const string& Key)
{
	if (Key == "basic")
	{
		return "Space";
	}

	if (Key == "ctrl" || Key == "alt")
	{
		return Key == "ctrl" ? "Ctrl" : "Alt";
	}

	return Key.size() == 1 ? string(1, char(toupper(static_cast<unsigned char>(Key.front())))) : Key;
}

static void ReadSpriteMotions(Studio& s)
{
	map<string, Client::SPRITE_MOTION> motions;

	if (FAILED(Client::CSpriteAsset::Read_Motions(motions)))
	{
		throw runtime_error("Data/actorMotions.json의 동작과 시트 좌표를 확인하세요.");
	}

	const map<string, string> titles = {
		{"pilot", "제국기사/브레이커"}, {"diver", "귀검사/웨펀마스터"}, {"keeper", "귀검사/검귀"}};
	map<string, string> labels = {{"idle", "대기"}, {"walk", "걷기"}, {"attack", "공격"},
		{"slash", "베기"}, {"thrust", "찌르기"}, {"upper", "올려베기"}, {"kick", "발차기"},
		{"practiceCtrl", "Ctrl · 씨 베인"},
		{"townWalk", "마을 걷기"}, {"meteorSword", "유성락"}, {"invisibleSwordCut", "무형참"},
		{"practiceChargeCrash", "차지 크래시"},
		{"practiceIllusionSlash", "환영검무"},
		{"practiceSwordOfMind", "심검"},
		{"practiceFlashCut", "섬단"},
		{"practiceFlowMindPowerUp", "류심"},
		{"practiceWeaponCombo", "리 귀검술"},
		{"practiceTripleSlash", "단공참"},
		{"practiceMomentarySlash", "발도"},
		{"practiceMomentarySlashEx", "극초발도"},
		{"practiceWhiteGhostSlash", "혼백참"}, {"practiceSpeedSlashUpper", "귀연참"},
		{"speedSlashFirst", "기본 베기"}, {"ghostDecollation", "악귀참수"}, {"oneSlashVS", "원귀 일섬"},
		{"swordDanceBS", "악귀연무"}, {"spiritMove", "귀신보"}, {"speedSlash", "귀연참"},
		{"ghostPierce", "연아"}, {"hellSlashBase", "혼백참"}, {"moonSpiritSlash", "월령참"},
		{"windSpiritVS", "원귀 신풍"}, {"unlimitedSpeedSlashBVS", "무식 신귀극참"}, {"hellSlash", "나락참"}};

	for (const auto& Skill : Shared::g_BreakerPractice)
	{
		labels.emplace(Skill.pMotion, ReplayKey(Skill.pKey) + " · " + Skill.pName);
	}

	for (auto& [actor, motion] : motions)
	{
		const bool monster = motion.SkillClips.empty();
		const string title = monster ? s.game.at("monsters").at(actor).at("name").get<string>() : titles.at(actor);
		const string group = "애니메이션/" + title + "/필드 동작";

		for (const auto& [name, sequence] : motion.Clips)
		{
			const string id = "motion/field/" + actor + "/" + name;
			const string label = labels.contains(name) ? labels.at(name) : name;

			RecordSpriteClip(s, motion, name, id, label, group);

			if (actor == "pilot")
			{
				// 저장된 동작 ID는 수련용 앵커를 유지한다. 다른 앵커는 같은 자세 번호로 비교한다.
				for (const string weapon : {"winter", "odyssey"})
				{
					RecordSpriteClip(s, motion, name, id + "/" + weapon, label, group + "/" + weapon, weapon);
				}
			}
			else if (actor == "diver" || actor == "keeper")
			{
				for (const string part : {"body_starter", "body_legend"})
				{
					const string grade = part == "body_starter" ? "기본 무기" : "레전더리 무기";
					RecordSpriteClip(s, motion, name, id + "/" + part, label + " · " + grade, group + "/" + grade, part);
				}
			}
		}

		if (monster)
		{
			// 저장된 고블린 자세와 미카엘라 패턴의 ID를 유지한다. 신규 박스는 개별 동작을 선택한다.
			const string name = actor == "warden" ? "attack" : "idle";

			RecordSpriteClip(s, motion, name, "motion/" + actor, title + " · " + labels.at(name), "애니메이션/" + title);
		}
		else
		{
			s.resourceIndex->skillMotions[actor] = make_shared<Client::SPRITE_MOTION>(move(motion));
		}
	}
}

static void ReadMotions(Studio& s)
{
	map<string, string> names;

	for (const auto& job : s.game.at("classes"))
	{
		names[job.at("id").get<string>()] = job.at("name").get<string>();
	}

	for (const auto& [id, name] : names)
	{
		vector<vector<string>> poses;

		for (int i = 0; i < 4; ++i)
		{
			poses.push_back({Client::CSpriteAsset::Idle_Path(id, i)});
		}

		const string source = id == "diver" ? "원본 대기 94~97 · beamswd0000 B1·B2·C1·C2 · 색상표 1" :
							  id == "keeper" ? "원본 대기 94~97 · katana0000 B/C · 색상표 2" : "제품 기본 원화 0~3";

		RecordMotion(s, "motion/" + id, name + " · 네 자세", name, poses, 1000. / 65., source);

		if (id == "diver" || id == "keeper")
		{
			for (const string grade : {"starter", "legend"})
			{
				const string idle = id + "_" + grade;
				const string key = "motion/town/" + id + "/" + grade;
				const string label = name + (grade == "starter" ? " · 기본 무기 대기" : " · 레전더리 무기 대기");
				vector<vector<string>> frames;
				for (int frame = 0; frame < 4; ++frame)
				{
					frames.push_back({Client::CSpriteAsset::Idle_Path(idle, frame)});
				}

				RecordMotion(s, key, label, name + "/마을 대기", frames, 1000. / 65., "Data/weaponLooks.json · " + idle);
				s.resourceIndex->clips.at(key).owner = "character/" + id;
			}
		}
	}

	const auto provenance = ReadResourceDoc(Path_FromUtf8("Assets/브레이커_장비_출처.json"));

	// 장착 아이템이 없는 윈터 파츠도 외형 표에 있다. 머리 목록은 머리 아이템으로 한정한다.
	vector<string> heads{"default"};

	for (const auto& item : s.game.at("items"))
	{
		if (item.value("kind", "") == "hair")
		{
			heads.push_back(item.at("id").get<string>());
		}
	}

	for (const auto& [id, sources] : provenance.at("layers").items())
	{
		vector<vector<string>> poses;
		string source;

		for (const auto& meta : sources)
		{
			if (!source.empty())
			{
				source += "\n";
			}

			source += meta.at("img").get<string>();
		}

		for (int i = 0; i < 4; ++i)
		{
			poses.push_back({"Appearance/" + id + to_string(i) + ".png"});
		}

		RecordMotion(s, "motion/appearance/" + id, id, "브레이커/외형 레이어", poses, 1000. / 65., source);
	}

	const auto& winter = provenance.at("comparisons").at("winter");
	const auto baseSize = provenance.at("outputSize").get<array<int, 2>>();
	const auto winterSize = winter.at("outputSize").get<array<int, 2>>();
	const int pad = winter.at("padding").get<int>();

	if (baseSize != array<int, 2>{165, 165} || pad != 3 || winterSize != array<int, 2>{165 + 2 * pad, 165 + 2 * pad})
	{
		throw runtime_error("윈터 앵커 기준 셀과 여백을 확인하세요.");
	}

	for (const auto& head : heads)
	{
		for (const string weapon : {"anchor", "odyssey", "winter"})
		{
			vector<vector<string>> poses;

			for (int i = 0; i < 4; ++i)
			{
				string suffix = to_string(i) + ".png";
				poses.push_back(
					{"Appearance/base" + suffix, "Appearance/" + head + suffix, "Appearance/" + weapon + suffix});
			}

			const string id = "motion/fitting/" + weapon + "/" + head;

			RecordMotion(s, id, head, "브레이커/착용 미리보기/" + weapon,
						 poses, 1000. / 65., "몸체 → 머리 → 무기 · Draw_Appearance");

			if (weapon == "winter")
			{
				// 171칸에 165칸의 몸과 머리를 가운데 놓는다. 원본 전체를 같은 배율로 그려 손의 위치를 보존한다.
				auto& clip = s.resourceIndex->clips.at(id);
				clip.bounds = {-pad, -pad, winterSize[0], winterSize[1]};

				for (auto& frame : clip.frames)
				{
					frame.regions = {{0, 0, baseSize[0], baseSize[1], 0, 0},
									 {0, 0, baseSize[0], baseSize[1], 0, 0},
									 {0, 0, winterSize[0], winterSize[1], -pad, -pad}};
				}
			}
		}
	}

	for (const auto& [id, name] : map<string, string>{{"Bag", "샌드백"},
														   {"BagOutline", "샌드백 강조"},
														   {"Master", "풍진"},
														   {"Student", "수련생"},
														   {"Sparring", "대련 상대"}})
	{
		vector<vector<string>> poses;

		for (int i = 0; i < 4; ++i)
		{
			poses.push_back({"Trial/" + id + to_string(i) + ".png"});
		}

		RecordMotion(s, "motion/trial/" + id, name, "깨달음의 시간", poses, 8, "수련장에 설치된 네 자세");
	}
}

// 손작성 프로젝트가 같은 바탕화면에 있을 때만 원본 마을·던전 페이지를 추가한다.
// Source/ 키는 미리보기 전용이다. 패키지나 서버 문서에 다른 프로젝트의 절대 경로를 저장하지 않는다.
static void Read_MapSources(Studio& s)
{
	const fs::path root = "../DNF/Assets";

	for (const string domain : {"Town", "Dungeon"})
	{
		const auto folder = root / domain;

		if (!fs::is_directory(folder))
		{
			continue;
		}

		for (const auto& entry :
			 fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied))
		{
			if (!entry.is_regular_file() ||
				(entry.path().extension() != ".dds" && entry.path().extension() != ".png"))
			{
				continue;
			}

			const auto relative = entry.path().lexically_relative(root);
			const string id = "Source/" + PathText(relative);
			const string group = "맵 · 던전/원본/" + PathText(relative.parent_path());

			Record(s, id, id, PathText(relative.filename()), group, PathText(relative));
		}
	}
}

// 레이드 시트를 일반 이미지로 다시 등록하면 검색 결과에 긴 띠 그림과 동작이 중복된다.
// 원본 파일 하나를 ID로 삼고 통합 리소스와 Effect Tool이 같은 프레임 표를 조회하게 한다.
static void RecordRaidSheet(Studio& s, const RAID_CLIP& source, const RAID_BOSS& boss,
	const string& caption, bool effect, set<string>& packed, const string& alias = {})
{
	const auto& part = source.sheet;
	const auto& path = part.strTexture;
	SpriteClip clip;
	clip.fps = source.fps;
	clip.domain = "pose";
	clip.owner = boss.owner;
	clip.vPageSize = {int(part.vSheetSize.x), int(part.vSheetSize.y)};
	clip.originalCount = static_cast<int>(part.Frames.size());

	// 잘라낸 영역의 크기가 프레임마다 바뀌어도 공통 기준점은 같은 화면 픽셀에 남도록 합집합을 구한다.
	int left = 0, top = 0, right = 0, bottom = 0;

	for (const auto& region : part.Frames)
	{
		const auto& r = region.Source;
		const int x = int(region.fLeft), y = int(region.fTop);
		left = min(left, x);
		top = min(top, y);
		right = max(right, x + int(r.w));
		bottom = max(bottom, y + int(r.h));
		auto& frame = clip.frames.emplace_back();
		frame.source = int(clip.frames.size()) - 1;
		frame.images.push_back(path);
		frame.regions.push_back({int(r.x), int(r.y), int(r.w), int(r.h), x, y});
	}

	clip.bounds = {left, top, right - left, bottom - top};

	for (auto& frame : clip.frames)
	{
		frame.rect = {0, 0, clip.bounds[2], clip.bounds[3]};
	}

	const bool paradox = path.starts_with("Paradox/");
	const bool harbor = path.starts_with("Harbor/");
	const string group = string(effect ? "이펙트/" : "애니메이션/") + (paradox ? "역설의 미궁/" : harbor ? "항구/" : "레이드/") + boss.title +
		(string_view(boss.owner) == "boss/venus" ? "/" + caption.substr(0, caption.rfind(" · ")) : "");

	const auto folder = path.substr(0, path.rfind('/') + 1);
	const string doc = path.starts_with("Paradox/Pattern/") ? "sheets.json" : paradox ? "clips.json" :
		path.starts_with("Raid/venus3/stars/") ? "stars.json" : path.ends_with("/walk.png") ? "walk.json" : path.find("/fx-") != string::npos ? "fx.json" : "clips.json";
	const auto& id = alias.empty() ? path : alias;
	Record(s, id, path, caption, group, path == "Paradox/Vanitas/body.png" ?
		"CEffect_Vanitas::Body" : harbor ? "Resource/Harbor/sheets.json" : "Resource/" + folder + doc);
	s.resourceIndex->clips.emplace(id, move(clip));
	packed.insert(path);
}

static array<unsigned, 2> PngSize(const fs::path& path);

static void Read_VanitasBody(Studio& s, set<string>& packed, const RAID_BOSS& boss)
{
	const string path = "Paradox/Vanitas/body.png";
	const auto [w, h] = PngSize("Resource/" + path);
	// 시트 좌표를 다시 쓰지 않고 실제 게임의 행동별 표본에서 UV와 발 오프셋을 복원한다.
	for (const auto& [action, title] : map<string, string>{{"idle","대기"}, {"walk","걷기"}, {"front","전방 공격"}, {"scatter","연쇄 착탄"}})
	{
		RAID_CLIP clip;
		clip.fps = 10.f;
		clip.sheet.strTexture = path;
		clip.sheet.vSheetSize = {float(w), float(h)};
		Shared::S2C_STATE state{};
		const bool front = action == "front";
		if (front || action == "scatter")
		{
			auto& cue = state.bossCues.emplace_back();
			cue.patternId = "vanitas." + action;
			cue.hitTick = front ? 8 : 10;
			cue.endTick = 20;
		}

		const int length = front ? 18 : action == "scatter" ? 10 : action == "walk" ? 16 : 2;
		for (int tick = 0; tick < length; tick += 2)
		{
			state.tick = tick;
			if (!state.bossCues.empty())
			{
				auto& cue = state.bossCues.front();
				cue.stage = state.tick < cue.hitTick ? "telegraph" : "impact";
			}

			const auto body = Client::CEffect_Vanitas::Body(state, 0.f, {}, false, action == "walk");
			const auto& uv = body.vUV;
			const auto width = roundf(uv.z * w), height = roundf(uv.w * h);
			clip.sheet.Frames.push_back({{roundf(uv.x * w), roundf(uv.y * h), width, height},
				roundf(body.Rect.x * width / body.Rect.w), roundf(body.Rect.y * height / body.Rect.h)});
		}

		RecordRaidSheet(s, clip, boss, string(boss.title) + " · " + title, false, packed,
			action == "idle" ? path : "motion/paradox/vanitas/" + action);
	}
}

static void Read_EncounterSheets(Studio& s, set<string>& packed)
{
	const auto stages = ReadResourceDoc("Resource/Paradox/stages.json");
	map<string, string> names;
	for (const auto& floor : stages.at("stages"))
	{
		for (const auto& row : floor.at("bosses"))
		{
			const string actor = row.value("actor", "vanitas"), owner = "boss/" + actor;
			const string title = to_string(floor.at("floor").get<int>()) + "층 · " + row.at("displayName").get<string>();
			names[actor] = title;
			const RAID_BOSS boss{owner.c_str(), title.c_str(), ""};
			if (actor == "vanitas")
			{
				Read_VanitasBody(s, packed, boss);
				continue;
			}

			const string folder = "Paradox/Actors/" + actor + "/";
			const auto clips = ReadResourceDoc("Resource/" + folder + "clips.json");
			for (const string action : {"idle", "walk", "attack"})
			{
				const string label = action == "idle" ? "대기" : action == "walk" ? "걷기" : "공격";
				const auto clip = ReadClip(clips.at(action), folder + action + ".png");
				RecordRaidSheet(s, clip, boss, title + " · " + label, false, packed);
			}
		}
	}

	auto sheets = ReadResourceDoc("Resource/Paradox/Pattern/sheets.json");
	const auto harbor = ReadResourceDoc("Resource/Harbor/sheets.json");
	sheets.insert(sheets.end(), harbor.begin(), harbor.end());
	names["rubra"] = "왜곡된 욕신, 루브라";
	names["selgeiper"] = "비정의 셀게이퍼";
	for (const auto& row : sheets)
	{
		const string path = row.at("sheet");
		const bool body = row.at("body");
		const string key = path.substr(path.rfind('/') + 1, path.size() - path.rfind('/') - 5);
		const string actor = row.at("actor");
		const string owner = "boss/" + actor;
		const string title = names.at(actor);
		const RAID_BOSS boss{owner.c_str(), title.c_str(), ""};
		const auto [w, h] = row.at("cell").get<array<float, 2>>();
		const auto [x, y] = row.at("foot").get<array<float, 2>>();
		RAID_CLIP clip;
		clip.sheet.strTexture = path;
		clip.sheet.vSheetSize = {4.f * w, 4.f * h};
		clip.fps = 12.f;
		for (int i = 0; i < 16; ++i)
		{
			clip.sheet.Frames.push_back({{(i % 4) * w, (i / 4) * h, w, h}, -x, -y});
		}

		const auto* pattern = Shared::Find_ParadoxPattern("paradox." + key);
		const string caption = pattern ? pattern->name : key == "disso_nantia.incoming" ? "쌍둥이 등장" :
			key == "nantia.change" ? "교대" : row.value("label", key);
		RecordRaidSheet(s, clip, boss, title + " · " + caption, !body, packed);
	}

	for (const string actor : {"noa", "bonoz"})
	{
		const bool noa = actor == "noa";
		const string id = "motion/paradox/" + actor;
		vector<vector<string>> poses;
		for (int i = 0; i < (noa ? 15 : 36); ++i)
		{
			poses.push_back({"Paradox/Entrance/bridge/" + actor + to_string(i + (noa ? 0 : 9)) + ".png"});
		}

		RecordMotion(s, id, noa ? "날아오르는 자, 노아" : "여행 중인 보노즈", "역설의 미궁/입구",
			poses, 1000. / (noa ? 150 : 100), "CParadoxEntrance");
		auto& clip = s.resourceIndex->clips.at(id);
		clip.bounds = {0, 0, noa ? 97 : 215, noa ? 135 : 181};
		for (auto& frame : clip.frames)
		{
			const auto [w, h] = PngSize("Resource/" + frame.images.front());
			frame.rect = {0, 0, clip.bounds[2], clip.bounds[3]};
			frame.regions.push_back({0, 0, int(w), int(h), (clip.bounds[2] - int(w)) / 2, clip.bounds[3] - int(h)});
		}
	}
}

static void ReadRaidSheets(Studio& s, set<string>& packed)
{
	if (!s.raids)
	{
		return;
	}

	const auto& bosses = s.raids->bosses;

	for (size_t i = 0; i < bosses.size() + s.raids->phases.size(); ++i)
	{
		const bool phase = i >= bosses.size();
		const auto& boss = phase ? raidBosses.back() : raidBosses.at(i);
		const auto& look = phase ? s.raids->phases.at(i - bosses.size()) : bosses.at(i);
		string title = boss.title;

		if (i >= 3)
		{
			const int number = int(i) - 2;
			const auto& rows = s.game.at("venusPatterns");
			const auto it = find_if(rows.begin(), rows.end(), [number](const Json& row)
			{
				return row.at("gate") == 3 && row.at("phase") == number;
			});

			title = to_string(number) + "페이즈 · " + (it == rows.end() ? title : it->at("boss").get<string>());
		}

		RecordRaidSheet(s, look.idle, boss, title + " · 대기", false, packed);
		if (!look.bFieldActor)
		{
			RecordRaidSheet(s, look.walk, boss, title + " · 걷기", false, packed);
		}
		RecordRaidSheet(s, look.attack, boss, title + " · 공격", false, packed);
		RecordRaidSheet(s, look.effect, boss, title + " · 이펙트", true, packed);

		if (look.bFieldActor)
		{
			continue;
		}

		ifstream source("Resource/" + look.folder + "fx.json");
		const auto fx = Json::parse(source);
		const int count = fx.at("frames"), columns = fx.at("columns");
		const float w = fx.at("cell").at(0), h = fx.at("cell").at(1);
		const float pivotX = fx.at("pivot").at(0), pivotY = fx.at("pivot").at(1);
		if (count < 1 || count > 4096 || columns < 1 || w < 1 || h < 1)
		{
			throw runtime_error("관문 시트의 프레임 정보가 잘못되었습니다. " + look.folder);
		}

		for (const auto& [key, row] : fx.at("clips").items())
		{
			RAID_CLIP clip;
			const bool ready = key.ends_with("-ready");
			const auto& rows = s.game.at("venusPatterns");
			const auto it = find_if(rows.begin(), rows.end(), [&](const Json& pattern)
			{
				return pattern.at("gate") == min(3, int(i)) && pattern.at("phase") == max(1, int(i) - 2) &&
					pattern.at("id") == key.substr(0, key.find('-'));
			});
			const int ticks = it == rows.end() ? 8 :
				ready ? it->at("windup").get<int>() : max(8, it->value("logicDuration", 1));
			clip.fps = float(count * Shared::TICKS_PER_SECOND) / ticks;
			clip.sheet.strTexture = look.folder + row.at("file").get<string>();
			clip.sheet.vSheetSize = {w * columns, h * ((count + columns - 1) / columns)};
			for (int frame = 0; frame < count; ++frame)
			{
				clip.sheet.Frames.push_back({{(frame % columns) * w, (frame / columns) * h, w, h}, -pivotX, -pivotY});
			}

			const string label = title + (key.ends_with("-ready") ? " · 전조 " : " · 타격 ") + row.at("label").get<string>();
			RecordRaidSheet(s, clip, boss, label, true, packed);
		}
	}

	auto Stars = ReadResourceDoc("Resource/Raid/venus3/stars/stars.json");
	auto& Layers = Stars.at("layers");
	Layers.push_back(Stars.at("ray"));
	for (const auto& Row : Layers)
	{
		const auto strPath = Row.at("sheet").get<string>();
		const auto Clip = ReadClip(Row, strPath);
		const auto strLabel = "3페이즈 · 수선화 별자리 · " + Row.at("label").get<string>();
		RecordRaidSheet(s, Clip, raidBosses.back(), strLabel, true, packed);
		s.resourceIndex->clips.at(strPath).blend = Row.at("light").get<bool>() ? "additive" : "alpha";
	}
}

// 전투에서 쓰는 키와 파일 이름은 서로 다르다. 합성 카탈로그에 없는 보조 시트도
// 클라이언트와 같은 키로 등록해 All Effects의 표본부터 실제 원본 셀까지 찾을 수 있게 한다.
static void Read_ReplaySheets(Studio& s, set<string>& Packed)
{
	const fs::path Resource = "Resource";
	auto& Index = *s.resourceIndex;
	struct REPLAY_SHEET
	{
		string Path, ID, Owner, Title, Action;
	};
	vector<REPLAY_SHEET> Sheets{
		{"Effect/Breaker/ctrl", "rep/breaker.practice.ctrl.", "character/breaker", "Ctrl · 씨 베인", "브레이커 → Ctrl"},
		{"Effect/Breaker/Neo", "rep/neo", "character/breaker", "Alt · 해신낙연", "브레이커 → Alt"}
	};

	// 브레이커의 기본 PvE 시연은 같은 키의 저작용 효과와 이름이 다를 수 있다.
	for (const auto& Skill : Shared::g_BreakerPractice)
	{
		const string Key = Skill.pKey;
		const auto Label = ReplayKey(Key);
		Sheets.push_back({"Effect/Breaker/" + Key, "rep/breaker.practice." + Key + ".", "character/breaker",
						  Label + " · " + Skill.pName, "브레이커 → " + Label});
	}

	// 귀검사의 원본 이름과 직업은 합성 카탈로그와 같다. 별도 시연이 없는 키는 아래에서 건너뛴다.
	for (const string Key : {"basic", "q", "w", "e", "r", "t", "y", "ctrl", "a", "s", "d", "f", "g", "h", "alt"})
	{
		const auto Label = ReplayKey(Key);

		for (const bool bWeapon : {true, false})
		{
			const string Skill = (bWeapon ? "weaponmaster." : "ghostblade.") + Key;
			const string Path = (bWeapon ? "Effect/WeaponMaster/" : "Effect/GhostBlade/") + Key;
			const string Name = s.assets.at(Index.positions.at(Skill)).name;
			Sheets.push_back({Path, "rep/" + Skill + ".", Index.clips.at(Skill).owner, Label + " · " + Name,
							  (bWeapon ? "웨펀마스터 → " : "검귀 → ") + Label});
		}
	}

	for (const auto& Sheet : Sheets)
	{
		const auto File = Resource / (Sheet.Path + ".json");

		if (!fs::is_regular_file(File))
		{
			continue;
		}

		const auto Book = ReadResourceDoc(File);
		const int iPages = Book.at("pages");

		if (iPages < 1 || iPages > 16)
		{
			throw runtime_error("스킬 시연 시트 수 오류 " + Sheet.Title);
		}

		for (int i = 0; i < iPages; ++i)
		{
			const string ID = Sheet.ID + to_string(i);
			const string Path = Sheet.Path + to_string(i) + ".png";
			const auto [w, h] = PngSize(Resource / Path);
			auto& Clip = Index.clips[ID];
			Clip.bReplayPage = true;
			// 한 시각에 여러 셀이 동시에 쓰인다. 원본 목록은 한 표본에 한 셀씩,
			// 전투 합성은 시연에 기록된 ms와 실제 시전 길이로 재생한다.
			Clip.fps = EFFECT_PREVIEW_FPS;
			Clip.vPageSize = {int(w), int(h)};
			Clip.owner = Sheet.Owner;
			Clip.blend = "premultiplied";
			Clip.selection = "1배속에서 저장 순서대로 초당 " + to_string(EFFECT_PREVIEW_FPS) +
				"장을 넘깁니다. 실제 시간과 합성은 All Effects → " + Sheet.Action + "에서 확인합니다.";
			Record(s, ID, Path, Sheet.Title + " · 원본 셀 " + to_string(i + 1), EffectGroup(Clip.owner) + "/" + Sheet.Title,
				   Book.at("source"));
			Packed.insert(Path);
		}

		for (const auto& Cell : Book.at("cells"))
		{
			const auto [iPage, x, y, w, h] = Cell.at("region").get<array<int, 5>>();
			const string ID = Sheet.ID + to_string(iPage);
			auto& Clip = Index.clips.at(ID);
			const int iFrame = Cell.at("frame");
			const auto& Image = Cell.at("img").get_ref<const string&>();
			auto& Page = Index.ReplayCells[ID];
			const auto Found = Page.find({x, y});

			// 천제극섬의 월드와 화면 고정 장면이 같은 셀을 공유한다. 원본 목록에서는 한 번만 표시한다.
			if (Found != Page.end())
			{
				const auto& Original = Clip.frames.at(Found->second.iFrame);

				if (Found->second.strImage != Image || Original.source != iFrame ||
					Original.rect != array<int, 4>{x, y, w, h})
				{
					throw runtime_error("시연 원본 셀 충돌 " + ID);
				}

				continue;
			}

			Page[{x, y}] = {Image, int(Clip.frames.size())};
			Clip.frames.push_back({{x, y, w, h}, iFrame});
			Clip.originalCount = max(Clip.originalCount, iFrame + 1);
		}
	}

	const string Handling = "Effect/WeaponMaster/handling.png";

	if (fs::is_regular_file(Resource / Handling))
	{
		const string ID = "weaponmaster/handling";
		auto& Clip = Index.clips[ID];
		Clip.owner = "character/diver";
		Clip.vPageSize = {1920, 832};
		Clip.fps = 20.;
		Clip.selection = "대기 검 5장, 낙하 검과 궤적, 착탄광을 순서대로 표시합니다.";

		const auto Add = [&](int x, int y, int w, int h, int count)
		{
			for (int i = 0; i < count; ++i)
			{
				Clip.frames.push_back({{x + i * w, y, w, h}, int(Clip.frames.size())});
			}
		};

		Add(0, 0, 144, 208, 5);
		Add(720, 0, 64, 176, 1);
		Add(800, 0, 32, 376, 6);
		Add(992, 0, 144, 656, 5);
		Add(0, 216, 128, 200, 6);
		Add(0, 416, 140, 160, 7);
		Add(0, 672, 320, 148, 6);
		Clip.originalCount = int(Clip.frames.size());
		Record(s, ID, Handling, "Alt · 이기어검술 · 대기와 낙하", EffectGroup(Clip.owner) + "/시연",
			   "SkillReplay/Swordman/HandlingSword.rep");
		Packed.insert(Handling);
	}

	for (const bool bCutin : {true, false})
	{
		const string Folder = bCutin ? "Effect/SwordCutins/" : "Effect/SwordLayers/";
		const auto File = Resource / Folder / "tracks.json";

		if (!fs::is_regular_file(File))
		{
			continue;
		}

		const auto Book = ReadResourceDoc(File);

		for (const auto& [Skill, Row] : Book.at("tracks").items())
		{
			const auto It = Index.positions.find(Skill);

			if (It == Index.positions.end())
			{
				continue;
			}

			const string ID = (bCutin ? "cutin/" : "layers/") + Skill;
			const string Path = Folder + Skill + ".png";

			if (Row.at("atlas") != Path)
			{
				throw runtime_error("귀검사 보조 시트 경로 오류 " + ID);
			}

			auto& Clip = Index.clips[ID];
			Clip.owner = Index.clips.at(Skill).owner;

			const auto [w, h] = PngSize(Resource / Path);
			Clip.vPageSize = {int(w), int(h)};
			Clip.fps = Row.value("fps", double(EFFECT_PREVIEW_FPS));
			Clip.original = Row.value("sourceImg", "");
			Clip.selection = "원본 셀 목록입니다. 시연의 빈 구간과 순서는 All Effects에서 재생합니다.";

			for (const auto& Frame : Row.at("frames"))
			{
				const int iFrame = Frame.at("sourceFrame");
				Clip.frames.push_back({Frame.at("rect").get<array<int, 4>>(), iFrame});
				Clip.originalCount = max(Clip.originalCount, iFrame + 1);
			}

			const string Name = ReplayKey(Skill.substr(Skill.rfind('.') + 1)) + " · " + s.assets.at(It->second).name +
								(bCutin ? " · 컷인" : " · 보조 효과");

			Record(s, ID, Path, Name, EffectGroup(Clip.owner) + "/시연", Row.at("replay"));
			Packed.insert(Path);
		}
	}
}

// 한 원음을 여러 키가 공유한다. 목록에는 파일 한 줄만 놓고 실제 시전 키를 모두 검색어에 남긴다.
static map<string, string> Sound_Folders(const Studio& s, map<string, string>& sources)
{
	map<string, string> folders;
	for (const auto& skill : Read_SkillBindings(s))
	{
		const string folder = "사운드/직업/" + SkillGroup(skill.action);
		const string title = skill.key + " · " + skill.name;
		for (const auto& cue : Effect_Sounds(s, skill.action))
		{
			auto& source = sources[cue.asset];
			if (source.find(title) == string::npos)
			{
				source += "\n" + title;
			}
			folders.try_emplace(cue.asset, folder);
		}
	}

	static const map<string, string> bosses{
		{"michaela", "미카엘라"}, {"sereina", "세레이나"}, {"ludis", "루디스"}, {"venus", "베누스"},
		{"vanitas", "바니타스"}, {"paradox.florian", "플로리안"}, {"paradox.disso_nantia", "디소 & 난티아"},
		{"paradox.nantia", "난티아"}, {"paradox.pius", "피우"}, {"paradox.vagus", "바구스"},
		{"harbor.rubra", "루브라"}, {"harbor.selgeiper", "셀게이퍼"}};
	for (const auto& [id, track] : s.resourceIndex->soundTracks)
	{
		for (const auto& [prefix, name] : bosses)
		{
			if (id.starts_with(prefix))
			{
				for (const auto& cue : track.cues)
				{
					folders.try_emplace(cue.asset, "사운드/보스/" + name);
				}
				break;
			}
		}
	}
	return folders;
}

void BuildAssets(Studio& s)
{
	s.assets.clear();
	s.resourceIndex = make_shared<ResourceIndex>();
	set<string> packed;

	ReadEffects(s, packed);
	Read_ReplaySheets(s, packed);
	ReadRaidSheets(s, packed);
	Read_EncounterSheets(s, packed);
	map<string, string> sources, labels;
	const auto ui = ReadResourceDoc(Path_FromUtf8("Assets/UI_출처.json"));

	for (const auto& row : ui)
	{
		sources[row.at("id").get<string>()] = row.at("source");
	}

	const auto refs = ReadResourceDoc(Path_FromUtf8("Assets/선별_출처.json"));

	for (const auto& row : refs)
	{
		string path = row.at("file");

		if (path.starts_with("Resource/") && row.at("source").is_array() && !row.at("source").empty())
		{
			sources[path.substr(9)] = row.at("source").front().get<string>();
		}
	}

	// 게임 HUD와 같은 슬롯 정의에서 아이콘 이름을 읽어 한글 스킬명으로도 찾을 수 있다.
	for (const auto& job : s.game.at("classes"))
	{
		for (const char* list : {"skills", "additionalSkills"})
		{
			if (!job.contains(list))
			{
				continue;
			}

			for (const auto& skill : job.at(list))
			{
				if (skill.contains("iconId"))
				{
					labels["Skill/" + skill.at("iconId").get<string>() + ".png"] = skill.at("name").get<string>();
				}
			}
		}
	}

	for (const auto& skill : s.game.at("extraSkills"))
	{
		if (skill.contains("iconId"))
		{
			labels["Skill/" + skill.at("iconId").get<string>() + ".png"] = skill.at("name").get<string>();
		}
	}

	for (const auto& [key, node] : s.game.at("tree").items())
	{
		if (node.at("skill").contains("iconId"))
		{
			labels["Skill/" + node.at("skill").at("iconId").get<string>() + ".png"] =
				node.at("skill").at("name").get<string>() + " · " + node.at("name").get<string>();
		}
	}

	const auto& neo = s.game.at("neoAwakening");

	if (neo.contains("iconId"))
	{
		labels["Skill/" + neo.at("iconId").get<string>() + ".png"] = neo.at("name").get<string>();
	}

	for (const auto& Skill : Shared::g_BreakerPractice)
	{
		labels[string("Skill/") + Skill.pIcon + ".png"] = ReplayKey(Skill.pKey) + " · " + Skill.pName;
	}

	if (fs::exists("Data/soundCatalog.json"))
	{
		const auto sounds = ReadResourceDoc("Data/soundCatalog.json");

		for (const auto& row : sounds.at("sounds"))
		{
			const string id = row.at("id");
			sources[id] = row.at("source").get<string>() + "\n" + row.at("verification").get<string>();
			labels[id] = row.at("label");
		}
	}

	Read_SequenceAudio(s, labels, sources);
	const auto soundFolders = Sound_Folders(s, sources);
	for (const auto& file : fs::recursive_directory_iterator("Resource"))
	{
		if (!file.is_regular_file())
		{
			continue;
		}

		string id = PathText(file.path().lexically_relative("Resource"));

		if (packed.contains(id))
		{
			continue;
		}

		const auto folder = soundFolders.find(id);
		Record(s, id, id, labels.contains(id) ? labels[id] : PathText(file.path().stem()),
			   folder == soundFolders.end() ? Domain(id) : folder->second, sources[id]);
	}

	Read_MapSources(s);
	ReadMotions(s);
	ReadSpriteMotions(s);

	for (size_t i = 0; i < s.assets.size(); ++i)
	{
		auto* folder = &s.resourceIndex->tree;
		const auto& path = s.assets[i].group;
		size_t begin = 0;

		while (begin < path.size())
		{
			auto slash = path.find('/', begin);
			folder = &folder->folders[path.substr(begin, slash - begin)];

			if (slash == string::npos)
			{
				break;
			}

			begin = slash + 1;
		}

		const auto clip = s.resourceIndex->clips.find(s.assets[i].id);

		if (clip != s.resourceIndex->clips.end() && !clip->second.parts.empty())
		{
			folder->folders[s.assets[i].name].asset = i;
		}
		else
		{
			folder->entries.push_back(i);
		}
	}
}

int AssetFrames(const Studio& s, const string& id)
{
	const auto& clips = s.resourceIndex->clips;
	auto it = clips.find(id);

	return it == clips.end() ? 1 : static_cast<int>(it->second.frames.size());
}

double AssetFps(const Studio& s, const string& id)
{
	const auto& clips = s.resourceIndex->clips;
	auto it = clips.find(id);

	return it == clips.end() ? 1. : it->second.fps;
}

// 시퀀서의 배우 선택과 이펙트 상세는 같은 원본을 같은 캐릭터로 분류한다.
string AssetOwner(const Studio& s, const string& id)
{
	const auto& clips = s.resourceIndex->clips;
	const auto clip = clips.find(id);

	if (clip != clips.end() && !clip->second.owner.empty())
	{
		return clip->second.owner;
	}

	if (id.starts_with("Appearance/") || id.starts_with("motion/appearance/") || id.starts_with("motion/fitting/"))
	{
		return "character/breaker";
	}

	string actor;

	if (id.starts_with("Actor/Winter/"))
	{
		return "world/dock/" + PathText(Path_FromUtf8(id).stem());
	}

	if (id == "Actor/raidgate.png")
	{
		return "world/dock/raidgate";
	}

	if (id.starts_with("motion/field/"))
	{
		actor = id.substr(13, id.find('/', 13) - 13);
	}
	else if (id.starts_with("Actor/Motion/"))
	{
		actor = id.substr(13, id.find('/', 13) - 13);
	}
	else if (id.starts_with("motion/"))
	{
		actor = id.substr(7);
	}
	else if (id.starts_with("Actor/"))
	{
		actor = id.substr(6, id.find_first_of("_.", 6) - 6);
	}

	if (actor == "pilot")
	{
		return "character/breaker";
	}

	if (actor == "diver" || actor == "keeper")
	{
		return "character/" + actor;
	}

	if (actor == "warden")
	{
		return "boss/warden";
	}

	if (actor == "crab" || actor == "wisp")
	{
		return "monster/" + actor;
	}

	return {};
}

static void SetPreviewSampling(const ImDrawList*, const ImDrawCmd* cmd)
{
	const auto rs = static_cast<ImGui_ImplDX11_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);

	if (!rs)
	{
		return;
	}

	rs->DeviceContext->PSSetSamplers(0, 1, &rs->SamplerNearest);

	if (cmd->UserCallbackData)
	{
		rs->DeviceContext->OMSetBlendState(static_cast<ID3D11BlendState*>(cmd->UserCallbackData), nullptr,
										   0xffffffff);
	}
}

static void Set_ReplaySampling(const ImDrawList*, const ImDrawCmd* pCommand)
{
	const auto State = static_cast<ImGui_ImplDX11_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);

	if (State)
	{
		State->DeviceContext->PSSetSamplers(0, 1, &State->SamplerLinear);
		State->DeviceContext->OMSetBlendState(static_cast<ID3D11BlendState*>(pCommand->UserCallbackData), nullptr, 0xffffffff);
	}
}

// PS_REPLAY의 원본 RGB에는 이미 텍스처 알파가 곱해져 있다. 정점에서 명령의 알파만
// 한 번 더 곱하고, 빛에는 ONE, 나머지에는 INV_SRC_ALPHA로 배경을 섞는다.
static bool Begin_ReplaySampling(Studio& s, ImDrawList& Draw, bool bLight)
{
	auto& Blend = bLight ? s.resourceIndex->pReplayLight : s.resourceIndex->pReplayAlpha;

	if (!Blend)
	{
		D3D11_BLEND_DESC Desc{};
		auto& Target = Desc.RenderTarget[0];
		Target.BlendEnable = TRUE;
		Target.SrcBlend = D3D11_BLEND_ONE;
		Target.DestBlend = bLight ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
		Target.SrcBlendAlpha = D3D11_BLEND_ONE;
		Target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
		Target.BlendOp = Target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
		Target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

		if (!s.device || FAILED(s.device->CreateBlendState(&Desc, &Blend)))
		{
			s.status = "시연 시트의 합성 상태를 생성하지 못했습니다.";
			return false;
		}
	}

	Draw.AddCallback(Set_ReplaySampling, Blend.Get());

	return true;
}

// 독립 시트의 가산은 SRC_ALPHA + ONE, 필드의 BS_Additive는 ONE + ONE이다.
// 두 경로 모두 가장 가까운 텍셀을 읽고 그림이 끝나면 ImGui의 기본 상태로 복귀한다.
static void BeginPreviewSampling(Studio& s, ImDrawList& draw, bool additive, bool field = false)
{
	static ComPtr<ID3D11BlendState> glow, fieldGlow;
	auto& state = field ? fieldGlow : glow;

	if (additive && !state)
	{
		D3D11_BLEND_DESC blend{};
		auto& b = blend.RenderTarget[0];
		b.BlendEnable = TRUE;
		b.SrcBlend = field ? D3D11_BLEND_ONE : D3D11_BLEND_SRC_ALPHA;
		b.DestBlend = D3D11_BLEND_ONE;
		b.SrcBlendAlpha = D3D11_BLEND_ZERO;
		b.DestBlendAlpha = D3D11_BLEND_ONE;
		b.BlendOp = b.BlendOpAlpha = D3D11_BLEND_OP_ADD;
		b.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		s.device->CreateBlendState(&blend, &state);
	}

	draw.AddCallback(SetPreviewSampling, additive ? state.Get() : nullptr);
}

static string Visual_Path(const Studio& s, const string& key)
{
	if (!key.starts_with("effect/"))
	{
		return key;
	}
	if (s.resourceIndex)
	{
		const auto& positions = s.resourceIndex->positions;
		const auto found = positions.find(key.substr(7));
		if (found != positions.end() && found->second < s.assets.size())
		{
			return s.assets[found->second].path;
		}
	}
	return {};
}

void Prime_OpeningTextures(Studio& s, ID3D11Device* device)
{
	if (!device || (device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED))
	{
		return;
	}

	// 첫 장을 디코딩할 때만 수백 ms가 걸리는 대형 시트가 있다. 로비에서는 초기 화면만 준비하고
	// 여유 메모리가 작거나 개별 파일 준비가 실패한 경우 그리기 시점의 기존 로딩 경로를 남긴다.
	constexpr uint64_t MiB = 1024 * 1024;
	uint64_t remaining = 704 * MiB;
	MEMORYSTATUSEX memory{};
	memory.dwLength = sizeof(memory);
	if (GlobalMemoryStatusEx(&memory))
	{
		remaining = min<uint64_t>(remaining, memory.ullAvailPhys / 4);
	}

	Studio loader;
	loader.device = device;
	for (const auto& key : Opening_Visuals(s))
	{
		const auto path = Visual_Path(s, key);
		if (!path.starts_with("Effect/") || !path.ends_with(".png") || loader.textures.contains(path))
		{
			continue;
		}
		try
		{
			const auto [w, h] = PngSize(fs::path("Resource") / Path_FromUtf8(path));
			const auto bytes = uint64_t(w) * h * 4;
			if (bytes <= remaining && loader.Texture(path))
			{
				remaining -= bytes;
			}
		}
		catch (const exception& error)
		{
			OutputDebugStringA(error.what());
		}
	}
	s.textures.merge(loader.textures);
}

// 선택한 시전이 중간에 처음 쓰는 페이지도 미리 준비한다. 빠르게 다른 문서를 고르면
// 진행 중인 한 작업만 회수하고 마지막 선택을 처리한다. 작업에 UI나 문서의 주소를 넘기지 않는다.
struct SKILL_PAGE_LOAD
{
	string requested;
	future<decltype(Studio::textures)> pages;
};

static vector<string> Skill_Paths(const Studio& s, const string& action)
{
	vector<string> paths;
	for (const auto& binding : Read_SkillBindings(s))
	{
		if (binding.action != action)
		{
			continue;
		}

		const string& effect = binding.effect;
		const auto add = [&](const string& id)
		{
			const auto found = s.resourceIndex->positions.find(id);
			if (found == s.resourceIndex->positions.end())
			{
				return false;
			}
			const auto& path = s.assets.at(found->second).path;
			if (path.starts_with("Effect/") && !s.textures.contains(path))
			{
				paths.push_back(path);
			}
			return true;
		};

		string prefix = "rep/" + effect + ".";
		if (binding.job == 0)
		{
			prefix = effect == "neo" ? "rep/neo" : "rep/breaker.practice." +
				(effect == "awakening" ? "ctrl" : effect) + ".";
		}
		// 페이지 수는 BuildAssets에서 검증한 시연 인덱스의 끝으로 정한다.
		int page = 0;
		while (add(prefix + to_string(page)))
		{
			++page;
		}
		if (!page)
		{
			add(effect);
		}
		add("cutin/" + effect);
		add("layers/" + effect);
		break;
	}
	return paths;
}

static auto Load_Pages(ComPtr<ID3D11Device> device, vector<string> paths)
{
	Studio loader;
	loader.device = device.Get();
	if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
	{
		try
		{
			for (const auto& path : paths)
			{
				loader.Texture(path);
			}
		}
		catch (...)
		{
			CoUninitialize();
			throw;
		}
		CoUninitialize();
	}
	return move(loader.textures);
}

bool Ready_SkillPages(Studio& s, const string& action)
{
	if (!s.windows.clientConnected || !s.resourceIndex || !s.device ||
		!(action.starts_with("breaker.") || action.starts_with("weaponmaster.") || action.starts_with("ghostblade.")) ||
		(s.device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED))
	{
		return true;
	}

	auto& cache = s.resourceIndex->skillPages;
	if (!cache)
	{
		cache = make_shared<SKILL_PAGE_LOAD>();
	}

	try
	{
		if (cache->pages.valid())
		{
			if (cache->pages.wait_for(chrono::seconds(0)) != future_status::ready)
			{
				return false;
			}
			s.textures.merge(cache->pages.get());
		}
		if (action != cache->requested)
		{
			cache->requested = action;
			auto paths = Skill_Paths(s, action);
			if (!paths.empty())
			{
				cache->pages = async(launch::async, Load_Pages, ComPtr<ID3D11Device>(s.device), move(paths));
				return false;
			}
		}
	}
	catch (const exception& error)
	{
		// 읽지 못한 페이지만 그릴 때 기존 경로로 재시도한다.
		s.status = error.what();
	}
	return true;
}

// 게임의 월드 사각형을 편집기 캔버스로 한 번만 옮긴다. 시트의 셀 크기에 맞춰 다시 축소하지 않는다.
void Draw_FieldVisual(Studio& s, ImDrawList& draw, const Client::FIELD_VISUAL& visual, ImVec2 origin, float scale)
{
	using Engine::VTXTEX_PASS;
	const auto& rect = visual.rect;
	const auto& color = visual.color;

	if (rect.w <= 0 || rect.h <= 0 || scale <= 0 || color.w <= 0)
	{
		return;
	}

	const bool bReplay = visual.pass == VTXTEX_PASS::REPLAY_ALPHA || visual.pass == VTXTEX_PASS::REPLAY_LIGHT;
	const auto Pixel = [bReplay](float f) { return bReplay ? f : round(f); };
	const ImVec2 lo{Pixel(origin.x + scale * rect.x), Pixel(origin.y + scale * rect.y)};
	const ImVec2 radius{max(1.f, Pixel(scale * rect.w)) * .5f, max(1.f, Pixel(scale * rect.h)) * .5f};
	const ImVec2 center{lo.x + radius.x, lo.y + radius.y};
	const auto tint = ImGui::ColorConvertFloat4ToU32({color.x, color.y, color.z, color.w});

	if (visual.pass == VTXTEX_PASS::ELLIPSE)
	{
		// 별자리 반구는 원의 위 절반을 읽는다. 아래쪽을 지면에서 자른다.
		const bool half = visual.uv.w == .5f;
		const ImVec2 mid{center.x, center.y + (half ? radius.y : 0.f)};
		const ImVec2 r{radius.x, radius.y * (half ? 2.f : 1.f)};

		if (half)
			draw.PushClipRect(lo, {mid.x + r.x, mid.y}, true);

		const float stroke = scale * visual.stroke;

		if (stroke > 0 && stroke < min(r.x, r.y))
		{
			// 필드의 외곽선은 반지름 안쪽에만 생긴다. ImGui에서는 가운데 선을 반 두께만큼 줄인다.
			draw.AddEllipse(mid, {r.x - stroke * .5f, r.y - stroke * .5f},
							tint, visual.rotation, 64, stroke);
		}
		else
		{
			draw.AddEllipseFilled(mid, r, tint, visual.rotation, 64);
		}

		if (half)
			draw.PopClipRect();

		return;
	}

	const float c = cos(visual.rotation), sn = sin(visual.rotation);
	const ImVec2 right{c * radius.x, sn * radius.x}, down{-sn * radius.y, c * radius.y};
	const ImVec2 a{center.x - right.x - down.x, center.y - right.y - down.y};
	const ImVec2 b{center.x + right.x - down.x, center.y + right.y - down.y};
	const ImVec2 d{center.x - right.x + down.x, center.y - right.y + down.y};
	const ImVec2 e{center.x + right.x + down.x, center.y + right.y + down.y};

	if (visual.pass == VTXTEX_PASS::COLOR)
	{
		draw.AddQuadFilled(a, b, e, d, tint);
		return;
	}

	const auto path = Visual_Path(s, visual.key);
	auto* srv = path.empty() || !s.device ? nullptr : s.Texture(path);

	if (!srv)
	{
		return;
	}

	const auto id = static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(srv));
	const auto& uv = visual.uv;
	const ImVec2 u0{uv.x, uv.y}, u1{uv.x + uv.z, uv.y + uv.w};

	if (bReplay)
	{
		// 별자리의 원본 BC7은 이미 빛의 RGB가 있는 독립 시트다. 게임의 PS_REPLAY처럼
		// 셀 내부 선형 표본과 ONE + ONE을 쓰고 8비트를 넘는 광량만 한 번 더 더한다.
		if (path.starts_with("Raid/venus3/stars/"))
		{
			const auto Clip = s.resourceIndex->clips.find(path);
			if (Clip == s.resourceIndex->clips.end() || !Begin_ReplaySampling(s, draw, true))
			{
				return;
			}
			const auto [w, h] = Clip->second.vPageSize;
			const ImVec2 First{u0.x + .5f / w, u0.y + .5f / h};
			const ImVec2 Last{u1.x - .5f / w, u1.y - .5f / h};
			const float fGain = color.x * color.w;
			for (float i = 0; i < fGain; i += 1.f)
			{
				const float fLight = min(1.f, fGain - i);
				const auto Light = ImGui::ColorConvertFloat4ToU32({fLight, fLight, fLight, 1});
				draw.AddImageQuad(id, a, b, e, d, First, {Last.x, First.y}, Last, {First.x, Last.y}, Light);
			}
			draw.AddCallback(ImDrawCallback_ResetRenderState, nullptr);
			return;
		}
		const auto Clip = s.resourceIndex->clips.find(visual.key.substr(7));

		if (Clip == s.resourceIndex->clips.end() || !Clip->second.bReplayPage ||
			!Begin_ReplaySampling(s, draw, visual.pass == VTXTEX_PASS::REPLAY_LIGHT))
		{
			return;
		}

		const auto [w, h] = Clip->second.vPageSize;
		const float dx = copysign(.5f / w, uv.z), dy = copysign(.5f / h, uv.w);
		const ImVec2 First{u0.x + dx, u0.y + dy}, Last{u1.x - dx, u1.y - dy};
		const auto RGBA = ImGui::ColorConvertFloat4ToU32({color.x * color.w, color.y * color.w, color.z * color.w, color.w});
		draw.AddImageQuad(id, a, b, e, d, First, {Last.x, First.y}, Last, {First.x, Last.y}, RGBA);
		draw.AddCallback(ImDrawCallback_ResetRenderState, nullptr);
		return;
	}

	const bool additive = visual.pass == VTXTEX_PASS::ADDITIVE;

	// ImGui의 정점 색은 채널당 8비트다. 1보다 큰 푸른 용의 색 배율은 초과분만 같은 UV로 더한다.
	const float gain = min(8.f, max({color.x, color.y, color.z}));

	for (float i = 0; i == 0 || i < gain; i += 1.f)
	{
		const auto rgba = ImGui::ColorConvertFloat4ToU32({color.x - i, color.y - i, color.z - i, color.w});

		BeginPreviewSampling(s, draw, additive || i > 0, additive);
		draw.AddImageQuad(id, a, b, e, d, u0, {u1.x, u0.y}, u1, {u0.x, u1.y}, rgba);
		draw.AddCallback(ImDrawCallback_ResetRenderState, nullptr);
	}
}

// CPlayer의 로컬 시전처럼 연출에 이미 몸이 들어간 구간에는 별도 배우를 생략한다.
// true는 해당 구간을 처리했다는 뜻이다. 숨긴 순간에 기본 자세를 다시 그리면 몸이 두 개가 된다.
bool Draw_SkillMotion(Studio& s, ImDrawList& draw, const string& actionId, const string& asset,
					  float elapsedTicks, int ticks, ImVec2 feet, float scale)
{
	constexpr string_view prefix = "motion/field/";
	if (!s.resourceIndex || !asset.starts_with(prefix) || ticks <= 0 || elapsedTicks < 0 || scale <= 0.f)
	{
		return false;
	}

	const auto split = asset.find('/', prefix.size());
	if (split == string::npos)
	{
		return false;
	}
	const auto actor = asset.substr(prefix.size(), split - prefix.size());
	const auto found = s.resourceIndex->skillMotions.find(actor);
	if (found == s.resourceIndex->skillMotions.end())
	{
		return false;
	}
	const auto& motion = *found->second;
	const auto variant = asset.find('/', split + 1);
	string clip = asset.substr(split + 1, variant - split - 1);
	float progress = clamp(float(elapsedTicks) / ticks, 0.f, 1.f);
	if (actionId == "weaponmaster.ctrl" && elapsedTicks < ticks)
	{
		return true;
	}
	if (actionId == "weaponmaster.alt" && elapsedTicks >= 13)
	{
		clip = "idle";
	}
	else if (actionId == "ghostblade.w")
	{
		if (progress >= .16f)
		{
			clip = "idle";
		}
		else
		{
			progress = progress < .08f ? .2f : .4f;
		}
	}
	else if (actionId == "ghostblade.alt")
	{
		const float time = 1066.f + 6234.f * progress;
		if (time < 1666.f || (time >= 1833.f && time < 6582.f))
		{
			return true;
		}
		clip = time < 5917.f ? "idle" : "slash";
		progress = max(0.f, (time - 5917.f) / (7300.f - 5917.f));
	}
	else if (actionId == "ghostblade.ctrl")
	{
		const float time = 1016.f + 3717.f * progress;
		if (time < 2350.f)
		{
			progress = (time - 1016.f) / (2350.f - 1016.f);
		}
		else if (time < 3633.f)
		{
			clip = "thrust";
			progress = (time - 2350.f) / (3633.f - 2350.f);
		}
		else
		{
			clip = "slash";
			progress = (time - 3633.f) / (4733.f - 3633.f);
		}
	}

	const auto frames = motion.Clips.find(clip);
	if (frames == motion.Clips.end() || frames->second.empty())
	{
		return false;
	}
	const size_t step = Engine::CSpriteAnimation::Sample_Progress(progress, frames->second.size());
	const auto frame = clip == "idle" ? motion.Sample_Loop(clip, double(elapsedTicks) / Shared::TICKS_PER_SECOND) :
		frames->second.at(step);
	const auto transforms = motion.Transforms.find(clip);
	const auto pose = transforms == motion.Transforms.end() ? Client::MOTION_TRANSFORM{} : transforms->second.at(step);

	// 표적은 3칸 앞이다. 단공참과 섬단은 실전처럼 표적을 지나친다. 검귀의 원귀 이동은 효과가 담당한다.
	Shared::STATE_CAST cast{};
	cast.job = actor == "diver" ? 1 : 0;
	cast.skill = actionId == "weaponmaster.d" ? 8 : actionId == "weaponmaster.t" ? 12 : 0;
	cast.facing = 1;
	cast.x = cast.originX + 3;
	cast.y = cast.originY;
	const float travel = actor == "keeper" ? 0.f : Client::Get_CastTravel(cast).x;
	constexpr float dotScale = 2.f * Client::g_iCanvasSizeY / 1080.f;
	const Engine::float2_t origin{pose.vOffset.x * dotScale + travel * pose.fTravel, pose.vOffset.y * dotScale};
	const float cosine = cos(pose.fRotation), sine = sin(pose.fRotation);
	const auto DrawPart = [&](const string& name)
	{
		const auto& part = motion.Parts.at(name);
		const auto& sprite = part.Frames.at(frame);
		Client::FIELD_VISUAL visual{};
		visual.key = part.strTexture;
		visual.uv = Engine::CSprite::Atlas_UV(sprite.Source, part.vSheetSize, pose.bFlip);
		visual.rect = Engine::CSprite::Frame_Rect(sprite, origin, dotScale, pose.bFlip);
		// 부위의 중심도 발을 기준으로 돌려야 머리와 무기까지 같은 회전축을 공유한다.
		auto& rect = visual.rect;
		const float x = rect.x + .5f * rect.w - origin.x;
		const float y = rect.y + .5f * rect.h - origin.y;
		rect.x += x * (cosine - 1.f) - y * sine;
		rect.y += x * sine + y * (cosine - 1.f);
		visual.rotation = pose.fRotation;
		Draw_FieldVisual(s, draw, visual, feet, scale);
	};

	const string part = variant != string::npos ? asset.substr(variant + 1) : actor == "pilot" ? "odyssey" : "body";
	if (!motion.Parts.contains(part))
	{
		return false;
	}
	if (actor == "pilot")
	{
		DrawPart("base");
		DrawPart("default");
	}
	DrawPart(part);
	return true;
}

static void DrawSprite(Studio& s, ImDrawList* draw, const string& path, const array<int, 4>& cell, ImVec2 topLeft, ImVec2 area,
					   bool additive, ImU32 Color, const DnfTools::EFFECT_SAMPLE* pPose = nullptr, bool bReplay = false)
{
	auto srv = s.Texture(path);

	if (!srv || !s.device || area.x <= 0 || area.y <= 0)
	{
		return;
	}

	ComPtr<ID3D11Resource> resource;
	srv->GetResource(&resource);
	ComPtr<ID3D11Texture2D> texture;

	if (FAILED(resource.As(&texture)))
	{
		return;
	}

	D3D11_TEXTURE2D_DESC desc{};
	texture->GetDesc(&desc);

	const float w = cell[2] ? float(cell[2]) : float(desc.Width),
				h = cell[3] ? float(cell[3]) : float(desc.Height);
	const float scale = min(area.x / w, area.y / h);
	const ImVec2 lo{round(topLeft.x + (area.x - w * scale) / 2),
					round(topLeft.y + (area.y - h * scale) / 2)};
	const ImVec2 hi{lo.x + round(w * scale), lo.y + round(h * scale)};
	const ImVec2 uv0{float(cell[0]) / desc.Width, float(cell[1]) / desc.Height},
		uv1{(cell[0] + w) / desc.Width, (cell[1] + h) / desc.Height};

	if (bReplay)
	{
		if (!Begin_ReplaySampling(s, *draw, false))
		{
			return;
		}

		const int iAlpha = int(Color >> IM_COL32_A_SHIFT) & 255;
		Color = IM_COL32(iAlpha, iAlpha, iAlpha, iAlpha);
	}
	else
	{
		BeginPreviewSampling(s, *draw, additive);
	}

	const auto TextureID = static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(srv));

	if (!pPose)
	{
		// 원본과 위치·배율·각도가 같으면 기존 정수 픽셀 경계를 그대로 쓴다.
		draw->AddImage(TextureID, lo, hi, uv0, uv1, Color);
	}
	else
	{
		// 기준점은 원래 사각형의 중심이다. 화면은 아래가 +Y라서 (cos, sin)이 시계 방향의 오른쪽 축이다.
		// 배율은 회전 전에 적용한다. 잘라 읽는 원본 UV는 움직이지 않고 네 모서리만 옮긴다.
		const ImVec2 Center{(lo.x + hi.x) * .5f + pPose->x, (lo.y + hi.y) * .5f + pPose->y};
		const float fHalfWidth = (hi.x - lo.x) * .5f * pPose->scaleX;
		const float fHalfHeight = (hi.y - lo.y) * .5f * pPose->scaleY;
		const float fCos = cos(pPose->rotation);
		const float fSin = sin(pPose->rotation);
		const ImVec2 Right{fCos * fHalfWidth, fSin * fHalfWidth};
		const ImVec2 Down{-fSin * fHalfHeight, fCos * fHalfHeight};
		const ImVec2 TopLeft{Center.x - Right.x - Down.x, Center.y - Right.y - Down.y};
		const ImVec2 TopRight{Center.x + Right.x - Down.x, Center.y + Right.y - Down.y};
		const ImVec2 BottomRight{Center.x + Right.x + Down.x, Center.y + Right.y + Down.y};
		const ImVec2 BottomLeft{Center.x - Right.x + Down.x, Center.y - Right.y + Down.y};
		draw->AddImageQuad(TextureID, TopLeft, TopRight, BottomRight, BottomLeft,
						   uv0, {uv1.x, uv0.y}, uv1, {uv0.x, uv1.y}, Color);
	}

	draw->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

static void DrawWithOpacity(Studio& s, ImDrawList* draw, const string& id, double seconds, ImVec2 corner, ImVec2 size,
							float opacity, float fCanvasScale = 0.f)
{
	const auto& index = *s.resourceIndex;
	const auto found = index.positions.find(id);

	if (found == index.positions.end())
	{
		return;
	}

	const auto& a = s.assets[found->second];
	const ImU32 White = IM_COL32(255, 255, 255, int(255 * clamp(opacity, 0.f, 1.f)));
	const auto it = index.clips.find(id);

	if (it == index.clips.end())
	{
		if (a.path.ends_with(".png") || a.path.ends_with(".dds"))
		{
			DrawSprite(s, draw, a.path, {}, corner, size, false, White);
		}

		return;
	}

	const auto& clip = it->second;

	if (clip.frames.empty() || !isfinite(seconds))
	{
		return;
	}

	// 긴 Animation 박스에서 관문 배우는 대기·보행만 반복한다. 공격이 끝난 뒤의 대기는 DrawAssetAt에서 고른다.
	// 리소스 단독 확인과 이펙트는 정지한 마지막 프레임까지 볼 수 있어야 한다.
	const bool repeat = fCanvasScale > 0.f && (id == "motion/warden" || id.starts_with("motion/field/warden/") ||
		(id.starts_with("Raid/") && (id.ends_with("/idle.png") || id.ends_with("/walk.png"))));
	const auto ePlayback = repeat ? Engine::SPRITE_PLAYBACK::LOOP : Engine::SPRITE_PLAYBACK::HOLD_LAST;
	const size_t frame = Engine::CSpriteAnimation::Sample_Frame(seconds * clip.fps, clip.frames.size(), ePlayback);
	const auto& f = clip.frames[frame];

	if (!f.regions.empty())
	{
		const float k = min(size.x / clip.bounds[2], size.y / clip.bounds[3]);
		const ImVec2 foot{corner.x + (size.x - clip.bounds[2] * k) * .5f - clip.bounds[0] * k,
						  corner.y + (size.y - clip.bounds[3] * k) * .5f - clip.bounds[1] * k};

		for (size_t i = 0; i < f.images.size(); ++i)
		{
			const auto& r = f.regions[i];

			DrawSprite(s, draw, f.images[i], {r[0], r[1], r[2], r[3]}, {foot.x + r[4] * k, foot.y + r[5] * k},
					   {r[2] * k, r[3] * k}, clip.blend == "additive", White);
		}
	}
	else if (!f.images.empty())
	{
		for (const string& image : f.images)
		{
			DrawSprite(s, draw, image, {}, corner, size, false, White);
		}
	}
	else if (f.source >= 0)
	{
		// 원본 요소를 Solo로 보면 합성에 앞서 추출한 픽셀이 필요하다. 배우·배경과 마찬가지로
		// 완성된 클립의 변환과 불투명도를 이 요소에 한 번 더 적용하지 않는다.
		if (!clip.bCatalogEffect)
		{
			DrawSprite(s, draw, a.path, f.rect, corner, size, clip.blend == "additive", White, nullptr, clip.bReplayPage);
			return;
		}

		const auto& Style = clip.Style;
		const float fDuration = float(clip.frames.size() / clip.fps);
		auto Pose = DnfTools::SampleEffectStyle(Style, float(seconds), fDuration);

		if (!Pose.visible || Pose.opacity <= 0.f)
		{
			return;
		}

		// 개별 미리보기는 창에 맞춘 캔버스, 시퀀서는 전체 액션의 캔버스가 기준이다.
		// 속도를 포함한 위치만 픽셀 단위로 환산한다. 배율과 회전은 창 크기에 영향을 받지 않는다.
		if (fCanvasScale <= 0.f)
		{
			fCanvasScale = min(size.x / 1280.f, size.y / 720.f);
		}

		Pose.x *= fCanvasScale;
		Pose.y *= fCanvasScale;

		const bool bMoved = Pose.x != 0.f || Pose.y != 0.f || Pose.rotation != 0.f;
		const bool bScaled = Pose.scaleX != 1.f || Pose.scaleY != 1.f;
		const bool bAdditive = Style.pass == "inherit" ? clip.blend == "additive" : Style.pass == "additive";

		// SampleEffectStyle이 색상의 알파와 소멸 비율을 이미 합쳤다. 슬롯의 불투명도만 한 번 더 곱한다.
		const int iAlpha = int(255 * clamp(opacity * Pose.opacity, 0.f, 1.f));
		const ImU32 Color = IM_COL32(int(255 * Style.color[0]), int(255 * Style.color[1]),
									 int(255 * Style.color[2]), iAlpha);

		DrawSprite(s, draw, a.path, f.rect, corner, size, bAdditive, Color, bMoved || bScaled ? &Pose : nullptr);
	}
}

void DrawAssetAt(Studio& s, const string& id, double seconds, ImVec2 corner, ImVec2 size,
				 float fCanvasScale, ImDrawList* target)
{
	auto* draw = target ? target : ImGui::GetWindowDrawList();
	if (fCanvasScale > 0.f && id.starts_with("Raid/") && id.ends_with("/attack.png"))
	{
		const auto& clips = s.resourceIndex->clips;
		const auto attack = clips.find(id);
		if (attack != clips.end() && seconds * attack->second.fps >= attack->second.frames.size())
		{
			// 같은 페이즈의 대기 시트만 사용한다. 시트가 없으면 공격의 마지막 프레임을 유지한다.
			const string idle = id.substr(0, id.rfind('/')) + "/idle.png";
			if (clips.contains(idle))
			{
				DrawWithOpacity(s, draw, idle, seconds, corner, size, 1.f, fCanvasScale);
				return;
			}
		}
	}
	DrawWithOpacity(s, draw, id, seconds, corner, size, 1.f, fCanvasScale);
}

static bool MatchesEffectOwner(const Studio& s, const Asset& a, const string& owner)
{
	return a.group.starts_with("이펙트/") && (owner.empty() || AssetOwner(s, a.id) == owner);
}

bool Open_EffectSource(Studio& s, const string& id)
{
	if (!s.resourceIndex || !s.resourceIndex->clips.contains(id) ||
		!s.resourceIndex->positions.contains(id) ||
		!MatchesEffectOwner(s, s.assets.at(s.resourceIndex->positions.at(id)), ""))
	{
		s.status = "원본 이펙트 시트를 찾을 수 없습니다. " + id;
		return false;
	}

	// 인수가 이전 재생 목록 안에 있는 문자열일 수도 있다. 페이지를 교체하기 전에 복사한다.
	const string ID = id;

	SetPage(s, TOOL_PAGE::EFFECT);
	auto& Index = *s.resourceIndex;

	Select_Showcase(s, EFFECT_GROUP::SOURCE);
	Index.EffectPreview = {};
	Index.EffectPreview.strAsset = ID;
	Index.DataFiles.Search.front() = Index.AllEffects.Search.front() = 0;
	Index.DataFiles.strRevealed.clear();
	Index.AllEffects.strRevealed.clear();
	s.ownerFilter = AssetOwner(s, ID);
	s.SelectAsset(ID);
	s.windows.clientPreview = true;
	ShowPanel(s, PANEL::LIST);
	ShowPanel(s, PANEL::TIMELINE);
	ShowPanel(s, PANEL::DETAIL);

	return true;
}

static bool IsPlayableSound(const Asset& a)
{
	return Is_SequenceSound(a.path);
}

static bool Is_StageAsset(const Studio& s, const string& id)
{
	if (id.starts_with("BC7/"))
	{
		const auto png = Path_FromUtf8(id).filename().replace_extension(".png");

		return s.resourceIndex->positions.contains("Map/" + PathText(png));
	}

	return id.starts_with("Map/") || id.starts_with("Source/") || id.starts_with("Trial/") ||
		   id.starts_with("Tile/") || id.starts_with("Actor/Winter/") || id == "Actor/raidgate.png";
}

static bool IsMatch(const Studio& s, const Asset& a, const RESOURCE_LIST& List)
{
	switch (List.eCategory)
	{
	case RESOURCE_GROUP::ANIMATION:
		if (!a.group.starts_with("애니메이션/") && !a.id.starts_with("motion/") &&
			!a.id.starts_with("Actor/") && !a.id.starts_with("Appearance/"))
		{
			return false;
		}
		break;
	case RESOURCE_GROUP::EFFECT:
		if (!MatchesEffectOwner(s, a, List.strOwner))
		{
			return false;
		}
		break;
	case RESOURCE_GROUP::SOUND:
		if (!IsPlayableSound(a))
		{
			return false;
		}
		break;
	case RESOURCE_GROUP::MAP:
		if (!Is_StageAsset(s, a.id))
		{
			return false;
		}
		break;
	default:
		break;
	}

	const char* pSearch = List.Search.data();

	if (!*pSearch)
	{
		return true;
	}

	return a.id.find(pSearch) != string::npos || a.name.find(pSearch) != string::npos || a.path.find(pSearch) != string::npos ||
		   a.group.find(pSearch) != string::npos || a.source.find(pSearch) != string::npos;
}

static bool FolderVisible(const Studio& s, const ResourceFolder& folder, const RESOURCE_LIST& List)
{
	if (folder.asset != SIZE_MAX && IsMatch(s, s.assets[folder.asset], List))
	{
		return true;
	}

	for (size_t n : folder.entries)
	{
		if (IsMatch(s, s.assets[n], List))
		{
			return true;
		}
	}

	for (const auto& [name, child] : folder.folders)
	{
		if (FolderVisible(s, child, List))
		{
			return true;
		}
	}

	return false;
}

static bool ContainsAsset(const ResourceFolder& node, size_t target)
{
	if (node.asset == target || find(node.entries.begin(), node.entries.end(), target) != node.entries.end())
	{
		return true;
	}

	for (const auto& [key, child] : node.folders)
	{
		if (ContainsAsset(child, target))
		{
			return true;
		}
	}

	return false;
}

static bool DrawFolder(const Studio& s, const ResourceFolder& folder, const RESOURCE_LIST& List,
					   string& strSelected, size_t reveal)
{
	bool bPicked = false;

	for (const auto& [name, child] : folder.folders)
	{
		if (!FolderVisible(s, child, List))
		{
			continue;
		}

		if (List.Search.front() || (reveal != SIZE_MAX && ContainsAsset(child, reveal)))
		{
			ImGui::SetNextItemOpen(true, ImGuiCond_Always);
		}

		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow |
								   ImGuiTreeNodeFlags_OpenOnDoubleClick;

		if (child.asset != SIZE_MAX && s.assets[child.asset].id == strSelected)
		{
			flags |= ImGuiTreeNodeFlags_Selected;
		}

		const bool open = ImGui::TreeNodeEx(name.c_str(), flags);

		if (child.asset != SIZE_MAX && ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
		{
			strSelected = s.assets[child.asset].id;
			bPicked = true;
		}

		if (reveal != SIZE_MAX && child.asset == reveal)
		{
			ImGui::SetScrollHereY(.5f);
		}

		if (open)
		{
			bPicked |= DrawFolder(s, child, List, strSelected, reveal);
			ImGui::TreePop();
		}
	}

	for (size_t n : folder.entries)
	{
		const auto& a = s.assets[n];

		if (!IsMatch(s, a, List))
		{
			continue;
		}

		ImGui::PushID(a.id.c_str());

		if (ImGui::Selectable(a.name.c_str(), strSelected == a.id))
		{
			strSelected = a.id;
			bPicked = true;
		}

		if (n == reveal)
		{
			ImGui::SetScrollHereY(.5f);
		}

		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s", a.id.c_str());
		}

		ImGui::PopID();
	}

	return bPicked;
}

// 리소스 패널에서 선택한 ID를 두 저작 문서에 반영한다. 파일 쓰기는 Studio::Save가 맡는다.
// 전조와 타격은 같은 패턴 안에서도 서로 다른 트랙이다. 같은 역할을 가진 트랙만 함께 바꾼다.
bool Apply_EffectBinding(Studio& s, const string& strID, Json& Row, const string& strField,
						 const string& strCandidate)
{
	const auto& strSelected = Row.at(strField).get_ref<const string&>();

	if (strSelected == strCandidate)
	{
		return false;
	}

	if (strField == "telegraphEffect" || strField == "impactEffect")
	{
		const string strRole = strField == "telegraphEffect" ? "warning" : "impact";
		vector<Json*> Targets;

		for (auto& Action : s.actions.at("actions"))
		{
			if (Action.at("patternId") != strID)
			{
				continue;
			}

			for (auto& Cue : Action.at("tracks"))
			{
				if (Cue.at("kind") != "effect" || Cue.at("role") != strRole)
				{
					continue;
				}

				// 한 트랙이라도 다르면 시퀀서에 별도 편집이 남아 있다. 앞에서 찾은 큐까지
				// 전부 보존하기 위해 이 검사 도중에는 어떤 asset도 바꾸지 않는다.
				if (Cue.at("asset") != strSelected)
				{
					s.status = "시퀀서에서 변경한 패턴 이펙트를 먼저 서버 패턴에 반영하세요.";
					return false;
				}

				Targets.push_back(&Cue);
			}
		}

		// 포인터는 이 함수에서만 쓴다. tracks 배열에 삽입하거나 삭제하지 않는다.
		for (auto* pCue : Targets)
		{
			pCue->at("asset") = strCandidate;
		}

		if (!Targets.empty())
		{
			s.dirtyActions = true;
		}
	}
	else if (strField != "asset")
	{
		return false;
	}

	// 일반 스킬은 skillEffects의 asset만 바꾼다. 같은 슬롯의 size와 opacity를 유지한다.
	Row.at(strField) = strCandidate;
	s.dirtyGame = true;

	return true;
}

static void ChangeEffectBinding(Studio& s, const string& id, const string& label, Json& row, const char* field,
								bool boss)
{
	const string selected = row.at(field).get<string>();
	const auto& positions = s.resourceIndex->positions;
	const auto current = positions.find(selected);
	const auto& name = current == positions.end() ? selected : s.assets[current->second].name;
	ImGui::PushID(id.c_str());
	ImGui::PushID(field);
	ImGui::TextWrapped("%s", label.c_str());
	ImGui::SetNextItemWidth(-1);

	if (ImGui::BeginCombo("##binding", name.c_str()))
	{
		for (const auto& effect : s.effects.at("effects"))
		{
			const string candidate = effect.at("id");
			const bool supported =
				boss ? effect.at("category") == "boss" : s.game.at("skillEffects").contains(candidate);

			if (!supported)
			{
				continue;
			}

			ImGui::PushID(candidate.c_str());

			const bool choose =
				ImGui::Selectable(s.assets.at(positions.at(candidate)).name.c_str(), selected == candidate);

			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s", candidate.c_str());
			}

			ImGui::PopID();

			if (choose)
			{
				Apply_EffectBinding(s, id, row, field, candidate);
			}
		}

		ImGui::EndCombo();
	}

	ImGui::PopID();
	ImGui::PopID();
}

// 액션 이름이 같아도 트랙 ID와 시작 틱은 다를 수 있다. 열린 문서의 실제 참조만 나열한다.
vector<EFFECT_USE> Find_ActionUses(const Studio& s, const string& strID)
{
	vector<EFFECT_USE> Uses;

	if (strID.empty())
	{
		return Uses;
	}

	const auto Default = Client::CEffect::Default_CastID(strID);

	if (strID.starts_with("Raid/"))
	{
		for (const auto& action : s.venusActions)
		{
			for (const auto& cue : action.at("tracks"))
			{
				if (cue.at("asset") == strID)
				{
					Uses.push_back({&action, &cue});
				}
			}
		}
	}

	// 시연 전용 시트는 플레이어 기본 배치의 ID로 연결한다. 직접 배치한 트랙은 그대로 유지한다.
	for (const auto* document : {&s.actions, &s.raidActions})
	{
		if (!document->contains("actions"))
		{
			continue;
		}

		for (const auto& action : document->at("actions"))
		{
			for (const auto& cue : action.at("tracks"))
			{
				if (cue.at("asset") == strID || (Default != strID && cue.at("asset") == Default &&
					cue.at("id") == "skill" && action.at("owner").get_ref<const string&>().starts_with("character/")))
				{
					Uses.push_back({&action, &cue});
				}
			}
		}
	}

	return Uses;
}

// 사용처 버튼은 현재 관문의 행만 새로 읽는다. 이름·시간을 바꾼 직후에도 같은 페이즈로 이동한다.
static vector<EFFECT_USE> Resource_Uses(Studio& s, const string& id)
{
	if (id.starts_with("Raid/"))
	{
		const auto owner = AssetOwner(s, id);
		for (int boss = 1; boss < int(raidBosses.size()); ++boss)
		{
			if (owner == raidBosses[boss].owner)
			{
				RaidPatterns(s, boss);
				break;
			}
		}
	}

	return Find_ActionUses(s, id);
}

void Draw_ActionUses(Studio& s, const vector<EFFECT_USE>& Uses)
{
	ImGui::SeparatorText("시퀀서 사용처");

	if (Uses.empty())
	{
		ImGui::TextDisabled("직접 연결된 액션이 없습니다.");
	}

	for (const auto& Use : Uses)
	{
		const auto& Action = *Use.pAction;
		const auto& Cue = *Use.pCue;
		const auto& strAction = Action.at("name").get_ref<const string&>();
		const auto& strCue = Cue.at("label").get_ref<const string&>();
		ImGui::PushID(Action.at("id").get_ref<const string&>().c_str());
		ImGui::PushID(Cue.at("id").get_ref<const string&>().c_str());

		if (ImGui::SmallButton("열기"))
		{
			OpenSequenceCue(s, Action, Cue);
		}

		ImGui::SameLine();
		ImGui::TextWrapped("%s · [%d, %d)틱", strAction.c_str(), Cue.at("start").get<int>(), Cue.at("end").get<int>());

		const string strAsset = Cue.at("asset");

		if (!strAsset.empty())
		{
			ImGui::TextDisabled("%s / %s", Cue.at("id").get_ref<const string&>().c_str(), strAsset.c_str());
		}

		if (strCue != strAction)
		{
			ImGui::TextDisabled("%s", strCue.c_str());
		}

		ImGui::PopID();
		ImGui::PopID();
	}
}

static void Draw_Bindings(Studio& s, const Asset& a, double seconds)
{
	const auto Source = Client::CEffect::Default_CastID(a.id);
	const bool bBreakerReplay = a.id.starts_with("rep/breaker.practice.") && Source != "awakening";

	if (Source != a.id)
	{
		ImGui::TextWrapped("전투 표시  %s  /  기본 스킬 ID  %s", a.id.c_str(), Source.c_str());

		if (ImGui::SmallButton("기본 시트 열기"))
		{
			Open_EffectSource(s, Source);
		}
	}

	// 시연 Q와 저작용 Q의 연결 ID가 같아도 이름은 각각 언바운드 템페스트와 훅 샷이다.
	if (bBreakerReplay)
	{
		for (const auto& Skill : Shared::g_BreakerPractice)
		{
			if (Source == Skill.pKey)
			{
				ImGui::BulletText("브레이커 · %s · %s", ReplayKey(Source).c_str(), Skill.pName);
			}
		}
	}

	for (const auto& job : s.game.at("classes"))
	{
		for (const char* list : {"skills", "additionalSkills"})
		{
			if (!job.contains(list))
			{
				continue;
			}

			for (const auto& skill : job.at(list))
			{
				if (!bBreakerReplay && skill.value("effectId", string()) == Source)
				{
					ImGui::BulletText("%s · %s", job.at("name").get_ref<const string&>().c_str(),
									  skill.at("name").get_ref<const string&>().c_str());
				}
			}
		}
	}

	if (s.game.at("neoAwakening").value("effectId", string()) == Source)
	{
		ImGui::BulletText("브레이커 · %s", s.game.at("neoAwakening").at("name").get_ref<const string&>().c_str());
	}

	for (const auto& node : s.game.at("tree"))
	{
		if (!bBreakerReplay && node.at("skill").value("effectId", string()) == Source)
		{
			ImGui::BulletText("브레이커 · %s 분기 · %s", node.at("name").get_ref<const string&>().c_str(),
							  node.at("skill").at("name").get_ref<const string&>().c_str());
		}
	}

	for (auto& [key, row] : s.game.at("skillEffects").items())
	{
		if (key != Source && row.at("asset") != Source)
		{
			continue;
		}

		ImGui::PushID(key.c_str());

		const auto& skills = s.game.at("extraSkills");
		string label = key;

		for (const auto& skill : skills)
		{
			if (skill.at("id") == key)
			{
				label = skill.at("name").get<string>();
			}
		}

		if (bBreakerReplay && key == Source)
		{
			label = "저작용 " + ReplayKey(key) + " · " + label;
		}

		ChangeEffectBinding(s, key, label + " · 이펙트", row, "asset", false);
		float size = row.at("size");
		float alpha = row.at("opacity");

		if (ImGui::SliderFloat("표시 크기", &size, .25f, 3.f, "%.2f"))
		{
			row["size"] = size;
			s.dirtyGame = true;
		}

		if (ImGui::SliderFloat("불투명도", &alpha, 0, 1, "%.2f"))
		{
			row["opacity"] = alpha;
			s.dirtyGame = true;
		}

		// 저작 중인 슬롯의 실제 바인딩을 같은 시각으로 재생한다. 재생 창의 원본과 비교해 결과를 확인한다.
		const ImVec2 start = ImGui::GetCursorScreenPos(),
					 box{max(1.f, ImGui::GetContentRegionAvail().x), 116.f};
		const ImVec2 end{start.x + box.x, start.y + box.y};
		auto draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(start, end, IM_COL32(25, 28, 34, 255));
		draw->PushClipRect(start, end, true);

		const auto& ActiveID = row.at("asset").get_ref<const string&>();
		const bool bUseReplay = a.id != Source && Source == ActiveID &&
								(!s.game.contains("effectStyles") || !s.game.at("effectStyles").contains(Source));

		DrawWithOpacity(s, draw, bUseReplay ? a.id : ActiveID, seconds,
						{start.x + box.x * .5f - 54 * size, start.y + box.y * .5f - 54 * size},
						{108 * size, 108 * size}, alpha);
		draw->PopClipRect();
		ImGui::Dummy(box);
		ImGui::PopID();
	}

	for (auto& pattern : s.game.at("patterns"))
	{
		const string id = pattern.at("id");
		const string name = pattern.at("name");

		for (const char* field : {"telegraphEffect", "impactEffect"})
		{
			if (pattern.at(field) == a.id)
			{
				ChangeEffectBinding(s, id, name + (string(field) == "impactEffect" ? " · 타격" : " · 전조"),
									pattern, field, true);
			}
		}
	}
}

// 콜라이더와 로직은 디스크 이미지가 아니다. 현재 저작본의 실제 박스를 찾아 같은 ID로 시퀀서를 연다.
static void Draw_CueActions(Studio& s, const Json& actions, const string& kind, const char* search,
							const char* pLabel, int& iCount)
{
	const int iBegin = iCount;

	for (const auto& action : actions)
	{
		string prefix;
		if (action.contains("venus"))
		{
			const auto* row = VenusPattern(s.game, action);
			if (!row)
			{
				continue;
			}
			prefix = format("{}관문 · {} · {}페이즈 / ", row->at("gate").get<int>(),
				row->at("boss").get_ref<const string&>(), row->at("phase").get<int>());
		}

		for (const auto& cue : action.at("tracks"))
		{
			if (cue.at("kind") != kind)
			{
				continue;
			}

			const string key = action.at("id").get<string>() + "/" + cue.at("id").get<string>();
			const string name = prefix + action.at("name").get<string>() + "  /  " + cue.at("label").get<string>();
			const string strRole = cue.value("role", ""), strOwner = action.at("owner");

			if (*search && name.find(search) == string::npos && key.find(search) == string::npos &&
				strRole.find(search) == string::npos && strOwner.find(search) == string::npos)
			{
				continue;
			}

			if (iCount++ == iBegin)
			{
				ImGui::SeparatorText(pLabel);
			}

			ImGui::PushID(key.c_str());

			if (ImGui::Selectable(name.c_str(), s.selectedAction == action.at("id").get_ref<const string&>()))
			{
				OpenSequenceCue(s, action, cue);
			}

			const int iStart = cue.at("start"), iEnd = cue.at("end");
			ImGui::TextWrapped("%s · %s", key.c_str(), strRole.empty() ? kind.c_str() : strRole.c_str());
			ImGui::TextDisabled("[%d, %d)틱  ·  %d – %d ms", iStart, iEnd,
								CompositionTimeline::Milliseconds(iStart), CompositionTimeline::Milliseconds(iEnd));

			if (kind == "collider" && cue.contains("quad"))
			{
				const auto& quad = cue.at("quad");
				ImGui::TextWrapped("Quad · %s · %.2f × %.2f칸 · 오프셋 (%.2f, %.2f)",
					quad.at("anchor").get_ref<const string&>().c_str(), quad.at("width").get<double>(),
					quad.at("height").get<double>(), quad.at("dx").get<double>(), quad.at("dy").get<double>());
			}
			else if (kind == "collider")
			{
				ImGui::TextWrapped("중심 (%d, %d) · 반경 %.2f칸 · 피해 %d · %s",
								   cue.at("x").get<int>(), cue.at("y").get<int>(), cue.at("radius").get<double>(),
								   cue.at("damage").get<int>(), cue.at("target").get_ref<const string&>().c_str());
			}

			for (const auto& Other : action.at("tracks"))
			{
				const bool bSibling = kind == "collider" ? Other.at("kind") == "stage" : Other.at("kind") == "collider";

				if (bSibling && Other.at("start") < iEnd && Other.at("end") > iStart)
				{
					ImGui::PushID(Other.at("id").get_ref<const string&>().c_str());

					if (ImGui::SmallButton(kind == "collider" ? "Logic 열기" : "Collider 열기"))
					{
						OpenSequenceCue(s, action, Other);
					}

					ImGui::SameLine();
					const auto& logic = kind == "collider" ? Other : cue;
					const auto& bounds = kind == "collider" ? cue : Other;
					const bool linked = logic.contains("colliderId") && logic.at("colliderId") == bounds.at("id");
					ImGui::TextWrapped("%s · %s", linked ? "연결됨" : "겹치는 구간",
						Other.at("label").get_ref<const string&>().c_str());
					ImGui::PopID();
				}
			}

			ImGui::Separator();
			ImGui::PopID();
		}
	}
}

static void Draw_CueCatalog(Studio& s, const char* search)
{
	const auto& Lane = lanes.at(static_cast<size_t>(s.resourceCategory));
	int iCount{};
	ImGui::TextWrapped("행을 누르면 해당 박스의 시작 틱과 Box Detail을 엽니다.");
	ImGui::BeginChild("##cue-catalog", {0, 0}, ImGuiChildFlags_Borders);
	if (s.actions.contains("actions"))
	{
		Draw_CueActions(s, s.actions.at("actions"), Lane.kind, search, "일반 액션 · 미카엘라", iCount);
	}

	// 관문을 처음 열기 전에도 시퀀서와 같은 배치를 찾는다. RaidPatterns의 반환 목록에는
	// 별도 초안도 포함되므로 여기서는 갱신된 관문 사본만 한 번 순회한다.
	for (int boss = 1; boss < int(raidBosses.size()); ++boss)
	{
		RaidPatterns(s, boss);
	}
	Draw_CueActions(s, s.venusActions, Lane.kind, search, "베누스 · 관문 패턴", iCount);
	if (s.raidActions.contains("actions"))
	{
		Draw_CueActions(s, s.raidActions.at("actions"), Lane.kind, search, "레이드 · 연습용 초안", iCount);
	}

	if (!iCount)
	{
		ImGui::TextDisabled("%s 검색 결과가 없습니다.", Lane.label);
	}

	ImGui::EndChild();
}

static void Draw_StageDetail(Studio& s, const Asset& asset)
{
	if (!Is_StageAsset(s, asset.id))
	{
		return;
	}

	const string key = PathText(Path_FromUtf8(asset.id).stem());
	const auto& maps = s.game.at("maps");

	if ((asset.id.starts_with("Map/") || asset.id.starts_with("BC7/")) && maps.contains(key))
	{
		const auto& map = maps.at(key);
		ImGui::Text("%s  ·  몬스터 %d", map.at("name").get_ref<const string&>().c_str(),
					int(map.at("spawns").size()));

		if (ImGui::Button("Map Tool에서 열기"))
		{
			s.selectedMap = key;
			SetPage(s, TOOL_PAGE::MAP);
		}
	}

	if (asset.id.starts_with("Source/"))
	{
		ImGui::TextDisabled("손작성 DNF · 읽기 전용");
	}
}

static const Asset* Find_Row(const Studio& s, const string& strID)
{
	const auto& Positions = s.resourceIndex->positions;
	const auto Found = Positions.find(strID);

	return Found == Positions.end() ? nullptr : &s.assets.at(Found->second);
}

static const SpriteClip* Find_Clip(const Studio& s, const string& strID)
{
	const auto& Clips = s.resourceIndex->clips;
	const auto Found = Clips.find(strID);

	return Found == Clips.end() ? nullptr : &Found->second;
}

static bool Draw_ResourceTree(Studio& s, RESOURCE_LIST& List, string& strSelected, float fHeight)
{
	bool bPicked = false;

	// 창마다 독립적으로 그린다. 다른 창의 검색어를 비우거나 선택한 폴더를 매 프레임 강제로 열지 않는다.
	if (ImGui::BeginChild("##asset-tree", {0, fHeight}, ImGuiChildFlags_Borders))
	{
		const auto& Index = *s.resourceIndex;
		size_t iReveal = SIZE_MAX;
		const auto Found = Index.positions.find(strSelected);

		if (List.strRevealed != strSelected && Found != Index.positions.end())
		{
			iReveal = Found->second;
			List.strRevealed = strSelected;
		}

		if (FolderVisible(s, Index.tree, List))
		{
			bPicked = DrawFolder(s, Index.tree, List, strSelected, iReveal);
		}
		else
		{
			ImGui::TextDisabled("표시할 리소스가 없습니다.");
		}
	}

	ImGui::EndChild();

	return bPicked;
}

// 원본 스트립의 한 칸은 클립 fps로 계산하고, 액션의 한 칸은 서버 틱으로 계산한다.
// 두 창은 선택된 효과의 시작부터 얼마나 흘렀는지 dSeconds 하나로 공유한다.
static void Seek_Frame(const SpriteClip& Clip, RESOURCE_PREVIEW& Preview, int iFrame)
{
	Preview.bPlaying = false;
	Preview.bActionTime = false;
	Preview.iFrame = clamp(iFrame, 0, int(Clip.frames.size()) - 1);

	// 초를 fps와 곱할 때 소수점 오차로 이전 칸이 선택되지 않게 한다.
	Preview.dSeconds = nextafter(Preview.iFrame / Clip.fps, numeric_limits<double>::infinity());
}

static void Seek_Action(const SpriteClip& Clip, RESOURCE_PREVIEW& Preview, double dTick)
{
	Preview.bActionTime = true;
	Preview.dSeconds = (dTick - Preview.iStartTick) / Dnf::TicksPerSecond;

	// 효과의 그림 수가 트랙보다 짧으면 Action Workbench와 같이 끝 그림을 유지한다.
	const double dFrame = Preview.dSeconds * Clip.fps;
	Preview.iFrame = int(clamp(dFrame, 0., double(Clip.frames.size() - 1)));
}

static bool In_EffectRange(const RESOURCE_PREVIEW& Preview)
{
	if (!Preview.bActionTime)
	{
		return true;
	}

	const double dLength = double(Preview.iEndTick - Preview.iStartTick) / Dnf::TicksPerSecond;

	return Preview.dSeconds >= 0. && Preview.dSeconds < dLength;
}

// 투명 화면에 선택한 이펙트만 그린다. 재생 시각은 Effect Sequencer가 정한 값을 그대로 쓴다.
// 합성 결과의 알파를 유지해야 뒤에 있는 실제 게임의 캐릭터와 배경이 남는다.
static void Draw_SourceAt(Studio& s, ImDrawList& draw, ImVec2 Origin, float fScale)
{
	const auto& preview = s.resourceIndex->EffectPreview;

	if (preview.strAsset.empty() || !In_EffectRange(preview))
	{
		return;
	}

	const string& id = preview.strSolo.empty() ? preview.strAsset : preview.strSolo;
	const auto* clip = Find_Clip(s, id);

	if (!clip || clip->frames.empty())
	{
		return;
	}

	const auto& frame = clip->frames.at(preview.iFrame);
	const float width = float(frame.rect[2]) * fScale;
	const float height = float(frame.rect[3]) * fScale;
	const float x = Origin.x + 640.f * fScale - width * .5f;
	const float y = Origin.y + 360.f * fScale - height * .5f;

	DrawAssetAt(s, id, preview.dSeconds, {x, y}, {width, height}, fScale, &draw);
}

void DrawClientEffect(Studio& s, ImDrawList& draw)
{
	if (Draw_ShowcaseOutput(s, draw))
	{
		return;
	}
	if (!s.windows.clientConnected)
	{
		Draw_SourceAt(s, draw, {0, 0}, 1.f);
		return;
	}

	// 합성 문서가 없는 원본 시트도 작업실의 발 기준점과 카메라 배율을 쓴다.
	if (const auto view = Read_FieldView())
	{
		const auto& camera = view->pLevel->Get_FieldCamera();
		const float zoom = camera.Get_Zoom();
		const auto feet = Preview_Feet(camera.World_ToCanvas(view->vFeet), zoom);
		Draw_SourceAt(s, draw, {feet.x - 640.f * zoom, feet.y - 360.f * zoom}, zoom);
	}
}

// 같은 프레임에서 여러 창을 그리거나 F1을 다시 열어도 한 번만 진행한다.
// 게임 창을 최소화하면 Render 자체를 건너뛰므로 복귀 때 쌓인 긴 정지 시간도 제외한다.
static float Frame_Delta(int& iLastFrame, int iFrame, float fSeconds)
{
	const int iPrevious = exchange(iLastFrame, iFrame);
	return iPrevious >= 0 && iPrevious == iFrame - 1 && fSeconds > 0.f && fSeconds < 1.f ? fSeconds : 0.f;
}

float Preview_Delta(int& iLastFrame)
{
	return Frame_Delta(iLastFrame, ImGui::GetFrameCount(), ImGui::GetIO().DeltaTime);
}

// 배속을 바꾼 프레임부터 새 속도를 적용한다. 시트나 액션의 끝을 지나면 남은 시간만 이월한다.
static void Advance_Preview(const SpriteClip& Clip, RESOURCE_PREVIEW& Preview, float fDeltaSeconds)
{
	if (!Preview.bPlaying || fDeltaSeconds <= 0.f || Clip.frames.empty())
	{
		return;
	}

	const double dSeconds = Preview.dSeconds + double(fDeltaSeconds) * Preview.fSpeed;
	if (Preview.bActionTime && Preview.iDuration > 0)
	{
		const double dTick = Preview.iStartTick + dSeconds * Dnf::TicksPerSecond;
		Seek_Action(Clip, Preview, fmod(dTick, double(Preview.iDuration)));
	}
	else
	{
		// 그림 크기를 읽는 커서와 DrawWithOpacity가 같은 초에서 같은 셀을 선택한다.
		Preview.dSeconds = fmod(dSeconds, Clip.frames.size() / Clip.fps);
		Preview.iFrame = int(Engine::CSpriteAnimation::Sample_Frame(
			Preview.dSeconds * Clip.fps,
			Clip.frames.size(),
			Engine::SPRITE_PLAYBACK::HOLD_LAST));
	}
}

static void Update_Preview(const Studio& s, const string& strSelected, RESOURCE_PREVIEW& Preview)
{
	if (Preview.strAsset != strSelected)
	{
		const auto* pLast = Find_Row(s, Preview.strAsset);

		if (pLast && IsPlayableSound(*pLast))
		{
			Stop_PreviewSound();
		}

		Preview = {};
		Preview.strAsset = strSelected;
	}

	if (const auto* pClip = Find_Clip(s, strSelected))
	{
		Advance_Preview(*pClip, Preview, Preview_Delta(Preview.iLastFrame));
	}
}

static void Draw_Playback(const SpriteClip& Clip, RESOURCE_PREVIEW& Preview)
{
	const int iLast = int(Clip.frames.size()) - 1;

	if (iLast < 1)
	{
		return;
	}

	if (ImGui::Button(Preview.bPlaying ? "정지" : "재생"))
	{
		if (Preview.bPlaying)
		{
			Preview.bPlaying = false;
		}
		else
		{
			if (Preview.bActionTime)
			{
				Seek_Frame(Clip, Preview, Preview.iFrame);
			}
			Preview.bPlaying = true;
		}
	}

	ImGui::SameLine();

	if (ImGui::ArrowButton("##previous", ImGuiDir_Left))
	{
		Seek_Frame(Clip, Preview, Preview.iFrame - 1);
	}

	ImGui::SameLine();

	if (ImGui::ArrowButton("##next", ImGuiDir_Right))
	{
		Seek_Frame(Clip, Preview, Preview.iFrame + 1);
	}

	if (ImGui::GetContentRegionAvail().x > 210.f)
	{
		ImGui::SameLine();
	}

	ImGui::SetNextItemWidth(-1);

	if (ImGui::SliderInt("##frame", &Preview.iFrame, 0, iLast, "Frame %d", ImGuiSliderFlags_AlwaysClamp))
	{
		Seek_Frame(Clip, Preview, Preview.iFrame);
	}

	if (ImGui::Button("1x"))
	{
		Preview.fSpeed = 1.f;
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-1.f);
	ImGui::SliderFloat("##speed", &Preview.fSpeed, .1f, 8.f, "%.2f x", ImGuiSliderFlags_AlwaysClamp);
}

// 전체 너비를 실제 재생 프레임 수로 나눈다. 드래그 중 포인터가 창 바깥으로 나가면
// 처음 또는 마지막 프레임에서 멈춘다. 원본 IMG 번호와 시간표의 칸 번호는 별개다.
static void Draw_FrameStrip(Studio& s, const SpriteClip& Clip, RESOURCE_PREVIEW& Preview)
{
	const int iCount = int(Clip.frames.size());

	if (iCount < 2)
	{
		return;
	}

	const auto Corner = ImGui::GetCursorScreenPos();
	const float fWidth = max(1.f, ImGui::GetContentRegionAvail().x);
	const float fStep = fWidth / iCount;
	const float fHeight = clamp(ImGui::GetContentRegionAvail().y * .13f, 23.f, 38.f);
	ImGui::InvisibleButton("##frame-strip", {fWidth, fHeight});

	if (!ImGui::IsItemVisible())
	{
		return;
	}

	const bool bDrag = ImGui::IsItemActive();
	const bool bHover = ImGui::IsItemHovered();
	int iPoint = -1;

	if (bDrag || bHover)
	{
		const float fRelative = ImGui::GetMousePos().x - Corner.x;
		iPoint = clamp(int(fRelative / fStep), 0, iCount - 1);

		if (bDrag)
		{
			Seek_Frame(Clip, Preview, iPoint);
		}

		ImGui::SetTooltip("Frame %d · %.3f s", iPoint, iPoint / Clip.fps);
	}

	const string& strID = Preview.strSolo.empty() ? Preview.strAsset : Preview.strSolo;
	const auto& Source = s.resourceIndex->clips.at(strID);
	const auto& Row = s.assets.at(s.resourceIndex->positions.at(strID));
	auto* pDraw = ImGui::GetWindowDrawList();

	for (int i = 0; i < iCount; ++i)
	{
		const ImVec2 Begin{Corner.x + fStep * i, Corner.y};
		const ImVec2 End{Corner.x + fStep * (i + 1), Corner.y + fHeight};
		const bool bSelected = i == Preview.iFrame;
		const ImU32 Fill = bSelected ? IM_COL32(30, 95, 91, 255) : IM_COL32(29, 36, 45, 255);
		pDraw->AddRectFilled(Begin, End, Fill);

		// 스트립에는 원본 그림을 유지한다. 표시 시작 전이나 소멸 후에도 편집할 칸을 찾을 수 있다.
		// 이동과 회전은 아래 재생 영역에서만 평가해 다른 칸의 그림을 덮지 않게 한다.
		const auto& Frame = Source.frames.at(i);

		if (fStep > 12.f && Frame.source >= 0)
		{
			DrawSprite(s, pDraw, Row.path, Frame.rect, {Begin.x + 2, Begin.y + 2}, {fStep - 4, fHeight - 4},
					   Source.blend == "additive", IM_COL32_WHITE, nullptr, Source.bReplayPage);
		}

		const ImU32 Border = bSelected ? IM_COL32(100, 238, 199, 255) :
							 i == iPoint ? IM_COL32(204, 224, 237, 255) : IM_COL32(62, 77, 94, 255);

		pDraw->AddRect(Begin, End, Border, 0.f, 0, bSelected ? 2.f : 1.f);
	}
}

static void Draw_Preview(Studio& s, const Asset& Row, const RESOURCE_PREVIEW& Preview, float fHeight,
						 bool bMainPreview = true)
{
	if (IsPlayableSound(Row))
	{
		if (ImGui::Button("미리듣기"))
		{
			Preview_Sound(s, Row.id);
		}

		ImGui::SameLine();

		if (ImGui::Button("소리 정지"))
		{
			Stop_PreviewSound();
		}

		return;
	}

	if (!Find_Clip(s, Row.id) && !Row.path.ends_with(".png") && !Row.path.ends_with(".dds"))
	{
		ImGui::TextDisabled("이미지 미리보기가 없는 자료입니다.");
		return;
	}

	const ImVec2 Corner = ImGui::GetCursorScreenPos();
	const ImVec2 Size{max(1.f, ImGui::GetContentRegionAvail().x), max(1.f, fHeight)};
	ImGui::Dummy(Size);

	if (!ImGui::IsItemVisible())
	{
		return;
	}

	const ImVec2 End{Corner.x + Size.x, Corner.y + Size.y};
	auto* pDraw = ImGui::GetWindowDrawList();
	pDraw->AddRectFilled(Corner, End, IM_COL32(22, 26, 32, 255));
	pDraw->PushClipRect(Corner, End, true);

	const auto& strID = Preview.strSolo.empty() ? Row.id : Preview.strSolo;

	if (In_EffectRange(Preview))
	{
		DrawAssetAt(s, strID, Preview.dSeconds, Corner, Size);
	}
	else
	{
		pDraw->AddText({Corner.x + 6, Corner.y + 6}, IM_COL32(159, 172, 185, 255),
					   Preview.dSeconds < 0 ? "이펙트 시작 전" : "이펙트 종료");
	}

	pDraw->PopClipRect();

	if (bMainPreview)
	{
		MarkPreview(s, Corner, Size);
	}
}

static void Draw_Solo(const Studio& s, const SpriteClip& Clip, RESOURCE_PREVIEW& Preview, string& strSelected)
{
	if (!Clip.parent.empty() && ImGui::Button("합성 이펙트 열기"))
	{
		strSelected = Clip.parent;
	}

	if (Clip.parts.empty())
	{
		return;
	}

	ImGui::SeparatorText("구성 요소 · Solo");

	if (ImGui::RadioButton("전체 합성", Preview.strSolo.empty()))
	{
		Preview.strSolo.clear();
	}

	for (const auto& strID : Clip.parts)
	{
		const auto& Part = s.assets.at(s.resourceIndex->positions.at(strID));
		ImGui::PushID(strID.c_str());

		if (ImGui::RadioButton(Part.name.c_str(), Preview.strSolo == strID))
		{
			Preview.strSolo = strID;
		}

		if (ImGui::GetContentRegionAvail().x > ImGui::GetItemRectSize().x + 176.f)
		{
			ImGui::SameLine();
		}

		if (ImGui::SmallButton("요소 상세"))
		{
			strSelected = strID;
		}

		ImGui::SameLine();

		if (ImGui::SmallButton("Solo 재생"))
		{
			// 요소의 공백은 부모 시간축을 유지한다. 재생 시작만 첫 그림으로 맞춘다.
			const auto& Frames = s.resourceIndex->clips.at(strID).frames;
			const auto First = find_if(Frames.begin(), Frames.end(), [](const SpriteFrame& Row)
			{
				return Row.source >= 0;
			});

			if (First != Frames.end())
			{
				Preview.strSolo = strID;
				Seek_Frame(Clip, Preview, int(First - Frames.begin()));
				Preview.bPlaying = true;
			}
		}

		ImGui::PopID();
	}
}

static void Draw_AssetName(const Studio& s, const Asset& Row)
{
	const string strOwner = AssetOwner(s, Row.id);

	if (const auto* pTitle = OwnerName(strOwner); !strOwner.empty() && pTitle)
	{
		ImGui::TextDisabled("%s", pTitle);
	}

	ImGui::TextWrapped("%s", Row.name.c_str());
	ImGui::TextDisabled("%s", Row.id.c_str());
}

static void Draw_AssetInfo(const Studio& s, const Asset& Row, const RESOURCE_PREVIEW& Preview)
{
	const auto* pClip = Find_Clip(s, Row.id);

	if (pClip && !pClip->frames.empty())
	{
		ImGui::SeparatorText("프레임");

		const auto& Frame = pClip->frames.at(Preview.iFrame);

		if (pClip->bReplayPage)
		{
			const auto& Cell = s.resourceIndex->ReplayCells.at(Row.id).at({Frame.rect[0], Frame.rect[1]});
			ImGui::TextWrapped("%s.img · #%d", Cell.strImage.c_str(), Frame.source);
		}

		ImGui::Text("#%d / %d   %.2f fps   %s", Preview.iFrame, int(pClip->frames.size()) - 1,
					pClip->fps, pClip->blend.c_str());

		if (!Frame.images.empty())
		{
			if (!Frame.regions.empty())
			{
				ImGui::Text("원본 프레임 #%d", Frame.source);
			}

			for (const auto& strPath : Frame.images)
			{
				ImGui::TextWrapped("%s", strPath.c_str());
			}
		}
		else if (Frame.source >= 0)
		{
			const auto [x, y, w, h] = Frame.rect;
			ImGui::Text("원본 #%d  ·  %d × %d", Frame.source, w, h);
			ImGui::Text("시트 위치  x %d   y %d", x, y);
		}
		else
		{
			ImGui::TextDisabled("이 프레임에는 요소가 없습니다.");
		}

		if (!Preview.strSolo.empty())
		{
			const auto& Solo = s.resourceIndex->clips.at(Preview.strSolo);
			const int iSource = Solo.frames.at(Preview.iFrame).source;

			if (iSource < 0)
			{
				ImGui::TextDisabled("단독 요소 표시 구간 밖");
			}
			else
			{
				ImGui::Text("단독 요소 · 원본 #%d · %s", iSource, Solo.blend.c_str());
			}
		}

		if (!pClip->selection.empty())
		{
			ImGui::TextWrapped("%s", pClip->selection.c_str());
		}

		if (!pClip->original.empty())
		{
			ImGui::TextWrapped("%s  ·  %s", pClip->original.c_str(), pClip->checksum.c_str());
		}

		if (!pClip->bc7.empty())
		{
			ImGui::TextWrapped("BC7   %s", pClip->bc7.c_str());
		}
	}

	ImGui::SeparatorText("설치 경로 · 출처");
	ImGui::TextWrapped("%s", Row.path.c_str());

	if (!Row.source.empty())
	{
		ImGui::TextWrapped("%s", Row.source.c_str());
	}
}

static void Draw_CategoryTabs(Studio& s, RESOURCE_LIST& List)
{
	// Map Tool에서 넘어오면 해당 지도의 탭을 한 번만 선택한다. 그 뒤에는 사용자가 누른 탭이 우선한다.
	const bool bRequested = s.focusMapResource || s.resourceCategory != List.eCategory;

	if (s.focusMapResource)
	{
		s.resourceCategory = RESOURCE_GROUP::MAP;
	}

	RESOURCE_GROUP eSelected = s.resourceCategory;

	if (ImGui::BeginTabBar("##resource-categories", ImGuiTabBarFlags_FittingPolicyScroll))
	{
		for (int i = int(RESOURCE_GROUP::ALL); i <= int(RESOURCE_GROUP::MAP); ++i)
		{
			const auto eGroup = static_cast<RESOURCE_GROUP>(i);
			const char* pLabel = "전체";

			if (eGroup == RESOURCE_GROUP::MAP)
			{
				pLabel = "맵 · 던전";
			}
			else if (eGroup != RESOURCE_GROUP::ALL)
			{
				pLabel = lanes.at(i).label;
			}

			const bool bFocus = bRequested && eGroup == s.resourceCategory;

			if (ImGui::BeginTabItem(pLabel, nullptr, bFocus ? ImGuiTabItemFlags_SetSelected : 0))
			{
				if (!bRequested)
				{
					eSelected = eGroup;
				}

				ImGui::EndTabItem();
			}
		}

		ImGui::EndTabBar();
	}

	if (List.eCategory != eSelected || s.focusMapResource)
	{
		List.Search.front() = 0;
		List.strRevealed.clear();
	}

	List.eCategory = eSelected;
	s.resourceCategory = eSelected;
}

static void Draw_Search(RESOURCE_LIST& List, const char* pHint)
{
	ImGui::SetNextItemWidth(-1);

	if (ImGui::InputTextWithHint("##search", pHint, List.Search.data(), List.Search.size()))
	{
		List.strRevealed.clear();
	}
}

void Draw_ResourceCatalog(Studio& s, bool separateSelection, RESOURCE_COMMANDS commands)
{
	auto& Index = *s.resourceIndex;
	auto& List = Index.Composition;

	// 통합 리소스에서 다른 배우나 배경을 훑어봐도 현재 편집 중인 이펙트와 Solo가 유지되어야 한다.
	auto& strSelected = separateSelection ? Index.strResourceSelection : s.selectedAsset;
	const bool bEnterMap = s.focusMapResource || List.eCategory != RESOURCE_GROUP::MAP;

	Draw_CategoryTabs(s, List);

	if (bEnterMap && List.eCategory == RESOURCE_GROUP::MAP)
	{
		strSelected = "Map/" + s.selectedMap + ".png";
	}

	s.focusMapResource = false;

	if (List.eCategory == RESOURCE_GROUP::COLLIDER || List.eCategory == RESOURCE_GROUP::LOGIC)
	{
		Draw_Search(List, "액션 · 박스 · ID 검색");
		Draw_CueCatalog(s, List.Search.data());
		return;
	}

	Draw_Search(List, "이름 · ID · 원본 경로 검색");

	if (!Index.positions.contains(strSelected))
	{
		strSelected = separateSelection ? s.selectedAsset : "motion/pilot";
	}

	// 검색 중에는 미리 보던 그림을 유지한다. 분류 자체가 달라졌을 때만 첫 후보를 고른다.
	RESOURCE_LIST Category{List.eCategory};
	const Asset* pSelected = Find_Row(s, strSelected);

	if (!pSelected || !IsMatch(s, *pSelected, Category))
	{
		strSelected.clear();

		for (const auto& Candidate : s.assets)
		{
			if (IsMatch(s, Candidate, Category))
			{
				strSelected = Candidate.id;
				break;
			}
		}
	}

	const auto Available = ImGui::GetContentRegionAvail();
	const bool bWide = Available.x >= 630.f;
	const float fListWidth = bWide ? clamp(Available.x * .38f, 210.f, 420.f) : 0.f;
	const float fListHeight = bWide ? 0.f : max(84.f, Available.y * (separateSelection ? .72f : .40f));

	if (ImGui::BeginChild("##resource-list", {fListWidth, fListHeight}))
	{
		Draw_ResourceTree(s, List, strSelected, 0);
	}

	ImGui::EndChild();

	if (bWide)
	{
		ImGui::SameLine();
	}

	if (ImGui::BeginChild("##resource-info", {0, 0}))
	{
		const auto* pAsset = Find_Row(s, strSelected);

		if (pAsset)
		{
			Draw_AssetName(s, *pAsset);
			if (commands)
			{
				const auto page = s.page;
				commands(s, *pAsset);
				if (page != s.page)
				{
					ImGui::EndChild();
					return;
				}
			}
			// 통합 리소스는 선택과 배치 명령만 담당한다. 재생 커서는 별도 Preview 창과 클라이언트가 공유한다.
			if (separateSelection)
			{
				ImGui::EndChild();
				return;
			}
			auto& Preview = Index.ResourcePreview;
			Update_Preview(s, strSelected, Preview);

			const auto pageBeforeDetail = s.page;
			Draw_StageDetail(s, *pAsset);
			if (s.page != pageBeforeDetail)
			{
				ImGui::EndChild();
				return;
			}

			const auto* pClip = Find_Clip(s, pAsset->id);

			if ((!commands || s.page == TOOL_PAGE::EFFECT) && MatchesEffectOwner(s, *pAsset, "") && ImGui::Button("Effect Tool에서 열기"))
			{
				Open_EffectSource(s, pAsset->id);
			}

			if ((!commands || s.page == TOOL_PAGE::EFFECT) && pClip && pClip->parent.empty() && MatchesEffectOwner(s, *pAsset, ""))
			{
				Draw_CastPreview(s, pAsset->id);
			}

			ImGui::SeparatorText("Preview");

			if (pClip)
			{
				Draw_Playback(*pClip, Preview);
			}

			Draw_Preview(s, *pAsset, Preview, max(110.f, ImGui::GetContentRegionAvail().y * .56f));

			if (pClip)
			{
				Draw_Solo(s, *pClip, Preview, strSelected);
			}

			Draw_AssetInfo(s, *pAsset, Preview);
			Draw_ActionUses(s, Resource_Uses(s, pAsset->id));
			Draw_Bindings(s, *pAsset, Preview.dSeconds);
		}
	}

	ImGui::EndChild();
}

static void Select_OwnerEffect(Studio& s)
{
	auto& List = s.resourceIndex->DataFiles;

	if (List.strOwner != s.ownerFilter)
	{
		List.strOwner = s.ownerFilter;
		List.Search.front() = 0;
		List.strRevealed.clear();
	}

	const Asset* pCurrent = Find_Row(s, s.selectedAsset);

	if (pCurrent && MatchesEffectOwner(s, *pCurrent, List.strOwner))
	{
		return;
	}

	s.selectedAsset.clear();

	for (const auto& Row : s.effects.at("effects"))
	{
		const auto& strID = Row.at("id").get_ref<const string&>();

		if (List.strOwner.empty() || AssetOwner(s, strID) == List.strOwner)
		{
			s.SelectAsset(strID);
			return;
		}
	}

	for (const auto& asset : s.assets)
	{
		if (MatchesEffectOwner(s, asset, List.strOwner))
		{
			s.SelectAsset(asset.id);
			return;
		}
	}
}

static vector<EFFECT_USE> Draw_EffectLists(Studio& s)
{
	auto& Index = *s.resourceIndex;
	const bool bFiles = BeginPanel(s, PANEL::FILES);

	if (Index.showcase)
	{
		if (bFiles)
		{
			Draw_ShowcaseFiles(s);
		}
	}
	else
	{
		if (bFiles)
		{
			DrawOwnerFilter(s);
		}

		// 시트와 실전 재생은 선택 기준이 다르다. 시트의 첫 항목으로 실전 트랙을 덮지 않는다.
		Select_OwnerEffect(s);

		if (bFiles)
		{
			Draw_Search(Index.DataFiles, "이펙트 이름 · ID · 원본 경로");
			Draw_ResourceTree(s, Index.DataFiles, s.selectedAsset, 0);
		}
	}

	EndPanel(s);

	const bool bAll = BeginPanel(s, PANEL::EXTRA);

	if (bAll)
	{
		Draw_EffectDocuments(s);
		if (s.page != TOOL_PAGE::EFFECT)
		{
			EndPanel(s);
			return {};
		}
		Draw_ShowcasePicker(s);
	}

	if (Index.showcase)
	{
		EndPanel(s);
		return {};
	}

	if (bAll)
	{
		Draw_Search(Index.AllEffects, "모든 직업 · 보스 이펙트 검색");

		const auto strBefore = s.selectedAsset;
		const float fHeight = max(76.f, ImGui::GetContentRegionAvail().y * .46f);

		Draw_ResourceTree(s, Index.AllEffects, s.selectedAsset, fHeight);

		if (strBefore != s.selectedAsset)
		{
			// 다른 직업의 효과를 직접 열면 왼쪽 Data Files도 그 직업으로 이동한다.
			s.ownerFilter = AssetOwner(s, s.selectedAsset);
		}
	}

	// Solo는 부모와 같은 시각의 원본 요소다. 사용처와 시간표는 합성본의 트랙을 함께 읽는다.
	const auto* pClip = Find_Clip(s, s.selectedAsset);
	const auto& strSource = pClip && !pClip->parent.empty() ? pClip->parent : s.selectedAsset;
	auto Uses = Resource_Uses(s, strSource);

	if (bAll)
	{
		if (const auto* pRow = Find_Row(s, strSource))
		{
			ImGui::TextWrapped("%s", pRow->name.c_str());
			Draw_ActionUses(s, Uses);
		}
	}

	EndPanel(s);

	return Uses;
}

static void Select_Usage(RESOURCE_PREVIEW& Preview, const EFFECT_USE& Use)
{
	const auto& Action = *Use.pAction;
	const auto& Cue = *Use.pCue;
	const int iStart = Cue.at("start");
	const int iEnd = Cue.at("end");
	const int iDuration = Action.at("duration");

	if (Preview.strAction == Action.at("id").get_ref<const string&>() &&
		Preview.strCue == Cue.at("id").get_ref<const string&>() &&
		Preview.iStartTick == iStart && Preview.iEndTick == iEnd && Preview.iDuration == iDuration)
	{
		return;
	}

	// 같은 이펙트를 두 번 쓴 액션도 발생 ID로 구분한다. 다른 발생을 선택하면 그 시작부터 보여 준다.
	const bool bFirstUse = Preview.strAction.empty() && !Preview.bActionTime;
	Action.at("id").get_to(Preview.strAction);
	Cue.at("id").get_to(Preview.strCue);
	Preview.iStartTick = iStart;
	Preview.iEndTick = iEnd;
	Preview.iDuration = iDuration;

	if (bFirstUse)
	{
		// All Effects에서 연 그림은 같은 원본 셀을 유지한다. 사용처를 바꿀 때만 처음으로 이동한다.
		return;
	}

	Preview.bPlaying = false;
	Preview.bActionTime = false;
	Preview.iFrame = 0;
	Preview.dSeconds = 0.;
}

static string Usage_Title(const EFFECT_USE& Use)
{
	return Use.pAction->at("name").get<string>() + " · " + Use.pCue->at("id").get<string>() +
		   "  [" + to_string(CompositionTimeline::Milliseconds(Use.pCue->at("start").get<int>())) +
		   ", " + to_string(CompositionTimeline::Milliseconds(Use.pCue->at("end").get<int>())) + ") ms";
}

static const EFFECT_USE& Draw_UsagePicker(Studio& s, const vector<EFFECT_USE>& Uses,
										 RESOURCE_PREVIEW& Preview)
{
	const EFFECT_USE* pSelected = &Uses.front();

	for (const auto& Use : Uses)
	{
		if (Use.pAction->at("id") == Preview.strAction && Use.pCue->at("id") == Preview.strCue)
		{
			pSelected = &Use;
			break;
		}

		if (Use.pAction->at("id") == s.selectedAction)
		{
			pSelected = &Use;
		}
	}

	const float fWidth = ImGui::GetContentRegionAvail().x;
	const float fButtons = ImGui::CalcTextSize("시간표 재생편집").x + 4.f * ImGui::GetStyle().FramePadding.x
						 + 2.f * ImGui::GetStyle().ItemSpacing.x + 2.f;
	const bool bWide = fWidth > fButtons + 124.f;
	ImGui::SetNextItemWidth(bWide ? fWidth - fButtons : -1.f);

	const auto strTitle = Usage_Title(*pSelected);

	if (ImGui::BeginCombo("##usage", strTitle.c_str()))
	{
		for (const auto& Use : Uses)
		{
			ImGui::PushID(Use.pAction->at("id").get_ref<const string&>().c_str());

			if (ImGui::Selectable(Usage_Title(Use).c_str(), &Use == pSelected))
			{
				pSelected = &Use;
			}

			ImGui::PopID();
		}

		ImGui::EndCombo();
	}

	Select_Usage(Preview, *pSelected);

	if (bWide)
	{
		ImGui::SameLine();
	}

	if (ImGui::Button(Preview.bPlaying ? "정지" : "시간표 재생"))
	{
		if (Preview.bPlaying)
		{
			Preview.bPlaying = false;
		}
		else
		{
			Preview.bActionTime = true;
			Preview.bPlaying = true;
		}
	}

	ImGui::SameLine();

	if (ImGui::Button("편집"))
	{
		OpenSequenceCue(s, *pSelected->pAction, *pSelected->pCue);
	}

	return *pSelected;
}

// 원본 시트는 합성 시퀀서와 같은 px/s를 쓰지만 액션 문서의 시각은 게임 틱이다.
static void Draw_EffectLanes(Studio& s, const EFFECT_USE& Use, const SpriteClip& Clip, RESOURCE_PREVIEW& Preview,
							 CompositionTimeline::TIME_SCALE& Scale)
{
	const auto& Tracks = Use.pAction->at("tracks");
	const auto Area = ImGui::GetContentRegionAvail();
	const float fTitle = CompositionTimeline::LabelWidth(max(1.f, Area.x));
	const float fRuler = CompositionTimeline::RulerHeight();
	const float fRow = CompositionTimeline::RowHeight();
	const float fBox = CompositionTimeline::BoxHeight();
	const float fCanvas = max(116.f, Area.y);

	// Fit 계산에 세로 스크롤바와 맨 끝 손잡이 여백을 남겨서, 행 수가 변해도 배율이 변하지 않는다.
	const float fAvailable = max(1.f, Area.x - fTitle - max(24.f, ImGui::GetStyle().ScrollbarSize + 8.f));
	const float fStep = Scale.Resolve(fAvailable, float(Preview.iDuration) / Dnf::TicksPerSecond) / Dnf::TicksPerSecond;
	const int iMinTicks = max(1, int(ceil(8.f / fStep)));

	// 같은 칸에 겹친 원본과 배경은 별도 줄에 놓는다. 배치가 늘어도 박스와 글자 높이는 그대로 둔다.
	TIMELINE_ROWS Layout;
	Layout.offsets.resize(Tracks.size());
	vector<size_t> sorted(Tracks.size());
	iota(sorted.begin(), sorted.end(), size_t{});
	stable_sort(sorted.begin(), sorted.end(), [&](size_t a, size_t b)
	{
		return Tracks.at(a).at("start").get<int>() < Tracks.at(b).at("start").get<int>();
	});

	for (size_t i : sorted)
	{
		const auto& Cue = Tracks.at(i);
		auto& Ends = Layout.ends.at(RowIndex(Cue.at("kind").get_ref<const string&>()));
		const int iStart = Cue.at("start");
		const auto it = find_if(Ends.begin(), Ends.end(), [iStart](int iEnd) { return iEnd <= iStart; });
		Layout.offsets[i] = int(it - Ends.begin());
		const int iVisibleEnd = max(iStart + iMinTicks, Cue.at("end").get<int>());
		if (it == Ends.end())
		{
			Ends.push_back(iVisibleEnd);
		}
		else
		{
			*it = iVisibleEnd;
		}
	}

	// 리소스 탭의 인덱스를 보존하고 왼쪽 제목만 Composition Sequencer의 순서로 표시한다.
	constexpr array<size_t, lanes.size()> order{0, 4, 1, 3, 2};
	array<float, lanes.size()> Top{}, Height{};
	float fHeight = fRuler;
	for (size_t i : order)
	{
		Top[i] = fHeight;
		Height[i] = max(1.f, float(Layout.ends[i].size())) * fRow;
		fHeight += Height[i];
	}

	const float fGutter = fHeight > fCanvas ? ImGui::GetStyle().ScrollbarSize : 0.f;
	const float fTrack = max(Area.x - fTitle - fGutter - 2.f, Preview.iDuration * fStep + 8.f);
	const float fWidth = fTitle + fTrack;
	ImGui::SetNextWindowContentSize({fWidth, fHeight});
	if (!ImGui::BeginChild("##effect-lanes", {0.f, fCanvas}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar))
	{
		ImGui::EndChild();
		return;
	}

	const bool bZoom = ImGui::IsWindowHovered() && Scale.Wheel(ImGui::GetIO().MouseWheel);

	const ImVec2 Origin = ImGui::GetCursorScreenPos();
	const float fLabelX = Origin.x + ImGui::GetScrollX();
	const float fLeft = Origin.x + fTitle;
	const float fVisibleLeft = fLabelX + fTitle;
	const float fRight = Origin.x + fWidth;
	const float fTop = Origin.y + ImGui::GetScrollY();
	const float fRowsTop = fTop + fRuler;
	const float fBottom = max(fRowsTop, Origin.y + fHeight);

	ImGui::InvisibleButton("##action-time", {fWidth, fHeight});

	const ImVec2 Mouse = ImGui::GetMousePos();
	const bool bHover = ImGui::IsItemHovered() && Mouse.x >= fVisibleLeft && Mouse.y >= fRowsTop;
	const bool bOpen = bHover && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
	if (ImGui::IsItemActive() && Mouse.x >= fVisibleLeft)
	{
		const int iTick = int(clamp((Mouse.x - fLeft) / fStep, 0.f, float(Preview.iDuration - 1)));
		Preview.bPlaying = false;
		Seek_Action(Clip, Preview, iTick);
	}

	auto* pDraw = ImGui::GetWindowDrawList();
	const double dTick = Preview.iStartTick + Preview.dSeconds * Dnf::TicksPerSecond;
	const float fCursor = fLeft + float(dTick) * fStep;
	const float fView = max(1.f, pDraw->GetClipRectMax().x - fVisibleLeft);
	if (Preview.bPlaying && !bZoom && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
		(fCursor < fVisibleLeft || fCursor >= fVisibleLeft + fView))
	{
		ImGui::SetScrollX(max(0.f, fCursor - fLeft - fView * .25f));
	}

	// 눈금과 제목은 창 가장자리에 고정하고 배치와 커서에만 스크롤을 반영한다.
	pDraw->PushClipRect({fLabelX, fRowsTop}, {fRight, fBottom}, true);
	for (size_t row = 0; row < order.size(); ++row)
	{
		const size_t i = order[row];
		CompositionTimeline::Draw_Lane(pDraw, row, {fLabelX, Origin.y + Top[i]}, fRight - fLabelX, fTitle, Height[i],
			CompositionTimeline::TrackColor(lanes[i].kind, true), lanes[i].label);
	}
	pDraw->PopClipRect();

	CompositionTimeline::Draw_Label(pDraw, {fLabelX, fTop}, fTitle, fRuler, "0  Timeline",
		ImGui::GetColorU32(ImGuiCol_TextDisabled));
	pDraw->PushClipRect({fVisibleLeft, fTop}, {fRight, fBottom}, true);
	CompositionTimeline::Draw_Ruler(pDraw, {Origin.x, fTop}, fTitle, fRuler, fBottom, int(ceil(fTrack / fStep)), fStep);
	pDraw->PushClipRect({fVisibleLeft, fRowsTop}, {fRight, fBottom}, true);
	for (size_t i = 0; i < Tracks.size(); ++i)
	{
		const auto& Cue = Tracks.at(i);
		const auto& kind = Cue.at("kind").get_ref<const string&>();
		const int iLane = RowIndex(kind);
		const int iStart = Cue.at("start");
		const int iEnd = Cue.at("end");
		const float y = Origin.y + Top[iLane] + fRow * Layout.offsets.at(i) + 1.f;
		const float x = fLeft + fStep * iStart;
		const ImVec2 Begin{x, y};
		const ImVec2 End{max(x + 8.f, fLeft + fStep * iEnd), y + fBox};
		const auto& strName = Cue.at("label").get_ref<const string&>();
		const bool bSelected = &Cue == Use.pCue;
		const bool bOver = bHover && ImGui::IsMouseHoveringRect(Begin, End);
		CompositionTimeline::Draw_Bar(pDraw, iLane, Begin, End, strName.c_str(), bSelected, true,
			CompositionTimeline::TrackColor(kind));

		if (bOver)
		{
			if (!bSelected)
			{
				pDraw->AddRect(Begin, End, IM_COL32_WHITE, 3.f);
			}

			ImGui::SetTooltip("%s  [%d, %d) ms\n두 번 클릭하여 편집", strName.c_str(),
							  CompositionTimeline::Milliseconds(iStart), CompositionTimeline::Milliseconds(iEnd));

			if (bOpen)
			{
				OpenSequenceCue(s, *Use.pAction, Cue);
			}
		}
	}
	pDraw->PopClipRect();

	CompositionTimeline::Draw_Cursor(pDraw, fCursor, fTop, fBottom);
	pDraw->PopClipRect();
	ImGui::EndChild();
}

static void Draw_EffectSequencer(Studio& s, const SpriteClip& Clip,
								 const vector<EFFECT_USE>& Uses, RESOURCE_PREVIEW& Preview)
{
	if (Uses.empty())
	{
		ImGui::TextDisabled("직접 연결된 액션 없음 · 원본 클립");
		Draw_Playback(Clip, Preview);
		Draw_FrameStrip(s, Clip, Preview);
		return;
	}

	const auto& Use = Draw_UsagePicker(s, Uses, Preview);

	// 보기 배율은 편집 창에 유지한다. 원본을 바꾸거나 새로 재생해도 재생 속도와 시각은 따로 보관된다.
	static CompositionTimeline::TIME_SCALE Scale{80.f, false};
	Scale.Draw_Zoom();
	if (ImGui::GetContentRegionAvail().x > ImGui::GetItemRectSize().x + ImGui::CalcTextSize("Fit").x +
		2.f * ImGui::GetStyle().FramePadding.x + ImGui::GetStyle().ItemSpacing.x)
	{
		ImGui::SameLine();
	}
	if (ImGui::Button("Fit"))
	{
		Scale.bFitRequested = true;
	}

	Draw_FrameStrip(s, Clip, Preview);
	Draw_EffectLanes(s, Use, Clip, Preview, Scale);
}

static void Draw_EffectWindows(Studio& s)
{
	const auto Uses = Draw_EffectLists(s);

	if (s.page != TOOL_PAGE::EFFECT || Draw_ShowcaseWindows(s))
	{
		return;
	}

	auto& Preview = s.resourceIndex->EffectPreview;

	Update_Preview(s, s.selectedAsset, Preview);

	const auto* pRow = Find_Row(s, Preview.strAsset);
	const auto* pClip = Find_Clip(s, Preview.strAsset);

	// 사용처가 모두 삭제됐으면 이전 액션의 시각을 재사용하지 않는다.
	if (Uses.empty() && !Preview.strAction.empty() && pClip)
	{
		Preview.strAction.clear();
		Preview.strCue.clear();
		Seek_Frame(*pClip, Preview, Preview.iFrame);
	}

	if (BeginPanel(s, PANEL::TIMELINE) && pRow && pClip)
	{
		Draw_EffectSequencer(s, *pClip, Uses, Preview);
	}

	EndPanel(s);

	// 시간표의 이동을 적용한 뒤 각 창에서 같은 시각을 읽는다. 요소 상세 버튼으로 선택이 바뀌면 다음 프레임부터
	// 새 클립과 새 커서를 함께 사용한다. 이전 클립의 첨자를 새 클립에 적용하지 않는다.
	if (BeginPanel(s, PANEL::LIST))
	{
		if (pRow && pClip)
		{
			Draw_AssetName(s, *pRow);
			Draw_Playback(*pClip, Preview);
			Draw_Solo(s, *pClip, Preview, s.selectedAsset);
		}
		else
		{
			ImGui::TextDisabled("이 대상에 등록된 이펙트가 없습니다.");
		}
	}

	EndPanel(s);

	if (BeginPanel(s, PANEL::PREVIEW) && pRow && pClip)
	{
		Draw_Preview(s, *pRow, Preview, ImGui::GetContentRegionAvail().y);
	}

	EndPanel(s);

	if (BeginPanel(s, PANEL::DETAIL) && pRow && pClip)
	{
		if (pClip->parent.empty())
		{
			Draw_CastPreview(s, pRow->id);
		}

		if (pClip->bCatalogEffect)
		{
			DrawEffectSettings(s, pRow->id);
		}
		else
		{
			ImGui::TextWrapped(pClip->parent.empty() ? "실제 재생에 쓰는 원본 시트입니다. 배치는 연결된 기술에서 확인하세요." :
							   "합성본을 구성하는 원본 요소입니다.");

			if (!pClip->parent.empty() && ImGui::Button("합성 이펙트 열기"))
			{
				s.SelectAsset(pClip->parent);
			}
		}

		Draw_AssetInfo(s, *pRow, Preview);

		if (pClip->parent.empty())
		{
			ImGui::SeparatorText("스킬 · 패턴 연결");
			Draw_Bindings(s, *pRow, Preview.dSeconds);
		}
	}

	EndPanel(s);

	// 무창 검사에서는 실제 Client가 들어가는 자리에 같은 원본·시각을 축소해서 합성한다.
	if (!s.windows.clientConnected && s.windows.clientPreview && !s.resourceIndex->showcase &&
		s.page == TOOL_PAGE::EFFECT)
	{
		const auto Area = DnfTools::PreviewArea(s.windows.Work, false);
		const ImVec2 Origin{float(Area.left), float(Area.top)}, End{float(Area.right), float(Area.bottom)};
		auto& Draw = *ImGui::GetBackgroundDrawList();
		Draw.PushClipRect(Origin, End, true);

		if (auto* pTexture = s.Texture("Map/vault.png"))
		{
			Draw.AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(pTexture)), Origin, End);
		}

		Draw_SourceAt(s, Draw, Origin, (End.x - Origin.x) / 1280.f);
		Draw.PopClipRect();
	}
}

void DrawResources(Studio& s)
{
	const bool bEffectPage = s.page == TOOL_PAGE::EFFECT;

	if (BeginPanel(s, PANEL::RESOURCES))
	{
		if (ImGui::CollapsingHeader("Raid Resources"))
		{
			DrawRaidResources(s);
		}

		Draw_ResourceCatalog(s, bEffectPage, s.windows.effectReturn ? Draw_CatalogCommands : nullptr);
	}

	EndPanel(s);

	if (bEffectPage && s.page == TOOL_PAGE::EFFECT)
	{
		Draw_EffectWindows(s);
	}
}

static array<unsigned, 2> PngSize(const fs::path& path)
{
	unsigned char h[24]{};
	ifstream f(path, ios::binary);

	if (!f.read(reinterpret_cast<char*>(h), sizeof(h)) || h[0] != 137 || h[1] != 'P' || h[2] != 'N' ||
		h[3] != 'G' || h[12] != 'I' || h[13] != 'H' || h[14] != 'D' || h[15] != 'R')
	{
		throw runtime_error("PNG 헤더 " + PathText(path));
	}

	auto decode = [](const unsigned char* v)
	{ return unsigned(v[0]) << 24 | unsigned(v[1]) << 16 | unsigned(v[2]) << 8 | v[3]; };

	return {decode(h + 16), decode(h + 20)};
}

static array<unsigned, 2> DdsSize(const fs::path& path)
{
	// 무창 문서 검사에서는 DX11 장치 없이 DDS 헤더의 높이와 너비로 프레임 경계를 확인한다.
	uint32_t Header[5]{};
	ifstream File(path, ios::binary);
	if (!File.read(reinterpret_cast<char*>(Header), sizeof(Header)) ||
		Header[0] != 0x20534444 || Header[1] != 124 || !Header[3] || !Header[4])
	{
		throw runtime_error("DDS 헤더 " + PathText(path));
	}

	return {Header[4], Header[3]};
}

// 실제 초를 넣어 중복 갱신, 창 복귀, 속도 변경과 반복 경계를 검사한다. ImGui나 장치는 필요 없다.
static void Check_PreviewTiming()
{
	int iLast = -1;
	if (Frame_Delta(iLast, 10, .25f) != 0.f || Frame_Delta(iLast, 11, .25f) != .25f ||
		Frame_Delta(iLast, 11, .25f) != 0.f || Frame_Delta(iLast, 13, .25f) != 0.f ||
		Frame_Delta(iLast, 14, 4.f) != 0.f || Frame_Delta(iLast, 15, .25f) != .25f)
	{
		throw runtime_error("미리보기 프레임 중복 또는 도구 복귀 시각 오류");
	}

	SpriteClip Clip;
	Clip.fps = EFFECT_PREVIEW_FPS;
	Clip.frames.resize(24);
	RESOURCE_PREVIEW Preview;
	Preview.bPlaying = true;
	Advance_Preview(Clip, Preview, .125f);
	Preview.fSpeed = 8.f;
	Advance_Preview(Clip, Preview, .125f);
	Preview.bPlaying = false;
	Advance_Preview(Clip, Preview, .125f);
	if (Preview.iFrame != 19 || abs(Preview.dSeconds * Clip.fps - 19.5) > .0001)
	{
		throw runtime_error("원본 시트 배속 변경·반복·일시정지 오류");
	}

	// 4틱에 열리는 트랙이다. 5틱에서 한 틱 지난 그림을 보여 주고 10틱에서 처음으로 돌아간다.
	Preview.iStartTick = 4;
	Preview.iEndTick = 8;
	Preview.iDuration = 10;
	Preview.fSpeed = 1.f;
	Preview.bPlaying = true;
	Seek_Action(Clip, Preview, 0.);
	Advance_Preview(Clip, Preview, .25f);
	if (!In_EffectRange(Preview) || Preview.iFrame != 3)
	{
		throw runtime_error("시전과 원본 시트의 재생 시각 불일치");
	}
	Advance_Preview(Clip, Preview, .25f);
	if (In_EffectRange(Preview) || Preview.iFrame != 0 || Preview.dSeconds >= 0.)
	{
		throw runtime_error("반복한 시간표에서 시전 전 구간이 생략됐습니다.");
	}
}

bool CheckResources(Studio& s, string& reason)
{
	try
	{
		if (!s.resourceIndex)
		{
			throw runtime_error("리소스 트리가 비어 있습니다.");
		}

		const auto& index = *s.resourceIndex;
		map<string, array<unsigned, 2>> dims;
		Check_PreviewTiming();

		for (const auto& effect : s.effects.at("effects"))
		{
			const string id = effect.at("id");
			const string owner = AssetOwner(s, id);

			if (owner.empty() || !OwnerName(owner))
			{
				throw runtime_error("이펙트 소유자 " + id);
			}

			const auto& catalogAsset = s.assets.at(index.positions.at(id));

			if (catalogAsset.group != EffectGroup(owner) || effect.at("name") != catalogAsset.name)
			{
				throw runtime_error("이펙트 분류·표시 이름 " + id);
			}

			for (const char* filter : {"character/breaker", "character/diver", "character/keeper", "boss/warden"})
			{
				if (MatchesEffectOwner(s, catalogAsset, filter) != (owner == filter))
				{
					throw runtime_error("이펙트 창 직업 필터 " + id);
				}
			}

			for (const auto& part : index.clips.at(id).parts)
			{
				if (AssetOwner(s, part) != owner)
				{
					throw runtime_error("합성 요소 소유자 " + part);
				}
			}
		}

		// 별도 시연이 설치된 키는 일반 PNG가 아닌 전투 텍스처 ID로 검색되어야 한다.
		const auto CheckReplay = [&](const string& Path, const string& ID, const string& Title)
		{
			if (!index.positions.contains(Path + ".json"))
			{
				return;
			}

			const auto Found = index.positions.find(ID);

			if (Found == index.positions.end() || !index.clips.at(ID).bReplayPage ||
				s.assets.at(Found->second).path != Path + "0.png" || !s.assets.at(Found->second).name.starts_with(Title))
			{
				throw runtime_error("시연 이름·전투 키 누락 " + Title);
			}
		};

		CheckReplay("Effect/WeaponMaster/ctrl", "rep/weaponmaster.ctrl.0", "Ctrl · 천제극섬");

		for (const auto& Skill : Shared::g_BreakerPractice)
		{
			const string Key = Skill.pKey;
			CheckReplay("Effect/Breaker/" + Key, "rep/breaker.practice." + Key + ".0", ReplayKey(Key) + " · " + Skill.pName);
		}

		for (const auto& [actor, owner] : map<string, string>{
				 {"pilot", "character/breaker"}, {"diver", "character/diver"}, {"keeper", "character/keeper"},
				 {"crab", "monster/crab"}, {"wisp", "monster/wisp"}, {"warden", "boss/warden"}})
		{
			const string motion = "motion/field/" + actor + "/walk";

			if (!index.clips.contains(motion) || AssetOwner(s, motion) != owner ||
				AssetOwner(s, "motion/" + actor) != owner)
			{
				throw runtime_error("배우 동작 분류 " + actor);
			}
		}

		// 같은 tide, sink 이름을 쓰는 외형도 서로 다른 원본 시트를 가리켜야 한다.
		for (const auto& row : s.game.at("venusPatterns"))
		{
			const int gate = row.at("gate"), phase = row.at("phase");
			const string owner = raidBosses.at(gate).owner;
			const string root = "Raid/" + owner.substr(5) + (phase > 1 ? to_string(phase) : "") + "/";
			const string effect = root + "fx-" + row.at("id").get<string>();
			for (const string& path : {root + "idle.png", root + "walk.png", root + "attack.png", effect + "-ready.png", effect + ".png"})
			{
				if (AssetOwner(s, path) != owner || !index.clips.contains(path) || index.clips.at(path).frames.empty())
				{
					throw runtime_error("관문별 애니메이션·연출 누락 " + path);
				}
			}
		}

		if (AssetFrames(s, "motion/paradox/noa") != 15 || AssetFrames(s, "motion/paradox/bonoz") != 36 ||
			AssetFrames(s, "motion/paradox/vanitas/walk") != 8 ||
			AssetFrames(s, "motion/paradox/vanitas/scatter") != 5 ||
			AssetFrames(s, "motion/paradox/vanitas/front") != 9)
		{
			throw runtime_error("역설의 미궁 입구·바니타스 동작 누락");
		}

		for (const string actor : {"florian", "disso_nantia", "nantia", "pius", "vagus"})
		{
			for (const string action : {"idle", "walk", "attack"})
			{
				const string path = "Paradox/Actors/" + actor + "/" + action + ".png";
				if (AssetOwner(s, path) != "boss/" + actor || !index.clips.contains(path))
				{
					throw runtime_error("역설의 미궁 보스 동작 누락 · " + path);
				}
			}
		}

		const auto paradox = ReadResourceDoc("Resource/Paradox/Pattern/sheets.json");
		for (const auto& row : paradox)
		{
			const string id = row.at("sheet");
			const auto& asset = s.assets.at(index.positions.at(id));
			if (AssetOwner(s, id) != "boss/" + row.at("actor").get<string>() || AssetFrames(s, id) != 16 ||
				!asset.group.starts_with(row.at("body").get<bool>() ? "애니메이션/역설의 미궁/" : "이펙트/역설의 미궁/"))
			{
				throw runtime_error("역설의 미궁 패턴의 소유자·분류·프레임 불일치 · " + id);
			}
		}

		for (const string actor : {"diver", "keeper"})
		{
			for (const string grade : {"starter", "legend"})
			{
				const string key = "motion/town/" + actor + "/" + grade;
				if (AssetFrames(s, key) != 4 || AssetOwner(s, key) != "character/" + actor)
				{
					throw runtime_error("직업별 마을 대기 누락 · " + key);
				}
			}

			for (const string part : {"body_starter", "body_legend"})
			{
				const string id = "motion/field/" + actor + "/walk";
				if (index.clips.at(id + "/" + part).frames.size() != index.clips.at(id).frames.size() ||
					AssetOwner(s, id + "/" + part) != AssetOwner(s, id))
				{
					throw runtime_error("등급별 동작 누락 · " + id + "/" + part);
				}
			}
		}

		// 기존 액션 파일의 고블린 자세 ID가 네 장의 공격 그림으로 되돌아가지 않게 검사한다.
		for (const string actor : {"crab", "wisp"})
		{
			const auto& idle = index.clips.at("motion/" + actor).frames;

			if (idle.size() != 1 || idle.front().source != 0)
			{
				throw runtime_error("몬스터 기본 대기 프레임 " + actor);
			}
		}

		for (const auto& a : s.assets)
		{
			const auto path = Path_FromUtf8(a.path);

			if (a.id.empty() || a.group.empty() || path.has_root_path() ||
				find(path.begin(), path.end(), fs::path("..")) != path.end())
			{
				throw runtime_error("리소스 경로 " + a.id);
			}

			// 외부 원본은 편집자 개인의 선택 자료다. 손작성 프로젝트의 변경이 제품 검증을 막지 않는다.
			if (a.id.starts_with("Source/"))
			{
				continue;
			}

			auto disk = a.path.starts_with("Assets/EffectParts/") ? path : fs::path("Resource") / path;

			if (!fs::is_regular_file(disk))
			{
				throw runtime_error("설치 누락 " + a.path);
			}

			if (a.path.ends_with(".png") && !dims.contains(a.path))
			{
				dims.emplace(a.path, PngSize(disk));
			}
			else if (a.path.ends_with(".dds") && index.clips.contains(a.id) && !dims.contains(a.path))
			{
				dims.emplace(a.path, DdsSize(disk));
			}
		}

		for (const auto& [id, c] : index.clips)
		{
			const auto& a = s.assets.at(index.positions.at(id));

			if (c.frames.empty() || !(c.fps > 0) || !isfinite(c.fps))
			{
				throw runtime_error("프레임 속도 " + id);
			}

			if (!c.parent.empty() && index.clips.at(c.parent).frames.size() != c.frames.size())
			{
				throw runtime_error("부모 프레임 수 " + id);
			}

			if (c.bReplayPage)
			{
				if (c.fps != EFFECT_PREVIEW_FPS)
				{
					throw runtime_error("시연 원본 재생 속도 오류 " + id);
				}

				const auto& Page = index.ReplayCells.at(id);
				const auto Source = Client::CEffect::Default_CastID(id);

				if (Page.size() != c.frames.size() || Source == id || AssetOwner(s, Source) != c.owner)
				{
					throw runtime_error("시연 원본 연결 오류 " + id);
				}

				for (size_t i = 0; i < c.frames.size(); ++i)
				{
					const auto& Rect = c.frames[i].rect;
					const auto& Cell = Page.at({Rect[0], Rect[1]});

					if (Cell.strImage.empty() || Cell.iFrame != int(i))
					{
						throw runtime_error("시연 원본 셀 연결 오류 " + id);
					}
				}
			}

			for (const auto& frame : c.frames)
			{
				if (!frame.regions.empty())
				{
					if (c.bounds[2] <= 0 || c.bounds[3] <= 0 || frame.regions.size() != frame.images.size())
					{
						throw runtime_error("동작 레이어 " + id);
					}

					for (size_t i = 0; i < frame.images.size(); ++i)
					{
						const auto& r = frame.regions[i];
						const auto extent = dims.at(frame.images[i]);

						if (id.starts_with("motion/fitting/") && (r[2] != int(extent[0]) || r[3] != int(extent[1])))
						{
							throw runtime_error("착용 레이어 원본 크기 " + id);
						}

						if (r[0] < 0 || r[1] < 0 || r[2] <= 0 || r[3] <= 0 || int64_t(r[0]) + r[2] > extent[0] ||
							int64_t(r[1]) + r[3] > extent[1])
						{
							throw runtime_error("동작 프레임 " + id);
						}
					}
				}
				else if (!frame.images.empty())
				{
					auto extent = dims.at(frame.images.front());

					for (const auto& image : frame.images)
					{
						if (dims.at(image) != extent)
						{
							throw runtime_error("자세 합성 캔버스 " + id);
						}
					}
				}
				else
				{
					const auto [x, y, w, h] = frame.rect;
					const auto [iWidth, iHeight] = dims.at(a.path);
					const bool bInvalidRect = x < 0 || y < 0 || w < 1 || h < 1;
					const bool bOutside = int64_t(x) + w > iWidth || int64_t(y) + h > iHeight;
					const bool bMissingSource = frame.source < 0 && c.parent.empty();

					if (bInvalidRect || bOutside || bMissingSource || frame.source >= c.originalCount)
					{
						throw runtime_error("원본 프레임 범위 " + id);
					}
				}
			}
		}

		for (const auto& job : s.game.at("classes"))
		{
			if (AssetFrames(s, "motion/" + job.at("id").get<string>()) != 4)
			{
				throw runtime_error("직업 포즈 누락");
			}
		}

		const auto& winter = index.clips.at("motion/fitting/winter/default").frames.at(3);

		if (winter.images.back() != "Appearance/winter3.png" || winter.regions.size() != 3 ||
			index.clips.contains("motion/fitting/anchor/winter") ||
			index.clips.at("motion/field/pilot/walk/winter").frames.front().images.back() != "Actor/Motion/pilot/winter.png" ||
			index.clips.at("motion/fitting/odyssey/pony_a").frames.at(3).images.back() !=
				"Appearance/odyssey3.png" ||
			index.clips.at("neo").parts.empty() || index.clips.at("q").parts.empty())
		{
			throw runtime_error("브레이커 외형·합성 요소 누락");
		}

		return true;
	}
	catch (const exception& e)
	{
		reason = e.what();
		return false;
	}
}

NS_END
