#include "Effect_Breaker.h"
#include "Effect_Vanitas.h"
#include "Effect_Venus.h"
#include "SpriteAnimation.h"
#include "GameInstance.h"

NS_BEGIN(Client)

static constexpr f32_t TickMs = 1000.f / Shared::TICKS_PER_SECOND;

// 피격·전조·고정 컷인과 시전 이펙트가 같은 연출 규칙을 쓴다. 호출자가 선택한 프레임과 좌표계는 유지한다.
static void Append_EffectFrame(vector<FIELD_VISUAL>& draws, const EFFECT_CLIP& clip, Engine::SPRITE_RECT rect,
							   const Engine::float4_t& uv, f32_t alpha, f32_t seconds, bool_t canvas, bool_t ground)
{
	// 판단 1. 매번 발생 후 경과 시간에서 직접 평가한다. 늦게 표시하거나 숨겨도 소리나 서버 시전 시계는 계속 진행한다.
	const auto sample = DnfTools::SampleEffectStyle(clip.Style, seconds, clip.fDuration);

	if (!sample.visible || sample.opacity <= 0.f)
	{
		return;
	}

	// 기준점은 원래 그림의 중심이다. 커진 폭과 높이의 절반만큼 왼쪽 위를 되돌린 뒤 위치·속도 오프셋을 더한다.
	const f32_t width = rect.w * sample.scaleX;
	const f32_t height = rect.h * sample.scaleY;
	rect.x += (rect.w - width) * .5f + sample.x;
	rect.y += (rect.h - height) * .5f + sample.y;
	rect.w = width;
	rect.h = height;

	// 셰이더가 원본 픽셀에 RGB를 곱한다. sample.opacity에는 이미 색상의 알파와 소멸 비율이 포함되어 있다.
	const auto& color = clip.Style.color;
	draws.push_back({clip.strTexture,
					 rect,
					 uv,
					 {color[0], color[1], color[2], alpha * sample.opacity},
					 clip.ePass,
					 canvas,
					 ground,
					 sample.rotation});
}

