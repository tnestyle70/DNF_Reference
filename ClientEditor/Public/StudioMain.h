#pragma once

#include "Studio.h"
#include "EditorLevels.h"
#include "ClientPreview.h"
#include "ScreenEffect.h"

NS_BEGIN(DnfStudio)

// 도구 창과 DX11 장치의 수명은 WinMain의 실행 구간과 같다. 저장값은 doc 안의 저작 문서로 한정한다.
struct View
{
	~View();

	// 입력을 반영하고 게임 화면 위에 그릴 패널과 별도 창을 차례로 제출한다.
	void Draw(bool offline);
	void Start_Documents();
	void Wait_OfflineDocuments();
	bool Ready_Documents();
	void UpdateToolWorkArea();
	void DrawPanels();
	void DrawConfirmation();
	void RenderPanels(bool offline);
	HRESULT Present_Windows();
	void CheckViews(const fs::path& exe);
	void ProfileEffects();

	// 문서가 미리보기와 레벨 전환보다 오래 살아야 두 작업이 같은 선택과 저작본을 읽을 수 있다.
	Studio doc;
	CClientPreview preview;
	CEditorLevels levels;
	HWND window = nullptr;
	bool visible = false;
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;

	// DXGI의 표시 대기 한도는 같은 장치가 소유한 창 전체에 적용된다.
	ComPtr<IDXGIDevice1> pDisplayDevice;
	UINT iGameLatency = 0;
	UINT iCurrentLatency = 0;

	ComPtr<ID3D11Texture2D> target;
	ComPtr<ID3D11RenderTargetView> rtv;
	Engine::CScreenEffect screenEffect;
	bool quit = false, askExit = false, askReload = false;
	// 작업은 View를 참조하지 않는다. 종료 시 남은 작업은 future가 회수한다.
	struct DOCUMENT_BATCH
	{
		unique_ptr<Studio> documents;
		array<fs::file_time_type, 6> stamps;
	};
	future<DOCUMENT_BATCH> loading;
	bool loadFailed = false;

	void InitializeImGui();
	void Target(UINT w, UINT h);
};

struct EditorOwner
{
	const char* id;
	const char* name;
	const wchar_t* job;
};

struct WorkbenchRoute
{
	TOOL_PAGE page = TOOL_PAGE::HUB;
	int owner = 0;
};

inline constexpr array<EditorOwner, 14> owners{{
	{"", "전체", L""},
	{"character/breaker", "브레이커", L"pilot"},
	{"character/diver", "웨펀마스터", L"diver"},
	{"character/keeper", "검귀", L"keeper"},
	{"boss/warden", "미카엘라", L""},
	{"boss/sereina", "세레이나", L""},
	{"boss/ludis", "루디스", L""},
	{"boss/venus", "베누스", L""},
	{"boss/vanitas", "정예 바니타스 대원", L""},
	{"boss/florian", "스러지는 플로리안", L""},
	{"boss/disso_nantia", "디소 & 난티아", L""},
	{"boss/nantia", "난티아", L""},
	{"boss/pius", "저주받은 피우", L""},
	{"boss/vagus", "확신의 바구스", L""}
}};

void SetPage(Studio& doc, TOOL_PAGE page);
WorkbenchRoute ParseRoute(const wstring& page, const wstring& job);
void SelectContext(Studio& doc, WorkbenchRoute route);

NS_END
