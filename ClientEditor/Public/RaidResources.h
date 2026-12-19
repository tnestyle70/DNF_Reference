#pragma once

#include "Studio_Defines.h"
#include "SpriteAsset.h"
#include "StateMessages.h"

NS_BEGIN(DnfStudio)

struct Studio;

// 에디터가 저작 문서를 열 때 한 번 검증한다. 픽셀 위치와 기준점은 필드 캐릭터와 같은 형식으로 보존한다.
// 시간은 초, fps는 초당 표본 수다. 클립의 표시 속도는 서버 판정 틱에 영향을 주지 않는다.
struct RAID_CLIP : Client::BOSS_CLIP
{
	const Engine::SPRITE_FRAME& Sample(double seconds) const;
};

struct RAID_LOOK
{
	string folder;
	wstring title;
	float scale{};
	// 미카엘라는 제품 캐릭터와 같은 시트를 쓴다. 베누스 관문만 별도 외형을 적용한다.
	bool bFieldActor{};
	RAID_CLIP idle, walk, attack, effect;
	size_t iAttackContactFrame{};
};

// 한 문서에서 선택할 수 있는 보스별 클립이다. 베누스의 추가 외형은 전투 대상을 늘리지 않는다.
struct RAID_LIBRARY
{
	array<RAID_LOOK, 4> bosses;
	vector<RAID_LOOK> phases;
	int phase = 0;
};

RAID_CLIP ReadClip(const Json& source, const string& expected);
shared_ptr<RAID_LIBRARY> LoadRaidResources();
void CheckRaidResources(Studio& s);
void DrawRaidResources(Studio& s);

// 판정에 관여하지 않는 클라이언트 측 표시 경계다. 실제 레벨이 초기화할 때 선택한 시트만 GPU에 올린다.
const RAID_LOOK* CurrentRaidLook();
HRESULT PrepareRaidTextures(Client::CSpriteAsset& assets, const RAID_LOOK& look);
void SetBossCanvasPosition(Engine::float2_t canvas);

NS_END
