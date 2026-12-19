#include "SpriteAsset.h"
#include "SpriteAnimation.h"
#include "UIText.h"
#include "Shader.h"
#include "Texture.h"
#include "VIBufferRect.h"
#include "GameInstance.h"
#include "MapData.h"

NS_BEGIN(Client)

const SPRITE_FRAME* BOSS_CLIP::Sample_Once(f64_t fSeconds, size_t iContactFrame) const
{
	const f64_t fFrame = fSeconds * fps + iContactFrame;
	if (!(fFrame >= 0. && fFrame < sheet.Frames.size()))
	{
		return nullptr;
	}

	return &sheet.Frames[static_cast<size_t>(fFrame)];
}

CSpriteAsset::CSpriteAsset(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context)
	: m_Device(move(device)), m_Context(move(context))
{
}

CSpriteAsset::~CSpriteAsset() = default;

shared_ptr<const SPRITE_TEXTURES> CSpriteAsset::Get_Textures() const
{
	return m_pTextures;
}

const WEAPON_LOOK* CSpriteAsset::Find_WeaponLook(const string& strActorID, const string& strItemID) const
{
	const auto iter = m_WeaponLooks.find(strItemID);

	if (iter == m_WeaponLooks.end() || iter->second.strActorID != strActorID)
	{
		return nullptr;
	}

	return &iter->second;
}

wstring CSpriteAsset::Font(int size, bool_t zoom)
{
	const auto key = make_pair(size, zoom);
	auto it = m_Fonts.find(key);

	if (it != m_Fonts.end())
	{
		return it->second;
	}

	const auto tag = L"Field" + to_wstring(size) + (zoom ? L"Z" : L"");
	const f32_t fSize = f32_t(size) * (zoom ? 1.5f : 1.f);

	if (FAILED(CUIText::Add_Font(tag, fSize)))
	{
		throw runtime_error("필드 글꼴 등록 실패");
	}

	m_Fonts.emplace(key, tag);

	return tag;
}

const string& CSpriteAsset::Venus_Background(uint8_t gate, uint8_t iPhase, bool_t bPrison) const
{
	if (!gate)
	{
		return m_strVenusLobby;
	}

	const auto& Gate = m_VenusGates.at(gate - 1);

	if (bPrison && !Gate.prison.empty())
	{
		return Gate.prison;
	}

	return iPhase >= 3 && !Gate.plaza.empty() ? Gate.plaza : Gate.background;
}

const PARADOX_BOARD& CSpriteAsset::Paradox_Board() const
{
	return m_ParadoxBoard;
}

// 관문마다 잃은 HP의 비율로 외형을 고른다. 3관문은 남은 HP가 75%, 50%, 25%가 되는 순간 다음 장으로 넘어간다.
// 최대 HP가 아직 없으면 첫 외형, HP가 0이면 마지막 외형이다. 몸과 HUD가 같은 결과를 조회한다.
const VENUS_STARS& CSpriteAsset::Get_VenusStars() const
{
	return m_VenusStars;
}

const VENUS_LOOK* CSpriteAsset::Venus_Look(uint8_t gate, int hp, int maxHp) const
{
	if (gate == 0 || gate > m_VenusGates.size())
	{
		return nullptr;
	}

	const auto& looks = m_VenusGates[gate - 1].looks;

	if (looks.empty())
	{
		return nullptr;
	}

	return &looks[Venus_PhaseIndex(hp, maxHp, looks.size())];
}

size_t CSpriteAsset::Venus_PhaseIndex(int hp, int maxHp, size_t iCount)
{
	if (maxHp <= 0 || iCount == 0)
	{
		return 0;
	}

	const size_t lost = static_cast<size_t>(maxHp - clamp(hp, 0, maxHp));

	return min(lost * iCount / static_cast<size_t>(maxHp), iCount - 1);
}

const SPRITE_MOTION& CSpriteAsset::Motion(const string& strActorID) const
{
	return m_Motions.at(strActorID);
}

const json& CSpriteAsset::Catalog() const
{
	return m_Catalog;
}

void CSpriteAsset::Set_VenusPatterns(const json& Rows)
{
	m_Catalog["venusPatterns"] = Rows;
}

const vector<FIELD_ITEM>& CSpriteAsset::Items() const
{
	return m_Items;
}

const vector<TOWN_PLACEMENT>& CSpriteAsset::Town() const
{
	return m_Town;
}

const vector<string>& CSpriteAsset::Rows(const string& map) const
{
	return m_Rows.at(map);
}

const wstring& CSpriteAsset::Name(const string& kind) const
{
	return m_Names.at(kind);
}

wstring CSpriteAsset::To_Wide(string_view text)
{
	if (text.empty())
	{
		return {};
	}

	const int size =
		MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);

	if (size <= 0)
	{
		throw invalid_argument("UTF-8 이름을 해석할 수 없습니다.");
	}

	wstring result(size, L'\0');

	MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), result.data(), size);

	return result;
}

// 파일을 열고 JSON 문법을 해석한다. 동작별 필수 키와 좌표 범위는 아래에서 검사한다.
static json Read_Data(const char* path)
{
	ifstream input(path, ios::binary);

	if (!input)
	{
		throw runtime_error("필드 게시 데이터를 열 수 없습니다.");
	}

	return json::parse(input);
}

