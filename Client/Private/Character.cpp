#include "Character.h"
#include "Effect_Venus.h"

NS_BEGIN(Client)

CCharacter::CCharacter(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CSpriteObject(pDevice, pContext)
{
}

CCharacter::CCharacter(const CCharacter& Prototype) : CSpriteObject(Prototype)
{
}

// Sync_Actors가 ID로 찾은 사본의 종류와 직업을 확인한다. 달라졌으면 새 원형에서 복제한다.
bool_t CCharacter::Matches(const Shared::STATE_ACTOR& Actor) const
{
	return m_Actor.kind == Actor.kind && m_Actor.slot == Actor.slot;
}

static ACTOR_POSITION Feet_Position(const Shared::STATE_ACTOR& Actor)
{
	return {f32_t(Actor.World_X()), f32_t(Actor.World_Y())};
}

// 두 표본의 칸 안쪽 위치까지 기록한 뒤 새 값으로 교체한다.
void CCharacter::Accept(
	const Shared::STATE_ACTOR& Actor,
	uint64_t iTick,
	f64_t fReceivedMs,
	string_view strMap,
	bool_t bLocal)
{
	// 방·배우·생존 상태가 달라지면 이전 걸음으로 새 위치까지 이어 그리지 않는다.
	if (m_strMap != strMap || m_Actor.id != Actor.id || iTick < m_iTick || Actor.hp <= 0 || m_Actor.hp <= 0)
	{
		m_Motion = {};
	}
	else
	{
		m_Motion.Accept(
			Feet_Position(m_Actor),
			Feet_Position(Actor),
			m_iTick,
			iTick,
			fReceivedMs,
			Actor.stepTicks,
			bLocal);
	}

	m_Actor = Actor;
	m_iTick = iTick;
	m_strMap = strMap;
}

ACTOR_POSE CCharacter::Sample(f64_t fNowMs) const
{
	return m_Motion.Sample(Feet_Position(m_Actor), fNowMs);
}

// CLevelWorld::Draw_Actors가 WORLD에 등록하기 전에 호출한다. 여기서는 이번 화면의 사각형만 쌓는다.
// 이후 CSpriteObject::Render가 그림자부터 각 부위까지 등록된 순서대로 CSprite::Render_Layers에 한 묶음으로 넘긴다.
void CCharacter::Compose(
	const Shared::S2C_STATE& State,
	f64_t fNowMs,
	f32_t fExtraTicks)
{
	DRAW_POSE Pose{};
	Pose.Movement = Sample(fNowMs);

	// 발, 그림자, 이름표가 함께 움직이도록 보간한 위치를 월드 픽셀로 바꾼다.
	m_vFeet = {65.f + Pose.Movement.x * 50.f, 265.f + Pose.Movement.y * 30.f};

	const SPRITE_PROFILE* pProfile = Find_Profile();

	if (!pProfile)
	{
		Begin_Sprite(m_vFeet.y, {true, m_vFeet});
		return;
	}

	Pose.iTimeMs = static_cast<uint64_t>((max)(0., fNowMs));
	Pose.bAlive = m_Actor.hp > 0;
	Pose.bFlip = m_Actor.facing < 0;

	if (m_Actor.weapon)
	{
		Pose.pWeapon = m_Assets->Find_WeaponLook(pProfile->pId, *m_Actor.weapon);
	}

	// 시전 중 지면을 따라 이동하는 거리는 이름표·그림자·장비에도 반영한다.
	// 공중제비와 도약 높이는 몸에만 적용하고 네트워크 위치와 카메라 보간은 그대로 둔다.
	const SPRITE_MOTION& Motion = m_Assets->Motion(pProfile->pId);

	Select_Pose(State, Motion, fExtraTicks, Pose);

	const auto iter = Motion.Transforms.find(Pose.strClip);

	if (iter != Motion.Transforms.end())
	{
		const auto& Step = iter->second.at(Pose.iClipStep);

		m_vFeet.x += Step.vOffset.x * (Pose.bFlip ? -g_fDotScale : g_fDotScale) + Pose.vTravel.x * Step.fTravel;
		m_vFeet.y += Pose.vTravel.y * Step.fTravel;
	}

	Begin_Sprite(m_vFeet.y, {true, m_vFeet});
	m_vLabel = {m_vFeet.x, m_vFeet.y - pProfile->fLabelHeight * g_fDotScale - 23.f};
	m_strName = Is_Enemy() ? m_Assets->Name(pProfile->pId)
						   : CSpriteAsset::To_Wide(m_Actor.name.value_or(m_Actor.id));
	Add_Shadow(State);

	// 구속은 바닥의 정렬·충돌 위치를 유지하고 몸과 이름표만 들어 올린다.
	const f32_t fLift = CEffect_Venus::Get_BindLift(State, m_Actor.id, fExtraTicks);
	m_vFeet.y -= fLift;
	m_vLabel.y -= fLift;

	if (Pose.bAlive && Pose.pWeapon)
	{
		// 1.8초 주기로 발밑 빛의 폭과 밝기를 함께 바꾼다.
		const f32_t fPhase = static_cast<f32_t>(Pose.iTimeMs % 1800) * (6.2831853f / 1800.f);
		Pose.fAuraPulse = .5f + .5f * sin(fPhase);
		Add_Aura(Pose);
	}

	Compose_Body(State, *pProfile, Motion, fExtraTicks, Pose);
	m_vFeet.y += fLift;
}

f32_t CCharacter::Feet_Y() const
{
	return m_vFeet.y;
}

float2_t CCharacter::Label_Position() const
{
	return m_vLabel;
}

const wstring& CCharacter::Name() const
{
	return m_strName;
}

bool_t CCharacter::Is_Enemy() const
{
	return m_Actor.kind.has_value();
}

void CCharacter::Add_Shadow(const Shared::S2C_STATE& State)
{
	SPRITE_LAYER Shadow{};
	Shadow.Rect = {m_vFeet.x - 28, m_vFeet.y - 9, 56, 18};
	Shadow.vColor = {.027f, .082f, .137f, .53f};
	Shadow.ePass = VTXTEX_PASS::ELLIPSE;
	Add_Quad(Shadow);

	// 전투에서는 캐릭터가 겹쳐도 내 위치를 확인할 수 있도록 발 아래 테두리를 추가한다.
	if (m_Actor.id == State.me && State.phase != "town")
	{
		SPRITE_LAYER Ring{};
		Ring.Rect = {m_vFeet.x - 30, m_vFeet.y - 10, 60, 20};
		Ring.vColor = {.447f, .914f, .816f, 1};
		Ring.ePass = VTXTEX_PASS::ELLIPSE;
		Ring.fStroke = 2.f;
		Add_Quad(Ring);
	}
}

// 심검 VP1에서 위·아래 두 분신은 본체와 다른 시각에 같은 원본 자세를 쓴다.
// 643~2550ms 구간의 각 칸 중앙 시각은 PrepareActorActions의 표본 시각과 같다.
static const SPRITE_FRAME* Find_SwordOfMindEcho(
	const SPRITE_MOTION& Motion,
	const MOTION_PART& Part,
	size_t iStep)
{
	const auto& Clip = Motion.Clips.at("practiceSwordOfMind");
	const f64_t fTimeMs = 643. + (static_cast<f64_t>(iStep) + .5) * (2550. - 643.) / static_cast<f64_t>(Clip.size());

	if (fTimeMs < 801. || fTimeMs >= 1173.)
	{
		return nullptr;
	}

	const uint32_t iSource = fTimeMs < 870. ? 21 : fTimeMs < 920. ? 26 : fTimeMs < 986. ? 117 : 118;
	const auto iter = find(Motion.SourceFrames.begin(), Motion.SourceFrames.end(), iSource);

	if (iter == Motion.SourceFrames.end())
	{
		return nullptr;
	}

	return &Part.Frames.at(static_cast<size_t>(iter - Motion.SourceFrames.begin()));
}

// 동작 결정이 끝난 뒤에만 부위를 순회한다. 몸, 머리, 장비는 한 프레임의 번호와 발 기준점을 공유한다.
void CCharacter::Add_MotionFrame(
	const SPRITE_MOTION& Motion,
	const DRAW_POSE& Pose,
	f32_t fScale)
{
	// 시연의 이동과 회전은 시전 방향으로 뒤집고, 시연 중에 몸을 돌린 순간에는 UV도 한 번 더 뒤집는다.
	const auto iter = Motion.Transforms.find(Pose.strClip);
	const MOTION_TRANSFORM Step = iter == Motion.Transforms.end() ? MOTION_TRANSFORM{} : iter->second.at(Pose.iClipStep);
	const f32_t fDirection = Pose.bFlip ? -1.f : 1.f;
	const bool_t bFlip = Pose.bFlip != Step.bFlip;
	const float2_t vOrigin{m_vFeet.x, m_vFeet.y + Step.vOffset.y * fScale};
	const f32_t fRotation = Step.fRotation * fDirection;
	const f32_t fCos = cos(fRotation);
	const f32_t fSin = sin(fRotation);

	for (const auto& strPart : Pose.Parts)
	{
		const MOTION_PART& Part = Motion.Parts.at(strPart);
		const SPRITE_FRAME& Frame = Part.Frames.at(Pose.iFrame);
		const SPRITE_RECT& Source = Frame.Source;
		const auto* pEcho = Pose.strClip == "practiceSwordOfMind"
								? Find_SwordOfMindEcho(Motion, Part, Pose.iClipStep) : nullptr;
		const auto Add_Echo = [&](f32_t fHeight)
		{
			if (!pEcho)
			{
				return;
			}

			// 원본 분신 하나는 같은 위치의 두 장이다. 저채도 패스로 옷의 음영을 남기고 흰빛을 덧댄다.
			const float2_t vEchoFeet{vOrigin.x - 70.f * fDirection * fScale, vOrigin.y + fHeight * fScale};
			SPRITE_LAYER Echo{};
			Echo.strTexture = Part.strTexture;
			Echo.Rect = CSprite::Frame_Rect(*pEcho, vEchoFeet, fScale, bFlip);
			Echo.vUV = CSprite::Atlas_UV(pEcho->Source, Part.vSheetSize, bFlip);
			Echo.ePass = VTXTEX_PASS::SPRITE_DESATURATE;
			Echo.vColor = {1.6f, 1.6f, 1.6f, 50.f / 255.f};
			Add_Quad(Echo);
			Echo.vColor = {6.f, 6.f, 6.f, 30.f / 255.f};
			Add_Quad(move(Echo));
		};

		// 좌우 반전 시 발을 중심으로 오른쪽 끝이 새 왼쪽 끝이 된다.
		// 부위마다 잘라낸 여백이 달라서 UV와 배치 오프셋을 함께 뒤집어야 머리와 앵커가 어긋나지 않는다.
		SPRITE_LAYER Quad{};
		Quad.Rect = CSprite::Frame_Rect(Frame, vOrigin, fScale, bFlip);

		if (fRotation != 0.f)
		{
			// 셰이더에 넘길 사각형은 중심이 회전축이다. 각 부위의 중심도 공통 발 위치 주위로 회전시킨다.
			const f32_t fX = Quad.Rect.x + .5f * Quad.Rect.w - vOrigin.x;
			const f32_t fY = Quad.Rect.y + .5f * Quad.Rect.h - vOrigin.y;
			Quad.Rect.x += fX * (fCos - 1.f) - fY * fSin;
			Quad.Rect.y += fX * fSin + fY * (fCos - 1.f);
			Quad.fRotation = fRotation;
		}

		Quad.strTexture = Part.strTexture;
		Quad.vColor.w = Pose.bAlive ? 1.f : .35f;
		Quad.vUV = CSprite::Atlas_UV(Source, Part.vSheetSize, bFlip);

		// 분신은 본체를 사이에 두고 그린다. 장비 광택은 본체에만 적용한다.
		Add_Echo(-50.f);
		Add_Part(strPart, Pose, move(Quad));
		Add_Echo(50.f);
	}
}

void CCharacter::Add_Part(const string& strPart, const DRAW_POSE& Pose, SPRITE_LAYER Quad)
{
	if (!Pose.pWeapon || !Pose.pWeapon->bGlow || strPart != Pose.pWeapon->strPart || !Pose.bAlive || Pose.bHurt)
	{
		Add_Quad(move(Quad));
		return;
	}

	// 대기 그림과 동작 시트 모두 확정된 위치, 회전, UV를 그대로 써야 광택이 무기와 함께 움직인다.
	Add_Quad(Quad);

	const f32_t fPhase = static_cast<f32_t>(Pose.iTimeMs % 1600) * (6.2831853f / 1600.f);
	const f32_t fLight = .17f + .08f * sin(fPhase);
	Quad.ePass = VTXTEX_PASS::ADDITIVE;
	Quad.vColor = {fLight, fLight * .80f, fLight * .39f, 1.f};
	Add_Quad(move(Quad));
}

HRESULT CCharacter::Initialize(void* pArg)
{
	// 필드가 넘긴 자원에서 텍스처 표만 Engine의 컴포넌트에 전달한다.
	const auto* pAssets = static_cast<const shared_ptr<CSpriteAsset>*>(pArg);

	if (!pAssets || !*pAssets)
	{
		return E_FAIL;
	}

	CSprite::SPRITE_DESC Desc{ (*pAssets)->Get_Textures() };

	if (FAILED(CSpriteObject::Initialize(&Desc)))
	{
		return E_FAIL;
	}

	m_Assets = *pAssets;

	return S_OK;
}

NS_END
