#include "Effect_Harbor.h"
#include "HarborAreas.h"
#include "Sprite.h"

NS_BEGIN(Client)

using Point = Engine::float2_t;
using Color = Engine::float4_t;
using Pass = Engine::VTXTEX_PASS;
using Shape = Shared::HARBOR_SHAPE;
using Cue = Shared::STATE_BOSS_CUE;
using Visuals = vector<FIELD_VISUAL>;

static constexpr f32_t Pi = 3.14159265f;

static Color Cell(int iFrame, bool_t bFlip = false)
{
	const f32_t u = (clamp(iFrame, 0, 15) % 4) * .25f;
	return {bFlip ? u + .25f : u, clamp(iFrame, 0, 15) / 4 * .25f, bFlip ? -.25f : .25f, .25f};
}

static Point Center(const Cue& Event)
{
	return {65.f + 50.f * Event.x, 265.f + 30.f * Event.y};
}

static bool_t Sample(const Cue& Event, uint64_t iTick, f32_t fExtraTicks, f32_t& t)
{
	f32_t fElapsed{};
	if (Event.startTick >= Event.hitTick || Event.hitTick >= Event.endTick ||
		!CEffect::Boss_Time(Event, iTick, fExtraTicks, fElapsed))
	{
		return false;
	}
	const auto iLength = Event.stage == "impact" ? Event.endTick - Event.hitTick : Event.hitTick - Event.startTick;
	t = clamp(fElapsed / f32_t(iLength), 0.f, 1.f);
	return true;
}

const wchar_t* CEffect_Harbor::Title(const Shared::S2C_STATE& State)
{
	return Shared::Harbor_Gate(State) == 2 ? L"비정의 셀게이퍼" : L"왜곡된 욕신, 루브라";
}

SPRITE_LAYER CEffect_Harbor::Body(const Shared::S2C_STATE& State, f32_t fExtraTicks,
	Point vFeet, bool_t bFlip, const CSpriteAsset& Assets)
{
	const string strRoot = Shared::Harbor_Gate(State) == 2 ? "Harbor/selgeiper/" : "Harbor/rubra/";
	SPRITE_LAYER Body;
	Body.strTexture = strRoot + (State.bossAction == "walk" ? "walk.png" : "idle.png");
	int iFrame = int((State.tick % 32 + fExtraTicks) * .5f) % 16;

	// 먼저 시작한 원이 끝나도 뒤따르는 낙하물 때문에 시전 자세를 다시 시작하지 않는다.
	for (const auto& Event : State.bossCues)
	{
		f32_t t{};
		if (!Shared::Find_HarborPattern(Event.patternId) || !Sample(Event, State.tick, fExtraTicks, t))
		{
			continue;
		}

		const bool_t bHit = Event.stage == "impact";
		Body.strTexture = strRoot + Event.patternId.substr(Event.patternId.rfind('.') + 1) + ".png";
		iFrame = Event.circleIndex ? 15 : (bHit ? 8 : 0) + min(7, int(t * 8));
		if (Event.patternId == "harbor.rubra.dive" && !bHit)
		{
			const f32_t u = clamp((t - .66f) * 3.f, 0.f, 1.f);
			vFeet.x += (Center(Event).x - vFeet.x) * u;
			vFeet.y += (Center(Event).y - vFeet.y) * u - 181.f * sinf(Pi * t);
		}
		break;
	}

	if (const auto* pPose = Assets.Pattern_Pose(Body.strTexture))
	{
		Body.Rect = CSprite::Frame_Rect(*pPose, vFeet, 1.f, bFlip);
		Body.vUV = Cell(iFrame, bFlip);
	}
	return Body;
}

struct HarborPaint final
{
	Visuals& Out;
	f32_t t;
	bool_t bHit;
	string strTexture;

	void Sheet(Point p, f32_t w, f32_t h, f32_t a, bool_t bFloor = false, f32_t angle = 0.f, const char* pPath = nullptr) const
	{
		Out.push_back({pPath ? pPath : strTexture, {p.x - w * .5f, p.y - h * .5f, w, h},
			Cell(int(t * 16)), {1, 1, 1, a}, Pass::ALPHA_BLEND, false, bFloor, angle});
	}

	void Box(Point p, f32_t w, f32_t h, Color c, f32_t angle = 0.f) const
	{
		Out.push_back({{}, {p.x - w * .5f, p.y - h * .5f, w, h}, {0, 0, 1, 1}, c,
			Pass::COLOR, false, true, angle});
	}