// 한 프레임에 보스 전조와 시전을 모두 평가한 뒤, 더 이상 등장하지 않는 소리만 중단한다.
void CEffect::Evaluate(const Shared::S2C_STATE& state, f32_t remainder, vector<FIELD_VISUAL>& draws)
{
	m_Active.clear();
	Update_SkillSounds(state.tick);

	const bool_t bVanitas = CEffect_Vanitas::Is_Active(state) && state.phase == "battle";

	if (!bVanitas)
	{
		m_VanitasSound.reset();
	}

	for (const auto& cue : state.bossCues)
	{
		f32_t elapsed = 0;

		// 배치가 있는 관문은 시각과 범위를 전용 평가기가 결정한다. 거울 위에 공통 공격 원을 중복하지 않는다.
		if (state.map == "harbor" || (state.paradox && state.paradox->gate && cue.patternId.starts_with("paradox.")) ||
			CEffect_Venus::Get_Phase(cue, state.venus.gate) || !Boss_Time(cue, state.tick, remainder, elapsed))
		{
			continue;
		}

		if (bVanitas && (cue.patternId == "vanitas.scatter" || cue.patternId == "vanitas.front"))
		{
			// 전조·착탄 그림은 관문 전용 평가기가 그린다. 여덟 원 중 첫 번째 하나만 소리 시계를 연다.
			if (cue.circleIndex == 0 && (!m_VanitasSound || m_VanitasSound->occurrenceId != cue.occurrenceId ||
				m_VanitasSound->stage != cue.stage))
			{
				m_VanitasSound = cue;
			}

			continue;
		}

		// 관문 장식과 별개로 각 원에 서버가 지정한 시트를 한 번만 붙인다.
		// sink도 적중 시 boss.wave를 받으므로 tide의 boss.impact를 덧씌우지 않는다.
		const bool_t bGate = state.venus.gate != 0;
		const bool_t bImpact = cue.stage == "impact";

		if (!bGate || state.phase == "battle")
		{
			const f32_t fX = 65.f + 50.f * cue.x, fY = 265.f + 30.f * cue.y;
			const f32_t fHalfWidth = 50.f * f32_t(cue.radius);
			const f32_t fHalfHeight = (bImpact ? 43.f : 30.f) * f32_t(cue.radius);
			const f32_t fOpacity = bGate ? (bImpact ? .78f : .34f) : (bImpact ? .92f : .63f);
			const size_t iFirst = draws.size();

			Clip(draws, cue.effectId, {fX - fHalfWidth, fY - fHalfHeight, 2 * fHalfWidth, 2 * fHalfHeight},
				 fOpacity, elapsed, false, !bImpact);

			// 송신된 boss.halo는 가산 합성이다. 관문에서 별자리·경고 원이 묻히지 않게 RGB도 줄인다.
			if (bGate && draws.size() > iFirst && draws.back().pass == VTXTEX_PASS::ADDITIVE)
			{
				auto& vColor = draws.back().color;
				vColor.x *= vColor.w;
				vColor.y *= vColor.w;
				vColor.z *= vColor.w;
			}
		}

		// 미카엘라의 저작 트랙은 해당 전투에서만 재생한다. 관문은 같은 패턴 ID를 쓰지만 음원이 다르다.
		if (!bGate && state.phase == "battle" && cue.circleIndex == 0 && state.tick >= cue.startTick)
		{
			const auto offset = m_PatternStart.find(cue.sequenceId);

			if (offset != m_PatternStart.end())
			{
				Sounds(cue.sequenceId, cue.occurrenceId,
					   offset->second + f32_t(state.tick - cue.startTick) + remainder);
			}
		}
	}

	Update_BossSounds(state, remainder);

	if (m_VanitasSound)
	{
		const auto& Cue = *m_VanitasSound;
		const auto iStart = Cue.stage == "impact" ? Cue.hitTick : Cue.startTick;

		if (state.tick >= iStart && state.tick - iStart < 40)
		{
			Sounds(Cue.effectId, Cue.occurrenceId, f32_t(state.tick - iStart) + remainder);
		}
	}

	Update_HandlingSwords(state);

	for (const auto& cast : state.casts)
	{
		Cast(draws, state, cast, remainder);
	}

	// W의 8틱이 끝나도 E로 깨뜨릴 수 있는 동안은 실제로 떨어졌던 위치에 남긴다.
	for (auto it = m_Barrels.begin(); it != m_Barrels.end();)
	{
		const auto& barrel = it->second;
		const auto until = barrel.burst ? *barrel.burst + 8 : barrel.start + g_iBarrelTicks;
		const auto owner = find_if(state.players.begin(), state.players.end(),
								   [&](const auto& actor) { return actor.id == it->first && actor.hp > 0; });

		if (state.tick < barrel.start || state.tick >= until || owner == state.players.end())
		{
			it = m_Barrels.erase(it);
			continue;
		}

		if (!barrel.burst && state.tick >= barrel.start + 8)
		{
			const f32_t fade = clamp((f32_t(until - state.tick) - remainder) / 4.f, 0.f, 1.f);
			const auto style = m_SkillStyle.empty() ? SKILL_EFFECT_STYLE{} : m_SkillStyle.front();

			Draw_BreakerBarrel(draws, barrel.position, style.fSize, fade * style.fOpacity, .28f);
		}

		++it;
	}

	for (const auto& key : m_Playing)
	{
		if (find(m_Active.begin(), m_Active.end(), key) == m_Active.end())
		{
			Engine::CGameInstance::Get().Stop_Sound(key);
		}
	}

	// 이번 목록이 다음 표본의 비교 기준이 된다. 문자열 전체를 복사하지 않고 버퍼만 맞바꾼다.
	m_Playing.swap(m_Active);
}

