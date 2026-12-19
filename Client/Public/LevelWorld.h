#pragma once

#include "ClientSettings.h"

#include "Camera.h"
#include "Character.h"
#include "FieldOverlay.h"
#include "Level.h"
#include "GameSession.h"
#include "Purchase.h"

NS_BEGIN(Client)

LEVEL Get_WorldLevel(const Shared::S2C_STATE& State);

enum class COMBAT_ACTION
{
	SURFACE,
	ATTACK,
	PICKUP,
	NEXT,
	TOWN,
	POTION,
	TARGETS,
	CLEAR,
	GUIDE,
	NAME,
	CONFIRM,
	CANCEL_NAME,
	BACK_TO_SELECT,
	WINDOW,
	RESULT_CARD,
	RESULT_CONTINUE,
	PARADOX_RETRY,
	VENUS_REWARDS,
	RESET_ENTRY,
	RESELECT_JOB,
	REVIVE
};
struct COMBAT_CLICK final
{
	COMBAT_ACTION action{};
	int index{};
	string id;
	bool_t operator==(const COMBAT_CLICK&) const = default;
};
class CUIWindow;
class CMonster;

// 마을과 전투 레벨의 공통 부모다. 같은 서버 표본으로 카메라와 배우를 갱신하고 스프라이트 자원을 공유한다.
class CLevelWorld : public Engine::CLevel
{
protected:
	CLevelWorld(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context, LEVEL level);

public:
	friend class CUIWindow;
	~CLevelWorld() override;

	// 매 프레임 갱신과 외부에서 요청하는 창 전환
	void Update_Priority(f32_t elapsed) override;
	void Update(f32_t elapsed) override;
	void Open_UIWindow(const string& key);

	// 같은 프레임에 그린 카메라와 보간된 발 위치를 함께 읽는다. 별도의 사본은 방에 등록하지 않는다.
	const Engine::CCamera& Get_FieldCamera() const;
	optional<float2_t> Get_ActorFeet(const string& strID) const;
	shared_ptr<CCharacter> Clone_Character(const Shared::STATE_ACTOR& Actor) const;
	const vector<string>& Get_MapRows(const string& strMap) const;

protected:
	virtual void Compose_World(const Shared::S2C_STATE& state, f64_t displayMs) = 0;
	virtual void Handle_WorldInput(const Shared::S2C_STATE& state);
	virtual bool_t Accepts_GameInput() const;
	virtual void On_Snapshot(const Shared::S2C_STATE&, f64_t)
	{
	}
	virtual void On_StateRoute(const Shared::S2C_STATE&)
	{
	}

	// runtime.json의 ui에서 읽은 버튼이다. 같은 Rect를 그리기와 클릭에 쓰고 strImage는 텍스처 키로 쓴다.
	struct HUD_WIDGET
	{
		Engine::SPRITE_RECT Rect{};
		string strImage{};
	};

	void Compose_UIWindows();
	bool_t Handle_UIWindows();
	bool_t UIWindow_Open() const;

	// 캐릭터 합성이 끝나면 그 프레임의 발 위치를 월드에서 캔버스로 변환할 수 있다.
	virtual void On_ActorComposed(const Shared::STATE_ACTOR&, const CCharacter&) {}
	// 레벨 전용 연출이 적을 대신 그리면 원래 몸과 이름표를 한 번 더 제출하지 않는다.
	virtual bool_t Draw_MonsterTransition(const Shared::S2C_STATE&, const Shared::STATE_ACTOR&, f64_t)
	{
		return false;
	}
	void Draw_HUD(const Shared::S2C_STATE& state);
	void Draw_TownChat(const Shared::S2C_STATE& State);
	void Button(Engine::SPRITE_RECT rect, const wstring& label, COMBAT_CLICK command, int layer = 75);
	void Bind(Engine::SPRITE_RECT rect, COMBAT_CLICK command, int layer);
	void Image(string key, Engine::SPRITE_RECT rect, int layer = 70, f32_t alpha = 1);
	void Fill(Engine::SPRITE_RECT rect, Engine::float4_t color, int layer);
	void Label(wstring text, Engine::SPRITE_RECT rect, int size, int layer = 75,
			   Engine::float4_t color = {1, 1, 1, 1});
	void Gauge(string key, Engine::SPRITE_RECT rect, f32_t health, int layer);