	void Ring(Point p, f32_t r, Color c, f32_t fStroke = 0.f) const
	{
		Out.push_back({{}, {p.x - r, p.y - r * .6f, r * 2, r * 1.2f}, {0, 0, 1, 1}, c,
			Pass::ELLIPSE, false, true, 0.f, fStroke});
	}
};

// 축별 픽셀 간격이 다른 격자에서 X의 수직 폭은 서버의 |dx|-|dy| 허용 오차에 맞춘다.
static void Stripe(const HarborPaint& d, Point p, f32_t radius, bool_t bCross, bool_t bGreen, bool_t bLink)
{
	const f32_t a = d.bHit ? 1.f - d.t : .38f + .62f * d.t;
	const f32_t width = radius * (bCross ? 1500.f / hypotf(50.f, 30.f) : 30.f);
	for (int i = 0; i < (bCross ? 2 : 1); ++i)
	{
		const f32_t angle = bCross ? atan2f(i ? -30.f : 30.f, 50.f) : 0.f;
		d.Box(p, 3096, 2 * width, {.95f, .01f, .13f, .31f * a}, angle);
		for (f32_t sign : {-1.f, 1.f})
		{
			d.Box({p.x - sinf(angle) * sign * width, p.y + cosf(angle) * sign * width},
				3096, 1.6f, {1, .8f, .85f, a}, angle);
		}
		if (bCross || d.bHit)
		{
			d.Box(p, 3096, 18, {.05f, 1, .87f, .38f * a}, angle);
			d.Box(p, 3096, 9, {.01f, .03f, .04f, .95f * a}, angle);
			d.Box(p, 3096, 2, {1, .84f, .89f, a}, angle);
		}
		if (!bLink || d.bHit)
		{
			if (!bCross && !bGreen && !bLink)
			{
				for (int j = 0; j < 6; ++j)
				{
					d.Sheet({92.f + j * 222, p.y - (d.bHit ? 60 : 14)}, 245, d.bHit ? 188.f : 72.f, a, !d.bHit);
				}
			}
			else
			{
				d.Sheet(p, 2140, 2 * width + 70, a, !d.bHit, angle);
			}
		}
	}
}

// 바깥 파도는 판정 타원 밖만 덮는다. 외곽선 안의 안전 영역에 붉은 원을 더하지 않는다.
static void Circle(const HarborPaint& d, Point p, f32_t r, bool_t bOutside, bool_t bGreen)
{
	const f32_t a = d.bHit ? 1.f - d.t : .66f + .34f * d.t;
	const Color c{.91f, .01f, .1f, .29f * a};
	if (bOutside)
	{
		const f32_t h = 2.f * r * .6f / 56.f;
		for (int i = 0; i < 56; ++i)
		{
			const f32_t y = (i - 27.5f) * h;
			const f32_t x = sqrtf(max(0.f, r * r - y * y / .36f));
			for (f32_t side : {-1.f, 1.f})
			{
				d.Box({p.x + side * (x + 820), p.y + y}, 1640, h, c);
			}
		}
		for (f32_t side : {-1.f, 1.f})
		{
			d.Box({p.x, p.y + side * (r * .6f + 420)}, 3200, 840, c);
		}
	}
	else
	{
		d.Ring(p, r, c);
		d.Ring(p, max(1.f, r * d.t), {.98f, .02f, .14f, .26f * a});
	}
	d.Ring(p, r, bGreen ? Color{.31f, 1, .76f, a} : Color{1, .85f, .9f, a}, 2.f);
}

static void Draw_Wall(const HarborPaint& d, Point p)
{
	const f32_t t = d.bHit ? 1.f : d.t * d.t * (3.f - 2.f * d.t);
	const f32_t x = p.x * t, y = 130.f + (p.y - 130.f) * t;
	const Color color{.02f, .47f, .35f, .35f};
	d.Box({x - 330, 360}, 660, 920, color);
	d.Box({x + 810, y - 260}, 1620, 520, color);
	d.Sheet({x - 40, 388}, 150, 822, .85f, true);
	d.Sheet({730, y - 55}, 180, 1780, .85f, true, Pi * .5f);
	d.Box({p.x, 360}, 2, 920, {.6f, 1, .95f, .9f});
	d.Box({686, p.y}, 1690, 2, {.6f, 1, .95f, .9f});
}