// 한 부위의 시트 좌표만 해석한다. 프레임마다 각각 다른 폭과 오프셋을 가진다.
static HRESULT Read_MotionPart(const json& Layer, size_t iFrameCount, MOTION_PART& OutPart,
							   const char* pSizeKey = "sheet")
{
	const auto [iSheetWidth, iSheetHeight] = Layer.at(pSizeKey).get<array<int32_t, 2>>();
	const auto& Frames = Layer.at("frames");

	// 예외 1. 시트 크기가 0이면 UV를 구할 수 없다. 같은 자세를 모든 부위에서 찾으려면 프레임 수도 같아야 한다.
	if (iSheetWidth <= 0 || iSheetHeight <= 0 || !Frames.is_array() || Frames.size() != iFrameCount)
	{
		return E_FAIL;
	}

	OutPart.vSheetSize = {static_cast<f32_t>(iSheetWidth), static_cast<f32_t>(iSheetHeight)};
	OutPart.Frames.reserve(iFrameCount);

	for (const auto& Row : Frames)
	{
		if (!Row.is_array() || Row.size() != 6)
		{
			return E_FAIL;
		}

		const auto [x, y, w, h, iLeft, iTop] = Row.get<array<int32_t, 6>>();

		// 예외 2. 시트 바깥을 읽으면 이웃 그림이 섞인다. 발 기준 오프셋은 시트 좌표가 아니므로 검사에서 제외한다.
		if (x < 0 || y < 0 || w <= 0 || h <= 0 || w > iSheetWidth - x || h > iSheetHeight - y)
		{
			return E_FAIL;
		}

		SPRITE_FRAME Frame{};
		Frame.Source = {static_cast<f32_t>(x), static_cast<f32_t>(y), static_cast<f32_t>(w), static_cast<f32_t>(h)};
		Frame.fLeft = static_cast<f32_t>(iLeft);
		Frame.fTop = static_cast<f32_t>(iTop);
		OutPart.Frames.push_back(Frame);
	}

	return S_OK;
}

// 파일에는 변환이 바뀌는 시점만 있다. 로딩할 때 클립 길이로 펼쳐 두면 모든 부위가 같은 순번을 참조한다.
static HRESULT Read_MotionTransforms(const json& Transforms, SPRITE_MOTION& OutMotion)
{
	if (!Transforms.is_object())
	{
		return E_FAIL;
	}

	for (const auto& [strClip, Changes] : Transforms.items())
	{
		if (!OutMotion.Clips.contains(strClip) || !Changes.is_array() || Changes.empty())
		{
			return E_FAIL;
		}

		const size_t iCount = OutMotion.Clips.at(strClip).size();
		auto& Steps = OutMotion.Transforms[strClip];
		Steps.reserve(iCount);
		MOTION_TRANSFORM Current{};

		for (const auto& Row : Changes)
		{
			if (!Row.is_array() || (Row.size() != 5 && Row.size() != 6) || !Row.at(0).is_number_unsigned() || !Row.at(4).is_boolean())
			{
				return E_FAIL;
			}

			const size_t iStep = Row.at(0).get<size_t>();

			if (iStep >= iCount || iStep < Steps.size() || (Steps.empty() && iStep != 0))
			{
				return E_FAIL;
			}

			Steps.resize(iStep, Current);
			Current.vOffset = {Row.at(1).get<f32_t>(), Row.at(2).get<f32_t>()};
			Current.fRotation = Row.at(3).get<f32_t>();
			Current.bFlip = Row.at(4).get<bool_t>();
			Current.fTravel = Row.size() == 6 ? Row.at(5).get<f32_t>() : 0.f;

			if (!(Current.fTravel >= 0.f && Current.fTravel <= 1.f))
			{
				return E_FAIL;
			}

			if (!std::isfinite(Current.vOffset.x) || !std::isfinite(Current.vOffset.y) || !std::isfinite(Current.fRotation))
			{
				return E_FAIL;
			}

			Steps.push_back(Current);
		}

		Steps.resize(iCount, Current);
	}

	return S_OK;
}

static HRESULT Read_Motion(const json& Record, bool_t bMonster, SPRITE_MOTION& OutMotion)
{
	Record.at("bounds").get_to(OutMotion.Bounds);
	Record.at("sourceFrames").get_to(OutMotion.SourceFrames);
	Record.at("clips").get_to(OutMotion.Clips);
	Record.at("slots").get_to(OutMotion.SkillClips);

	const size_t iFrameCount = OutMotion.SourceFrames.size();

	if (!OutMotion.Clips.contains("walk") || !iFrameCount)
	{
		return E_FAIL;
	}

	// 판단 1. 몬스터는 서버의 직업 슬롯을 사용하지 않는다. 대기·보행·공격을 각각 따로 가져야
	// 누락된 보행 대신 파일 이름이 비슷한 공격을 읽는 일이 없다.
	if (bMonster)
	{
		if (!OutMotion.SkillClips.empty() || !OutMotion.Clips.contains("idle") || !OutMotion.Clips.contains("attack"))
		{
			return E_FAIL;
		}
	}
	else if (OutMotion.SkillClips.empty())
	{
		return E_FAIL;
	}

	// 예외 1. 기술이 가리키는 동작을 찾을 수 없거나 자세가 하나도 없으면 캐릭터가 프레임을 고를 수 없다.
	for (const auto& strClip : OutMotion.SkillClips)
	{
		if (!OutMotion.Clips.contains(strClip))
		{
			return E_FAIL;
		}
	}

	for (const auto& [strClip, Sequence] : OutMotion.Clips)
	{
		if (Sequence.empty() || *max_element(Sequence.begin(), Sequence.end()) >= iFrameCount)
		{
			return E_FAIL;
		}
	}

	if (Record.contains("transforms") && FAILED(Read_MotionTransforms(Record.at("transforms"), OutMotion)))
	{
		return E_FAIL;
	}

	for (const auto& [strPart, Layer] : Record.at("layers").items())
	{
		MOTION_PART Part{};

		if (FAILED(Read_MotionPart(Layer, iFrameCount, Part)))
		{
			return E_FAIL;
		}

		Part.strTexture = "Actor/Motion/" + OutMotion.strActorID + "/" + strPart + ".png";
		OutMotion.Parts.emplace(strPart, move(Part));
	}

	// 예외 2. Select_Parts가 항상 선택할 수 있는 기본 부위는 로딩 중에 존재를 확인한다.
	if (OutMotion.strActorID == "pilot")
	{
		for (const char* pRequired : {"base", "default", "anchor", "odyssey", "winter"})
		{
			if (!OutMotion.Parts.contains(pRequired))
			{
				return E_FAIL;
			}
		}
	}
	else if (!OutMotion.Parts.contains("body") ||
			 ((OutMotion.strActorID == "diver" || OutMotion.strActorID == "keeper") && !OutMotion.Parts.contains("body_unarmed")))
	{
		return E_FAIL;
	}

	return S_OK;
}

