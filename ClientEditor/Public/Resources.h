#pragma once

#include "Studio.h"
#include "EffectStyle.h"
#include "SequenceAudio.h"

struct ImVec2;

NS_BEGIN(Client)
class CSpriteAsset;
struct SPRITE_MOTION;
NS_END

NS_BEGIN(DnfStudio)

// PNG의 도트 좌표 또는 한 자세에 합성되는 외형 경로다. 모델 포인터나 GPU 객체는 저작 데이터에 저장하지 않는다.
struct SpriteFrame
{
	array<int, 4> rect{};
	int source = -1;
	vector<string> images;
	vector<array<int, 6>> regions;
};

struct SpriteClip
{
	vector<SpriteFrame> frames;
	vector<string> parts;
	string blend = "alpha";
	string parent;
	string original;
	string checksum;
	string bc7;
	string domain;
	string owner;
	string selection;
	array<int, 4> bounds{};
	int originalCount = 0;
	// 등록할 때 속도를 지정하지 않은 클립은 CheckResources에서 걸러낸다.
	double fps{};
	// effectCatalog.json에 등재된 완성본만 게임과 같은 스타일을 읽는다.
	bool bCatalogEffect = false;
	bool bReplayPage = false;
	array<int, 2> vPageSize{};
	// 저작본 로드와 상세 편집 시에만 갱신한다. 재생 창에서는 같은 프레임에 여러 번 JSON을 해석할 필요가 없다.
	DnfTools::EFFECT_STYLE Style;
};

struct ResourceFolder
{
	map<string, ResourceFolder> folders;
	vector<size_t> entries;
	size_t asset = SIZE_MAX;
};

// Data Files, All Effects와 통합 리소스의 검색어·펼침 위치는 서로 독립적이다.
struct RESOURCE_LIST
{
	RESOURCE_GROUP eCategory = RESOURCE_GROUP::ALL;
	array<char, 180> Search{};
	string strOwner;
	string strRevealed;
};

// 실전 합성 표본과 시간표가 없는 시연 원본 셀을 넘기는 기준이다.
inline constexpr int EFFECT_PREVIEW_FPS = 60;
float Preview_Delta(int& iLastFrame);

// 선택한 자산과 시각을 여러 창에서 공유한다. 인덱스를 다시 읽으면 커서와 단독 재생도 초기화한다.
// 저작 문서에는 에셋 ID와 바인딩을 저장한다. 재생 중인 시각은 편집기의 임시 상태다.
struct RESOURCE_PREVIEW
{
	string strAsset;
	string strSolo;
	int iFrame = 0;
	bool bPlaying = false;
	int iLastFrame = -1;
	float fSpeed = 1.f;
	double dSeconds = 0;

	// 액션 시간표에서는 전조가 시작되기 전도 가리킬 수 있다. 이때 클립 경과 시간은 음수다.
	// 원본 스트립을 누르면 다시 클립의 fps를 기준으로 재생한다.
	bool bActionTime = false;
	string strAction;
	string strCue;
	int iStartTick = 0;
	int iEndTick = 0;
	int iDuration = 0;
};

// 그리는 동안에만 현재 문서의 액션과 트랙을 빌린다. 다음 프레임에는 ID로 다시 찾는다.
struct EFFECT_USE
{
	const Json* pAction{};
	const Json* pCue{};
};

