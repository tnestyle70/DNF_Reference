#pragma once

#include "Studio.h"
#include "EditorCommands.h"
#include "Composition.h"

NS_BEGIN(DnfStudio)

// Boss Tool의 Apply 한 번 동안만 보유한다. 편집기는 박스의 절대 시작·끝 틱을 다루므로
// 판정 틱을 그대로 저장하고 game.patterns에 쓸 때 전조 길이(windup)로 바꾼다.
struct BOSS_PATTERN_EDIT
{
	string strName;
	int iWarningTick{};
	int iHitTick{};
	int iLogicDurationTicks{1};
	double dRadius{};
	int iDamage{};
	string strTarget;
	string strWarningAsset;
	string strImpactAsset;
};

// 창이 소유하는 재생 위치, 드래그 시작값, 재생 시간이다. Save와 Cook은 이 상태를 제외한다.
struct SequenceCursor
{
	string action, cue;
	// 선택과 그룹 이동은 배치 ID로 찾는다. tracks의 배열은 추가·복제하면 재할당된다.
	set<string> selection;
	int oldTick = 0;
	// 창의 보기 배율과 필터는 문서의 틱·원본 ID에 영향을 주지 않는다.
	string group = "Character";
	string region;
	int floor{};
	CompositionTimeline::TIME_SCALE scale;
	string lifetimeAction;
	int lifetimeMs{}, lastDuration{};
	int requestedTab = -1;
	char search[128]{};
	char assetSearch[128]{};
	char patternName[96]{};
	// 저장과 판정은 20Hz 정수 틱, 재생 도중의 그림만 틱당 3장을 읽는다.
	int subframe = 0;
	int tick = 0, kind = 0, drag = 0, grabTick = 0, oldStart = 0, oldEnd = 0;
	bool playing = false, repeat = false;
	bool previewWaiting = false;
	bool highlightCollider = true;
	// 표시 행은 다섯 개다. 배경과 컷인은 삽입할 때만 별도 kind로 구별한다.
	bool backdrop = false, cutin = false;
	double elapsed{};
	bool finished{};
};

// 현재 커서에서 읽은 몸 동작과 그 박스가 시작된 뒤의 시간이다. 저장 문서나 서버로 전달하지 않는다.
struct RAID_PREVIEW_POSE
{
	string strClip = "idle";
	float fSeconds{};
	int iPhase = 1;
};

void DrawSequence(Studio& studio);
void Draw_EffectDocuments(Studio& studio);
void Draw_CatalogCommands(Studio& s, const Asset& asset);
// Profiler는 현재 커서에서 열린 박스의 수와 그중 한 그림의 경로를 읽는다.
bool Describe_Sequence(const Studio& studio, string& action, int& tick, int& layers, string& texture);
// F1과 시퀀서가 공통으로 요청한다. 특정 패턴은 배열 순서가 바뀌어도 유지되는 patternId로 지정한다.
bool RequestRaidPlayback(Studio& studio, RAID_PLAY mode, const string& patternId = {});
RAID_PREVIEW_POSE SampleRaidPreview(Studio& studio);
void LoadRaidActions(Studio& studio);
void Validate_RaidDocument(const Studio& s, const Json& document);
Json Edited_VenusActions(const Studio& s);
void DrawClientSequence(Studio& studio, ImDrawList& draw);
void Seek_SequenceSample(int tick);
void OpenSequenceCue(Studio& studio, const Json& action, const Json& cue);
void StopSequence();
bool CheckSequence(Studio& studio, string& reason);
bool CheckSequenceEditing(Studio& studio, string& reason);
bool Open_LogicExample(Studio& s, string& reason);
NS_END
