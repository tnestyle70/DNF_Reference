#include "Player.h"

#include "DuelPresentation.h"
#include "SpriteAnimation.h"

NS_BEGIN(Client)

CPlayer::CPlayer(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CCharacter(pDevice, pContext)
{
}

CPlayer::CPlayer(const CPlayer& Prototype) : CCharacter(Prototype)
{
}

void CPlayer::Add_Aura(const DRAW_POSE& Pose)
{
	const f32_t fWidth = 100.f + 6.f * Pose.fAuraPulse;
	SPRITE_LAYER Aura{};
	Aura.strTexture = "Effect/focus.png";
	Aura.Rect = {m_vFeet.x - fWidth * .5f, m_vFeet.y - 35.f, fWidth, 70.f};
	Aura.vColor = Pose.pWeapon->vAura;
	Aura.vColor.w *= .7f + .3f * Pose.fAuraPulse;
	Add_Quad(move(Aura));
}

void CPlayer::Select_Pose(const Shared::S2C_STATE& State, const SPRITE_MOTION& Motion,
						  f32_t fExtraTicks, DRAW_POSE& OutPose) const
{
	// 실장비를 벗은 경우에만 무기 레이어를 뺀다. 장비 정보가 없는 미리보기와 전직 체험은 기본 외형을 쓴다.
	OutPose.bUnarmed = m_Actor.weapon && m_Actor.weapon->empty() && !State.trial;
	Select_Parts(Motion, OutPose);
	Select_PlayerAction(State, Motion, fExtraTicks, OutPose);
}

void CPlayer::Compose_Body(
	const Shared::S2C_STATE&,
	const SPRITE_PROFILE& Profile,
	const SPRITE_MOTION& Motion,
	f32_t,
	DRAW_POSE& Pose)
{
	// 전용 대기가 없는 자세와 피격은 기본 PNG를 변형한다.
	if (Pose.strClip.empty())
	{
		m_vLabel.y -= Pose.fHeight;
		Add_PlayerIdle(Profile, Pose);
		return;
	}

	Add_MotionFrame(Motion, Pose, g_fDotScale);
}

void CPlayer::Select_PlayerAction(
	const Shared::S2C_STATE& State,
	const SPRITE_MOTION& Motion,
	f32_t fExtraTicks,
	DRAW_POSE& OutPose) const
{
	// 사망하면 클립 이름을 비워 둔다. Add_PlayerIdle이 기본 그림을 흐리게 표시한다.
	if (!OutPose.bAlive)
	{
		return;
	}

	// 피격으로 끊긴 기술이나 아직 화면에 남은 이동 보간보다 서버가 확정한 반응을 우선한다.
	if (State.map == "arena" && Select_DuelReaction(State, fExtraTicks, OutPose))
	{
		return;
	}

	// 보행은 65ms씩 8장이다. 칸마다 시간을 다시 세면 매번 첫 자세로 돌아간다.
	if (OutPose.Movement.walking)
	{
		OutPose.strClip = State.phase != "battle" && Motion.Clips.contains("townWalk") ? "townWalk" : "walk";
		OutPose.iFrame = Motion.Sample_Loop(OutPose.strClip, OutPose.iTimeMs / 1000.);
	}
	else if (State.phase == "battle" && State.map != "arena" && Motion.Clips.contains("idle"))
	{
		OutPose.strClip = "idle";
		OutPose.iFrame = Motion.Sample_Loop("idle", OutPose.iTimeMs / 1000.);
	}

	// 이동 중에도 시전 자세와 시전 당시의 방향이 우선한다.
	// 같은 배우의 이전 연출이 남아 있으면 뒤에 추가된 유효한 시전이 최종 자세를 결정한다.
	bool_t bAwakeBody = false;

	for (const auto& Cast : State.casts)
	{
		if (Cast.id != m_Actor.id || Cast.skill >= Motion.SkillClips.size() || Cast.total <= 0)
		{
			continue;
		}

		OutPose.strClip = Motion.SkillClips[Cast.skill];
		OutPose.vTravel = {};

		const auto* pSkill = Find_BreakerReplay(State, Cast);

		if (pSkill && Motion.Clips.contains(pSkill->pMotion) &&
			m_Assets->Get_Textures()->contains(string("effect/rep/breaker.practice.") + pSkill->pKey + ".0"))
		{
			OutPose.strClip = pSkill->pMotion;
			OutPose.vTravel = Get_CastTravel(Cast);
		}
		else if (Uses_SeaBane(State, Cast) && Motion.Clips.contains("practiceCtrl") &&
				 m_Assets->Get_Textures()->contains("effect/rep/breaker.practice.ctrl.0"))
		{
			OutPose.strClip = "practiceCtrl";
		}

		OutPose.bFlip = Cast.facing < 0;
		bAwakeBody = false;

		const f32_t fElapsedTicks = static_cast<f32_t>(Cast.total - Cast.left) + fExtraTicks;
		f32_t fProgress = clamp(fElapsedTicks / static_cast<f32_t>(Cast.total), 0.f, 1.f);

		// 천제극섬 원본은 준비 자세부터 회수까지 각성한 본체도 그린다. 로컬 전용 연출에만 중복을 막는다.
		if (State.map != "arena" && Cast.id == State.me && Cast.skill == 2 &&
			static_cast<PLAYER_JOB>(Cast.job) == PLAYER_JOB::WEAPON_MASTER &&
			Cast.total == Shared::WEAPON_MASTER_CTRL_TICKS && Cast.left > 0 &&
			(!Cast.effectId || *Cast.effectId == "weaponmaster.ctrl") &&
			m_Assets->Get_Textures()->contains("effect/rep/weaponmaster.ctrl.0"))
		{
			bAwakeBody = true;
			continue;
		}

		if (State.map != "arena" && static_cast<PLAYER_JOB>(Cast.job) == PLAYER_JOB::WEAPON_MASTER &&
			Cast.skill == 11 && fElapsedTicks >= 13.f && (!Cast.effectId || *Cast.effectId == "weaponmaster.alt") &&
			m_Assets->Get_Textures()->contains("effect/weaponmaster/handling") && Motion.Clips.contains("idle"))
		{
			// 650ms의 띠 컷인이 끝나면 검은 등에 남고 본체는 이동과 다음 공격을 바로 따른다.
			OutPose.strClip = OutPose.Movement.walking ? "walk" : "idle";
			OutPose.iFrame = Motion.Sample_Loop(OutPose.strClip, OutPose.iTimeMs / 1000.);
			OutPose.bFlip = m_Actor.facing < 0;
			continue;
		}

		if (State.map != "arena")
		{
			// 이펙트와 같은 시연 구간을 60Hz로 표본화했다. 편집한 기술은 기존 슬롯 자세를 유지한다.
			struct REPLAY_MOTION
			{
				PLAYER_JOB eJob;
				uint8_t iSlot;
				const char* pID;
				const char* pClip;
			};
			static constexpr REPLAY_MOTION Actions[]{
				{PLAYER_JOB::WEAPON_MASTER, 1, "weaponmaster.q", "practiceChargeCrash"},
				{PLAYER_JOB::WEAPON_MASTER, 3, "weaponmaster.w", "meteorSword"},
				{PLAYER_JOB::WEAPON_MASTER, 4, "weaponmaster.e", "practiceIllusionSlash"},
				{PLAYER_JOB::WEAPON_MASTER, 5, "weaponmaster.r", "practiceSwordOfMind"},
				{PLAYER_JOB::WEAPON_MASTER, 6, "weaponmaster.a", "practiceFlowMindPowerUp"},
				{PLAYER_JOB::WEAPON_MASTER, 7, "weaponmaster.s", "practiceWeaponCombo"},
				{PLAYER_JOB::WEAPON_MASTER, 8, "weaponmaster.d", "practiceTripleSlash"},
				{PLAYER_JOB::WEAPON_MASTER, 9, "weaponmaster.f", "practiceMomentarySlash"},
				{PLAYER_JOB::WEAPON_MASTER, 10, "weaponmaster.g", "practiceMomentarySlashEx"},
				{PLAYER_JOB::WEAPON_MASTER, 12, "weaponmaster.t", "practiceFlashCut"},
				{PLAYER_JOB::WEAPON_MASTER, 13, "weaponmaster.y", "invisibleSwordCut"},
				{PLAYER_JOB::GHOST_BLADE, 0, "ghostblade.basic", "speedSlashFirst"},
				{PLAYER_JOB::GHOST_BLADE, 1, "ghostblade.q", "ghostDecollation"},
				{PLAYER_JOB::GHOST_BLADE, 4, "ghostblade.e", "oneSlashVS"},
				{PLAYER_JOB::GHOST_BLADE, 5, "ghostblade.r", "swordDanceBS"},
				{PLAYER_JOB::GHOST_BLADE, 6, "ghostblade.a", "spiritMove"},
				{PLAYER_JOB::GHOST_BLADE, 7, "ghostblade.s", "practiceSpeedSlashUpper"},
				{PLAYER_JOB::GHOST_BLADE, 8, "ghostblade.d", "ghostPierce"},
				{PLAYER_JOB::GHOST_BLADE, 9, "ghostblade.f", "practiceWhiteGhostSlash"},
				{PLAYER_JOB::GHOST_BLADE, 10, "ghostblade.g", "moonSpiritSlash"},
				{PLAYER_JOB::GHOST_BLADE, 12, "ghostblade.t", "windSpiritVS"},
				{PLAYER_JOB::GHOST_BLADE, 13, "ghostblade.y", "unlimitedSpeedSlashBVS"},
				{PLAYER_JOB::GHOST_BLADE, 14, "ghostblade.h", "hellSlash"}
			};

			for (const auto& Action : Actions)
			{
				if (static_cast<PLAYER_JOB>(Cast.job) == Action.eJob && Cast.skill == Action.iSlot &&
					(!Cast.effectId || *Cast.effectId == Action.pID) && Motion.Clips.contains(Action.pClip) &&
					m_Assets->Get_Textures()->contains(string("effect/rep/") + Action.pID + ".0"))
				{
					OutPose.strClip = Action.pClip;

					if (Action.eJob == PLAYER_JOB::WEAPON_MASTER)
					{
						OutPose.vTravel = Get_CastTravel(Cast);
					}

					break;
				}
			}
		}

		if (State.map != "arena" && static_cast<PLAYER_JOB>(Cast.job) == PLAYER_JOB::GHOST_BLADE &&
			(Cast.skill == 2 || Cast.skill == 3 || Cast.skill == 11))
		{
			// 편집한 기술과 구형 리소스는 원래 자세를 쓴다. 새 시연의 준비·합격·회수만 나눠 읽는다.
			const string strID = Cast.skill == 2 ? "ghostblade.ctrl" : Cast.skill == 3 ? "ghostblade.w" : "ghostblade.alt";

			if ((!Cast.effectId || *Cast.effectId == strID) && m_Assets->Get_Textures()->contains("effect/rep/" + strID + ".0"))
			{
				if (Cast.skill == 3)
				{
					// 연참의 네 검격은 원귀가 한다. 시전자는 원본 10, 13번을 거친 뒤 대기로 돌아간다.
					if (fProgress >= .16f)
					{
						OutPose.strClip.clear();
						continue;
					}

					fProgress = fProgress < .08f ? .2f : .4f;
				}
				else if (Cast.skill == 11)
				{
					// 각성 직후와 화면 전환 구간은 시연에 전신이 들어 있다. 이동을 재개하면 본체를 다시 보인다.
					const f32_t fTime = 1066.f + 6234.f * fProgress;
					const bool_t bTransformed = Cast.id == State.me && fTime >= 1833.f && fTime < 6582.f;
					bAwakeBody = (fTime < 1666.f || bTransformed) && m_Actor.x == Cast.originX &&
								 m_Actor.y == Cast.originY && !OutPose.Movement.walking;

					if (fTime < 5917.f && !bAwakeBody)
					{
						OutPose.strClip.clear();
						continue;
					}

					if (fTime >= 5917.f && Motion.Clips.contains("slash"))
					{
						OutPose.strClip = "slash";
						fProgress = (fTime - 5917.f) / (7300.f - 5917.f);
					}
				}
				else if (Motion.Clips.contains("thrust") && Motion.Clips.contains("slash"))
				{
					// 참살은 원귀 등장 뒤 교차 베기와 마지막 가로 베기를 서로 다른 동작으로 놓는다.
					const f32_t fTime = 1016.f + 3717.f * fProgress;

					if (fTime < 2350.f)
					{
						fProgress = (fTime - 1016.f) / (2350.f - 1016.f);
					}
					else if (fTime < 3633.f)
					{
						OutPose.strClip = "thrust";
						fProgress = (fTime - 2350.f) / (3633.f - 2350.f);
					}
					else
					{
						OutPose.strClip = "slash";
						fProgress = (fTime - 3633.f) / (4733.f - 3633.f);
					}
				}
			}
		}

		const auto& Clip = Motion.Clips.at(OutPose.strClip);
		size_t iStep{};

		if (State.map == "arena" && Cast.job < 3 && Cast.skill < 15)
		{
			// 결투에서는 유효 구간에 반드시 접촉 그림을 보여 준다.
			const auto& Skill = Shared::Get_DuelSkill(Cast.job, Cast.skill);
			const auto iDuelFrame = static_cast<uint32_t>(Duel_CastFrame(Cast, fExtraTicks));
			iStep = Shared::Duel_PoseIndex(Skill, Clip.size(), iDuelFrame);
		}
		else
		{
			// 일반 던전에서는 20Hz 시전 구간을 클립의 자세 수만큼 균등하게 나눈다.
			iStep = CSpriteAnimation::Sample_Progress(fProgress, Clip.size());
		}

		// iStep은 클립 안의 재생 순번이다. 이 순번으로 모든 부위가 공유할 시트 첨자를 찾는다.
		OutPose.iClipStep = min(iStep, Clip.size() - 1);
		OutPose.iFrame = Clip[OutPose.iClipStep];
	}

	if (bAwakeBody)
	{
		OutPose.Parts.clear();
	}
}

// 서버는 조작 가능 시점과 공중 높이를 판정한다. 여기서는 다음 표본을 기다리는 동안의 몸과 이름표만 그린다.
bool_t CPlayer::Select_DuelReaction(
	const Shared::S2C_STATE& State,
	f32_t fExtraTicks,
	DRAW_POSE& OutPose) const
{
	const auto* pFighter = Find_DuelFighter(State, m_Actor.id);

	if (!pFighter || !pFighter->reactionTotal)
	{
		return false;
	}

	// 결투 반응은 60Hz 프레임으로 계산한다. 진행률은 0부터 1까지다.
	const f32_t fReactionFrame = pFighter->reactionFrame + Duel_ExtraFrames(fExtraTicks);
	const f32_t fReactionProgress = clamp(fReactionFrame / pFighter->reactionTotal, 0.f, 1.f);
	const f32_t fBackDirection = OutPose.bFlip ? 1.f : -1.f;

	switch (pFighter->reaction)
	{
	case Shared::DUEL_REACTION::HIT:
		OutPose.fTilt = fBackDirection * .28f * (1.f - fReactionProgress);
		OutPose.bHurt = fReactionFrame < 5.f;
		break;
	case Shared::DUEL_REACTION::AIR:
		// 후속타는 이미 떠 있던 높이에서 다시 상승한다. 클라이언트의 로컬 시작 시간을 새로 잡지 않는다.
		OutPose.fHeight = static_cast<f32_t>(
			Shared::Duel_Height(fReactionFrame, pFighter->reactionTotal, pFighter->peak));
		OutPose.fTilt = fBackDirection * (.22f + 1.35f * fReactionProgress);
		OutPose.bHurt = fReactionFrame < 5.f;
		break;
	case Shared::DUEL_REACTION::DOWN:
		OutPose.fTilt = fBackDirection * 1.5707963f;
		break;
	case Shared::DUEL_REACTION::RISE:
		OutPose.fTilt = fBackDirection * 1.5707963f * (1.f - fReactionProgress);
		break;
	default:
		return false;
	}

	return true;
}

void CPlayer::Add_PlayerIdle(const SPRITE_PROFILE& Profile, const DRAW_POSE& Pose)
{
	const f32_t fPhase = static_cast<f32_t>(Pose.iTimeMs % 2000) * .003141593f + m_vFeet.x * .04f;
	const f32_t fLift = Pose.bAlive && Pose.fTilt == 0.f ? 1.f + sin(fPhase) : 0.f;

	// 대기 PNG의 왼쪽 위가 원점이다. 반전할 때는 발의 X와 UV를 함께 뒤집는다.
	const f32_t fOriginX = Pose.bFlip ? Profile.fSide - Profile.fFootX : Profile.fFootX;
	SPRITE_LAYER Quad{};
	Quad.Rect.x = m_vFeet.x - fOriginX * g_fDotScale;
	Quad.Rect.y = m_vFeet.y - Profile.fFootY * g_fDotScale - round(fLift);
	Quad.Rect.w = Profile.fSide * g_fDotScale;
	Quad.Rect.h = Profile.fSide * g_fDotScale;
	Quad.vUV = {Pose.bFlip ? 1.f : 0.f, 0, Pose.bFlip ? -1.f : 1.f, 1};
	Quad.vColor.w = Pose.bAlive ? 1.f : .35f;

	// 공중 높이와 기울기는 몸에만 적용한다. 발밑 그림자와 정렬 위치는 바닥에 남긴다.
	Quad.Rect.y -= Pose.fHeight;

	if (Pose.fTilt != 0.f)
	{
		// 몸통을 축으로 그림 중심을 회전한 뒤 누운 각도에 맞춰 몸통을 내린다.
		const f32_t fHalfSide = .5f * Quad.Rect.w;
		const f32_t fTorsoHeight = .5f * Profile.fLabelHeight * g_fDotScale;
		const f32_t fOffsetX = fHalfSide - fOriginX * g_fDotScale;
		const f32_t fOffsetY = fHalfSide - Profile.fFootY * g_fDotScale + fTorsoHeight;
		const f32_t fCosTilt = cos(Pose.fTilt);
		const f32_t fSinTilt = sin(Pose.fTilt);

		Quad.Rect.x += fOffsetX * (fCosTilt - 1.f) - fOffsetY * fSinTilt;
		Quad.Rect.y += fOffsetX * fSinTilt + fOffsetY * (fCosTilt - 1.f)
					 + (fTorsoHeight - 26.f) * (1.f - fCosTilt);
		Quad.fRotation = Pose.fTilt;
	}

	if (Pose.bHurt)
	{
		Quad.vColor = {1.f, .47f, .38f, 1.f};
	}

	Add_IdleParts(Profile, Pose, Quad);
}

NS_END
