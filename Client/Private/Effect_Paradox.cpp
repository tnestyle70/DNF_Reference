#include "Effect_Paradox.h"
#include "ParadoxAreas.h"

NS_BEGIN(Client)

using Pass = Engine::VTXTEX_PASS;
using Visuals = vector<FIELD_VISUAL>;
using Point = Engine::float2_t;
using Color = Engine::float4_t;
using Cue = Shared::STATE_BOSS_CUE;
using Shape = Shared::PARADOX_SHAPE;
static constexpr f32_t Pi = 3.14159265f;
static constexpr const char* Folder = "Paradox/Pattern/";

static Color Cell_UV(int iCell, bool_t bFlip = false)
{
	const f32_t u = .25f * (iCell % 4), v = .25f * (iCell / 4);
	return {bFlip ? u + .25f : u, v, bFlip ? -.25f : .25f, .25f};
}

static bool_t Sample(const Cue& Event, uint64_t iTick, f32_t fExtraTicks, f32_t& t)
{
	f32_t fElapsed{};

	if (Event.startTick >= Event.hitTick || Event.hitTick >= Event.endTick ||
		!CEffect::Boss_Time(Event, iTick, fExtraTicks, fElapsed))
	{
		return false;
	}

	const auto iDuration = Event.stage == "impact" ? Event.endTick - Event.hitTick : Event.hitTick - Event.startTick;
	t = clamp(fElapsed / f32_t(iDuration), 0.f, 1.f);
	return true;
}

optional<SPRITE_LAYER> CEffect_Paradox::Body(const Shared::S2C_STATE& State, f32_t fExtraTicks,
	Point vFeet, bool_t bFlip, const CSpriteAsset& Assets)
{
	if (!State.paradox || !State.paradox->gate || State.phase != "battle")
	{
		return nullopt;
	}

	const auto iFloor = Shared::Paradox_Floor(State.paradox->gate);
	const auto Pose = [&](const string& strName, int iFrame) -> optional<SPRITE_LAYER>
	{
		SPRITE_LAYER Body;
		Body.strTexture = Folder + strName + ".png";
		const auto* pFrame = Assets.Pattern_Pose(Body.strTexture);

		if (!pFrame)
		{
			return nullopt;
		}

		Body.Rect = CSprite::Frame_Rect(*pFrame, vFeet, 1.f, bFlip);
		Body.vUV = Cell_UV(iFrame, bFlip);
		return Body;
	};

	for (const auto& Event : State.bossCues)
	{
		f32_t t{};

		if (!Event.patternId.starts_with("paradox.") || !Sample(Event, State.tick, fExtraTicks, t))
		{
			continue;
		}

		// 후속 촉수의 적중 지연이 시전자 동작을 처음으로 되감지 않게 한다.
		const int iFrame = Event.circleIndex ? 15 : (Event.stage == "impact" ? 8 : 0) + min(7, int(t * 8));
		return Pose(Event.patternId.substr(8), iFrame);
	}

	// 서버 전체의 누적 틱과 구별한다. 재접속해도 미궁 제한시간이 지난 만큼만 시트를 읽는다.
	const int iElapsed = int(Shared::PARADOX_TICKS) - int(State.paradox->ticksLeft);

	if (iFloor == 3 && iElapsed >= 0 && iElapsed < 30 && State.bossCues.empty())
	{
		return Pose("disso_nantia.incoming", min(15, int((iElapsed + fExtraTicks) * 16.f / 30.f)));
	}

	return nullopt;
}

static void Draw(Visuals& Out, const char* pName, Point vCenter, f32_t w, f32_t h, f32_t t,
	f32_t fAlpha = 1.f, bool_t bGround = false, f32_t fAngle = 0.f, bool_t bFlip = false)
{
	if (fAlpha <= 0.f || w <= 0.f || h <= 0.f)
	{
		return;
	}

	const auto UV = Cell_UV(clamp(int(t * 16), 0, 15), bFlip);

	Out.push_back({string(Folder) + "fx-" + pName + ".png", {vCenter.x - w * .5f, vCenter.y - h * .5f, w, h},
		UV, {1, 1, 1, fAlpha}, Pass::ALPHA_BLEND, false, bGround, fAngle});
}

