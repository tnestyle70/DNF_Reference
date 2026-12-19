#include "Monster.h"
#include "Effect_Venus.h"
#include "Effect_Vanitas.h"
#include "Effect_Paradox.h"
#include "Effect_Harbor.h"
#include "Sprite.h"
#include "SpriteAnimation.h"
#include "VenusAreas.h"

NS_BEGIN(Client)

CMonster::CMonster(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext) : CCharacter(pDevice, pContext)
{
}

CMonster::CMonster(const CMonster& Prototype) : CCharacter(Prototype)
{
}

const CCharacter::SPRITE_PROFILE* CMonster::Find_Profile() const
{
	static constexpr SPRITE_PROFILE Enemies[] = {{"crab", 76}, {"wisp", 76}, {"warden", 156}};

	for (const auto& Profile : Enemies)
	{
		if (Profile.pId == *m_Actor.kind)
		{
			return &Profile;
		}
	}

	return nullptr;
}

f32_t Venus_FlightHeight(f32_t fElapsedTicks, f32_t fDurationTicks)
{
	if (fElapsedTicks <= 0.f || fElapsedTicks >= fDurationTicks)
	{
		return 0.f;
	}

	// 처음 14틱과 마지막 17틱에 가속·감속하고 정점에서는 옷자락과 함께 작게 부유한다.
	const auto Ease = [](f32_t t)
	{
		t = clamp(t, 0.f, 1.f);
		return t * t * (3.f - 2.f * t);
	};
	const f32_t fLift = Ease(fElapsedTicks / 14.f) * Ease((fDurationTicks - fElapsedTicks) / 17.f);
	return fLift * (185.f + 4.f * sin(fElapsedTicks * (6.2831853f / 42.f)));
}

optional<VENUS_FLIGHT> Sample_VenusFlight(const Shared::S2C_STATE& State, const CSpriteAsset& Assets, f32_t fExtraTicks)
{
	if (State.map != "vault" || State.venus.gate != 3 || State.phase != "battle")
	{
		return nullopt;
	}

	// 각 착탄 원과 마지막 횡단 열의 수명은 다르지만 시작 틱은 같다. 0번 원이 사라져도 계속 뜬다.
	for (const auto& Cue : State.bossCues)
	{
		if (Cue.sequenceId == "venus.3.3.tide" && State.tick >= Cue.startTick && State.tick < Cue.endTick)
		{
			const f32_t fElapsed = static_cast<f32_t>(State.tick - Cue.startTick) + fExtraTicks;
			if (const auto* pRow = CEffect_Venus::Find_Branch(Assets, Cue, State.venus.gate))
			{
				const auto fWindup = pRow->at("windup").get<f32_t>();
				return VENUS_FLIGHT{fElapsed, fWindup, fWindup + pRow->at("logicDuration").get<f32_t>()};
			}
			return VENUS_FLIGHT{fElapsed, Shared::VENUS_STAR_WINDUP, Shared::VENUS_STAR_TICKS};
		}
	}
	return nullopt;
}

