#include "Effect_Breaker.h"
#include "DuelPresentation.h"
#include "PlayerJob.h"

NS_BEGIN(Client)

// 잔상은 새 타격이 아니다. 본체와 같은 시트에서 지연된 프레임을 뽑아 기준점 쪽으로 모은다.
// 슬롯 순서대로 클립 ID, 시전 길이에 대한 지연 비율, 출발점의 픽셀 차이, 회전각(라디안)이다.
struct SWORD_ECHO final
{
	const char* pClip;
	f32_t fDelay;
	float2_t vOffset;
	f32_t fRotation;
};

static constexpr SWORD_ECHO WeaponMaster[] = {
	{"weaponmaster.basic", .12f, {-22,   6}, -.12f},
	{"weaponmaster.q",     .15f, {-42,  18},  .00f},
	{"weaponmaster.ctrl",  .10f, {  0, -45},  .12f},
	{"weaponmaster.w",     .10f, {-68,-164}, -.16f},
	{"weaponmaster.e",     .13f, { 12, -23},  .24f},
	{"weaponmaster.r",     .18f, {  0,  12}, -.28f},
	{"weaponmaster.a",     .14f, {-35, -22}, -.18f},
	{"weaponmaster.s",     .12f, {-22,   6}, -.12f},
	{"weaponmaster.d",     .16f, {-74,   0},  .00f},
	{"weaponmaster.f",     .18f, {-12, -18},  .14f},
	{"weaponmaster.g",     .17f, {  0,  14},  .32f},
	{"weaponmaster.alt",   .14f, {  0, -48},  .17f},
	{"weaponmaster.t",     .12f, {-62,  16},  .00f},
	{"weaponmaster.y",     .12f, {-76,   0},  .00f},
	{"weaponmaster.h",     .14f, {-84,  10},  .00f}
};
static constexpr SWORD_ECHO GhostBlade[] = {
	{"ghostblade.basic", .16f, {-28,  -6},  .09f},
	{"ghostblade.q",     .15f, {-48, -32},  .13f},
	{"ghostblade.ctrl",  .12f, {  0, -34}, -.12f},
	{"ghostblade.w",     .18f, { 38,  10}, -.18f},
	{"ghostblade.e",     .11f, {-92, -28},  .04f},
	{"ghostblade.r",     .18f, { 38,  10}, -.18f},
	{"ghostblade.a",     .18f, {-86,   0},  .00f},
	{"ghostblade.s",     .15f, {-42,  12}, -.20f},
	{"ghostblade.d",     .15f, {-48,  38}, -.13f},
	{"ghostblade.f",     .16f, {  0,  45},  .12f},
	{"ghostblade.g",     .14f, { 22, -36}, -.18f},
	{"ghostblade.alt",   .12f, {  0,  48},  .09f},
	{"ghostblade.t",     .14f, {-52,  22},  .08f},
	{"ghostblade.y",     .12f, {-18, -24}, -.17f},
	{"ghostblade.h",     .10f, {-46, -72}, -.12f}
};
static constexpr const char* BreakerClips[] = {
	"pulse", "q", "awakening", "w", "e", "r", "a", "s", "d", "f", "g", "neo", "t", "y", "h"
};
// 서버의 기본 클립과 같은 슬롯에서만 시연 합성을 사용한다. 전용 시연이 없는 칸은 기존 연출을 유지한다.
static constexpr const char* BreakerReplays[] = {
	nullptr, "breaker.hookshot", nullptr, "breaker.thrust", "breaker.tide", "breaker.gale", "breaker.uppercut",
	"breaker.cannonkick", "breaker.pierce", "breaker.bisection", "breaker.deepwater", nullptr,
	"breaker.hull", "breaker.wave", "breaker.riptide"
};
static_assert(size(BreakerReplays) == size(BreakerClips));
static_assert(size(WeaponMaster) == size(GhostBlade) && size(WeaponMaster) == size(BreakerClips));

static const SWORD_ECHO* Find_SwordEcho(PLAYER_JOB eJob, uint8_t iSlot)
{
	if (iSlot >= size(WeaponMaster))
	{
		return nullptr;
	}

	switch (eJob)
	{
	case PLAYER_JOB::WEAPON_MASTER:
		return &WeaponMaster[iSlot];
	case PLAYER_JOB::GHOST_BLADE:
		return &GhostBlade[iSlot];
	default:
		return nullptr;
	}
}