static void Mark(Visuals& Out, Point vCenter, f32_t w, f32_t h, Color vColor,
	f32_t fAngle = 0.f, f32_t fStroke = 0.f)
{
	// 전조 시작과 잔광 종료 때는 채움 높이가 0이다. 테두리 등 나머지 연출은 계속 그린다.
	if (vColor.w <= 0.f || w <= 0.f || h <= 0.f)
	{
		return;
	}

	Out.push_back({{}, {vCenter.x - w * .5f, vCenter.y - h * .5f, w, h}, {0, 0, 1, 1}, vColor,
		fStroke > 0.f ? Pass::ELLIPSE : Pass::COLOR, false, true, fAngle, fStroke});
}

static void Draw_Vanitas(Visuals& Out, const Cue& Event, Point vOrigin, f32_t fDir, f32_t t, bool_t bHit)
{
	if (Event.patternId == "vanitas.front")
	{
		const f32_t fWidth = fDir > 0 ? 1240.f - vOrigin.x : vOrigin.x - 40.f;

		for (int i = 0; i < 7; ++i)
		{
			// 1층의 도형 전조와 원본 대원의 폭탄은 그대로 유지하고 미궁 공용 연무를 더한다.
			const Point vMist{vOrigin.x + fDir * fWidth * ((i + .5f) / 7.f),
				vOrigin.y - 90.f - 80.f * t + 85.f * sinf(i * 2.7f)};
			Draw(Out, "mist", vMist, 210, 336, t, bHit ? 1.f - t : .5f * t, !bHit, .3f * fDir, i % 2 != 0);
		}
	}
	else if (Event.patternId == "vanitas.scatter")
	{
		const f32_t fSize = f32_t(100 * Event.radius);
		const Point vPoint{vOrigin.x, vOrigin.y - (bHit ? 35.f : 3.f)};

		Draw(Out, "spark", vPoint, fSize * 1.45f, fSize * (bHit ? 1.3f : .78f),
			bHit ? t : .51f + .21f * t, bHit ? 1.f - t : .54f * t, !bHit);
		if (!Out.empty() && Out.back().key == "Paradox/Pattern/fx-spark.png")
		{
			Out.back().color.x = .15f;
		}
	}
}

static void Draw_Cross(Visuals& Out, Point vCenter, f32_t fRadius, f32_t t, bool_t bHit)
{
	// 서버의 ||dx|-|dy|| ≤ r 에서 한 칸은 가로 50, 세로 30이다. 수직거리를 픽셀로 환산한다.
	const f32_t fAngle = atan2f(30.f, 50.f);
	const f32_t fWidth = 2.f * fRadius * (50.f * 30.f / sqrtf(50.f * 50.f + 30.f * 30.f));
	const f32_t fFade = bHit ? 1.f - t : .36f + .64f * t;

	for (const f32_t fSign : {-1.f, 1.f})
	{
		const f32_t a = fSign * fAngle;
		Mark(Out, vCenter, 2880, fWidth, {.94f, 0, .09f, .38f * fFade}, a);

		for (const f32_t side : {-1.f, 1.f})
		{
			const Point vEdge{vCenter.x - side * sinf(a) * fWidth * .5f, vCenter.y + side * cosf(a) * fWidth * .5f};
			Mark(Out, vEdge, 2880, 2, {1, .08f, .16f, fFade}, a);
		}

		Mark(Out, vCenter, 2880, bHit ? 34.f : 22.f, {1, .01f, .06f, fFade}, a);
		Mark(Out, vCenter, 2880, bHit ? 24.f : 15.f, {.018f, .002f, .019f, fFade}, a);
		Draw(Out, "cross", vCenter, 2800, bHit ? 132.f : 70.f, t, fFade, false, a, fSign < 0);
	}

	if (bHit)
	{
		Draw(Out, "slash3", {vCenter.x, vCenter.y - 63.f}, 270, 376, t, fFade);
	}
}