f64_t SPRITE_MOTION::Get_FrameRate(string_view strClip)
{
	if (strClip == "walk" || strClip == "townWalk")
	{
		return 1000. / 65.;
	}

	if (strClip.starts_with("practice") || strClip == "meteorSword" || strClip == "invisibleSwordCut" ||
		strClip == "speedSlashFirst" || strClip == "ghostDecollation" || strClip == "swordDanceBS" ||
		strClip == "spiritMove" || strClip == "speedSlash" || strClip == "ghostPierce" ||
		strClip == "moonSpiritSlash" || strClip == "hellSlash" || strClip == "oneSlashVS" ||
		strClip == "hellSlashBase" || strClip == "windSpiritVS" || strClip == "unlimitedSpeedSlashBVS")
	{
		return 60.;
	}

	return strClip == "idle" ? 8. : 12.;
}

uint32_t SPRITE_MOTION::Sample_Loop(const string& strClip, f64_t fSeconds) const
{
	// 원본 번호와 아틀라스의 번호는 다르다. 예를 들어 고블린 보행은 원본 11번부터 시작한다.
	const auto& Sequence = Clips.at(strClip);
	const f64_t fFrame = fSeconds * Get_FrameRate(strClip);
	const size_t iStep = CSpriteAnimation::Sample_Frame(fFrame, Sequence.size(), SPRITE_PLAYBACK::LOOP);

	return Sequence.at(iStep);
}

static SPRITE_RECT Winter_Rect(const json& rect)
{
	const auto r = rect.get<array<f32_t, 4>>();
	constexpr f32_t scale = 720.f / 1196.f;

	if (!(r[2] > 0 && r[3] > 0))
	{
		throw invalid_argument("마을 그림의 크기가 잘못되었습니다.");
	}

	return {640.f + (r[0] - 950.f) * scale, r[1] * scale, r[2] * scale, r[3] * scale};
}