// 구형 패킷이 ID를 생략했을 때만 쓰는 기본값이다. 서버가 보낸 유효한 다른 클립과 숨김 설정은 유지한다.
static string Default_CastClip(const Shared::STATE_CAST& Cast, const SWORD_ECHO* pEcho)
{
	if (pEcho)
	{
		return pEcho->pClip;
	}

	if (static_cast<PLAYER_JOB>(Cast.job) != PLAYER_JOB::BREAKER || Cast.skill >= size(BreakerClips))
	{
		return "pulse";
	}

	if (Cast.skill == 1 && (Cast.node == "focus" || Cast.node == "surge"))
	{
		return Cast.node;
	}

	return BreakerClips[Cast.skill];
}

// 빈 구간에 이전 그림을 남기지 않는다. 월드와 컷인은 각자 기준 시각을 정해 같은 탐색을 사용한다.
static const SKILL_FRAME_RUN* Find_SwordRun(const EFFECT_CLIP& Clip, f32_t fClock)
{
	const auto& Runs = Clip.SourceRuns;
	const auto Run = upper_bound(Runs.begin(), Runs.end(), fClock, [](f32_t fTime, const SKILL_FRAME_RUN& Entry)
	{
		return fTime < static_cast<f32_t>(Entry.iEnd);
	});

	return Run != Runs.end() && fClock >= static_cast<f32_t>(Run->iStart) ? &*Run : nullptr;
}

// 시전 길이와 위치는 필드 값을 유지한다. 시연의 첫 그림과 마지막 그림 사이의 간격만 이 길이에 맞춘다.
static void Apply_SwordRun(vector<FIELD_VISUAL>& Draws, const EFFECT_CLIP& Clip, f32_t fProgress, bool_t bMirror)
{
	const auto* Run = Find_SwordRun(Clip, fProgress * static_cast<f32_t>(Clip.SourceRuns.back().iEnd));

	if (!Run)
	{
		// 시연에서 이 IMG가 사라진 동안은 빈 구간이다. 다른 시전과 사운드는 계속 진행한다.
		Draws.pop_back();
		return;
	}

	// 카탈로그의 중심점, 변환, 색과 패스를 한 번만 계산한 뒤 표본에 기록된 순서대로 UV를 바꾼다.
	// 예를 들어 극초발도는 검은 검흔 8번 뒤에 광선 0번이 같은 표본으로 나온다.
	for (size_t i = 0; i < Run->Frames.size(); ++i)
	{
		if (i)
		{
			Draws.push_back(Draws.back());
		}

		const auto& Frame = Clip.Frames[Run->Frames[i]];
		Draws.back().uv = bMirror ? Frame.vMirrored : Frame.vNormal;
	}
}

string CEffect::Default_CastID(const string& strClip)
{
	for (size_t i = 0; i < size(BreakerReplays); ++i)
	{
		if (BreakerReplays[i] && strClip == BreakerReplays[i])
		{
			return BreakerClips[i];
		}
	}

	if (strClip == "breaker.basic" || strClip == "breaker.seabane")
	{
		return strClip == "breaker.basic" ? "pulse" : "awakening";
	}

	if (strClip == "weaponmaster/handling")
	{
		return "weaponmaster.alt";
	}

	if (strClip.starts_with("rep/neo"))
	{
		return "neo";
	}

	constexpr string_view strPracticePrefix = "rep/breaker.practice.";

	if (strClip.starts_with("rep/breaker.practice.ctrl."))
	{
		return "awakening";
	}

	if (strClip.starts_with(strPracticePrefix))
	{
		return strClip.substr(strPracticePrefix.size(), strClip.rfind('.') - strPracticePrefix.size());
	}

	if (strClip.starts_with("rep/ghostblade.") || strClip.starts_with("rep/weaponmaster."))
	{
		return strClip.substr(4, strClip.rfind('.') - 4);
	}

	if (strClip.starts_with("cutin/") || strClip.starts_with("layers/"))
	{
		return strClip.substr(strClip.find('/') + 1);
	}

	return strClip;
}