void CEffect::Stop()
{
	for (const auto& key : m_Playing)
	{
		Engine::CGameInstance::Get().Stop_Sound(key);
	}

	m_Playing.clear();
	m_Active.clear();
	Clear_SkillSounds();
	m_Barrels.clear();
	m_HandlingStarts.clear();
	m_VanitasSound.reset();
	m_BossSounds.clear();
	m_LastBoss.reset();
}

void CEffect::Update_BossSounds(const Shared::S2C_STATE& State, f32_t fExtraTicks)
{
	const auto Boss = find_if(State.enemies.begin(), State.enemies.end(),
							  [](const auto& Actor) { return Actor.kind == "warden" && Actor.hp > 0; });

	// 항구와 미궁 상층은 패턴 ID 자체가 보스와 동작을 구분한다.
	const bool_t bUpperFloor = State.paradox && Shared::Paradox_Floor(State.paradox->gate) >= 2;
	const bool_t bEncounter = bUpperFloor || State.map == "harbor";

	if (!m_bSound || State.phase != "battle" || Boss == State.enemies.end())
	{
		m_BossSounds.clear();
		m_LastBoss.reset();
		return;
	}

	const bool_t bVanitas = CEffect_Vanitas::Is_Active(State);
	const uint8_t iGate = bUpperFloor ? State.paradox->gate : (bVanitas ? 5 : State.venus.gate);

	if (!m_LastBoss || m_LastBoss->strID != Boss->id || iGate != m_LastBoss->iGate)
	{
		m_BossSounds.clear();
		m_LastBoss = BOSS_POSITION{Boss->id, Boss->x, Boss->y, iGate};
	}

	// 원의 개수와 렌더링 횟수가 달라도 한 발생·역할당 채널 하나만 연다.
	// 같은 단계 도중 HP가 경계를 넘어가도 이미 울리던 음원을 처음부터 다시 틀지 않는다.
	const auto Queue = [&](const string& strOccurrence, const string& strRole, uint64_t iStart, uint8_t iPhase = 0)
	{
		for (const auto& Sound : m_BossSounds)
		{
			if (Sound.strOccurrence == strOccurrence && Sound.strRole == strRole && Sound.iStart == iStart)
			{
				return;
			}
		}

		string strLook = "michaela";

		if (bVanitas)
		{
			strLook = "vanitas";
		}
		else if (iGate == 1 || iGate == 2)
		{
			strLook = iGate == 1 ? "sereina" : "ludis";
		}
		else if (iGate == 3)
		{
			strLook = "venus" + to_string(iPhase ? iPhase : 1 + CSpriteAsset::Venus_PhaseIndex(Boss->hp, Boss->maxHp, 4));
		}

		const string strAction = bEncounter ? "boss." + strRole : "boss." + strLook + "." + strRole;

		if (m_Actions.contains(strAction))
		{
			m_BossSounds.push_back({strAction, strOccurrence, strRole, iStart});
		}
	};

	for (const auto& Cue : State.bossCues)
	{
		f32_t fElapsed{};

		if (Cue.circleIndex != 0 || Cue.effectId == "venus.bind" || Cue.effectId == "venus.shatter" ||
			!Boss_Time(Cue, State.tick, fExtraTicks, fElapsed))
		{
			continue;
		}

		if (bEncounter)
		{
			Queue(Cue.occurrenceId, Cue.patternId + "." + Cue.stage,
				  Cue.stage == "impact" ? Cue.hitTick : Cue.startTick);
		}
		else if (bVanitas && Cue.patternId == "vanitas.scatter" && Cue.stage == "telegraph")
		{
			Queue(Cue.occurrenceId, "scatter.prepare", Cue.startTick);
			Queue(Cue.occurrenceId, "scatter.cast", Cue.startTick);
		}
		else if (!bVanitas && (Cue.patternId == "tide" || Cue.patternId == "sink") &&
				 (iGate != 0 || Cue.stage == "impact"))
		{
			Queue(Cue.occurrenceId, Cue.patternId + "." + Cue.stage,
				  Cue.stage == "impact" ? Cue.hitTick : Cue.startTick, CEffect_Venus::Get_Phase(Cue, iGate));
		}
	}

	// 관문 패턴의 적중 자세도 판정이 끝날 때까지 매 틱 strike로 온다. 그 구간은 위의 패턴 음원만 쓴다.
	// 평타는 첫 표본에서만 시작하고, 같은 자세가 남아 있는 동안에는 새 발생 ID를 만들지 않는다.
	const bool_t bStriking = State.bossAction == "strike";
	if (!bEncounter && !bVanitas && bStriking && !m_LastBoss->bStriking && (!iGate || State.bossCues.empty()))
	{
		Queue(Boss->id + "/" + to_string(State.tick), "strike", State.tick);
	}

	m_LastBoss->bStriking = bStriking;

	// 보간 화면마다 발소리를 내지 않는다. 실제 좌표가 바뀐 표본에서 보행 음원이 있는 외형만 선택한다.
	if (!bEncounter && iGate == 3 && (m_LastBoss->x != Boss->x || m_LastBoss->y != Boss->y))
	{
		Queue(Boss->id + "/" + to_string(State.tick), "step", State.tick);
	}

	m_LastBoss->x = Boss->x;
	m_LastBoss->y = Boss->y;
	erase_if(m_BossSounds, [&](const BOSS_SOUND& Sound)
	{
		return State.tick < Sound.iStart || State.tick - Sound.iStart >= 120;
	});

	for (auto& Sound : m_BossSounds)
	{
		// 보간이 다음 패킷보다 앞서도 이미 지나간 시작·종료 경계를 다시 밟지 않는다.
		Sound.fSampleTick = max(Sound.fSampleTick, f32_t(State.tick - Sound.iStart) + fExtraTicks);
		Sounds(Sound.strAction, Sound.strOccurrence, Sound.fSampleTick);
	}
}