static void Draw_Frontal(Visuals& Out, const Cue& Event, Point vOrigin, f32_t fDir,
	f32_t fRadius, f32_t t, bool_t bHit)
{
	const f32_t w = fDir > 0 ? 1240.f - vOrigin.x : vOrigin.x - 40.f;
	const f32_t h = 60.f * fRadius;
	const Point vCenter{vOrigin.x + fDir * w * .5f, vOrigin.y};
	const f32_t fFade = bHit ? 1.f - t : .4f + .6f * t;
	const bool_t bFlip = fDir < 0;

	Mark(Out, vCenter, w, h, {1, .025f, .095f, .17f * fFade});
	Mark(Out, vCenter, w, h * (bHit ? 1.f : t), {1, .065f, .125f, .47f * fFade});
	for (const f32_t side : {-1.f, 1.f})
	{
		Mark(Out, {vCenter.x, vCenter.y + side * h * .5f}, w, 2, {1, .6f, .46f, .96f * fFade});
	}

	const Point vStrike{vCenter.x, vCenter.y - 48.f};

	if (Event.patternId == "paradox.florian.spear")
	{
		if (!bHit)
		{
			Draw(Out, "blade", {vOrigin.x + fDir * (42 + 86 * t), vOrigin.y - 108.f},
				84, 206, t, fFade, false, -fDir * Pi * .5f);
		}
		else
		{
			Mark(Out, vCenter, w, 10.f * fFade, {.12f, .85f, 1, fFade});
			Draw(Out, "blade", vStrike, 84, w, t, fFade, false, -fDir * Pi * .5f);
		}
		Draw(Out, "volt", vStrike, w, 160.f, bHit ? t : .7f * t, bHit ? fFade : .72f * t);
	}
	else if (Event.patternId == "paradox.disso_nantia.dash")
	{
		Draw(Out, "dash", vStrike, w, 132, t, fFade, false, 0, bFlip);
		Draw(Out, "cross", vStrike, w, 48, t, fFade, false, 0, bFlip);
		if (bHit)
		{
			Draw(Out, "slash1", {vOrigin.x + fDir * min(w, 300.f), vStrike.y}, 390, 106, t, fFade, false, 0, bFlip);
		}
	}
	else
	{
		Draw(Out, "line", vCenter, w, h, t, fFade, true, 0, bFlip);
		if (bHit)
		{
			Draw(Out, "streak", vStrike, h * 1.5f, w, t, fFade, false, -fDir * Pi * .5f);
			Draw(Out, "last", {vOrigin.x + fDir * 124.f, vOrigin.y - 88.f}, 434, 410, t, fFade, false, 0, bFlip);
		}
	}
}

static void Draw_Circle(Visuals& Out, const Cue& Event, Point vCenter, Point vBoss,
	f32_t fRadius, f32_t t, bool_t bHit)
{
	const f32_t w = 100.f * fRadius, h = 60.f * fRadius;
	const f32_t fFade = bHit ? 1.f - t : .42f + .58f * t;
	const Point vRaised{vCenter.x, vCenter.y - 60.f};

	Out.push_back({{}, {vCenter.x - w * .5f, vCenter.y - h * .5f, w, h}, {0, 0, 1, 1},
		{1, .015f, .095f, .37f * fFade}, Pass::ELLIPSE, false, true});
	Mark(Out, vCenter, w, h, {1, .35f, .31f, fFade}, 0, 3);

	if (Event.patternId == "paradox.florian.sword")
	{
		// 원본 검을 수직으로 세우고 판정 원의 앞뒤에 나누어 놓는다. 검끝이 경계에 닿는 시각이 적중이다.
		Mark(Out, vCenter, w, h, {.1f, .72f, 1, fFade}, 0, 8);
		for (int i = 0; i < 16; ++i)
		{
			const f32_t a = i * Pi / 8 + (bHit ? 1.f + t : t) * .45f;
			const Point vPoint{vCenter.x + w * .5f * cosf(a), vCenter.y + h * .5f * sinf(a)};
			const f32_t fLift = bHit ? 0.f : 115.f * (1.f - t) + 8.f * sinf(t * 8.f + i);
			Draw(Out, "blade", {vPoint.x, vPoint.y - 68.f - fLift}, 55, 136, t, fFade, sinf(a) < 0);
		}
		Draw(Out, "volt", vCenter, w * 1.1f, h, bHit ? t : t * .52f, fFade, !bHit);
	}
	else if (Event.patternId == "paradox.disso_nantia.slash" || Event.patternId == "paradox.nantia.burst")
	{
		const bool_t bBurst = Event.patternId == "paradox.nantia.burst";
		Draw(Out, "slash1", vCenter, w * 1.27f, h, bHit ? t : .3f * (1 - t), fFade, !bHit);

		if (!bHit)
		{
			Draw(Out, bBurst ? "slash3" : "slash2", {vBoss.x, vBoss.y - 74.f},
				bBurst ? 164.f : 270.f, bBurst ? 228.f : 110.f, .5f * (1 - t), fFade);
		}
		else
		{
			Draw(Out, "slash2", vRaised, w * 1.55f, h * 1.12f, t, fFade);
			Draw(Out, "slash3", vRaised, w * .86f, w * 1.18f, t, fFade);
			if (bBurst)
			{
				Draw(Out, "slash3", vRaised, w, w * 1.4f, t, fFade, false, 0, true);
			}
		}
	}
	else if (Event.patternId == "paradox.pius.tentacle")
	{
		Draw(Out, "root", vCenter, w, h, t, fFade, true);
		if (bHit)
		{
			Draw(Out, "tentacle", vRaised, w * 1.45f, h * 1.3f, t, fFade, false, 0, Event.circleIndex == 1);
		}
	}
	else if (Event.patternId == "paradox.pius.ball")
	{
		if (!bHit)
		{
			const Point vOrb{vBoss.x + (vCenter.x - vBoss.x) * t,
				vBoss.y + (vCenter.y - vBoss.y) * t - 188.f * (1 - t) - 88.f * sinf(Pi * t)};
			Draw(Out, "ball", vOrb, 122, 118, t, fFade);
		}
		else
		{
			Draw(Out, "boom", {vCenter.x, vCenter.y - 141.f}, w, 354, t, fFade);
		}
	}
	else
	{
		Draw(Out, "ring", vCenter, w, h, t, fFade, true);
		if (bHit)
		{
			Draw(Out, "circle", vRaised, w * 1.3f, h * 1.21f, t, fFade);
		}
	}
}