void CMonster::Compose_Body(const Shared::S2C_STATE& State, const SPRITE_PROFILE&, const SPRITE_MOTION& Motion,
							f32_t fExtraTicks, DRAW_POSE& Pose)
{
	if (m_Actor.kind == "warden" && State.map == "harbor")
	{
		m_AttackTick.reset();
		if (Pose.bAlive)
		{
			auto Body = CEffect_Harbor::Body(State, fExtraTicks, m_vFeet, Pose.bFlip, *m_Assets);
			m_strName = CEffect_Harbor::Title(State);
			m_vLabel = {m_vFeet.x, m_vFeet.y - 248.f};
			Add_Quad(move(Body));
		}
		return;
	}

	if (m_Actor.kind == "warden" && CEffect_Vanitas::Is_Active(State))
	{
		m_strName = L"보스- 정예 바니타스 대원";
		m_vLabel = {m_vFeet.x, m_vFeet.y - 252.f};
		Add_Quad(CEffect_Vanitas::Body(State, fExtraTicks, m_vFeet, Pose.bFlip, Pose.Movement.walking));
		return;
	}

	if (m_Actor.kind == "warden" && State.paradox && State.paradox->gate)
	{
		if (const auto* pLook = m_Assets->Paradox_Actor(State.paradox->gate, m_Actor.hp, m_Actor.maxHp))
		{
			if (Pose.bAlive)
			{
				if (auto Body = CEffect_Paradox::Body(State, fExtraTicks, m_vFeet, Pose.bFlip, *m_Assets))
				{
					m_AttackTick.reset();
					m_strName = pLook->title;
					m_vLabel = {m_vFeet.x, m_vFeet.y + pLook->idle.sheet.Frames.front().fTop * pLook->scale - 24.f};
					Add_Quad(move(*Body));
					return;
				}
			}

			Compose_Boss(State, *pLook, Pose, fExtraTicks);
			return;
		}
	}

	if (m_Actor.kind == "warden" && State.venus.gate)
	{
		// 시작 시점의 외형을 착지까지 유지한다. 사망이나 관문 전환 뒤에는 비행 상태가 남지 않는다.
		if (const auto Flight = Pose.bAlive ? Sample_VenusFlight(State, *m_Assets, fExtraTicks) : nullopt)
		{
			if (const auto* pLook = m_Assets->Venus_Look(3, 2, 4))
			{
				Compose_Boss(State, *pLook, Pose, fExtraTicks, Flight);
				return;
			}
		}

		// 예배당의 황금 조명에서는 옥좌에서 일어난 몸을 쓴다. HP와 판정 패턴은 첫 외형 그대로다.
		const bool_t bStanding = State.venus.gate == 3 &&
			any_of(State.bossCues.begin(), State.bossCues.end(), [&](const auto& Cue)
			{
				return Cue.sequenceId == "venus.3.1.sink" && State.tick >= Cue.startTick && State.tick < Cue.endTick;
			});
		const auto* pLook = bStanding ? m_Assets->Venus_Look(3, 3, 4) :
			m_Assets->Venus_Look(State.venus.gate, m_Actor.hp, m_Actor.maxHp);
		if (pLook)
		{
			Compose_Boss(State, *pLook, Pose, fExtraTicks);
			return;
		}
	}

	Pose.Parts = {"body"};
	Select_MonsterAction(State, Motion, fExtraTicks, Pose);
	Add_MotionFrame(Motion, Pose, g_fDotScale);
}

// 적중 전에는 준비 자세를 음수 시간으로 읽는다. 실제 타격 자세와 소리는 서버가 적중 표본을 보낸 뒤에만 나온다.
optional<f64_t> CMonster::Sample_BossAttack(const Shared::S2C_STATE& State, f32_t fExtraTicks, f64_t fLeadSeconds)
{
	if (m_iGate != State.venus.gate || State.phase != "battle" || (m_AttackTick && *m_AttackTick > State.tick))
	{
		m_iGate = State.venus.gate;
		m_AttackTick.reset();
		m_bStriking = false;
	}

	if (State.phase != "battle" || m_Actor.hp <= 0)
	{
		return nullopt;
	}

	// 베누스의 strike는 판정 종료까지 유지된다. 후속 원만 남거나 감금이 끝나도 첫 타격을 다시 시작하지 않는다.
	const bool_t bStrike = State.bossAction == "strike";
	if (bStrike && (!State.venus.gate || (!m_bStriking && State.bossCues.empty())))
	{
		m_AttackTick = State.tick;
	}
	m_bStriking = bStrike;

	for (const auto& Cue : State.bossCues)
	{
		if (Cue.circleIndex != 0 || Cue.effectId == "venus.bind" || Cue.effectId == "venus.shatter" ||
			State.tick < Cue.startTick || State.tick >= Cue.endTick)
		{
			continue;
		}

		if (Cue.stage == "impact" && State.tick >= Cue.hitTick)
		{
			m_AttackTick = Cue.hitTick;
			break;
		}

		if (Cue.stage == "telegraph" && State.tick < Cue.hitTick)
		{
			const f64_t fRemaining = (f64_t(Cue.hitTick - State.tick) - fExtraTicks) / Shared::TICKS_PER_SECOND;

			if (fRemaining <= fLeadSeconds)
			{
				return -max(.0001, fRemaining);
			}
		}
	}

	if (!m_AttackTick)
	{
		return nullopt;
	}

	return (f64_t(State.tick - *m_AttackTick) + fExtraTicks) / Shared::TICKS_PER_SECOND;
}