	// rect와 depth는 1280×720 확대 전 월드 픽셀이다. WORLD에서 depth가 클수록 나중에 그린다.
	void Queue_Sprite(Engine::RENDERGROUP group, f32_t depth, Engine::SPRITE_RECT rect, string texture,
					  Engine::float4_t uv = {0, 0, 1, 1}, Engine::float4_t color = {1, 1, 1, 1},
					  Engine::VTXTEX_PASS pass = Engine::VTXTEX_PASS::POINT_SPRITE, f32_t stroke = 0.f,
					  f32_t rotation = 0.f);
	void Queue_Label(f32_t depth, Engine::float2_t world, wstring text, int fontSize, Engine::float4_t color,
					 bool_t shadow = true);
	void Queue_CanvasSprite(int layer, Engine::SPRITE_RECT rect, string texture, Engine::float4_t uv = {0, 0, 1, 1},
							Engine::float4_t color = {1, 1, 1, 1},
							Engine::VTXTEX_PASS pass = Engine::VTXTEX_PASS::POINT_SPRITE, f32_t stroke = 0.f,
							f32_t rotation = 0.f);
	void Queue_CanvasLabel(int layer, Engine::float2_t point, wstring text, int size, Engine::float4_t color,
						   Engine::TEXT_ALIGN align = Engine::TEXT_ALIGN::CENTER);
	virtual string World_Background(const Shared::S2C_STATE& State) const;
	Engine::float2_t Sample_ActorFeet(const Shared::STATE_ACTOR& Actor, f64_t fNowMs) const;
	void Draw_Paradox(const string& strEnvironment);
	Engine::float2_t World_ToCanvas(Engine::float2_t value) const;
	static Engine::float2_t Cell_ToWorld(f32_t x, f32_t y);
	static bool_t Pick_Cell(Engine::float2_t world, int& column, int& row);
	bool_t Use_BC7() const;
	f32_t Elapsed_Ticks(f64_t displayMs) const;
	f64_t Sample_Time() const;

private:
	shared_ptr<CSpriteObject> Acquire_Sprite();
	shared_ptr<CFieldOverlay> Acquire_Overlay();

	void Sync_Actors(const Shared::S2C_STATE& state, f64_t now);
	void Draw_Background();
	void Draw_HarborDeck();
	void Draw_Obstacles(const Shared::S2C_STATE& State);
	void Draw_Actors(const Shared::S2C_STATE& state, f64_t now);

protected:
	// 버튼을 그릴 때 넣은 명령을 입력에서 같은 인덱스로 찾는다.
	vector<COMBAT_CLICK> m_Clicks;
	map<string, HUD_WIDGET> m_HudWidgets{};
	CPurchase m_Purchase;

	LEVEL m_Level;
	Engine::CCamera m_Camera;
	shared_ptr<CSpriteAsset> m_Assets;
	unique_ptr<CUIWindow> m_Window;
	string m_strWindowKey;
	uint64_t m_iTradeRevision{};
	// 우클릭 대상을 고를 때 이름이나 목록 순서 대신 이 프레임의 서버 배우 ID를 쓴다.
	string m_strHoveredPlayer;

private:
	// 서버 ID로 이동 이력을 유지한다. 그림과 이름표는 매 프레임 사용 개수만 초기화해 앞에서부터 재사용한다.
	map<string, shared_ptr<CCharacter>> m_Actors;
	vector<shared_ptr<CSpriteObject>> m_Sprites;
	vector<shared_ptr<CFieldOverlay>> m_Overlays;
	size_t m_Used{}, m_UsedOverlays{};
	// 새 표본일 때만 배우 목록을 갱신하고 다음 수신 전까지 화면 위치를 보간한다.
	uint64_t m_StateRevision{};
	optional<uint64_t> m_iContentTick;
	f64_t m_SampleMs{}, m_LastMoveMs{-1000};
	int m_LastDx{}, m_LastDy{};
	string m_Background;
	bool_t m_HasBC7{};

	// 필드 초기화와 레벨별 자원 준비
public:
	HRESULT Initialize() override;

private:
	HRESULT Ready_Prototypes();

protected:
	HRESULT Ready_Background(string id);
	HRESULT Ready_HarborDeck();
	HRESULT Load_HUD();
	virtual unique_ptr<CMonster> Create_MonsterPrototype();
	virtual HRESULT Ready_World() = 0;
};

NS_END