void CEffect_Paradox::Evaluate(const Shared::S2C_STATE& State, f32_t fExtraTicks, Visuals& Out)
{
	if (!State.paradox || !State.paradox->gate || State.phase != "battle" || State.enemies.empty())
	{
		return;
	}

	const auto iFloor = Shared::Paradox_Floor(State.paradox->gate);
	const auto& Boss = State.enemies.front();
	const Point vBoss{65.f + 50.f * Boss.x, 265.f + 30.f * Boss.y};
	const f32_t fDir = Boss.facing < 0 ? -1.f : 1.f;

	for (const auto& Event : State.bossCues)
	{
		f32_t t{};

		if (!Sample(Event, State.tick, fExtraTicks, t))
		{
			continue;
		}

		const bool_t bHit = Event.stage == "impact";
		const Point vCenter{65.f + 50.f * Event.x, 265.f + 30.f * Event.y};

		if (iFloor == 1)
		{
			Draw_Vanitas(Out, Event, vCenter, fDir, t, bHit);
			continue;
		}

		if (iFloor == 3 && Event.patternId == "paradox.nantia.change")
		{
			const f32_t fTime = bHit ? .5f + t * .5f : t * .5f;
			Draw(Out, "change", {vCenter.x - 48.f * fDir, vCenter.y - 100.f}, 283, 263,
				fTime, bHit ? 1.f - t * t : t, false, 0, fDir < 0);
			continue;
		}

		const auto* pPattern = Shared::Find_ParadoxPattern(Event.patternId);

		if (!pPattern || pPattern->floor != iFloor || Event.radius <= 0.)
		{
			continue;
		}

		const f32_t fRadius = f32_t(Event.radius);

		switch (pPattern->shape)
		{
		case Shape::CIRCLE:
			Draw_Circle(Out, Event, vCenter, vBoss, fRadius, t, bHit);
			break;
		case Shape::CROSS:
			Draw_Cross(Out, vCenter, fRadius, t, bHit);
			break;
		case Shape::FRONT:
		case Shape::DASH:
			Draw_Frontal(Out, Event, vCenter, fDir, fRadius, t, bHit);
			break;
		}
	}
}

HRESULT CEffect_Paradox::Ready(CSpriteAsset& Assets, uint8_t iGate)
{
	return Assets.Load_PatternSheets(false, iGate);
}

NS_END
