#include "Effect.h"
#include "PlayerJob.h"

NS_BEGIN(Client)

static constexpr uint64_t g_iHandlingTicks = 30 * Shared::TICKS_PER_SECOND;
// 발사 간격은 40ms, 상승 250ms와 낙하·착탄 450ms를 마지막 검까지 유지한다.
static constexpr f32_t g_fStagger = .8f;
static constexpr f32_t g_fRiseTicks = 5.f;
static constexpr uint64_t g_iVolleyTicks = 18;
static constexpr f32_t g_fSwordScale = 2.f * g_iCanvasSizeY / 1080.f;
static constexpr uint8_t g_iWeaponMaster = static_cast<uint8_t>(PLAYER_JOB::WEAPON_MASTER);

void CEffect::Update_HandlingSwords(const Shared::S2C_STATE& State)
{
	if (!m_bHandlingAtlas || State.phase != "battle" || State.map == "arena")
	{
		m_HandlingStarts.clear();
		return;
	}

	for (const auto& Cast : State.casts)
	{
		if (Cast.job != g_iWeaponMaster || Cast.total <= 0 || Cast.left <= 0 || Cast.left > Cast.total)
		{
			continue;
		}

		const auto iAge = static_cast<uint64_t>(Cast.total - Cast.left);
		const auto iStart = State.tick >= iAge ? State.tick - iAge : 0;

		if (Cast.skill == AltSlot)
		{
			if (!Cast.effectId || *Cast.effectId == "weaponmaster.alt")
			{
				auto& Swords = m_HandlingStarts[Cast.id];

				if (Swords.iStart != iStart)
				{
					Swords = {iStart, {}};
				}
			}

			continue;
		}

		const auto It = m_HandlingStarts.find(Cast.id);

		if (It == m_HandlingStarts.end() || iStart <= It->second.iStart || iAge >= g_iVolleyTicks)
		{
			continue;
		}

		// 같은 슬롯의 연속 공격은 서버에서 직전 시전을 교체한다. 이미 보낸 검은 원래 표적까지 떨어진다.
		auto& Volleys = It->second.Volleys;

		if (Volleys.empty() || Volleys.back().iStart < iStart)
		{
			const float2_t vOrigin{65.f + 50.f * f32_t(Cast.originX), 265.f + 30.f * f32_t(Cast.originY)};
			const float2_t vTarget{65.f + 50.f * f32_t(Cast.x), 265.f + 30.f * f32_t(Cast.y)};
			Volleys.push_back({iStart, vOrigin, vTarget, Cast.facing});
		}
	}

	erase_if(m_HandlingStarts, [&](auto& Entry)
	{
		const auto& Swords = Entry.second;

		return State.tick < Swords.iStart || State.tick - Swords.iStart >= g_iHandlingTicks ||
			   none_of(State.players.begin(), State.players.end(), [&](const auto& Player)
			   {
				   return Player.id == Entry.first && Player.slot == g_iWeaponMaster && Player.hp > 0;
			   });
	});

	for (auto& [strID, Swords] : m_HandlingStarts)
	{
		erase_if(Swords.Volleys, [&](const SWORD_VOLLEY& Volley)
		{
			return State.tick < Volley.iStart || State.tick - Volley.iStart >= g_iVolleyTicks;
		});
	}
}