struct ResourceIndex
{
	// 시연의 실제 시트는 여러 원본 IMG를 섞어 보관한다. 페이지별 셀 원점으로 출처를 되찾는다.
	struct REPLAY_CELL
	{
		string strImage;
		int iFrame{};
	};
	map<string, map<pair<int, int>, REPLAY_CELL>> ReplayCells;
	// 플레이어는 동작 순번별 이동·회전도 필요하다. 필드가 없는 작업실에서도 같은 원본 표를 읽는다.
	map<string, shared_ptr<const Client::SPRITE_MOTION>> skillMotions;
	ComPtr<ID3D11BlendState> pReplayAlpha, pReplayLight;
	shared_ptr<struct EffectShowcase> showcase;
	shared_ptr<struct SKILL_FRAME_CACHE> skillFrames;
	shared_ptr<struct SKILL_PAGE_LOAD> skillPages;
	// 전체 도구 탭을 오가는 동안 항구 시퀀서가 사용하는 별도 표본과 섞이지 않게 보관한다.
	shared_ptr<EffectShowcase> inactiveEffects;
	string inactiveEffectOwner, inactiveEffectAsset;
	shared_ptr<Client::CSpriteAsset> venusAssets;
	// 원본 시트로 이동한 뒤 변경된 사본으로 같은 전투 시점을 다시 평가한다.
	int iReturnGroup{}, iReturnEntry{}, iReturnFrame{};
	string strReturnName;
	// 초안 모드에서만 유지한다. 클립의 Style에는 미리 볼 값, game에는 마지막 Apply만 남는다.
	bool bDraftMode{};
	map<string, Json> StyleDrafts;
	// 원본 시트의 각 요소는 편집 세션 안에서만 조절한다. 저작 문서와 게시본에는 기록하지 않는다.
	map<string, DnfTools::EFFECT_STYLE> ElementPreviews;
	RESOURCE_LIST DataFiles{RESOURCE_GROUP::EFFECT};
	RESOURCE_LIST AllEffects{RESOURCE_GROUP::EFFECT};
	RESOURCE_LIST Composition;
	RESOURCE_PREVIEW EffectPreview;
	RESOURCE_PREVIEW ResourcePreview;
	string strResourceSelection;
	unordered_map<string, SpriteClip> clips;
	unordered_map<string, SOUND_TRACK> soundTracks;
	unordered_map<string, size_t> positions;
	ResourceFolder tree;
};

void BuildAssets(Studio& studio);
void Prime_OpeningTextures(Studio& studio, ID3D11Device* device);
bool Ready_SkillPages(Studio& studio, const string& action);
bool Draw_ElementPreview(DnfTools::EFFECT_STYLE& Style);
bool Open_EffectSource(Studio& s, const string& id);
vector<EFFECT_USE> Find_ActionUses(const Studio& s, const string& strID);
void Draw_ActionUses(Studio& s, const vector<EFFECT_USE>& Uses);
Json Preview_Game(const Studio& s);
// 같은 ID면 변경하지 않는다. 패턴과 트랙 편집이 충돌해도 원래 문서 두 개를 보존한다.
bool Apply_EffectBinding(Studio& s, const string& strID, Json& Row, const string& strField,
						 const string& strCandidate);
// 카탈로그는 원본만 찾는다. 배치를 허용하는 작업실이 선택된 원본에 대한 명령을 제공한다.
using RESOURCE_COMMANDS = void (*)(Studio&, const Asset&);
void Draw_ResourceCatalog(Studio& s, bool separateSelection, RESOURCE_COMMANDS commands = nullptr);
void DrawResources(Studio& studio);
bool CheckResources(Studio& studio, string& reason);
string AssetOwner(const Studio& studio, const string& id);
// 시퀀서는 1280×720 화면의 축소 배율을 전달한다. 개별 미리보기는 그 영역의 배율로 환산한다.
void DrawAssetAt(Studio& studio, const string& id, double seconds, ImVec2 topLeft, ImVec2 size,
				 float fCanvasScale = 0.f, ImDrawList* target = nullptr);
bool Draw_SkillMotion(Studio& s, ImDrawList& draw, const string& actionId, const string& asset,
					  float elapsedTicks, int ticks, ImVec2 feet, float scale);
void DrawClientEffect(Studio& studio, ImDrawList& draw);
int AssetFrames(const Studio&, const string& id);
double AssetFps(const Studio&, const string& id);
NS_END