bool_t CEffect::Is_Visible(const Engine::SPRITE_RECT& Rect, const Engine::SPRITE_RECT& Bounds, f32_t rotation)
{
	// 판단 1. 회전한 폭과 높이를 두 화면 축에 투영한다. 원래 사각형이 화면 밖이어도 회전한 모서리가 보일 수 있다.
	// 이 외접 사각형은 제출 여부에만 쓴다. 그릴 때의 크기와 중심, 서버의 판정 영역은 변경하지 않는다.
	if (rotation != 0.f)
	{
		const f32_t c = abs(cos(rotation));
		const f32_t s = abs(sin(rotation));
		const f32_t halfWidth = (Rect.w * c + Rect.h * s) * .5f;
		const f32_t halfHeight = (Rect.w * s + Rect.h * c) * .5f;
		const f32_t x = Rect.x + Rect.w * .5f;
		const f32_t y = Rect.y + Rect.h * .5f;

		return x - halfWidth < Bounds.x + Bounds.w && x + halfWidth > Bounds.x &&
			   y - halfHeight < Bounds.y + Bounds.h && y + halfHeight > Bounds.y;
	}

	return Rect.x < Bounds.x + Bounds.w && Rect.x + Rect.w > Bounds.x && Rect.y < Bounds.y + Bounds.h &&
		   Rect.y + Rect.h > Bounds.y;
}

bool_t CEffect::Boss_Time(const Shared::STATE_BOSS_CUE& cue, uint64_t tick, f32_t remainder, f32_t& elapsed)
{
	const bool_t impact = cue.stage == "impact";

	if (!impact && cue.stage != "telegraph")
	{
		return false;
	}

	// 판단 1. 적중 틱은 전조의 끝이자 충격의 시작이다. 같은 틱에 두 장이 겹치지 않게 한다.
	const auto start = impact ? cue.hitTick : cue.startTick;
	const auto end = impact ? cue.endTick : cue.hitTick;

	if (tick < start || tick >= end)
	{
		return false;
	}

	elapsed = f32_t(tick - start) + min(clamp(remainder, 0.f, 1.99f), f32_t(end - tick));

	return true;
}

