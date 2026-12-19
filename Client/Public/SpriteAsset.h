#pragma once

#include "Client_Defines.h"
#include "Sprite.h"
#include "RoomMessages.h"

NS_BEGIN(Client)

// 한 부위의 모든 자세가 텍스처 한 장을 공유한다. vSheetSize는 픽셀 영역을 UV로 바꿀 때 쓴다.
struct MOTION_PART
{
	float2_t vSheetSize{};
	string strTexture{};
	vector<SPRITE_FRAME> Frames{};
};

// 표시 이름과 배경·아이콘만 리소스 표에서 빌린다. 입장과 완료는 서버가 보낸 관문 번호를 쓴다.
struct PARADOX_LOOK
{
	wstring strTitle, strCategory;
	string strEnvironment;
	vector<wstring> BossNames;
	vector<string> Actors;
	int iChangePercent{};

	size_t BossIndex(int iHP, int iMaxHP) const;
	int32_t iIcon{};
	int32_t iRecommendedFame{};
	// 녹화의 초상과 기대 보상은 표시 전용이다. 방에 생성할 몬스터와 지급 아이템은 서버가 결정한다.
	string strRewardIcon, strStatusIcon;
	wstring strRecordedNames;
	vector<string> RecordedPortraits;
};

// 좌표는 원본 1070×600 기준이다. main은 해당 행의 중앙 관문 첨자다.
struct PARADOX_ROW
{
	f32_t y{};
	vector<f32_t> X;
	size_t iMain{};
	vector<size_t> Gold;
};

struct PARADOX_PAGE
{
	array<PARADOX_ROW, Shared::PARADOX_FLOOR_COUNT> Rows{};
	vector<array<size_t, 4>> Links;
};

struct PARADOX_BOARD
{
	array<PARADOX_PAGE, 2> Pages{};
	int32_t iFirstLayout{}, iRepeatLayout{};

	int32_t Background(uint8_t iPage) const;

	const PARADOX_PAGE& Layout(uint8_t iPage) const;

	vector<int32_t> Frames;
	vector<uint32_t> EndMs;
	size_t iSwitch{};
};

// 레이드와 미궁은 같은 동작 시트를 쓴다. 동작마다 프레임 수와 재생률은 다르다.
struct BOSS_CLIP
{
	// 적중 이전에는 음수 초를 넘긴다. 단발 클립의 양 끝을 벗어나면 대기 자세를 선택할 수 있게 비운다.
	const SPRITE_FRAME* Sample_Once(f64_t fSeconds, size_t iContactFrame = 0) const;

	MOTION_PART sheet;
	f32_t fps{};
};

struct BOSS_LOOK
{
	wstring title;
	string portrait;
	f32_t scale{};
	int phase{};
	// 같은 관문 안에서는 외형을 바꿔도 최대 체력 줄 수가 바뀌지 않는다.
	int iLevel{};
	int iMaxLines{};
	BOSS_CLIP idle, attack, effect, walk;
	size_t iAttackContactFrame{};
};

using VENUS_CLIP = BOSS_CLIP;
using VENUS_LOOK = BOSS_LOOK;

// 별자리의 어두운 본체와 빛은 개별 IMG의 프레임 수, 발밑 위치와 합성 방식을 유지한다.
struct VENUS_STAR_LAYER
{
	BOSS_CLIP Clip;
	bool_t bLight{};
	f32_t fGain{1.f};
};

struct VENUS_STARS
{
	vector<VENUS_STAR_LAYER> Burst;
	BOSS_CLIP Ray;
};

// 같은 그림도 시연 시각에 따라 발 위치와 방향이 다르다. 이동은 원본 픽셀, 회전은 화면 시계 방향 라디안이다.
struct MOTION_TRANSFORM
{
	float2_t vOffset{};
	f32_t fRotation{};
	bool_t bFlip{};
	f32_t fTravel{}; // 시전자에서 표적까지 이동한 비율
};

// 캐릭터와 편집기 미리보기가 같은 동작 표를 읽는다. SourceFrames는 원본 번호, Clips는 시트 내부 번호다.
// 기술 번호 → SkillClips의 동작 이름 → Clips의 재생 순서 → 각 부위의 Frames 첨자로 이어진다.
struct SPRITE_MOTION
{
	string strActorID{};
	array<int32_t, 4> Bounds{};
	vector<uint32_t> SourceFrames{};
	vector<string> SkillClips{};
	map<string, vector<uint32_t>> Clips{};
	map<string, vector<MOTION_TRANSFORM>> Transforms{};
	map<string, MOTION_PART> Parts{};

	// 실제 동작과 편집기 미리보기가 같은 속도로 반복한다. 스킬 시전 길이는 서버 틱을 따른다.
	static f64_t Get_FrameRate(string_view strClip);
	uint32_t Sample_Loop(const string& strClip, f64_t fSeconds) const;
};

// 같은 아이템 ID의 게임 수치와 소유자는 서버가 정한다. 여기는 그릴 부위와 효과만 보관한다.
struct WEAPON_LOOK
{
	string strActorID;
	string strPart;
	float4_t vAura{};
	bool_t bGlow{};
};

struct FIELD_ITEM
{
	string id, shop, kind;
	wstring name;
	uint64_t price{};
};

struct TOWN_PLACEMENT
{
	string texture, action;
	wstring name;
	SPRITE_RECT rect;
	int row{};
};

// 한 레벨이 쓰는 스프라이트와 프레임 좌표를 준비해 모든 캐릭터가 같은 텍스처를 공유한다.
class CSpriteAsset final
{
	NO_COPY(CSpriteAsset)

public:
	CSpriteAsset(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context);
	~CSpriteAsset();