// CLevelWorld가 레벨을 열 때 한 번 호출한다. 모든 표와 텍스처가 준비된 뒤에만 배우를 복제한다.
HRESULT CSpriteAsset::Initialize()
{
	try
	{
		if (FAILED(Load_Catalog()) || FAILED(Load_Paradox()) || FAILED(Load_Motions()) || FAILED(Load_PlayerIdleTextures()))
		{
			return E_FAIL;
		}

		// 부위 목록을 모두 읽은 뒤에야 장착 키가 가리키는 그림을 검증할 수 있다.
		if (FAILED(Load_WeaponLooks()))
		{
			return E_FAIL;
		}
	}
	catch (const exception& Error)
	{
		// 파일과 필드가 누락되면 부분적으로 읽은 표로 재생하지 않는다. 실패한 레벨과 함께 자원을 정리한다.
		OutputDebugStringA(Error.what());
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CSpriteAsset::Load_Texture(const string& key, const filesystem::path& relative)
{
	if (key.empty() || relative.empty() || relative.has_root_path() || relative.lexically_normal() != relative ||
		*relative.begin() == L"..")
	{
		return E_FAIL;
	}

	if (m_pTextures->contains(key))
	{
		return S_OK;
	}

	auto tex = CTexture::Create(m_Device, m_Context, (filesystem::path(L"Resource") / relative).wstring(), 1);

	if (!tex)
	{
		return E_FAIL;
	}

	m_pTextures->emplace(key, move(tex));

	return S_OK;
}

HRESULT CSpriteAsset::Load_Town()
{
	const auto placements = Read_Data("Data/winterActors.json");

	for (const auto& row : placements)
	{
		TOWN_PLACEMENT actor;
		actor.texture = row.at("image");
		actor.action = row.at("action");
		actor.name = To_Wide(row.at("name").get_ref<const string&>());
		actor.rect = Winter_Rect(row.at("rect"));
		actor.row = clamp(int(lround((actor.rect.y + actor.rect.h - 265.f) / 30.f)), 0, 11);

		if (!actor.texture.starts_with("Actor/Winter/") || FAILED(Load_Texture(actor.texture, To_Wide(actor.texture))))
		{
			return E_FAIL;
		}

		m_Town.push_back(move(actor));

		if (row.contains("signs"))
		{
			for (const auto& sign : row.at("signs"))
			{
				TOWN_PLACEMENT item;
				item.texture = sign.at("image");
				item.rect = Winter_Rect(sign.at("rect"));
				item.row = 11;

				if (!item.texture.starts_with("UI/Town/") || FAILED(Load_Texture(item.texture, To_Wide(item.texture))))
				{
					return E_FAIL;
				}

				m_Town.push_back(move(item));
			}
		}
	}

	return m_Town.empty() ? E_INVALIDARG : S_OK;
}

// 배경 키와 외형 폴더는 각각 한 경로 조각이다. 상위 폴더나 절대 경로를 저작 키로 받지 않는다.
static bool_t Is_VenusKey(string_view key)
{
	return !key.empty() && key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
							   string_view::npos;
}

// 50개 구역이 배치 두 개와 층별 원본 다섯 개를 공유한다. 진도 번호는 그림 배열의 첨자가 아니다.
HRESULT CSpriteAsset::Load_Paradox()
{
	const auto Table = Read_Data("Resource/Paradox/stages.json");
	const auto& Rows = Table.at("stages");
	decltype(m_Paradox) Looks{};
	PARADOX_BOARD Board;
	const auto& Campaign = Table.at("campaign");
	Board.iFirstLayout = Campaign.at("firstLayout").get<int>();
	Board.iRepeatLayout = Campaign.at("repeatLayout").get<int>();

	if (Table.at("version") != 3 || Campaign.at("pageCount") != Shared::PARADOX_PAGE_COUNT ||
		Board.iFirstLayout < 1 || Board.iFirstLayout > int(Board.Pages.size()) ||
		Board.iRepeatLayout < 1 || Board.iRepeatLayout > int(Board.Pages.size()) ||
		Table.at("canvas") != json::array({1070, 600}) ||
		!Rows.is_array() || Rows.size() != Looks.size() || Table.at("pages").size() != Board.Pages.size())
	{
		return E_FAIL;
	}

	// 완전히 가려지는 프레임에서만 지도를 교체한다. 서버 타이머는 UI 시계와 무관하다.
	const auto& Transition = Table.at("transition");
	Board.Frames = Transition.at("frames").get<vector<int32_t>>();
	Board.iSwitch = Transition.at("switchIndex").get<size_t>();

	const auto Delays = Transition.at("delaysMs").get<vector<int32_t>>();

	if (!Board.iSwitch || Board.iSwitch >= Board.Frames.size() ||
		Board.Frames.size() != Delays.size() || Delays.size() > 67)
	{
		return E_FAIL;
	}

	uint32_t iEnd = 0;

	for (size_t i = 0; i < Delays.size(); ++i)
	{
		if (Delays[i] <= 0 || Delays[i] > 1000 || Board.Frames[i] < 0 || Board.Frames[i] >= 67 ||
			!filesystem::is_regular_file("Resource/Paradox/Board/mist/" + to_string(Board.Frames[i]) + ".png"))
		{
			return E_FAIL;
		}

		iEnd += Delays[i];
		Board.EndMs.push_back(iEnd);
	}

	for (size_t i = 0; i < Board.Pages.size(); ++i)
	{
		auto& Page = Board.Pages[i];
		const auto& Area = Table.at("pages").at(i);

		if (Area.at("area") != i + 1 || Area.at("rows").size() != Page.Rows.size())
		{
			return E_FAIL;
		}

		for (size_t j = 0; j < Page.Rows.size(); ++j)
		{
			const auto& Data = Area.at("rows").at(j);
			auto& Row = Page.Rows[j];
			Row.y = Data.at("y").get<f32_t>();
			Row.X = Data.at("x").get<vector<f32_t>>();
			Row.iMain = Data.at("main").get<size_t>();
			Row.Gold = Data.at("gold").get<vector<size_t>>();

			if (Row.y < 50 || Row.y > 540 || Row.X.size() > 10 || Row.iMain >= Row.X.size() ||
				!is_sorted(Row.X.begin(), Row.X.end()) || Row.X.front() < 40 || Row.X.back() > 1030 ||
				any_of(Row.Gold.begin(), Row.Gold.end(), [&](size_t n) { return n >= Row.X.size() || n == Row.iMain; }))
			{
				return E_FAIL;
			}
		}

		Page.Links = Area.at("links").get<vector<array<size_t, 4>>>();

		for (const auto& Link : Page.Links)
		{
			if (Link[0] >= Page.Rows.size() || Link[2] >= Page.Rows.size() ||
				Link[1] >= Page.Rows[Link[0]].X.size() || Link[3] >= Page.Rows[Link[2]].X.size())
			{
				return E_FAIL;
			}
		}
	}

	for (size_t i = 0; i < Looks.size(); ++i)
	{
		const auto& Row = Rows.at(i);
		auto& Look = Looks[i];
		const auto strCategory = Row.at("category").get<string>();

		if (Row.at("floor") != i + 1 || !Row.at("icon").is_number_unsigned())
		{
			return E_FAIL;
		}

		Look.strTitle = To_Wide(Row.at("title").get<string>());
		Look.strCategory = To_Wide(Table.at("categories").at(strCategory).at("name").get<string>());
		Look.strEnvironment = Row.at("environment").get<string>();
		Look.iRecommendedFame = Row.value("recommendedFame", 0);
		Look.iIcon = Row.at("icon").get<int32_t>();

		if (Row.contains("bosses"))
		{
			const auto& Records = Row.at("bosses");

			if (!Records.is_array() || Records.size() != (i == 2 ? 2u : 1u))
			{
				return E_FAIL;
			}

			for (const auto& Record : Records)
			{
				const auto Name = To_Wide(Record.at("displayName").get<string>());
				const auto Path = Record.at("portrait").get<string>();

				if (Name.empty() || Name.size() > 18 ||
					(Path != "Vanitas/portrait.png" && Path != "Portrait/florian.png" &&
					 Path != "Portrait/disso_nantia.png" && Path != "Portrait/nantia.png" &&
					 Path != "Actors/pius/portrait.png" && Path != "Actors/vagus/portrait.png") ||
					!filesystem::is_regular_file("Resource/Paradox/" + Path))
				{
					return E_FAIL;
				}

				if (!Look.strRecordedNames.empty())
				{
					Look.strRecordedNames += L" → ";
				}

				if (i != 0)
				{
					const auto strActor = Record.at("actor").get<string>();

					if (!Is_VenusKey(strActor) ||
						!filesystem::is_regular_file("Resource/Paradox/Actors/" + strActor + "/clips.json"))
					{
						return E_FAIL;
					}

					Look.Actors.push_back(strActor);
				}

				if (!Look.BossNames.empty())
				{
					Look.iChangePercent = Record.at("atHpPercent").get<int>();

					if (Look.iChangePercent <= 0 || Look.iChangePercent >= 100)
					{
						return E_FAIL;
					}
				}

				Look.BossNames.push_back(Name);
				Look.strRecordedNames += Name;
				Look.RecordedPortraits.push_back("Paradox/" + Path);
			}
		}

		const auto Read_Icon = [&](const char* pKey, string& Icon)
		{
			if (!Row.contains(pKey))
			{
				return true;
			}

			if (!Row.at(pKey).is_number_unsigned())
			{
				return false;
			}

			Icon = "Paradox/Rewards/" + to_string(Row.at(pKey).get<uint32_t>()) + ".png";
			return filesystem::is_regular_file("Resource/" + Icon);
		};

		if (!Read_Icon("rewardIcon", Look.strRewardIcon) || !Read_Icon("statusIcon", Look.strStatusIcon))
		{
			return E_FAIL;
		}

		if (Look.BossNames.empty())
		{
			return E_FAIL;
		}

		const auto& Key = Look.strEnvironment;

		if ((Key != "glasssepulchre" && Key != "hallofregret" && Key != "hushedtheater" && Key != "stillplaza") ||
			Look.strTitle.empty() || Look.strCategory.empty() || (Look.iIcon != 0 && Look.iIcon != 4) ||
			Look.iRecommendedFame < 0 || !filesystem::is_regular_file("Resource/Map/paradox-" + Key + ".png") ||
			!filesystem::is_regular_file("Resource/Paradox/Board/door/" + to_string(Look.iIcon) + ".png"))
		{
			return E_FAIL;
		}
	}

	// 모든 배치와 층 참조를 검사한 뒤 한꺼번에 교체한다.
	m_Paradox = move(Looks);
	m_ParadoxBoard = move(Board);

	return S_OK;
}

const PARADOX_LOOK& CSpriteAsset::Paradox_Look(uint8_t iGate) const
{
	return m_Paradox.at(Shared::Paradox_Floor(iGate) - 1);
}

// 입장한 한 층의 시트만 올린다. 쌍둥이는 교대 전 두 배우를 모두 준비해 전투 중 파일 접근을 막는다.
HRESULT CSpriteAsset::Load_ParadoxActors(uint8_t iGate)
{
	const auto iFloor = Shared::Paradox_Floor(iGate);

	if (!iFloor)
	{
		return E_FAIL;
	}

	if (m_iActorFloor == iFloor)
	{
		return S_OK;
	}

	const auto& Floor = Paradox_Look(iGate);
	vector<BOSS_LOOK> Actors;

	for (const auto& strActor : Floor.Actors)
	{
		const string strPath = "Paradox/Actors/" + strActor + "/";
		const auto Data = Read_Data(("Resource/" + strPath + "clips.json").c_str());
		auto& Look = Actors.emplace_back();
		Look.title = Floor.BossNames.at(Actors.size() - 1);
		Look.scale = 1.f;

		if (FAILED(Load_BossClip(Data.at("idle"), strPath + "idle.png", Look.idle)) ||
			FAILED(Load_BossClip(Data.at("attack"), strPath + "attack.png", Look.attack)) ||
			FAILED(Load_BossClip(Data.at("walk"), strPath + "walk.png", Look.walk)))
		{
			return E_FAIL;
		}
	}

	m_ParadoxActors.swap(Actors);
	m_iActorFloor = iFloor;

	return S_OK;
}

// 편집기에서 관문 0은 전체 목록이다. 일반 전투는 해당 층의 본체와 효과만 GPU에 올린다.
HRESULT CSpriteAsset::Load_PatternSheets(bool_t bHarbor, uint8_t iGate)
{
	try
	{
		const auto iFloor = Shared::Paradox_Floor(iGate);
		const string strFolder = bHarbor ? "Harbor/" : "Paradox/Pattern/";
		const auto Data = Read_Data(("Resource/" + strFolder + "sheets.json").c_str());
		auto Poses = m_PatternPoses;
		size_t iCount{};

		for (const auto& Row : Data)
		{
			if (!bHarbor && iGate && Row.at("floor") != iFloor)
			{
				continue;
			}

			const auto Path = Row.at("sheet").get<string>();
			const auto Cell = Row.at("cell").get<array<int, 2>>();
			const auto Foot = Row.at("foot").get<array<int, 2>>();

			if (!Path.starts_with(strFolder) || Path.find("..") != string::npos || !Path.ends_with(".png") ||
				Cell[0] <= 0 || Cell[1] <= 0 || Cell[0] > 1024 || Cell[1] > 1024 ||
				FAILED(Load_Texture(Path, Path)))
			{
				return E_FAIL;
			}

			if (Row.at("body").get<bool_t>())
			{
				Poses[Path] = {{0, 0, f32_t(Cell[0]), f32_t(Cell[1])}, -f32_t(Foot[0]), -f32_t(Foot[1])};
			}

			++iCount;
		}

		if (!iCount)
		{
			return E_FAIL;
		}

		m_PatternPoses.swap(Poses);
		return S_OK;
	}
	catch (const exception&)
	{
		return E_FAIL;
	}
}

const SPRITE_FRAME* CSpriteAsset::Pattern_Pose(const string& strPath) const
{
	const auto iter = m_PatternPoses.find(strPath);
	return iter == m_PatternPoses.end() ? nullptr : &iter->second;
}

const BOSS_LOOK* CSpriteAsset::Paradox_Actor(uint8_t iGate, int iHP, int iMaxHP) const
{
	if (m_ParadoxActors.empty() || m_iActorFloor != Shared::Paradox_Floor(iGate))
	{
		return nullptr;
	}

	return &m_ParadoxActors.at(Paradox_Look(iGate).BossIndex(iHP, iMaxHP));
}

static string Read_VenusBackground(const json& stage)
{
	auto key = stage.at("background").get<string>();

	if (!Is_VenusKey(key) || !filesystem::is_regular_file("Resource/Map/" + key + ".png"))
	{
		throw invalid_argument("베누스 배경을 찾을 수 없습니다.");
	}

	return key;
}

// 마을에서도 배경을 고를 수 있도록 관문 표와 시트 로딩을 나눈다. 한 레벨에서 같은 표를 다시 열지 않는다.
HRESULT CSpriteAsset::Load_VenusStages()
{
	if (!m_strVenusLobby.empty())
	{
		return S_OK;
	}

	try
	{
		const auto document = Read_Data("Data/venusStages.json");
		const auto& rows = document.at("gates");
		array<VENUS_GATE, 3> gates{};

		if (!document.at("version").is_number_unsigned() || document.at("version") != 1 ||
			!rows.is_array() || rows.size() != gates.size())
		{
			return E_FAIL;
		}

		auto lobby = Read_VenusBackground(document.at("lobby"));
		set<string> folders;

		for (size_t i = 0; i < gates.size(); ++i)
		{
			const auto& row = rows.at(i);
			const auto& phases = row.at("phaseFolders");

			// 서버는 관문 번호 1~3을 보낸다. 3관문 연출은 네 외형의 effect 시트를 각각 참조한다.
			if (!row.at("gate").is_number_unsigned() || row.at("gate") != i + 1 ||
				!phases.is_array() || phases.size() != (i == 2 ? 4u : 1u) || !row.at("scale").is_number())
			{
				return E_FAIL;
			}

			auto& gate = gates[i];
			gate.background = Read_VenusBackground(row);
			if (i == 0 && row.contains("prison"))
			{
				gate.prison = Read_VenusBackground(row.at("prison"));
			}
			if (i == 2 && row.contains("plaza"))
			{
				gate.plaza = Read_VenusBackground(row.at("plaza"));
			}

			gate.title = To_Wide(row.at("title").get_ref<const string&>());
			gate.scale = row.at("scale").get<f32_t>();
			gate.portrait = row.at("portrait").get<string>();

			const filesystem::path portrait(gate.portrait);

			if (gate.title.find_first_not_of(L" \t\r\n") == wstring::npos || !isfinite(gate.scale) ||
				gate.scale <= 0.f || portrait.parent_path().parent_path() != "Raid" || portrait.extension() != ".png" ||
				!Is_VenusKey(portrait.parent_path().filename().string()) || !Is_VenusKey(portrait.stem().string()) ||
				!filesystem::is_regular_file("Resource/" + gate.portrait))
			{
				return E_FAIL;
			}

			// 이전 문서는 관문 초상화를 유지한다. 새 문서는 모든 외형의 제목과 얼굴을 한꺼번에 확인한다.
			if (row.contains("hud"))
			{
				const auto& hud = row.at("hud");

				if (!hud.at("faces").is_object() || hud.at("faces").size() != phases.size() ||
					!hud.at("level").is_number_unsigned() || !hud.at("maxLines").is_number_unsigned() ||
					hud.at("level") < 1 || hud.at("level") > 999 ||
					hud.at("maxLines") < 1 || hud.at("maxLines") > 999999)
				{
					return E_FAIL;
				}

				gate.iLevel = hud.at("level").get<int>();
				gate.iMaxLines = hud.at("maxLines").get<int>();
			}

			for (const auto& phase : phases)
			{
				const auto& folder = phase.get_ref<const string&>();

				if (!Is_VenusKey(folder) || !folders.insert(folder).second ||
					!filesystem::is_regular_file("Resource/Raid/" + folder + "/clips.json"))
				{
					return E_FAIL;
				}

				if (gate.iMaxLines > 0)
				{
					const auto& face = row.at("hud").at("faces").at(folder);
					auto strTitle = To_Wide(face.at("title").get_ref<const string&>());

					if (strTitle.find_first_not_of(L" \t\r\n") == wstring::npos ||
						!filesystem::is_regular_file("Resource/Raid/Hud/" + folder + ".png"))
					{
						return E_FAIL;
					}

					gate.FaceTitles.emplace(folder, move(strTitle));
				}

				gate.phaseFolders.push_back(folder);
			}
		}

		m_VenusGates.swap(gates);
		m_strVenusLobby.swap(lobby);
	}
	catch (const exception& error)
	{
		OutputDebugStringA(error.what());
		return E_FAIL;
	}

	return S_OK;
}

// 관문이 바뀌어도 같은 레이드 레벨을 유지한다. 여섯 외형이 모두 준비된 뒤 몸과 HUD에 공개한다.
HRESULT CSpriteAsset::Load_Venus()
{
	if (FAILED(Load_VenusStages()))
	{
		return E_FAIL;
	}

	if (!m_VenusGates.front().looks.empty())
	{
		return S_OK;
	}

	try
	{
		auto gates = m_VenusGates;

		for (auto& gate : gates)
		{
			for (const auto& folder : gate.phaseFolders)
			{
				auto& look = gate.looks.emplace_back();
				look.iLevel = gate.iLevel;
				look.iMaxLines = gate.iMaxLines;
				look.title = gate.FaceTitles.empty() ? gate.title : gate.FaceTitles.at(folder);
				look.portrait = gate.FaceTitles.empty() ? gate.portrait : "Raid/Hud/" + folder + ".png";
				look.scale = gate.scale;
				look.phase = static_cast<int>(gate.looks.size());

				if (FAILED(Load_Texture(look.portrait, look.portrait)) || FAILED(Load_VenusLook(folder, look)))
				{
					return E_FAIL;
				}
			}
		}

		// 페이지 하나가 실패해도 이전 레벨의 유효한 클립을 덮어쓰지 않는다.
		VENUS_STARS Stars;
		const string strRoot = "Raid/venus3/stars/";
		const auto Source = Read_Data("Resource/Raid/venus3/stars/stars.json");
		const auto& Layers = Source.at("layers");
		if (!Layers.is_array() || Layers.size() != 8 ||
			FAILED(Load_BossClip(Source.at("ray"), strRoot + "boomnline.dds", Stars.Ray)))
		{
			return E_FAIL;
		}

		for (const auto& Row : Layers)
		{
			const auto strPath = Row.at("sheet").get<string>();
			auto& Layer = Stars.Burst.emplace_back();
			Layer.bLight = Row.at("light").get<bool_t>();
			Layer.fGain = Row.at("gain").get<f32_t>();
			if (!strPath.starts_with(strRoot) || !strPath.ends_with(".dds") ||
				!(Layer.fGain > 0.f && Layer.fGain <= 4.f) ||
				FAILED(Load_BossClip(Row, strPath, Layer.Clip)))
			{
				return E_FAIL;
			}
		}

		m_VenusStars = move(Stars);
		m_VenusGates.swap(gates);
	}
	catch (const exception& error)
	{
		OutputDebugStringA(error.what());
		return E_FAIL;
	}

	return S_OK;
}

HRESULT CSpriteAsset::Load_BossClip(const json& Data, const string& strPath, BOSS_CLIP& Clip)
{
	const auto iCount = Data.at("frames").size();
	Clip.fps = Data.at("fps").get<f32_t>();
	auto& Sheet = Clip.sheet;
	Sheet.strTexture = strPath;

	if (Data.at("sheet") != strPath || !iCount || iCount > 4096 || !isfinite(Clip.fps) ||
		Clip.fps <= 0 || Clip.fps > 120 || FAILED(Read_MotionPart(Data, iCount, Sheet, "size")))
	{
		return E_FAIL;
	}

	return Load_Texture(strPath, strPath);
}

HRESULT CSpriteAsset::Load_VenusLook(const string& folder, VENUS_LOOK& look)
{
	const string path = "Raid/" + folder + "/";
	auto source = Read_Data(("Resource/" + path + "clips.json").c_str());
	source["walk"] = Read_Data(("Resource/" + path + "walk.json").c_str());

	if (FAILED(Load_BossClip(source.at("idle"), path + "idle.png", look.idle)) ||
		FAILED(Load_BossClip(source.at("attack"), path + "attack.png", look.attack)) ||
		FAILED(Load_BossClip(source.at("effect"), path + "effect.png", look.effect)) ||
		FAILED(Load_BossClip(source.at("walk"), path + "walk.png", look.walk)))
	{
		return E_FAIL;
	}

	const auto& Contact = source.at("walk").at("attackContactFrame");

	if (!Contact.is_number_unsigned() || Contact >= look.attack.sheet.Frames.size())
	{
		return E_FAIL;
	}

	Contact.get_to(look.iAttackContactFrame);

	return S_OK;
}

// 로더와 편집기 모두 여기서 문서 전체를 검증한다. 읽기에 실패하면 이전에 쓰던 표를 유지한다.
HRESULT CSpriteAsset::Read_Motions(map<string, SPRITE_MOTION>& OutMotions)
{
	map<string, SPRITE_MOTION> staged;

	try
	{
		const auto Records = Read_Data("Data/actorMotions.json");

		for (const string strActorID : {"pilot", "diver", "keeper", "crab", "wisp", "warden"})
		{
			SPRITE_MOTION Motion{};
			Motion.strActorID = strActorID;

			const bool_t bMonster = strActorID == "crab" || strActorID == "wisp" || strActorID == "warden";

			if (FAILED(Read_Motion(Records.at(strActorID), bMonster, Motion)))
			{
				return E_FAIL;
			}

			staged.emplace(strActorID, move(Motion));
		}
	}
	catch (const exception& Error)
	{
		OutputDebugStringA(Error.what());
		return E_FAIL;
	}

	OutMotions.swap(staged);

	return S_OK;
}

HRESULT CSpriteAsset::Load_Catalog()
{
	if (FAILED(Load_Texture("block", L"Tile/block.png")))
	{
		return E_FAIL;
	}

	// 서버와 같은 맵을 읽는다. 가방과 상점은 아래에서 만든 목록과 같은 문서를 참조해야 인덱스와 가격이 일치한다.
	auto Catalog = Read_Data("Data/runtime.json");

	m_Rows = Shared::Read_MapRows(Catalog.at("maps"));

	for (const auto& [strId, Monster] : Catalog.at("monsters").items())
	{
		m_Names.emplace(strId, To_Wide(Monster.at("name").get_ref<const string&>()));
	}

	for (const auto& Item : Catalog.at("items"))
	{
		FIELD_ITEM Entry{};
		Entry.id = Item.at("id").get<string>();
		Entry.shop = Item.value("shop", "");
		Entry.kind = Item.value("kind", "accessory");
		Entry.name = To_Wide(Item.at("name").get_ref<const string&>());
		Entry.price = Item.at("price").get<uint64_t>();
		m_Items.push_back(move(Entry));
	}

	m_Catalog = move(Catalog);

	return S_OK;
}

HRESULT CSpriteAsset::Load_Motions()
{
	if (FAILED(Read_Motions(m_Motions)))
	{
		return E_FAIL;
	}

	for (const auto& [strActorID, Motion] : m_Motions)
	{
		if (FAILED(Load_MotionTextures(Motion)))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

HRESULT CSpriteAsset::Load_MotionTextures(const SPRITE_MOTION& Motion)
{
	for (const auto& [strName, Part] : Motion.Parts)
	{
		if (FAILED(Load_Texture(Part.strTexture, To_Wide(Part.strTexture))))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

string CSpriteAsset::Equipped_IdleID(const string& strActorID, string_view strWeapon)
{
	if (strWeapon.empty() && (strActorID == "diver" || strActorID == "keeper"))
	{
		return strActorID + "_unarmed";
	}

	if ((strActorID == "diver" && strWeapon == "blue_beam") ||
		(strActorID == "keeper" && strWeapon == "steel_katana"))
	{
		return strActorID + "_starter";
	}

	if ((strActorID == "diver" && strWeapon == "legend_beam") ||
		(strActorID == "keeper" && strWeapon == "legend_katana"))
	{
		return strActorID + "_legend";
	}

	return strActorID;
}

string CSpriteAsset::Idle_Path(const string& strActorID, int iPose)
{
	const bool_t bKeeper = strActorID == "keeper" || strActorID == "keeper_1" ||
						   strActorID == "keeper_2" || strActorID == "keeper_3";
	const string strName = bKeeper ? "keeper_idle" + strActorID.substr(6) : strActorID;

	return "Actor/" + strName + (iPose ? "_" + to_string(iPose) : "") + ".png";
}

// 플레이어만 장비별 기본 PNG를 사용한다. 몬스터는 대기를 포함해 전부 동작 시트에서 읽는다.
HRESULT CSpriteAsset::Load_PlayerIdleTextures()
{
	if (FAILED(Load_Texture("Effect/focus.png", "Effect/focus.png")))
	{
		return E_FAIL;
	}

	for (const auto& [strPart, Part] : Motion("pilot").Parts)
	{
		const auto strKey = "Appearance/" + strPart + "0.png";

		if (FAILED(Load_Texture(strKey, To_Wide(strKey))))
		{
			return E_FAIL;
		}
	}

	for (const string strId : {"diver", "keeper"})
	{
		// body_starter는 마을에서 diver_starter 또는 keeper_starter를 쓴다.
		for (const auto& [strPart, Part] : Motion(strId).Parts)
		{
			if (strPart != "body" && strPart != "body_starter" && strPart != "body_legend" && strPart != "body_unarmed")
			{
				return E_FAIL;
			}

			const auto strIdleID = strId + strPart.substr(4);

			if (FAILED(Load_Texture("Actor/" + strIdleID + ".png", Idle_Path(strIdleID))))
			{
				return E_FAIL;
			}
		}
	}

	return S_OK;
}

HRESULT CSpriteAsset::Load_WeaponLooks()
{
	const auto Document = Read_Data("Data/weaponLooks.json");
	const auto& Weapons = Document.at("weapons");

	if (Document.at("version") != 1 || !Weapons.is_object())
	{
		return E_FAIL;
	}

	// 직업 번호와 무기 ID는 이미 읽은 게임 표에서 얻는다. 외형 표에는 같은 정보를 다시 적지 않는다.
	map<string, WEAPON_LOOK> Looks;
	const auto& Classes = m_Catalog.at("classes");

	for (const auto& Item : m_Catalog.at("items"))
	{
		if (Item.value("kind", "") != "weapon")
		{
			continue;
		}

		const auto& strID = Item.at("id").get_ref<const string&>();
		const auto& Record = Weapons.at(strID);
		const auto& Aura = Record.at("aura");

		if (!Aura.is_array() || Aura.size() != 4)
		{
			return E_FAIL;
		}

		WEAPON_LOOK Look{};
		Look.strActorID = Classes.at(Item.at("job").get<size_t>()).at("id").get<string>();
		Look.strPart = Record.at("part").get<string>();
		Look.bGlow = Record.value("glow", false);

		const auto Color = Aura.get<array<f32_t, 4>>();

		for (const auto fChannel : Color)
		{
			if (!(0.f <= fChannel && fChannel <= 1.f))
			{
				return E_FAIL;
			}
		}

		Look.vAura = {Color[0], Color[1], Color[2], Color[3]};

		// 귀검사의 시트는 몸과 무기를 합친 한 장이다. 무기 광택을 몸 전체에 적용하지 않는다.
		const auto& Parts = Motion(Look.strActorID).Parts;
		const bool_t bSeparate = Look.strActorID == "pilot";

		if (!Parts.contains(Look.strPart) ||
			(bSeparate && Look.strPart != "anchor" && Look.strPart != "odyssey" && Look.strPart != "winter"))
		{
			return E_FAIL;
		}

		// 장비창과 필드가 서로 다른 등급을 고르지 않도록 전투 부위와 대기 그림 키도 대조한다.
		if (!bSeparate && (Look.bGlow || !Look.strPart.starts_with("body") ||
			Equipped_IdleID(Look.strActorID, strID) != Look.strActorID + Look.strPart.substr(4)))
		{
			return E_FAIL;
		}

		if (!Looks.emplace(strID, move(Look)).second)
		{
			return E_FAIL;
		}
	}

	if (Looks.size() != Weapons.size())
	{
		return E_FAIL;
	}

	m_WeaponLooks.swap(Looks);

	return S_OK;
}

// 한 번 등록하는 원형에는 공용 셰이더와 단위 사각형만 연결한다.
// 레벨마다 달라지는 텍스처 표는 각 게임 객체가 컴포넌트를 복제할 때 넘긴다.
unique_ptr<CSprite> CSpriteAsset::Create_SpritePrototype(
	ComPtr<ID3D11Device> pDevice,
	ComPtr<ID3D11DeviceContext> pContext)
{
	auto& Game = CGameInstance::Get();

	auto pShader = dynamic_pointer_cast<CShader>(
		Game.Clone_Prototype(g_iStaticLevelIndex, L"Prototype_Component_Shader_VtxTex", nullptr));
	auto pRect = dynamic_pointer_cast<CVIBufferRect>(
		Game.Clone_Prototype(g_iStaticLevelIndex, L"Prototype_Component_VIBuffer_Rect", nullptr));

	return CSprite::Create(pDevice, pContext, move(pShader), move(pRect), Game.Get_CanvasSize());
}

size_t PARADOX_LOOK::BossIndex(int iHP, int iMaxHP) const
{
	return BossNames.size() > 1 && iMaxHP > 0 && int64_t(iHP) * 100 <= int64_t(iMaxHP) * iChangePercent ? 1 : 0;
}

int32_t PARADOX_BOARD::Background(uint8_t iPage) const
{
	return iPage == 1 ? iFirstLayout : iRepeatLayout;
}

const PARADOX_PAGE& PARADOX_BOARD::Layout(uint8_t iPage) const
{
	return Pages.at(Background(iPage) - 1);
}

NS_END