// 서버가 보낸 warden의 발을 기준으로 관문별 몸체를 그린다. 이동과 교대 중에도 그림자 기준점은 같다.
void CMonster::Compose_Boss(const Shared::S2C_STATE& State, const BOSS_LOOK& Look, const DRAW_POSE& Pose,
						  f32_t fExtraTicks, optional<VENUS_FLIGHT> Flight)
{
	m_strName = Flight ? L"수선화 별자리" : Look.title;

	// 월드 정렬과 그림자는 지면에 두고 본체와 이름표, 몸에 붙은 효과에만 같은 높이를 뺀다.
	const f32_t fLift = Flight ? Venus_FlightHeight(Flight->fElapsedTicks, Flight->fDurationTicks) : 0.f;
	const float2_t vBody{m_vFeet.x, m_vFeet.y - fLift};
	const f32_t height = -Look.idle.sheet.Frames.front().fTop * Look.scale;

	m_vLabel = {vBody.x, vBody.y - height - 24.f};

	if (!Pose.bAlive)
	{
		m_AttackTick.reset();
		m_bStriking = false;
		return;
	}

	const auto draw = [&](const BOSS_CLIP& clip, const SPRITE_FRAME& frame, float2_t anchor)
	{
		const auto& sheet = clip.sheet;
		SPRITE_LAYER quad{};
		quad.strTexture = sheet.strTexture;
		quad.Rect = CSprite::Frame_Rect(frame, anchor, Look.scale, Pose.bFlip);
		quad.vUV = CSprite::Atlas_UV(frame.Source, sheet.vSheetSize, Pose.bFlip);
		Add_Quad(move(quad));
	};
	const f64_t fLead = f64_t(Look.iAttackContactFrame) / Look.attack.fps;
	optional<f64_t> Hit;
	if (Flight)
	{
		// 후속 착탄마다 공격을 다시 시작하지 않는다. 중간 합류 시에도 첫 접촉 기준으로 자세를 읽는다.
		m_AttackTick.reset();
		m_iGate = State.venus.gate;
		m_bStriking = true;
		Hit = (f64_t(Flight->fElapsedTicks) - Flight->fWindupTicks) / Shared::TICKS_PER_SECOND;
	}
	else
	{
		Hit = Sample_BossAttack(State, fExtraTicks, fLead);
	}
	const auto* pAttack = Hit ? Look.attack.Sample_Once(*Hit, Look.iAttackContactFrame) : nullptr;

	if (pAttack)
	{
		draw(Look.attack, *pAttack, vBody);
	}
	else
	{
		const auto& Clip = !Flight && (Pose.Movement.walking || State.bossAction == "chase") ? Look.walk : Look.idle;
		const f64_t fSeconds = Flight ? f64_t(Flight->fElapsedTicks) / Shared::TICKS_PER_SECOND : Pose.iTimeMs / 1000.;
		const size_t iFrame = CSpriteAnimation::Sample_Frame(fSeconds * Clip.fps,
															Clip.sheet.Frames.size(), SPRITE_PLAYBACK::LOOP);
		draw(Clip, Clip.sheet.Frames[iFrame], vBody);
	}

	if (const auto* pEffect = Hit ? Look.effect.Sample_Once(*Hit) : nullptr)
	{
		draw(Look.effect, *pEffect, {vBody.x, vBody.y - height * .45f});
	}
}

// 위치 보간과 전조 원은 동시에 진행될 수 있다. 전조가 있다는 이유로 보행을 공격으로 덮지 않는다.
void CMonster::Select_MonsterAction(const Shared::S2C_STATE& State, const SPRITE_MOTION& Motion, f32_t fExtraTicks,
									DRAW_POSE& OutPose)
{
	OutPose.strClip = "idle";

	const bool_t bBoss = Motion.strActorID == "warden";
	f64_t fSeconds = OutPose.iTimeMs / 1000.;

	if (!OutPose.bAlive)
	{
		// 사망한 대상은 마지막 발 위치에 첫 대기 자세만 흐리게 남긴다.
		fSeconds = 0.;
	}
	else
	{
		if (OutPose.Movement.walking || (bBoss && State.bossAction == "chase"))
		{
			OutPose.strClip = "walk";
		}

		if (bBoss)
		{
			// 미카엘라의 기존 63~72번 중 팔을 들어 올린 66번을 적중 자세로 맞춘다.
			const f64_t fRate = SPRITE_MOTION::Get_FrameRate("attack");
			const f64_t fLead = 3. / fRate;
			const auto Hit = Sample_BossAttack(State, fExtraTicks, fLead);

			if (Hit && (*Hit + fLead) * fRate < Motion.Clips.at("attack").size())
			{
				OutPose.strClip = "attack";
				fSeconds = *Hit + fLead;
			}
		}
	}

	OutPose.iFrame = Motion.Sample_Loop(OutPose.strClip, fSeconds);
}

unique_ptr<CMonster> CMonster::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	auto pInstance = unique_ptr<CMonster>(new CMonster(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CMonster::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CMonster>(new CMonster(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