	// 레벨은 텍스처를 추가하고 각 사본은 같은 표에서 부위의 키를 조회한다.
public:
	shared_ptr<const SPRITE_TEXTURES> Get_Textures() const;

	// 한 자세를 만드는 동안만 빌린다. 미장착이거나 다른 직업의 키이면 기본 외형을 사용한다.
	const WEAPON_LOOK* Find_WeaponLook(const string& strActorID, const string& strItemID) const;
	// 직업 선택창은 아직 필드의 외형 표가 없다. 장비 ID를 같은 대기 그림 키로 변환한다.
	static string Equipped_IdleID(const string& strActorID, string_view strWeapon);
	// 필드와 장비창이 같은 대기 원본을 쓴다. 첫 자세만 번호 접미사를 생략한다.
	static string Idle_Path(const string& strActorID, int iPose = 0);

	wstring Font(int size, bool_t zoom);
	// 대기 마을은 0이다. 같은 관문에서도 감금 중이거나 베누스 3형태에 진입하면 배경이 바뀐다.
	const string& Venus_Background(uint8_t gate, uint8_t iPhase = 1, bool_t bPrison = false) const;
	const PARADOX_LOOK& Paradox_Look(uint8_t iGate) const;
	HRESULT Load_ParadoxActors(uint8_t iGate);
	HRESULT Load_PatternSheets(bool_t bHarbor, uint8_t iGate = 0);
	const SPRITE_FRAME* Pattern_Pose(const string& strPath) const;
	const BOSS_LOOK* Paradox_Actor(uint8_t iGate, int iHP, int iMaxHP) const;
	const PARADOX_BOARD& Paradox_Board() const;
	const VENUS_STARS& Get_VenusStars() const;
	const VENUS_LOOK* Venus_Look(uint8_t gate, int hp, int maxHp) const;
	static size_t Venus_PhaseIndex(int hp, int maxHp, size_t iCount);
	const SPRITE_MOTION& Motion(const string& strActorID) const;
	// 필드가 살아 있는 동안 UI가 읽는 저작 데이터다. 다음 레벨은 새 Cook 결과를 읽는다.
	const json& Catalog() const;
	// 이 레벨이 사용할 관문 표다. 호출자는 서버 카탈로그 검사를 마친 행 전체를 넘긴다.
	void Set_VenusPatterns(const json& Rows);
	const vector<FIELD_ITEM>& Items() const;
	const vector<TOWN_PLACEMENT>& Town() const;
	const vector<string>& Rows(const string& map) const;
	const wstring& Name(const string& kind) const;
	static wstring To_Wide(string_view text);

	// 레벨이 소유하는 텍스처와 동작 표
private:
	ComPtr<ID3D11Device> m_Device;
	ComPtr<ID3D11DeviceContext> m_Context;
	// 레벨이 준비한 표는 마지막 사본이 프레임을 제출할 때까지 유지한다.
	shared_ptr<SPRITE_TEXTURES> m_pTextures{ make_shared<SPRITE_TEXTURES>() };
	map<string, SPRITE_MOTION> m_Motions;
	map<string, WEAPON_LOOK> m_WeaponLooks;
	// 대기 마을과 미리보기에도 배경 키가 필요하다. 실제 시트는 레이드와 보스 미리보기에서만 읽는다.
	struct VENUS_GATE
	{
		string background;
		string prison, plaza;
		wstring title;
		string portrait;
		f32_t scale{};
		int iLevel{};
		int iMaxLines{};
		map<string, wstring> FaceTitles;
		vector<string> phaseFolders;
		vector<VENUS_LOOK> looks;
	};
	string m_strVenusLobby;
	array<VENUS_GATE, 3> m_VenusGates{};
	VENUS_STARS m_VenusStars;
	array<PARADOX_LOOK, Shared::PARADOX_FLOOR_COUNT> m_Paradox{};
	vector<BOSS_LOOK> m_ParadoxActors;
	map<string, SPRITE_FRAME> m_PatternPoses;
	uint8_t m_iActorFloor{};
	PARADOX_BOARD m_ParadoxBoard{};
	map<string, vector<string>> m_Rows;
	map<string, wstring> m_Names;
	vector<TOWN_PLACEMENT> m_Town;
	json m_Catalog;
	vector<FIELD_ITEM> m_Items;
	map<pair<int, bool_t>, wstring> m_Fonts;

	// 객체의 초기화 및 생성
public:
	HRESULT Initialize();
	HRESULT Load_Texture(const string& key, const filesystem::path& relative);
	HRESULT Load_Town();
	HRESULT Load_Paradox();
	HRESULT Load_VenusStages();
	HRESULT Load_Venus();
	static HRESULT Read_Motions(map<string, SPRITE_MOTION>& OutMotions);

private:
	HRESULT Load_Catalog();
	HRESULT Load_Motions();
	HRESULT Load_MotionTextures(const SPRITE_MOTION& Motion);
	HRESULT Load_PlayerIdleTextures();
	HRESULT Load_WeaponLooks();
	HRESULT Load_BossClip(const json& Data, const string& strPath, BOSS_CLIP& Clip);
	HRESULT Load_VenusLook(const string& folder, VENUS_LOOK& look);

public:
	static unique_ptr<CSprite> Create_SpritePrototype(
		ComPtr<ID3D11Device> pDevice,
		ComPtr<ID3D11DeviceContext> pContext);
};

NS_END