// 경고와 피격은 클립에 기록된 초당 프레임 수를 사용한다. 서버의 한 틱은 1/20초이므로
// 경과 틱을 초로 환산해 첫 프레임부터 읽고, 그림이 먼저 끝나면 마지막 프레임을 유지한다.
void CEffect::Clip(vector<FIELD_VISUAL>& draws, const string& id, Engine::SPRITE_RECT rect, f32_t alpha, f32_t ticks,
				   bool_t canvas, bool_t ground) const
{
	if (alpha <= 0)
	{
		return;
	}

	const auto found = m_Clips.find(id);

	if (found == m_Clips.end())
	{
		return;
	}

	const auto& clip = found->second;
	const f32_t fFrame = ticks * clip.fFramesPerSecond / Shared::TICKS_PER_SECOND;
	const size_t frame = Engine::CSpriteAnimation::Sample_Frame(fFrame, clip.Frames.size(),
															   Engine::SPRITE_PLAYBACK::HOLD_LAST);

	Append_EffectFrame(draws, clip, rect, clip.Frames[frame].vNormal, alpha, ticks / Shared::TICKS_PER_SECOND, canvas,
					   ground);
}

size_t CEffect::Clip_Count() const
{
	return m_Clips.size();
}

// 스킬은 시전 전체 길이에 맞춰 모든 프레임을 재생한다. 같은 표본을 두 번 그리더라도
// 커서를 따로 전진시키지 않으므로 시전자의 동작과 이펙트가 같은 진행률을 유지한다.
void CEffect::Combat_Clip(vector<FIELD_VISUAL>& draws, const string& id, f32_t x, f32_t y, f32_t scale, f32_t alpha,
						  f32_t progress, bool_t mirror) const
{
	if (alpha <= 0)
	{
		return;
	}

	const auto found = m_Clips.find(id);

	if (found == m_Clips.end())
	{
		return;
	}

	const auto& clip = found->second;
	const f32_t width = (clip.vNativeExtent.x > 0 ? clip.vNativeExtent.x * 4 / 3 : 140) * scale;
	const f32_t height = (clip.vNativeExtent.y > 0 ? clip.vNativeExtent.y * 4 / 3 : 140) * scale;

	// 시전 속도에 따라 원본 재생도 늘어나므로 위치·회전과 UV를 같은 클립 시각에서 구한다.
	const f32_t normalized = clamp(progress, 0.f, 1.f);
	const size_t frame = Engine::CSpriteAnimation::Sample_Progress(normalized, clip.Frames.size());
	const auto& Frame = clip.Frames[frame];

	Append_EffectFrame(draws, clip, {x - width * .5f, y - height * .5f, width, height},
					   mirror ? Frame.vMirrored : Frame.vNormal, alpha, normalized * clip.fDuration, false, false);
}