void CEffect::Draw_HandlingSwords(
	vector<FIELD_VISUAL>& Draws,
	const Shared::S2C_STATE& State,
	const Shared::STATE_ACTOR& Actor,
	float2_t vFeet,
	f32_t fExtraTicks) const
{
	const auto It = m_HandlingStarts.find(Actor.id);

	if (It == m_HandlingStarts.end())
	{
		return;
	}

	const auto& Swords = It->second;
	const f32_t fAge = static_cast<f32_t>(State.tick - Swords.iStart) + fExtraTicks;
	const f32_t fAlpha = clamp((g_iHandlingTicks - fAge) / 8.f, 0.f, 1.f) *
						 (!State.warnings.empty() ? .38f : State.me == Actor.id ? 1.f : .58f);

	// 검은 일반 알파, 궤적과 충격은 가산 합성이다. 가산 패스는 RGB에 밝기를 직접 적용한다.
	const auto Add = [&](SPRITE_RECT Cell, float2_t vAnchor, float2_t vPivot, f32_t fScale,
						 f32_t fOpacity, bool_t bFlip, bool_t bLight, bool_t bGround, f32_t fAngle = 0.f)
	{
		const f32_t fAmount = fAlpha * fOpacity;

		if (fAmount <= 0.f)
		{
			return;
		}

		const f32_t fX = bFlip ? Cell.w - vPivot.x : vPivot.x;
		const SPRITE_RECT Rect{vAnchor.x - fX * fScale, vAnchor.y - vPivot.y * fScale,
							   Cell.w * fScale, Cell.h * fScale};
		const auto vUV = CSprite::Atlas_UV(Cell, {1920, 832}, bFlip);
		const f32_t fLight = bLight ? fAmount : 1.f;
		Draws.push_back({"effect/weaponmaster/handling", Rect, vUV, {fLight, fLight, fLight, fAmount},
						 bLight ? VTXTEX_PASS::ADDITIVE : VTXTEX_PASS::ALPHA_BLEND, false, bGround, fAngle});
	};

	// 다섯 장의 공통 원점이 등 쪽이다. 본체와 같은 보간 발 좌표를 써서 방향 전환 중에도 붙어 있게 한다.
	const f32_t fLast = Swords.Volleys.empty() ? 100.f :
		static_cast<f32_t>(State.tick - Swords.Volleys.back().iStart) + fExtraTicks;

	for (int i = 4; i >= 0; --i)
	{
		const f32_t fIn = clamp((fAge - 7.f - i * 1.3f) / 3.f, 0.f, 1.f);
		const f32_t fLaunch = fLast - i * g_fStagger;
		const f32_t fReturn = fLaunch < 0.f ? 1.f : clamp((fLaunch - 8.f) / 3.f, 0.f, 1.f);

		Add({144.f * i, 0, 144, 208}, vFeet, {142, 254}, g_fSwordScale, fIn * fReturn, Actor.facing < 0, false, true);
	}

	if (fLast < 6.f)
	{
		Add({128.f * floorf(fLast), 216, 128, 200}, vFeet, {102, 255}, g_fSwordScale, .9f, Actor.facing < 0, true, true);
	}

	for (const auto& Volley : Swords.Volleys)
	{
		const f32_t fElapsed = static_cast<f32_t>(State.tick - Volley.iStart) + fExtraTicks;

		for (int i = 0; i < 5; ++i)
		{
			const f32_t fLaunch = fElapsed - i * g_fStagger;

			if (fLaunch < 0.f || fLaunch >= g_fRiseTicks + 9.f)
			{
				continue;
			}

			if (fLaunch < g_fRiseTicks)
			{
				// 대기 검과 같은 셀·발 원점에서 출발한다. 공격 뒤 방향을 바꿔도 이미 뜬 검의 경로는 유지한다.
				const f32_t fSide = Volley.iFacing < 0 ? -1.f : 1.f;
				const f32_t fRise = fLaunch / g_fRiseTicks;
				const f32_t fTurn = min(1.f, fRise * 2.f);
				const f32_t fFade = min(1.f, (1.f - fRise) * 4.f);
				const float2_t vBlade{
					Volley.vOrigin.x - fSide * (115.f + i * 18.f) * fRise,
					Volley.vOrigin.y - (145.f + 225.f * fRise) * fRise};
				const f32_t fAngle = fSide * fTurn * (.12f + .32f * i);

				Add({144.f * i, 0, 144, 208}, vBlade, {142, 254}, g_fSwordScale,
					fFade, fSide < 0, false, true, fAngle);

				// 원본 발사광은 칼자루 뒤를 따라가다가 화면 위에서 소멸한다.
				const float2_t vTrail{vBlade.x + fSide * 20.f * fRise, vBlade.y + 80.f * fRise};
				Add({128.f * (1.f + floorf(fRise * 4.f)), 216, 128, 200}, vTrail,
					{102, 255}, g_fSwordScale, .68f * fTurn * fFade, fSide < 0, true, true);
				continue;
			}

			// 낙하의 마지막 위치는 표적 발밑이다. 칼끝을 바닥에 고정한 채 착탄광만 소멸시킨다.
			const f32_t fTime = fLaunch - g_fRiseTicks;
			const float2_t vGround{Volley.vTarget.x + (i - 2) * 34.f * Volley.iFacing,
								   Volley.vTarget.y + (i % 2 ? 8.f : -5.f)};
			const f32_t fFall = min(1.f, fTime / 3.f);
			const float2_t vTip{vGround.x, vGround.y - (1.f - fFall * fFall) * 415.f};
			const f32_t fOut = clamp((9.f - fTime) / 3.f, 0.f, 1.f);

			Add({800.f + 32.f * floorf(fTime / 1.5f), 0, 32, 376}, vTip, {16, 370}, 1.25f, fOut, false, true, false);

			if (fTime >= 3.f)
			{
				const f32_t fFrame = floorf(fTime - 3.f);

				Add({992.f + 144.f * min(fFrame, 4.f), 0, 144, 656}, vGround, {72, 650}, .77f, .48f * fOut, false, true, false);
				Add({140.f * fFrame, 416, 140, 160}, vGround, {70, 137}, 1.5f, fOut, i % 2 == 0, true, false);
				Add({320.f * fFrame, 672, 320, 148}, vGround, {10, 131}, 1.03f, fOut, i % 2 == 0, true, false);
			}

			Add({720, 0, 64, 176}, vTip, {27, 161}, 1.05f, fOut, false, false, false);
		}
	}
}

NS_END
