#pragma once

#include "Client_Defines.h"
#include "ActorMotion.h"
#include "SpriteObject.h"
#include "SpriteAsset.h"
#include "StateMessages.h"

NS_BEGIN(Client)

// 서버의 배우 한 명에 대응하는 사본이다. 마지막 상태와 이동 이력을 보관하고 매 프레임 발 위치와 자세를 구한다.
class CCharacter abstract : public CSpriteObject
{
	// 원형에서 장치와 컨텍스트를 물려받고, 이동 이력은 사본마다 새로 쌓는다.
protected:
	CCharacter(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CCharacter(const CCharacter& Prototype);

public:
	~CCharacter() override = default;

	// 새 서버 표본이 오면 Sync_Actors가 ID로 찾은 사본을 계속 쓸 수 있는지 먼저 확인한다.
public:
	bool_t Matches(const Shared::STATE_ACTOR& Actor) const;
	void Accept(
		const Shared::STATE_ACTOR& Actor,
		uint64_t iTick,
		f64_t fReceivedMs,
		string_view strMap,
		bool_t bLocal = false);

	// 카메라 추적과 부위 배치에 같은 시각의 보간 위치를 쓴다.
public:
	ACTOR_POSE Sample(f64_t fNowMs) const;
	void Compose(
		const Shared::S2C_STATE& State,
		f64_t fNowMs,
		f32_t fExtraTicks);

	// Draw_Actors가 Compose 직후 이름표와 체력 막대를 배치할 때 읽는다.
public:
	f32_t Feet_Y() const;

	float2_t Label_Position() const;

	const wstring& Name() const;

	bool_t Is_Enemy() const;

	// 원본 도트 한 칸의 크기를 기준 화면 높이에 맞춘다.
protected:
	static constexpr f32_t g_fDotScale = 2.f * g_iCanvasSizeY / 1080.f;

	// pId로 동작 표를 찾는다. 이름표의 기준 높이는 자세가 바뀌어도 유지한다.
	struct SPRITE_PROFILE
	{
		const char* pId{};
		f32_t fLabelHeight{};

		// 플레이어 대기 PNG의 한 변과 이미지 안의 발 좌표다.
		f32_t fSide{};
		f32_t fFootX{};
		f32_t fFootY{};
	};

	// Compose에서 한 번 만들고 모든 부위가 공유한다. Movement는 칸 단위의 보간 결과다.
	struct DRAW_POSE
	{
		ACTOR_POSE Movement{};
		uint64_t iTimeMs{};
		bool_t bAlive{};
		bool_t bFlip{};

		// 레벨이 소유한 외형을 이번 Compose 동안만 빌린다. 부위와 발밑 효과가 같은 장비를 본다.
		const WEAPON_LOOK* pWeapon{};
		bool_t bUnarmed{};
		f32_t fAuraPulse{};

		// Parts 순서로 그린다. iFrame은 각 부위 시트의 Frames 첨자다.
		vector<string> Parts{};
		string strClip{};
		uint32_t iFrame{};
		float2_t vTravel{}; // 시전 당시 정해진 표적까지의 월드 픽셀 변위
		size_t iClipStep{}; // 같은 시트 첨자를 다시 써도 시연의 발 위치와 회전은 달라질 수 있다.

		// 높이와 회전은 몸에만 적용한다. 바닥 정렬과 그림자의 기준은 계속 m_vFeet다.
		f32_t fHeight{};
		f32_t fTilt{};
		bool_t bHurt{};
	};

	// 프로필이 있는 배우만 그림자, 발밑 효과, 몸 순으로 레이어를 쌓는다.
protected:
	virtual const SPRITE_PROFILE* Find_Profile() const = 0;

private:
	virtual void Select_Pose(const Shared::S2C_STATE&, const SPRITE_MOTION&, f32_t, DRAW_POSE&) const {}
	void Add_Shadow(const Shared::S2C_STATE& State);

protected:
	virtual void Add_Aura(const DRAW_POSE&) {}
	virtual void Compose_Body(
		const Shared::S2C_STATE& State,
		const SPRITE_PROFILE& Profile,
		const SPRITE_MOTION& Motion,
		f32_t fExtraTicks,
		DRAW_POSE& Pose) = 0;

	void Add_MotionFrame(
		const SPRITE_MOTION& Motion,
		const DRAW_POSE& Pose,
		f32_t fScale);
	void Add_Part(const string& strPart, const DRAW_POSE& Pose, SPRITE_LAYER Quad);

	// 사본마다 유지하는 서버 표본과 화면 위치
protected:
	// 레벨과 동작·장비 표를 공유한다. 그림을 제출할 때 쓰는 Com_Sprite는 사본마다 별도로 복제한다.
	shared_ptr<CSpriteAsset> m_Assets;

	// m_Actor는 서버가 확정한 상태다. 화면 이동을 보간해도 이 값은 다음 Accept까지 유지한다.
	CActorMotion m_Motion{};
	Shared::STATE_ACTOR m_Actor{};
	uint64_t m_iTick{};
	string m_strMap{};

	// 발과 이름표 위치는 월드 픽셀 단위다. 카메라 이동과 확대는 나중에 적용한다.
	float2_t m_vFeet{};
	float2_t m_vLabel{};
	wstring m_strName{};

	// 파생 클래스가 자기 타입으로 복제해야 직업별 부위와 몬스터 동작이 유지된다.
public:
	HRESULT Initialize(void* pArg) override;
	shared_ptr<CPrototype> Clone(void* pArg) override = 0;
};

NS_END
