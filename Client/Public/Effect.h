#pragma once

#include "SpriteAsset.h"
#include "EffectStyle.h"
#include "StateMessages.h"

NS_BEGIN(Client)

// 원본 시트에서 한 프레임을 읽는 UV다. 시트 크기와 자르기 영역이 레벨 수명 동안
// 고정되므로, 로드할 때 오른쪽과 왼쪽을 모두 구하고 재생 중에는 방향만 고른다.
struct EFFECT_FRAME final
{
	Engine::float4_t vNormal{};
	Engine::float4_t vMirrored{};
};

// 같은 시각에 보인 원본 그림들을 카탈로그 시트의 첨자로 바꿔 둔다.
// 월드 그림은 첫 출현, 고정 컷인은 시전 시작부터 센다. 다음 표본의 시작은 제외한다.
struct SKILL_FRAME_RUN final
{
	uint32_t iStart{}, iEnd{};
	vector<size_t> Frames;
};

// effectCatalog.json 한 항목이다. 텍스처 키와 패스는 같은 클립을 쓰는 모든 발생이 공유한다.
struct EFFECT_CLIP final
{
	filesystem::path Atlas;
	filesystem::path CompressedAtlas;
	string strTexture;
	// nativeExtent는 원본 스킬의 표시 크기다. PNG의 잘라 읽을 영역과는 독립적이다.
	Engine::float2_t vNativeExtent{};
	f32_t fFramesPerSecond{};
	// 한 바퀴의 길이(초)와 ID별 연출은 모든 발생이 공유한다. 진행 중인 시각은 각 발생에서 따로 구한다.
	f32_t fDuration{};
	DnfTools::EFFECT_STYLE Style{};
	Engine::VTXTEX_PASS ePass = Engine::VTXTEX_PASS::ALPHA_BLEND;
	vector<EFFECT_FRAME> Frames;
	vector<SKILL_FRAME_RUN> SourceRuns;
	bool_t bCustomStyle{};
};

// runtime.json의 extraSkills 순서대로 저장한다. skillEffects에 개별 설정이 없으면
// 원래 크기와 불투명도를 유지한다. 어떤 그림을 쓸지는 서버의 STATE_CAST.effectId가 결정한다.
struct SKILL_EFFECT_STYLE final
{
	f32_t fSize = 1.f;
	f32_t fOpacity = 1.f;
};

// 시퀀서에서 클라이언트가 직접 재생하는 트랙만 변환한다. scene 중 backdrop만 배경에 해당한다.
enum class CUE_KIND
{
	SOUND,
	BACKDROP,
	EFFECT,
	CINEMATIC
};

// 시퀀서의 시작 틱을 포함하고 종료 틱을 제외한다. 소리 재시작을 막는 키에 트랙 id가 들어간다.
struct ACTION_CUE final
{
	string strID;
	CUE_KIND eKind{};
	// SOUND와 BACKDROP은 Resource 기준 경로, EFFECT와 CINEMATIC은 클립 ID를 보관한다.
	string strAsset;
	f32_t fStartTick{};
	f32_t fEndTick{};
	Engine::SPRITE_RECT CanvasRect{};
};

// 한 프레임용 그리기 요청이다. canvas는 고정 컷인, ground는 캐릭터 아래에 깔리는 전조다.
struct FIELD_VISUAL final
{
	string key;
	Engine::SPRITE_RECT rect{};
	Engine::float4_t uv{0, 0, 1, 1}, color{1, 1, 1, 1};
	Engine::VTXTEX_PASS pass{Engine::VTXTEX_PASS::POINT_SPRITE};
	bool_t canvas{}, ground{};
	// 화면 중심 기준이 아니라 이 사각형의 중심 기준으로 시계 방향 회전한다. 단위는 라디안이다.
	f32_t rotation{};
	// ELLIPSE 패스의 외곽선 두께다. 0이면 내부를 채운다.
	f32_t stroke{};
};