// STATE_CAST의 슬롯은 서버가 기본 공격, Q, Ctrl 다음에 W~G와 Alt, T, Y, H를 놓은 순서다.
// 이 번호를 저장하거나 패킷으로 다시 보내지 않는다. 아래 값은 필드 이펙트 배치에만 사용한다.
// 발사 지점에서 시작하는 근접 기술과 대상 셀 위에 생성되는 장판은 기준점이 다르다.
// 같은 키라도 직업별 기술이 다르므로 전 직업 공통인 각성기만 먼저 처리한다.
bool_t CEffect::Uses_TargetPosition(uint8_t job, uint8_t slot)
{
	if (slot == CtrlSlot || slot == AltSlot)
	{
		return true;
	}

	switch (static_cast<PLAYER_JOB>(job))
	{
	case PLAYER_JOB::BREAKER:
		return slot == ESlot || slot == GSlot || slot == YSlot;
	case PLAYER_JOB::WEAPON_MASTER:
		return slot == FirstExtraSlot || slot == RSlot;
	case PLAYER_JOB::GHOST_BLADE:
		return slot == ESlot || slot == TSlot;
	default:
		return false;
	}
}

void CEffect::Cast(vector<FIELD_VISUAL>& draws, const Shared::S2C_STATE& state, const Shared::STATE_CAST& cast,
				   f32_t remainder)
{
	if (cast.total <= 0)
	{
		return;
	}

	const auto slot = cast.skill;
	const auto job = cast.job;
	const bool_t bBreaker = static_cast<PLAYER_JOB>(job) == PLAYER_JOB::BREAKER;

	// 결투 중 전체 화면 컷인은 상대의 준비 동작을 가린다. 이때는 양쪽 모두 월드 이펙트만 쓴다.
	const bool_t bDuel = state.map == "arena" && state.duel;
	const bool_t local = !bDuel && cast.id == state.me;
	const bool_t danger = !state.warnings.empty();
	const bool_t bNeo = bBreaker && slot == AltSlot;
	const f32_t fElapsed = bDuel ? Duel_CastFrame(cast, remainder)
								 : clamp(f32_t(cast.total - cast.left) + remainder, 0.f, f32_t(cast.total));

	// 사운드 큐는 계속 20Hz 기준이다. 한 공격의 발생 키는 반올림 전의 정수 프레임으로 고정한다.
	const f32_t tick = bDuel ? fElapsed / Shared::DUEL_FRAMES_PER_TICK : fElapsed;
	f32_t progress = fElapsed / cast.total;
	bool_t bPreparing = false;

	if (bDuel && job < 3 && slot < 15)
	{
		// 첫 접촉 그림에서 기술 이펙트를 시작한다. 피해·펄스는 실제 적중을 받은 경우에만 보인다.
		const auto& Skill = Shared::Get_DuelSkill(job, slot);
		bPreparing = fElapsed < Skill.startup;
		progress = clamp((fElapsed - Skill.startup) / (Skill.active + Skill.recovery), 0.f, 1.f);
	}

	const auto* pEcho = Find_SwordEcho(static_cast<PLAYER_JOB>(job), slot);
	string effect = cast.effectId && m_Clips.contains(*cast.effectId) ? *cast.effectId : Default_CastClip(cast, pEcho);
	const auto age = static_cast<uint64_t>(max(0, cast.total - cast.left));
	const auto iClock = bDuel ? state.duel->frame : state.tick;
	const auto start = iClock >= age ? iClock - age : 0;
	const string occurrence = cast.id + "/" + to_string(slot) + "/" + to_string(start);

	// 브레이커의 짧은 클립 이름에만 직업 접두어를 붙인다. 이미 직업이 들어간 ID는 유지한다.
	string take = effect;

	if (bBreaker && effect.find('.') == string::npos)
	{
		take = "breaker." + effect;
	}

	if (bNeo)
	{
		take = "breaker.neo";
	}

	// 카메라 밖으로 나간 시전도 재생 시각과 소리는 갱신한다. 화면 복귀 시 이미 지난 소리를 재시작하지 않는다.
	const f32_t fTotalTicks = bDuel ? static_cast<f32_t>(cast.total) / Shared::DUEL_FRAMES_PER_TICK :
									   static_cast<f32_t>(cast.total);

	if (const auto* pPractice = Find_BreakerReplay(state, cast))
	{
		const string strReplay = string("breaker.practice.") + pPractice->pKey;

		if (Draw_SkillReplay(draws, strReplay, cast, progress,
							 danger ? .38f : local ? 1.f : .58f, local))
		{
			Play_SkillSounds(m_SkillSounds.contains(strReplay) ? strReplay : pPractice->pSound,
							 occurrence, tick, fTotalTicks, state.tick);
			return;
		}
	}

	// 원래 단축키에 연결된 시연만 그 구간의 연속 타격음을 사용한다.
	const bool_t bSwordSource = !bDuel && pEcho && effect == pEcho->pClip && m_Replays.contains(effect);
	const bool_t bSwordCtrl = bSwordSource && slot == CtrlSlot && state.map != "arena" && cast.effectId == effect &&
		((effect == "weaponmaster.ctrl" && cast.total == Shared::WEAPON_MASTER_CTRL_TICKS) ||
		 (effect == "ghostblade.ctrl" && cast.total == Shared::GHOST_BLADE_CTRL_TICKS));

	if (bSwordSource && (slot != CtrlSlot || bSwordCtrl))
	{
		auto strTrack = effect;
		strTrack.insert(strTrack.find('.'), ".practice");

		if (m_SkillSounds.contains(strTrack))
		{
			take = strTrack;
		}
	}

	// 기본 각성기의 긴 PvE 시전만 원본의 시각을 쓴다. 결투와 편집한 클립은 기존 음원 표를 유지한다.
	if (bBreaker && state.map != "arena" && (slot == CtrlSlot || slot == AltSlot) && cast.effectId == BreakerClips[slot])
	{
		const auto iTicks = bNeo ? Shared::BREAKER_ALT_TICKS : Shared::BREAKER_CTRL_TICKS;
		const auto* pTrack = bNeo ? "breaker.practice.alt" : "breaker.practice.ctrl";

		if (cast.total == iTicks && m_Replays.contains(bNeo ? "neo" : pTrack) && m_SkillSounds.contains(pTrack))
		{
			take = pTrack;
		}
	}

	Play_SkillSounds(take, occurrence, tick, fTotalTicks, state.tick);

	if (bPreparing)
	{
		return;
	}

	if (Uses_SeaBane(state, cast) &&
		Draw_SkillReplay(draws, "breaker.practice.ctrl", cast, progress, danger ? .38f : 1.f, true))
	{
		return;
	}

	if (bNeo && local && progress < 1.f)
	{
		// 시연에 이미 포함된 배우와 이펙트에 기존 월드용 G 그림이 한 번 더 섞이지 않게 한다.
		if (const auto Replay = m_Replays.find("neo"); Replay != m_Replays.end())
		{
			// 배경과 타격은 서버가 보낸 전체 시전 길이에 맞춘다. 초상만 시전 후 실제 경과 시간으로 읽는다.
			// 원본 723~1539ms 구간의 24장이 389ms로 압축되거나 배경에 중복되지 않게 한다.
			const auto& Scene = Replay->second.Sample_Progress(progress).Draws;
			const auto& Portrait = Replay->second.Sample_ElapsedMs(tick * (1000.f / Shared::TICKS_PER_SECOND)).Portrait;
			draws.insert(draws.end(), Scene.begin(), Scene.end());
			draws.insert(draws.end(), Portrait.begin(), Portrait.end());
			return;
		}

		// 구형 게시본과 편집자가 교체한 컷인은 기존 시퀀서에서 읽는다.
		Draw_BreakerNeo(draws, progress * 64.f, 1.f);
	}

	SKILL_EFFECT_STYLE Style{};

	if (bBreaker)
	{
		Style = Select_BreakerEffect(slot, effect);
	}

	const f32_t targetX = 65.f + 50.f * f32_t(cast.x);
	const auto* pTarget = bDuel ? Find_DuelFighter(state, cast.targetId) : nullptr;
	const f32_t targetY = 197.f + 30.f * f32_t(cast.y) - (pTarget ? pTarget->height : 0.f);
	const bool_t mirror = cast.facing < 0;
	const bool_t atTarget = Uses_TargetPosition(job, slot);
	const f32_t x = atTarget ? targetX : 65.f + 50.f * cast.originX + (mirror ? -66.f : 66.f);
	const f32_t y = atTarget ? targetY : 195.f + 30.f * cast.originY;
	const f32_t alpha = clamp((1 - progress) * 7, 0.f, 1.f) * Style.fOpacity;

	// 브레이커 Q는 집중광을 먼저 그리고 그 위에 본체를 합성한다. 텍스처 순으로 재정렬하지 않는다.
	if (effect == "q" && bBreaker)
	{
		Combat_Clip(draws, "focus", x, y, Style.fSize, .78f * alpha, progress, mirror);
	}

	// 원래 슬롯과 기본 클립이 모두 일치할 때만 시연에서 함께 나온 그림을 한 장으로 재생한다.
	// Q 분기, 교체한 시트, 기존 클립에 저장한 위치·색·숨김, 구형 게시본과 결투 프레임은 유지한다.
	bool_t bReplay = false;

	if (bBreaker && !bDuel && slot < size(BreakerReplays) && effect == BreakerClips[slot])
	{
		const char* pReplay = BreakerReplays[slot];

		if (pReplay && m_Clips.contains(pReplay))
		{
			const auto Original = m_Clips.find(effect);

			if (Original != m_Clips.end() && !Original->second.bCustomStyle)
			{
				effect = pReplay;
				bReplay = true;
			}
		}
	}

	// 천제극섬의 각성 본체와 무대는 시전자만 본다. 파티원에게는 마지막 검광이 생긴 구간만 표시한다.
	if (bSwordCtrl && effect == "weaponmaster.ctrl" && !local)
	{
		const auto& Replay = m_Replays.at(effect);
		const f32_t fRemainingMs = (1.f - progress) * (Replay.iEndMs - Replay.Samples.front().iTimeMs);
		const auto iSlashMs = m_Clips.at(effect).SourceRuns.back().iEnd;

		if (fRemainingMs > iSlashMs)
		{
			return;
		}

		progress = 1.f - fRemainingMs / iSlashMs;
	}

	// 원본 명령이 있는 기술은 단일 그림을 대체한다. 기존 30틱 천제극섬은 편집한 시트를 유지한다.
	const bool_t bSwordReplay = !bDuel && pEcho && effect == pEcho->pClip &&
		(effect != "weaponmaster.ctrl" || (bSwordCtrl && local)) &&
		((effect == "weaponmaster.alt" && m_HandlingStarts.contains(cast.id)) ||
		 Draw_SkillReplay(draws, effect, cast, progress, danger ? .38f : local ? 1.f : .58f, local));

	if (!(bNeo && local) && !bSwordReplay)
	{
		const size_t iBody = draws.size();

		Combat_Clip(draws, effect, x, y, Style.fSize, alpha, progress, mirror);

		const bool_t bSword = !bDuel && pEcho && effect == pEcho->pClip && draws.size() > iBody;
		const auto* pSword = bSword ? &m_Clips.at(effect) : nullptr;

		if (pSword && !pSword->SourceRuns.empty() && !pSword->bCustomStyle)
		{
			Apply_SwordRun(draws, *pSword, progress, mirror);

			// 주 그림의 공백에서도 같은 시연 시각에 나온 보조 그림은 계속 보인다.
			if (slot == AltSlot || slot == YSlot || slot == 14)
			{
				const auto It = m_SwordCutins.find(effect + ".layers");

				if (It != m_SwordCutins.end())
				{
					const auto& Layer = It->second;
					const f32_t fClock = progress * static_cast<f32_t>(pSword->SourceRuns.back().iEnd);

					if (const auto* Run = Find_SwordRun(Layer, fClock))
					{
						const auto& Frame = Layer.Frames[Run->Frames.front()];
						const f32_t fWidth = Layer.vNativeExtent.x * 4 / 3;
						const f32_t fHeight = Layer.vNativeExtent.y * 4 / 3;
						const Engine::SPRITE_RECT Rect{x - fWidth * .5f, y - fHeight * .5f, fWidth, fHeight};
						const auto& UV = mirror ? Frame.vMirrored : Frame.vNormal;
						draws.insert(draws.begin() + iBody, FIELD_VISUAL{Layer.strTexture, Rect, UV,
									 {1.f, 1.f, 1.f, alpha}, Layer.ePass});
					}
				}
			}
		}
		// 전용 시연이 없는 기본 베기와 기존 편집본의 지연 잔상은 이전처럼 재생한다.
		else if (pSword && progress > pEcho->fDelay)
		{
			const f32_t fTime = (progress - pEcho->fDelay) / (1.f - pEcho->fDelay);
			const f32_t fTravel = (1.f - fTime) * (1.f - fTime);
			const f32_t fFacing = mirror ? -1.f : 1.f;
			const f32_t fVisibility = danger ? .38f : local ? 1.f : .58f;
			const f32_t fFade = min(1.f, fTime * 7.f) * (1.f - fTime);
			const f32_t fAlpha = .62f * alpha * fVisibility * fFade;

			Combat_Clip(draws, effect, x + fFacing * pEcho->vOffset.x * fTravel, y + pEcho->vOffset.y * fTravel,
						.9f, fAlpha, fTime, mirror);

			if (draws.size() > iBody + 1)
			{
				auto& Echo = draws.back();
				Echo.rotation += fFacing * pEcho->fRotation * (1.f - fTime);

				// ONE + ONE에서는 출력 알파가 밝기를 줄이지 못한다.
				const f32_t fLight = Echo.pass == VTXTEX_PASS::ADDITIVE ? Echo.color.w : 1.f;
				Echo.color.x *= fLight * .64f;
				Echo.color.y *= fLight * (static_cast<PLAYER_JOB>(job) == PLAYER_JOB::GHOST_BLADE ? .65f : .91f);
				Echo.color.z *= fLight;

				// 원본 클립의 합성 방식은 보존한다. 알파 시트에서 파생한 잔상에만 직업별 필터를 붙인다.
				if (Echo.pass == VTXTEX_PASS::ALPHA_BLEND)
				{
					Echo.pass = static_cast<PLAYER_JOB>(job) == PLAYER_JOB::GHOST_BLADE ?
						VTXTEX_PASS::SPRITE_GHOST : VTXTEX_PASS::SPRITE_TRAIL;
				}

				swap(draws[iBody], Echo);
			}
		}
	}

	if (bBreaker)
	{
		// 부가 연출은 시전자 장비에 맞춘다. 시전자가 이미 떠났다면 원래 시트만 남긴다.
		const auto owner = find_if(state.players.begin(), state.players.end(),
								   [&](const auto& player) { return player.id == cast.id; });

		if (owner != state.players.end())
		{
			const f32_t visibility = bDuel ? .46f : danger ? .55f : local ? 1.f : .65f;
			BREAKER_CAST_VIEW view{{65.f + 50.f * cast.originX, 195.f + 30.f * cast.originY},
								   {targetX, targetY}, progress, Style.fSize * (bDuel ? .74f : 1.f),
								   alpha * visibility, mirror, owner->weapon == "odyssey"};

			if (slot == FirstExtraSlot && !bDuel)
			{
				// W는 대상의 현재 이동과 무관하게 시전 당시의 전방에 통을 떨어뜨린다.
				auto& barrel = m_Barrels[cast.id];

				if (barrel.start != start || barrel.position.y == 0)
				{
					const f32_t ahead = clamp(abs(targetX - view.origin.x), 110.f, 240.f);
					const f32_t dropX = clamp(view.origin.x + (mirror ? -ahead : ahead), 58.f, 1222.f);
					barrel = {{dropX, view.origin.y + 70.f}, start, nullopt};
				}

				view.barrel = barrel.position;
				view.combo = barrel.burst.has_value();
				view.alpha = Style.fOpacity * visibility;
			}
			else if (slot == ESlot && !bDuel)
			{
				// 다른 사람의 W와 연결하지 않는다. 시작 틱이 같은 E를 다시 그리면 같은 파편이 재생된다.
				const auto it = m_Barrels.find(cast.id);

				if (it != m_Barrels.end() && start > it->second.start && start - it->second.start < g_iBarrelTicks &&
					(!it->second.burst || it->second.burst == start))
				{
					it->second.burst = start;
					view.combo = true;
					view.barrel = it->second.position;
				}
			}

			// 합성 안에 이미 들어간 궤적을 다시 그리지 않는다. W의 통은 E 연계에도 필요하다.
			if (!bReplay || slot == FirstExtraSlot || (slot == ESlot && view.combo))
			{
				Draw_BreakerLayers(*this, draws, slot, view);
			}
		}
	}

	if (!bSwordReplay && !atTarget && !cast.targetId.empty() && abs(x - targetX) > 120 && tick < 7)
	{
		Clip(draws, "pulse", {targetX - 92, targetY - 46, 184, 92}, .85f * alpha, tick);
	}

	if (bBreaker && slot == CtrlSlot && local && tick < 18)
	{
		const f32_t fade = clamp((tick + 1) / 4, 0.f, 1.f) * clamp((18 - tick) / 7, 0.f, 1.f);

		Clip(draws, "awakening", {0, 0, 1280, 720}, fade * (danger ? .38f : 1.f), tick, true);
	}

	if (local && pEcho && (slot == CtrlSlot || slot == AltSlot) && effect == pEcho->pClip && progress < 1.f)
	{
		const auto It = m_SwordCutins.find(bSwordCtrl ? effect + ".pve" : effect);

		if (It != m_SwordCutins.end() && !m_Clips.at(effect).bCustomStyle)
		{
			// 긴 각성기의 컷인은 본체와 같은 원본 시계를 쓴다. 나머지는 기존 시전 시작 기준이다.
			const auto& Cutin = It->second;
			f32_t fElapsedMs = tick * (1000.f / Shared::TICKS_PER_SECOND);

			if (bSwordCtrl)
			{
				const auto& Replay = m_Replays.at(effect);
				const auto iBegin = Replay.Samples.front().iTimeMs;
				fElapsedMs = iBegin + progress * (Replay.iEndMs - iBegin);
			}

			if (const auto* Run = Find_SwordRun(Cutin, fElapsedMs))
			{
				const auto& Size = Cutin.vNativeExtent;
				const Engine::SPRITE_RECT Rect{0.f, (g_iCanvasSizeY - Size.y) * .5f, Size.x, Size.y};
				draws.push_back({Cutin.strTexture, Rect, Cutin.Frames[Run->Frames.front()].vNormal,
								 {1.f, 1.f, 1.f, danger ? .38f : 1.f}, Cutin.ePass, true});
			}
		}
	}
}

