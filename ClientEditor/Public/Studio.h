#pragma once

#include "Studio_Defines.h"
#include "ToolWindows.h"
#include "EditorCommands.h"

NS_BEGIN(DnfStudio)

// 복구는 문서를 열기 직전에 호출한다. Save는 저작본만, Cook은 검증을 마친 제품 사본까지 교체한다.
enum class STORE_COMMAND
{
	RECOVER,
	SAVE,
	COOK
};

// 애니메이션부터 로직까지는 Composition.h의 행 순서다. 전체와 맵은 통합 리소스에서만 선택한다.
enum class RESOURCE_GROUP : int
{
	ALL = -1,
	ANIMATION,
	EFFECT,
	COLLIDER,
	SOUND,
	LOGIC,
	MAP
};

// 자산 인덱스에 등록한 원본 한 개다. 여러 액션에서 같은 id를 참조해도 파일 경로는 한 번만 관리한다.
struct Asset
{
	string id, path, name, group, source;
};

struct ResourceIndex;
struct RAID_LIBRARY;
struct ITEM_WORKBENCH;

// 편집기가 가진 문서 사본과 현재 선택이다. 파일에는 안정적인 ID만 저장하고 GPU 포인터·커서는 저장하지 않는다.
struct Studio
{
	void SelectAsset(const string& id);

	ID3D11ShaderResourceView* Texture(const string& path);
	bool Save();
	bool Cook();

	// ID로 찾는 원본 표와 보스 표는 도구가 공유한다. 선택을 바꿔도 문서의 수정 여부는 남는다.
	shared_ptr<ResourceIndex> resourceIndex;
	shared_ptr<RAID_LIBRARY> raids;
	shared_ptr<ITEM_WORKBENCH> itemWorkbench;
	Json game, actions, effects;
	EDITOR_COMMANDS commands;
	Json raidActions;
	// 게임 문서의 관문별 행에서 만든 편집용 박스다. 독립된 문서로 저장하지 않는다.
	Json venusActions = Json::object();
	string raidRevision;
	bool dirtyRaids = false;
	vector<Asset> assets;
	string selectedAsset, selectedAction, ownerFilter, status;
	bool dirtyActions = false, dirtyGame = false, effectsOnly = false;

	// 창을 오가도 같은 저작 사본과 선택 ID를 사용한다. 탭, 브러시, 시퀀서 커서는 저장하지 않는다.
	TOOL_PAGE page = TOOL_PAGE::HUB;
	TOOL_WINDOWS windows;
	string selectedMap = "dock";
	bool focusMapResource = false;
	RESOURCE_GROUP resourceCategory = RESOURCE_GROUP::ALL;
	bool showBox = false;

	// 화면 효과는 미리보기 사각형에만 적용한다. 메뉴와 시퀀서에는 후처리를 하지 않는다.
	D3D11_VIEWPORT preview{};
	int screenMode = 0;

	// View가 보유한 장치를 빌린다. textures의 SRV는 자체 참조를 가지며 문서를 다시 열면 비운다.
	ID3D11Device* device = nullptr;
	string gameHash, actionsHash, runtimeGameHash, runtimeActionsHash;
	unordered_map<string, ComPtr<ID3D11ShaderResourceView>> textures;

	// 문서 준비는 새 사본에서 끝낸다. 창, 장치와 입력 상태는 교체하지 않는다.
	static unique_ptr<Studio> Prepare_Documents();
	void Adopt_Documents(Studio& staged);
	void Load();
};

void DrawContent(Studio&);
void DrawRaidResources(Studio& s);
// 시퀀서의 owner ID를 사용해 Effect Detail과 같은 편집 대상을 가리킨다. 빈 값은 전체다.
const char* OwnerName(const string& owner);
NS_END