void CEffect::Play_SkillSounds(const string& strAction, const string& strOccurrence,
							   f32_t fElapsedTicks, f32_t fTotalTicks, uint64_t iWorldTick)
{
	if (!m_bSound || fTotalTicks <= 0.f)
	{
		return;
	}

	const auto Track = m_SkillSounds.find(strAction);
	// 원본 시연 키와 문서 키가 다르더라도 직접 배치한 Sound 박스가 우선한다.
	string strDocument = strAction;
	if (const auto iPractice = strDocument.find(".practice."); iPractice != string::npos)
	{
		strDocument.erase(iPractice, string_view(".practice").size());
		if (strDocument == "breaker.ctrl")
		{
			strDocument = "breaker.awakening";
		}
		else if (strDocument == "breaker.alt")
		{
			strDocument = "breaker.neo";
		}
	}
	const auto Authored = m_Actions.find(strDocument);

	// 직접 추가한 도달 가능한 음원을 우선한다. 8틱 시전의 15틱 큐는 재생 기회가 없다.
	if (Track == m_SkillSounds.end() || (Authored != m_Actions.end() &&
		any_of(Authored->second.begin(), Authored->second.end(), [fTotalTicks](const ACTION_CUE& Cue)
		{
			return Cue.eKind == CUE_KIND::SOUND && Cue.fStartTick < fTotalTicks;
		})))
	{
		Sounds(strDocument, strOccurrence, fElapsedTicks);
		return;
	}

	const auto& Clips = Track->second;
	const f32_t fGain = .35f / sqrtf(max(1.f, static_cast<f32_t>(Clips.size()) / 3.f));

	for (size_t i = 0; i < Clips.size(); ++i)
	{
		const auto& Sound = Clips[i];
		const f32_t fOffsetMs = (fElapsedTicks - fTotalTicks * Sound.fStartRatio) * TickMs;

		if (fOffsetMs < 0.f || fOffsetMs >= Sound.fDurationMs)
		{
			continue;
		}

		const auto Key = CSpriteAsset::To_Wide("skill/" + strOccurrence + "/" + to_string(i));

		if (m_SkillEnds.contains(Key))
		{
			continue;
		}

		const f32_t fRemainingMs = Sound.fDurationMs - fOffsetMs;

		// 늦게 받은 패킷은 지난 구간을 건너뛴다. 시작한 원음은 시전이 사라져도 끝까지 둔다.
		if (S_OK == CGameInstance::Get().Play_Sound(Key, Sound.strPath, fOffsetMs, fRemainingMs, fGain))
		{
			// 짧은 음원이 먼저 끝나도 같은 시전의 마지막 표본까지 키를 보관한다.
			const f32_t fKeepTicks = max(fTotalTicks - fElapsedTicks, fRemainingMs / TickMs);

			m_SkillEnds.emplace(Key, iWorldTick + 1 + static_cast<uint64_t>(ceilf(fKeepTicks)));
		}
	}
}

void CEffect::Update_SkillSounds(uint64_t iWorldTick)
{
	for (auto it = m_SkillEnds.begin(); it != m_SkillEnds.end();)
	{
		if (iWorldTick >= it->second)
		{
			CGameInstance::Get().Stop_Sound(it->first);
			it = m_SkillEnds.erase(it);
		}
		else
		{
			++it;
		}
	}
}

void CEffect::Clear_SkillSounds()
{
	for (const auto& Sound : m_SkillEnds)
	{
		CGameInstance::Get().Stop_Sound(Sound.first);
	}

	m_SkillEnds.clear();
}

void CEffect::Sounds(const string& sequence, const string& occurrence, f32_t tick)
{
	// 편집기에서 시간을 앞뒤로 옮길 때 실제 플레이 중인 사운드 채널을 건드리지 않는다.
	if (!m_bSound)
	{
		return;
	}

	const auto take = m_Actions.find(sequence);

	if (take == m_Actions.end())
	{
		return;
	}

	for (const auto& cue : take->second)
	{
		if (cue.eKind != CUE_KIND::SOUND || tick < cue.fStartTick || tick >= cue.fEndTick)
		{
			continue;
		}

		const auto key = CSpriteAsset::To_Wide(occurrence + "/" + cue.strID);

		if (find(m_Active.begin(), m_Active.end(), key) != m_Active.end())
		{
			continue;
		}

		m_Active.push_back(key);

		if (find(m_Playing.begin(), m_Playing.end(), key) == m_Playing.end())
		{
			// 보스의 전조와 적중은 원음의 꼬리가 겹친다. 일반 시퀀서의 기존 음량은 유지한다.
			const bool_t bBoss = sequence.starts_with("boss.") || sequence.starts_with("michaela.") ||
								 sequence.starts_with("vanitas.");
			const f32_t fGain = sequence == "boss.venus2.step" ? .18f : (bBoss ? .4f : 1.f);
			Engine::CGameInstance::Get().Play_Sound(key, (m_Root / L"Resource" / cue.strAsset).wstring(),
													(tick - cue.fStartTick) * TickMs, (cue.fEndTick - tick) * TickMs,
													fGain);
		}
	}
}

NS_END