const CEffect::REPLAY_SAMPLE& CEffect::REPLAY::Sample_Progress(f32_t fProgress) const
{
	return Sample_ElapsedMs((iEndMs - Samples.front().iTimeMs) * clamp(fProgress, 0.f, 1.f));
}

const CEffect::REPLAY_SAMPLE& CEffect::REPLAY::Sample_ElapsedMs(f32_t fElapsedMs) const
{
	const auto iTime = Samples.front().iTimeMs + static_cast<uint32_t>(fElapsedMs);
	const auto Next = upper_bound(Samples.begin(), Samples.end(), iTime,
		[](uint32_t iMs, const REPLAY_SAMPLE& Sample) { return iMs < Sample.iTimeMs; });

	return *prev(Next);
}

bool_t CEffect::Draw_SkillReplay(vector<FIELD_VISUAL>& Draws, const string& strID, const Shared::STATE_CAST& Cast,
								f32_t fProgress, f32_t fVisibility, bool_t bLocal) const
{
	const auto Replay = m_Replays.find(strID);

	if (Replay == m_Replays.end())
	{
		return false;
	}

	// 비어 있는 표본과 종료 시각에도 옛 주 그림을 끼워 넣지 않는다.
	if (fProgress >= 1.f)
	{
		return true;
	}

	const auto* Sample = &Replay->second.Sample_Progress(fProgress);

	// 천제극섬의 무대 그림은 위아래가 비어 있다. 전용 화면이 시작된 표본에만 검은 바탕을 깐다.
	if (bLocal && strID == "weaponmaster.ctrl" &&
		any_of(Sample->Draws.begin(), Sample->Draws.end(), [](const FIELD_VISUAL& Layer)
		{
			return Layer.canvas && !Layer.key.empty() && Layer.color.w > 0.f;
		}))
	{
		Draws.push_back({{}, {0, 0, 1280, 720}, {0, 0, 1, 1}, {0.f, 0.f, 0.f, fVisibility}, VTXTEX_PASS::COLOR, true});
	}

	// 시연은 화면의 명암을 저장하지 않는다. 내 기술에만 녹화의 암전과 충격광을 적용한다.
	if (bLocal)
	{
		struct LIGHT_CUE final
		{
			string_view strID;
			f32_t fDimStart, fDimEnd, fDarkness;
			f32_t fFlashTime, fFlashWidth;
		};

		// 시간은 시전 시작부터 밀리초다. 타격 후 사라지는 잔광은 하얀 섬광과 별개다.
		static constexpr LIGHT_CUE Cues[]{
			{"breaker.practice.q", 200.f, 1900.f, .46f, 0.f, 0.f},
			{"breaker.practice.r", 0.f, 0.f, 0.f, 700.f, 86.f},
			{"breaker.practice.d", 915.f, 1580.f, .54f, 1240.f, 72.f},
			{"breaker.practice.g", 650.f, 1260.f, .58f, 1100.f, 105.f},
			{"weaponmaster.w", 0.f, 890.f, .47f, 0.f, 0.f},
			{"weaponmaster.t", 120.f, 1130.f, .58f, 0.f, 0.f}
		};

		for (const auto& Cue : Cues)
		{
			if (strID != Cue.strID)
			{
				continue;
			}

			const f32_t fMs = fProgress * Cast.total * (1000.f / Shared::TICKS_PER_SECOND);
			const f32_t fDim = clamp((fMs - Cue.fDimStart) / 110.f, 0.f, 1.f) *
							   clamp((Cue.fDimEnd - fMs) / 260.f, 0.f, 1.f);
			const f32_t fFlash = Cue.fFlashWidth > 0.f ? max(0.f, 1.f - abs(fMs - Cue.fFlashTime) / Cue.fFlashWidth) : 0.f;
			const f32_t fAlpha = max(Cue.fDarkness * fDim, .65f * fFlash);

			if (fAlpha > 0.f)
			{
				const float4_t vTint{fFlash, fFlash, .06f + .94f * fFlash, fAlpha * fVisibility};
				Draws.push_back({{}, {0, 0, 1280, 720}, {0, 0, 1, 1}, vTint, VTXTEX_PASS::COLOR, true, true});
			}

			break;
		}
	}

	// 훈련장 바닥을 먼저 어둡게 한다. 다른 플레이어의 각성으로 내 화면을 덮지 않는다.
	if (bLocal && (strID == "ghostblade.h" || strID == "ghostblade.alt"))
	{
		const bool_t bAlt = strID == "ghostblade.alt";
		const f32_t fIn = clamp((fProgress - (bAlt ? .1f : 0.f)) / (bAlt ? .08f : .18f), 0.f, 1.f);
		const f32_t fOut = clamp((1.f - fProgress) / (bAlt ? .11f : .25f), 0.f, 1.f);
		const f32_t fAlpha = (bAlt ? .83f : .64f) * fIn * fOut * fVisibility;
		const f32_t fBlue = bAlt ? clamp(1.8f - abs(fProgress - .24f) * 28.f, 0.f, 1.f) : 0.f;
		const float4_t vColor{.01f + .03f * fBlue, .015f + .19f * fBlue, .04f + .47f * fBlue, fAlpha};
		Draws.push_back({{}, {0, 0, 1280, 720}, {0, 0, 1, 1}, vColor,
						 VTXTEX_PASS::COLOR, true, true});
	}

	// 각성 전신의 피벗을 고정 배경의 원점과 맞춘다. 다른 시점에서는 실제 표적 위에 남긴다.
	const bool_t bTransformed = bLocal && strID == "ghostblade.alt" && Sample->bAtTarget && Sample->iTimeMs < 6582;

	// 유성락과 각성기는 시전자 발에서 시작해 표적 발로 기준점이 바뀐다.
	const f32_t fFeetX = 65.f + 50.f * static_cast<f32_t>(Sample->bAtTarget ? Cast.x : Cast.originX);
	const f32_t fFeetY = 265.f + 30.f * static_cast<f32_t>(Sample->bAtTarget ? Cast.y : Cast.originY);
	const auto vTravel = Get_CastTravel(Cast);

	for (size_t i = 0; i < Sample->Draws.size(); ++i)
	{
		const auto& Layer = Sample->Draws[i];

		if (Layer.canvas && !bLocal)
		{
			continue;
		}

		auto& Draw = Draws.emplace_back(Layer);
		Draw.color.w *= fVisibility;

		if (Layer.canvas)
		{
			continue;
		}

		if (Cast.facing < 0)
		{
			Draw.rect.x = -Draw.rect.x - Draw.rect.w;
			Draw.uv.x += Draw.uv.z;
			Draw.uv.z = -Draw.uv.z;
			Draw.rotation = -Draw.rotation;
		}

		Draw.canvas = bTransformed;
		Draw.rect.x += bTransformed ? 640.f : fFeetX;
		Draw.rect.y += bTransformed ? 360.f + 80.f * 4.f / 3.f : fFeetY;

		if (!Sample->Travel.empty())
		{
			Draw.rect.x += vTravel.x * Sample->Travel[i];
			Draw.rect.y += vTravel.y * Sample->Travel[i];
		}
	}

	return true;
}

NS_END