// 동일 시전이 다음 표본에 다시 와도 서버 틱과 남은 수명으로 같은 프레임을 고른다.
class CEffect final
{
public:
	// 표본과 틱 사이의 경과량으로 한 프레임에 필요한 그림과 소리를 다시 구한다.
	void Evaluate(const Shared::S2C_STATE& state, f32_t remainder, vector<FIELD_VISUAL>& visuals);
	void Draw_HandlingSwords(vector<FIELD_VISUAL>& Draws, const Shared::S2C_STATE& State,
							 const Shared::STATE_ACTOR& Actor, Engine::float2_t vFeet, f32_t fExtraTicks) const;
	void Stop();
	static bool_t Is_Visible(const Engine::SPRITE_RECT& Rect, const Engine::SPRITE_RECT& Bounds, f32_t rotation = 0.f);
	static bool_t Boss_Time(const Shared::STATE_BOSS_CUE& cue, uint64_t tick, f32_t remainder, f32_t& elapsed);
	// 최종 그림의 클립에서 시전 시 기본 ID를 찾는다. 교체된 스킬은 별도로 대조한다.
	static string Default_CastID(const string& strClip);
	void Clip(vector<FIELD_VISUAL>& draws, const string& id, Engine::SPRITE_RECT rect, f32_t alpha, f32_t ticks,
			  bool_t canvas = false, bool_t ground = false) const;
	size_t Clip_Count() const;

private:
	static bool_t Uses_TargetPosition(uint8_t job, uint8_t slot);
	void Cast(vector<FIELD_VISUAL>& draws, const Shared::S2C_STATE& state, const Shared::STATE_CAST& cast,
			  f32_t remainder);
	void Combat_Clip(vector<FIELD_VISUAL>& draws, const string& id, f32_t x, f32_t y, f32_t size, f32_t opacity,
					 f32_t progress, bool_t mirror) const;
	SKILL_EFFECT_STYLE Select_BreakerEffect(uint8_t iSlot, string& OutEffect) const;
	bool_t Draw_SkillReplay(vector<FIELD_VISUAL>& Draws, const string& strID, const Shared::STATE_CAST& Cast,
						   f32_t fProgress, f32_t fVisibility, bool_t bLocal) const;
	void Update_HandlingSwords(const Shared::S2C_STATE& State);
	void Draw_BreakerNeo(vector<FIELD_VISUAL>& draws, f32_t tick, f32_t opacity);
	void Sounds(const string& sequence, const string& occurrence, f32_t ticks);
	void Update_BossSounds(const Shared::S2C_STATE& State, f32_t fExtraTicks);
	void Play_SkillSounds(const string& strAction, const string& strOccurrence,
						  f32_t fElapsedTicks, f32_t fTotalTicks, uint64_t iWorldTick);
	void Update_SkillSounds(uint64_t iWorldTick);
	void Clear_SkillSounds();

private:
	static constexpr uint8_t BasicSlot = 0;
	static constexpr uint8_t CtrlSlot = 2;
	static constexpr uint8_t FirstExtraSlot = 3;
	static constexpr uint8_t ESlot = 4;
	static constexpr uint8_t RSlot = 5;
	static constexpr uint8_t GSlot = 10;
	static constexpr uint8_t AltSlot = 11;
	static constexpr uint8_t TSlot = 12;
	static constexpr uint8_t YSlot = 13;

private:
	// 클립과 트랙은 이름으로 찾고 추가 기술의 크기와 불투명도는 슬롯 순서로 읽는다.
	map<string, EFFECT_CLIP> m_Clips;
	// 시전자에게만 보이는 귀검사 컷인은 월드의 편집 대상과 분리한다. 키는 원래 시전 ID다.
	map<string, EFFECT_CLIP> m_SwordCutins;
	// 녹화의 순서를 유지한 시작 위치와 PCM 실제 길이를 구분한다. 결투도 파형은 원속도로 재생한다.
	struct SKILL_SOUND
	{
		wstring strPath;
		f32_t fStartRatio{};
		f32_t fDurationMs{};
	};
	map<string, vector<SKILL_SOUND>> m_SkillSounds;
	// 같은 시전의 반복 표본에서 재시작하지 않고 시전이 끝난 다음에도 음원 뒷부분을 유지한다.
	map<wstring, uint64_t> m_SkillEnds;
	map<string, vector<ACTION_CUE>> m_Actions;
	map<string, f32_t> m_PatternStart;
	vector<SKILL_EFFECT_STYLE> m_SkillStyle;
	// W의 낙하 위치를 시전자별로 유지한다. E가 소비한 통은 해당 E 시전 동안만 파편의 원점으로 쓴다.
	struct BARREL
	{
		Engine::float2_t position{};
		uint64_t start{};
		optional<uint64_t> burst;
	};
	map<string, BARREL> m_Barrels;
	// 이기어검술은 시전이 끝나도 남는다. 서버의 시전자 ID별로 마지막 발동 틱을 기억한다.
	struct SWORD_VOLLEY
	{
		uint64_t iStart{};
		Engine::float2_t vOrigin{}, vTarget{};
		int32_t iFacing{};
	};
	struct HANDLING_SWORDS
	{
		uint64_t iStart{};
		vector<SWORD_VOLLEY> Volleys;
	};
	bool_t m_bHandlingAtlas{};
	map<string, HANDLING_SWORDS> m_HandlingStarts;
	// 두 목록은 연속된 표본을 비교한다. Evaluate 끝에서 버퍼를 맞바꿔 다음 프레임에도 용량을 재사용한다.
	vector<wstring> m_Playing, m_Active;
	// 바니타스의 마지막 착탄음은 12틱짜리 그림이 사라진 뒤에도 원본 길이만큼 이어진다.
	optional<Shared::STATE_BOSS_CUE> m_VanitasSound;
	// 전조와 적중은 서로 다른 시작 틱을 가진다. 그림보다 긴 소리와 발생 당시 외형을 보관한다.
	struct BOSS_SOUND
	{
		string strAction, strOccurrence, strRole;
		uint64_t iStart{};
		f32_t fSampleTick{};
	};
	struct BOSS_POSITION
	{
		string strID;
		int32_t x{}, y{};
		uint8_t iGate{};
		bool_t bStriking{};
	};
	vector<BOSS_SOUND> m_BossSounds;
	optional<BOSS_POSITION> m_LastBoss;
	// 표본은 원본 명령 순서를 보관한다. 재생 위치는 각 시전의 경과 시간으로 독립적으로 구한다.
	struct REPLAY_SAMPLE
	{
		uint32_t iTimeMs{};
		bool_t bAtTarget{};
		vector<FIELD_VISUAL> Draws;
		// 해신낙연 초상은 같은 시연의 배경과 다른 시계로 찾는다. 사라진 표본은 빈 채로 둔다.
		vector<FIELD_VISUAL> Portrait;
		// 원귀가 지나간 자리에 남은 검흔과 이동 중인 원귀는 같은 시각에도 위치가 다르다.
		// 일섬·신풍에서만 각 그림의 발동점(0)부터 도착점(1)까지의 비율을 저장한다.
		vector<f32_t> Travel;
	};
	struct REPLAY
	{
		const REPLAY_SAMPLE& Sample_Progress(f32_t fProgress) const;
		const REPLAY_SAMPLE& Sample_ElapsedMs(f32_t fElapsedMs) const;
		vector<REPLAY_SAMPLE> Samples;
		uint32_t iEndMs{};
		size_t iPages{};
		string strTexture, strPath;
	};
	map<string, REPLAY> m_Replays;
	filesystem::path m_Root;
	bool_t m_bSound = true;

	// 클립과 시퀀서를 읽고 현재 레벨이 쓸 텍스처를 준비한다.
public:
	HRESULT Load(const filesystem::path& root, bool_t bSound = true);
	// 전달한 두 문서는 로드하는 동안만 빌린다. 하나라도 유효하지 않으면 기존 재생 상태를 유지한다.
	HRESULT Load(const filesystem::path& root, bool_t bSound, const json& Runtime, const json& Actions);
	HRESULT Load_VanitasSounds();
	HRESULT Prepare(CSpriteAsset& assets, bool_t bUseCompressed, const Shared::S2C_STATE& State) const;

private:
	// Load의 임시 객체에만 채운다. JSON 참조는 각 함수가 끝날 때 사라진다.
	void Read_Clips();
	void Read_CombatSettings(const json& Runtime);
	void Read_SkillSounds(const string& strFile, const std::set<string>& PracticeIDs = {});
	void Read_Actions(const json& Sequences);
	void Read_Replays();
	void Read_Replay(const string& strID, const string& strPath, const string& strTexture, bool_t bCanvas);
	void Read_BossSounds();
};

NS_END