static void Draw_Area(const HarborPaint& d, const Cue& Event, const string& key, Point p, f32_t r)
{
	const f32_t u = d.t;
	const f32_t h = 11 * sinf(Pi * u);
	if (key == "rain")
	{
		if (d.bHit)
		{
			d.Sheet({p.x, p.y - 83}, 154, 235, 1);
		}
		else
		{
			d.Sheet({p.x + 78 * (1 - u), p.y - 42 - 373 * (1 - u * u)}, 63, 132, 1, false, .21f);
		}
	}
	else if (key == "whirlpool")
	{
		if (d.bHit)
		{
			d.Sheet({p.x, p.y - 66}, r * 1.4f, r * 1.78f, 1);
		}
		else
		{
			d.Sheet(p, 2.14f * r, 1.35f * r, 1, true);
			d.Sheet({p.x, p.y - 92 - h}, 128, 128, 1, false, -u * Pi, "Harbor/selgeiper/fx-orb.png");
		}
	}
	else if (key == "phantom")
	{
		d.Sheet({p.x, p.y - 104}, 208, 223, d.bHit ? 1.f : .48f + u * .34f);
	}
	else if (key == "cage")
	{
		const auto w = d.bHit ? 205.f : 130.f + 66.f * u;
		d.Sheet({p.x, p.y - w * .39f}, w, w, .94f);
	}
	else if (key == "sweep")
	{
		d.Sheet(p, 2 * r, r, 1, true);
	}
	else if (key == "dive")
	{
		d.Sheet({p.x, p.y - 117 - (d.bHit ? 0 : h * 8)}, 471, 323, .91f, !d.bHit);
	}
	else
	{
		const bool_t bWave = key == "abyss";
		const f32_t w = 2.f * r * (1.f + (Event.circleIndex && d.bHit ? 1.6f * u : 0.f));
		d.Sheet(p, w, w * (bWave ? .61f : .48f), .89f, !d.bHit);
	}
}

void CEffect_Harbor::Evaluate(const Shared::S2C_STATE& State, f32_t fExtraTicks, Visuals& Out)
{
	if (State.map != "harbor" || State.phase != "battle")
	{
		return;
	}

	for (const auto& Event : State.bossCues)
	{
		const auto* pPattern = Shared::Find_HarborPattern(Event.patternId);
		f32_t t{};
		if (!pPattern || !Sample(Event, State.tick, fExtraTicks, t))
		{
			continue;
		}

		const auto p = Center(Event);
		const bool_t bHit = Event.stage == "impact";
		const bool_t bGreen = pPattern->gate == 2;
		const string key = Event.patternId.substr(Event.patternId.rfind('.') + 1);
		const string prefix = string("Harbor/") + pPattern->actor + "/fx-";
		const HarborPaint d{Out, t, bHit, prefix + key + (bHit ? ".png" : "-ready.png")};
		const auto shape = Shared::Harbor_Shape(*pPattern, Event.circleIndex);
		const auto radius = f32_t(Event.radius);

		if (shape == Shape::WALL)
		{
			Draw_Wall(d, p);
		}
		else if (shape == Shape::LANE || shape == Shape::CROSS)
		{
			const bool_t bLink = key == "tether";
			// 장벽의 두 번째 판정은 수평 파도 시트를 빌린다.
			const auto& stripe = key == "wall" ?
				HarborPaint{Out, t, bHit, prefix + (bHit ? "sweep.png" : "sweep-ready.png")} : d;
			Stripe(stripe, p, radius, shape == Shape::CROSS, bGreen, bLink);
			if (bLink && !bHit && !Event.circleIndex)
			{
				const Point orb{p.x - 128.f * (1.f - t), p.y - 93.f - 16.f * sinf(Pi * t)};
				if (!State.players.empty())
				{
					const auto& target = State.players.front();
					const f32_t x = 65.f + 50.f * target.x - orb.x, y = 208.f + 30.f * target.y - orb.y;
					d.Box({orb.x + x * .5f, orb.y + y * .5f}, hypotf(x, y), 3, {.43f, .94f, 1, .84f}, atan2f(y, x));
				}
				d.Sheet(orb, 176, 176, 1.f, false, 2 * Pi * t);
			}
		}
		else
		{
			Circle(d, p, 50.f * radius, shape == Shape::OUTSIDE, bGreen);
			Draw_Area(d, Event, key, p, 50.f * radius);
		}
	}
}

HRESULT CEffect_Harbor::Ready(CSpriteAsset& Assets, string_view strMap)
{
	return strMap == "harbor" ? Assets.Load_PatternSheets(true) : E_INVALIDARG;
}

NS_END
