#include "Effect_Venus.h"
#include "Sprite.h"
#include "VenusPatterns.h"
#include "VenusAreas.h"

NS_BEGIN(Client)

using Kind = CEffect_Venus::KIND;
using Anchor = CEffect_Venus::ANCHOR;
using Cue = CEffect_Venus::CUE;
using Point = Engine::float2_t;
using Color = Engine::float4_t;
using Pass = Engine::VTXTEX_PASS;
static constexpr f32_t Pi = 3.14159265f;

static void Draw_GateLayer(const Cue& Layer,
					f32_t fLocalTick,
					Point vTarget,
					Point vBoss,
					f32_t fRadius,
					const CSpriteAsset& Assets,
					vector<FIELD_VISUAL>& Out);

// 준비된 여섯 문서 중 관문과 서버 ID가 모두 일치하는 연출만 빌린다.
static const VenusPatterns::PATTERN* Find_Pattern(uint8_t iGate, string_view strPattern)
{
	using namespace VenusPatterns;
	static constexpr const PATTERN* Tide[]{&SereinaTide, &LudisTide, &VenusTide};
	static constexpr const PATTERN* Sink[]{&SereinaSink, &LudisSink, &VenusSink};

	if (iGate < 1 || iGate > size(Tide))
	{
		return nullptr;
	}

	if (strPattern == "tide")
	{
		return Tide[iGate - 1];
	}

	return strPattern == "sink" ? Sink[iGate - 1] : nullptr;
}

static constexpr const char* GemTexture = "Raid/venus2/jewel.png";
static constexpr const char* LeatherTexture = "Raid/sereina/prison-leather.png";
static constexpr const char* WeaveTexture = "Raid/sereina/prison-weave.png";
static constexpr const char* RopeTexture = "Raid/sereina/prison-rope.png";
static constexpr const char* MirrorTexture = "Raid/venus/mirror.png";
static constexpr const char* CutIns[]{"Raid/sereina/cutin.png", "Raid/ludis/cutin.png", "Raid/venus/cutin.png"};
static constexpr const wchar_t* Lines[]{L"거울 속에 무엇이 보이지?", L"눈부신가? 이게 나의 빛이야.",
								L"들어라. 미천한 것들아."};

static f32_t Fade(f32_t t)
{
	return clamp(min(t * 6.f, (1.f - t) * 6.f), 0.f, 1.f);
}

// 단계별 시각만 표의 기준 틱으로 환산한다. 적중 판정과 경고 원의 크기는 패킷이 정한 그대로다.
static bool_t Sample(const Shared::STATE_BOSS_CUE& Event,
			uint64_t iTick,
			f32_t fExtraTicks,
			f32_t fWindup,
			f32_t& fPatternTick)
{
	f32_t fElapsed{};

	if (Event.hitTick <= Event.startTick || Event.endTick <= Event.hitTick ||
		!CEffect::Boss_Time(Event, iTick, fExtraTicks, fElapsed))
	{
		return false;
	}

	// 늦은 패킷 때문에 보간 시계가 끝까지 가더라도 서버가 impact를 보낼 때까지 횡파를 시작하지 않는다.
	fPatternTick = Event.stage == "impact"
		? fWindup + 8.f * fElapsed / f32_t(Event.endTick - Event.hitTick)
		: min(fWindup - .001f, fWindup * fElapsed / f32_t(Event.hitTick - Event.startTick));

	return true;
}

// 모든 부위가 한 프레임의 출력 배열을 빌린다. 텍스처는 CSpriteAsset에 이미 올라온 시트를 쓴다.
struct Paint final
{
	vector<FIELD_VISUAL>& Out;
	const CSpriteAsset& Assets;
	f32_t alpha;

	void Shape(Point p, f32_t w, f32_t h, Color color, f32_t angle = 0.f, f32_t stroke = 0.f,
			   bool_t behind = false, bool_t half = false, Pass pass = Pass::ELLIPSE) const
	{
		if (w <= 0.f || h <= 0.f || color.w * alpha <= .001f)
		{
			return;
		}

		auto& v = Out.emplace_back();
		v.rect = {p.x - w * .5f, p.y - h * .5f, w, h};
		v.color = color;
		v.color.w *= alpha;
		v.pass = pass;
		v.rotation = angle;
		v.stroke = stroke;
		v.ground = behind;

		if (half)
		{
			// ELLIPSE의 위쪽 UV 절반만 써서 지면 아래로 내려가는 부분을 자른다.
			v.uv.w = .5f;
		}
	}

	void Line(Point from, Point to, f32_t width, Color color, bool_t behind = false) const
	{
		const f32_t x = to.x - from.x, y = to.y - from.y;

		Shape({(from.x + to.x) * .5f, (from.y + to.y) * .5f}, hypotf(x, y) + .8f, width, color,
			  atan2f(y, x), 0, behind, false, Pass::COLOR);
	}

	void Star(Point p, f32_t r, Color color) const
	{
		Shape(p, 2 * r, 2 * r, {color.x, color.y, color.z, color.w * .2f});
		Shape(p, r * 2.7f, r * .32f, color);
		Shape(p, r * .34f, r * 3.f, {1, .97f, 1, color.w});
	}

	void Sheet(Point p, int iPhase, f32_t t, f32_t size, bool_t behind = false, f32_t intensity = 1.f) const
	{
		// 네 가지 외형의 effect 시트에 있는 불꽃, 파편, 별빛, 광륜을 각기 다른 지연으로 재생한다.
		const auto* pLook = Assets.Venus_Look(3, 5 - iPhase, 4);

		if (!pLook || pLook->effect.sheet.Frames.empty())
		{
			return;
		}

		const auto& sheet = pLook->effect.sheet;
		const size_t i = min(sheet.Frames.size() - 1, size_t(clamp(t, 0.f, 1.f) * f32_t(sheet.Frames.size())));
		const auto& frame = sheet.Frames[i];
		auto& v = Out.emplace_back();
		v.key = sheet.strTexture;
		v.uv = CSprite::Atlas_UV(frame.Source, sheet.vSheetSize, false);
		v.rect = CSprite::Frame_Rect(frame, p, size, false);
		v.pass = Pass::ADDITIVE;
		v.ground = behind;

		// ONE + ONE은 알파로 광량을 감쇠하지 않는다. 잔광이 끝날 때 RGB도 함께 내린다.
		const f32_t light = alpha * intensity;
		v.color = {light, light, light, alpha};
	}
};

// 거울의 부유와 두 보석의 반짝임은 같은 경과 시간을 읽고 서로 다른 주기로 움직인다.
static void Draw_Mirror(const Paint& d, Point p, f32_t t, f32_t scale)
{
	p.y += 6.f * sinf(2 * Pi * t);

	const f32_t s = scale * (.78f + .22f * min(1.f, t * 5.f));
	const f32_t w = 189 * s, h = 282 * s;
	d.Shape(p, w * 1.05f, h, {.87f, .22f, .74f, .1f});
	d.Out.push_back({MirrorTexture, {p.x - w * .5f, p.y - h * .5f, w, h},
					 {0, 0, 1, 1}, {1, 1, 1, d.alpha}, Pass::SPRITE_MIRROR});
	d.Star({p.x, p.y - 108 * s}, s * (8.f + 3.f * sinf(13 * t)), {1, .91f, .77f, 1});
	d.Star({p.x - 71 * s, p.y + 34 * s}, s * (5.f + 3.f * sinf(17 * t)), {.94f, .58f, 1, .87f});
}

static void Draw_Sparks(const Paint& d, Point p, f32_t t, f32_t s);

// 빛의 띠는 정점에서 좁아지고 곡선이 휘어질 때 넓어진다. 중심선과 외곽을 같은 표본으로 잇는다.
static void Draw_Ribbon(const Paint& d, Point p, f32_t t, f32_t s, bool_t bFlare = true)
{
	const f32_t amp = (56 + 31 * sinf(t * Pi)) * s;

	for (int i = 0; i < 4; ++i)
	{
		d.Shape({p.x, p.y - 137}, (322.f - 53 * i) * s, 610 * s, {1, .17f, .53f, .12f}, .24f, 0, true);
	}

	for (int strand = 0; strand < 2; ++strand)
	{
		Point last = p;

		for (int j = 1; j <= 18; ++j)
		{
			const f32_t u = j / 18.f;
			const f32_t phase = 7.5f * u - 5.f * t + Pi * strand;
			const Point next{p.x + 84 * u + amp * sinf(phase) * sinf(2.6f * u), p.y - 440 * u * s};
			const f32_t w = 1.6f + 7 * (1 + cosf(phase));
			d.Line(last, next, w + 12.f, {1, .35f, .55f, .16f}, true);
			d.Line(last, next, w, {1, .7f, .34f, .65f}, true);
			d.Line(last, next, 2.2f, {1, .99f, .76f, .96f}, true);
			last = next;
		}
	}

	if (bFlare)
	{
		d.Sheet({p.x + 43, p.y - 206}, 4, .15f + t * .32f, s * 1.2f, true);
	}
	else
	{
		Draw_Sparks(d, {p.x + 43, p.y - 206}, t, 1.42f);
	}
}

// 3차원 보석의 윗면과 아래 모서리를 서로 다른 폭으로 겹쳐서 원근감과 회전을 표현한다.
static void Draw_Jewel(const Paint& d, Point p, f32_t t, f32_t s)
{
	p.y += sinf(t * 2 * Pi) * 9;

	const f32_t tilt = .15f * sinf(7 * t);
	const Color gold{1, .58f, .32f, .85f};
	d.Shape(p, 169 * s, 113 * s, {.88f, .03f, .68f, .18f}, tilt);
	d.Shape(p, 128 * s, 66 * s, gold, tilt, 2.f);
	d.Shape(p, 72 * s, 72 * s, {.47f, .01f, .43f, 1}, Pi * .25f + tilt, 0, false, false, Pass::COLOR);
	d.Shape({p.x, p.y - 7 * s}, 92 * s, 52 * s, {.73f, .06f, .72f, 1}, tilt);
	d.Shape({p.x, p.y - 17 * s}, 67 * s, 24 * s, {1, .43f, .84f, .84f}, tilt);

	for (f32_t side : {-1.f, 1.f})
	{
		const Point rim{p.x + side * 49 * s, p.y + tilt * side * 43 * s};
		d.Line(rim, {p.x, p.y + 49 * s}, 3, gold);
		d.Line(rim, {p.x - 5 * s, p.y + 10 * s}, 2, {1, .52f, 1, .85f});
		d.Line({p.x + 24 * side * s, p.y - 24 * s}, {p.x - 5 * s, p.y + 10 * s}, 2, {1, .94f, 1, .86f});
	}

	d.Sheet({p.x, p.y - 2}, 3, .2f + .07f * sinf(9 * t), 1.02f * s);
	d.Star({p.x + 24 * s, p.y - 23 * s}, 8, {1, .91f, .56f, 1});
}

static void Draw_Sparks(const Paint& d, Point p, f32_t t, f32_t s)
{
	// 난수를 저장하지 않는다. 같은 표본을 정지하거나 되감아도 입자의 위치가 같다.
	for (int i = 0; i < 16; ++i)
	{
		const f32_t phase = fmodf(t * 1.5f + .373f * i, 1.f);
		const f32_t a = 2.4f * i + .5f * phase;
		const f32_t r = (28 + 128 * phase) * s;
		const Point q{p.x + r * cosf(a), p.y + r * sinf(a) * .66f - 46 * phase};
		const Color glow{1, .78f, .41f, sinf(Pi * phase)};

		if (i % 4 == 0)
		{
			d.Star(q, 4.3f * s, glow);
		}
		else
		{
			d.Shape(q, 3.8f, 3.8f, glow, Pi * .25f, 0, false, false, Pass::COLOR);
		}
	}
}

static void Draw_Wave(const Paint& d, Point p, f32_t t, f32_t s, f32_t direction)
{
	// 횡파는 명중 시각에만 스친다. 이동 방향은 보스에서 피격 지점 쪽으로 잡는다.
	const f32_t reach = s * (220.f + 510.f * sqrtf(t));

	for (int i = 0; i < 7; ++i)
	{
		d.Shape(p, 2.7f * reach, (201.f - 31 * i) * s, {.05f, .7f, 1, .11f}, 0, 0, true);
	}

	for (int i = 0; i < 10; ++i)
	{
		const f32_t x = direction * (t - .5f) * (120 + 11 * i);
		d.Shape({p.x + x, p.y + 12 * i - 81}, 2.6f * reach, i % 3 == 0 ? 3.f : 1.f,
				{.44f, .94f, 1, .43f});
	}

	Point last{p.x - reach * direction, p.y};

	for (int i = 1; i <= 28; ++i)
	{
		const f32_t u = i / 28.f;
		const f32_t arc = 10.f * u - 5.f * t;
		const Point next{p.x + direction * reach * (2 * u - 1), p.y - 68 * s * sinf(Pi * u) * sinf(arc)};
		const f32_t w = (7 + 5 * cosf(arc)) * s;
		d.Line(last, next, w * 3, {1, .49f, .15f, .15f});
		d.Line(last, next, w, {1, .82f, .41f, .9f});
		d.Line(last, next, 2.6f, {1, 1, .9f, .96f});
		last = next;
	}

	d.Sheet(p, 4, t, 1.6f * s);
}

// 낙하선의 밝은 왼쪽 끝을 목표 지점에 고정한다. 회전은 쿼드 중심을 기준으로 적용된다.
static void Draw_StarRay(const Paint& d, Point p, f32_t fProgress, f32_t fAge, f32_t fSide)
{
	const auto& Ray = d.Assets.Get_VenusStars().Ray;
	const auto* pFrame = Ray.Sample_Once(max(0.f, fAge) / Shared::TICKS_PER_SECOND);
	if (!pFrame || fProgress <= 0.f || d.alpha <= 0.f)
	{
		return;
	}

	const f32_t fAxisX = .216f * fSide;
	const Point vAxis{fAxisX, -sqrtf(1.f - fAxisX * fAxisX)};
	const f32_t fLength = 704.f;
	const f32_t fCenter = fLength * (1.5f - fProgress);
	const f32_t w = fLength, h = pFrame->Source.h * .74f;
	auto& RayPart = d.Out.emplace_back();
	RayPart.key = Ray.sheet.strTexture;
	RayPart.rect = {p.x + vAxis.x * fCenter - w * .5f, p.y + vAxis.y * fCenter - h * .5f, w, h};
	RayPart.rotation = atan2f(vAxis.y, vAxis.x);
	RayPart.uv = CSprite::Atlas_UV(pFrame->Source, Ray.sheet.vSheetSize, false);
	RayPart.ground = true;
	RayPart.pass = Pass::ALPHA_BLEND;
	RayPart.color.w = d.alpha;
}

// 별의 충격점은 이동하지 않는다. 각각 길이가 다른 원본 그림은 자기 마지막 칸에서 끝난다.
// 인물 뒤에 일반 알파로 그림자와 파편을 먼저 그리고, 검은 바탕의 빛만 셀 경계 안에서 가산한다.
static void Draw_StarBurst(const Paint& d, Point p, f32_t fTicks, f32_t fScale)
{
	if (fTicks < 0.f || d.alpha <= 0.f || fScale <= 0.f)
	{
		return;
	}

	for (const auto& Layer : d.Assets.Get_VenusStars().Burst)
	{
		const auto& Sheet = Layer.Clip.sheet;
		const bool_t bFloor = Sheet.Frames.size() == 1;
		const auto* pFrame = Layer.Clip.Sample_Once(bFloor ? 0. : fTicks / Shared::TICKS_PER_SECOND);
		if (!pFrame)
		{
			continue;
		}

		auto& Part = d.Out.emplace_back();
		Part.key = Sheet.strTexture;
		Part.rect = CSprite::Frame_Rect(*pFrame, p, fScale, false);
		Part.uv = CSprite::Atlas_UV(pFrame->Source, Sheet.vSheetSize, false);
		Part.ground = true;
		Part.pass = Layer.bLight ? Pass::REPLAY_LIGHT : Pass::ALPHA_BLEND;
		Part.color = Layer.bLight ? Color{Layer.fGain, Layer.fGain, Layer.fGain, d.alpha}
								 : Color{1, 1, 1, Layer.fGain * d.alpha};
	}
}

static void Draw_Rift(const Paint& d, Point p, f32_t t, f32_t s)
{
	const f32_t length = min(1.f, .22f + t * 2.f) * s;
	const Point end{p.x + 311 * length, p.y - 432 * length};
	d.Line(p, end, 20 * s, {.077f, .01f, .13f, .98f});
	d.Line(p, end, 6 * s, {.56f, .02f, .96f, 1});
	d.Line(p, end, 2 * s, {1, .59f, 1, 1});
	d.Line({p.x + 63, p.y - 85}, {p.x - 24, p.y - 165}, 6, {.18f, .02f, .46f, .87f});
	d.Line({p.x + 101, p.y - 141}, {p.x + 222, p.y - 189}, 2, {.73f, .32f, 1, 1});
	d.Sheet({p.x + 55, p.y - 75}, 3, .16f, 1.2f);
}

// 문서에는 경로 대신 정해진 관문·외형·패턴만 저장한다. 준비와 그리기가 같은 키를 쓴다.
static string Branch_Texture(int iGate, int iPhase, string_view strPattern, bool_t bReady)
{
	static constexpr const char* Folders[]{"sereina", "ludis", "venus", "venus2", "venus3", "venus4"};
	if (iGate < 1 || iGate > 3 || iPhase < 1 || iPhase > (iGate == 3 ? 4 : 1) ||
		(strPattern != "tide" && strPattern != "sink"))
	{
		return {};
	}

	return format("Raid/{}/fx-{}{}.png", Folders[iGate + iPhase - 2], strPattern, bReady ? "-ready" : "");
}

uint8_t CEffect_Venus::Get_Phase(const Shared::STATE_BOSS_CUE& Event, uint8_t iGate)
{
	// 서버가 전조 시작 때 고정한 외형이다. 중간에 체력 경계를 넘어도 그림과 소리가 바뀌지 않는다.
	const string_view ID = Event.sequenceId;
	if (iGate < 1 || iGate > 3 || !ID.starts_with("venus.") || ID.size() < 11 ||
		ID[6] != '0' + iGate || ID[7] != '.' || ID[8] < '1' || ID[8] > (iGate == 3 ? '4' : '1') ||
		ID[9] != '.' || ID.substr(10) != Event.patternId)
	{
		return 0;
	}

	return static_cast<uint8_t>(ID[8] - '0');
}

const json* CEffect_Venus::Find_Branch(const CSpriteAsset& Assets, const Shared::STATE_BOSS_CUE& Event,
												uint8_t iGate)
{
	const auto iPhase = Get_Phase(Event, iGate);
	const auto& Catalog = Assets.Catalog();
	if (iPhase && Catalog.contains("venusPatterns"))
	{
		for (const auto& Row : Catalog.at("venusPatterns"))
		{
			if (Row.at("gate") == iGate && Row.at("phase") == iPhase && Row.at("id") == Event.patternId)
			{
				return &Row;
			}
		}
	}

	return nullptr;
}

void CEffect_Venus::Draw_Branch(const json& Row, f32_t fTick, Point vTarget, Point vBoss,
								uint32_t iCircle, vector<FIELD_VISUAL>& Out)
{
	const auto fWindup = Row.at("windup").get<f32_t>();
	if (fTick < 0.f || fTick >= fWindup + 8.f)
	{
		return;
	}

	const bool_t bReady = fTick < fWindup;
	const auto& Layer = Row.at(bReady ? "ready" : "impact");
	const auto fAlpha = Layer.at("alpha").get<f32_t>();
	if (fAlpha <= 0.f || (iCircle && Layer.at("once").get<bool_t>()))
	{
		return;
	}

	const string strKey = Branch_Texture(Row.at("gate").get<int>(), Row.at("phase").get<int>(),
										 Row.at("id").get_ref<const string&>(), bReady);
	if (strKey.empty())
	{
		return;
	}

	// 두 시트의 기준점은 모두 셀 중앙이다. 전조 마지막 셀이 타격 첫 프레임을 덮지 않는다.
	const f32_t fProgress = bReady ? fTick / fWindup : (fTick - fWindup) / 8.f;
	const int iFrame = min(15, static_cast<int>(fProgress * 16.f));
	const auto vUV = CSprite::Atlas_UV({256.f * (iFrame % 4), 256.f * (iFrame / 4), 256, 256},
									   {1024, 1024}, false);
	const Point vBase = Layer.at("anchor") == "boss" ? vBoss : vTarget;
	const f32_t fSize = Layer.at("size").get<f32_t>();
	const f32_t x = vBase.x + Layer.at("x").get<f32_t>() - fSize * .5f;
	const f32_t y = vBase.y + Layer.at("y").get<f32_t>() - fSize * .5f;
	Out.push_back({strKey, {x, y, fSize, fSize}, vUV, {1, 1, 1, fAlpha}, Pass::ALPHA_BLEND});
}

static Point Area_Center(const Shared::VENUS_AREA& Area)
{
	return {65.f + 50.f * Area.x, 265.f + 30.f * Area.y};
}

static f32_t Ease(f32_t t)
{
	t = clamp(t, 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

// 광장에서는 세 번째 별의 위치, 가방에서는 자일의 발밑에 문양을 둔다.
// 원반과 꽃은 캐릭터의 뒤에, 캐릭터를 따라가는 작은 표식만 앞으로 보낸다.
static void Draw_Narcissus(const Paint& d, Point p, f32_t age)
{
	const auto first = d.Out.size();
	const f32_t pulse = .5f + .5f * sinf(age * .22f);
	const f32_t w = 216.f * (.94f + .06f * pulse);
	d.Shape(p, w * 2, w * .56f, {.014f, .028f, .11f, .66f});
	d.Shape(p, w * 2, w * .56f, {.04f, .68f, 1, .18f}, 0, 9);
	d.Shape(p, w * 2, w * .56f, {.12f, .94f, 1, .91f}, 0, 2);
	d.Shape(p, w * 1.49f, w * .42f, {.68f, .08f, .37f, .56f}, 0, 3);
	for (int i = 0; i < 42; ++i)
	{
		const f32_t a = 2 * Pi * i / 42.f + age * .015f;
		const Point q{p.x + .76f * w * cosf(a), p.y + .21f * w * sinf(a)};
		const f32_t spin = atan2f(.28f * cosf(a), -sinf(a));
		d.Shape(q, 9 + 21 * fabsf(sinf(a)), 7, {.05f, .03f, .10f, .97f}, spin, 3);
		d.Shape(q, 9 + 21 * fabsf(sinf(a)), 7, {.57f, .43f, .48f, .87f}, spin, 1);
	}
	// 바닥에 작은 폭발 시트를 확대하면 꽃 너머로 사각 픽셀이 남는다.
	// 꽃의 발광부는 월드 크기로 그리고, 궤도 위의 작은 별만 시간에 따라 회전한다.
	for (int i = 12; i > 0; --i)
	{
		const f32_t fRadius = (7.f + 8.f * i) * (.9f + .1f * pulse);
		d.Shape(p, fRadius * 2.f, fRadius * .54f, {.38f, .29f, 1.f, .043f + .009f * (12 - i)});
	}
	for (int i = 0; i < 12; ++i)
	{
		const f32_t a = 2 * Pi * i / 12.f - age * .04f;
		const f32_t fLight = .5f + .5f * sinf(a * 3.f + age * .29f);
		const Point q{p.x + .57f * w * cosf(a), p.y + .155f * w * sinf(a)};
		d.Star(q, 1.7f + 1.8f * fLight, {.42f, .8f, 1.f, .25f + fLight * .65f});
	}
	d.Shape(p, 112, 4, {1, .58f, .98f, .74f});
	d.Star(p, 14 + 3 * pulse, {1, .83f, 1, 1});

	// 163초의 꽃과 외곽 별을 축 중심으로 대칭 배치한다.
	constexpr Point petal[]{{0, 0}, {19, -29}, {27, -60}, {19, -79}, {34, -91},
							 {38, -118}, {24, -132}, {9, -128}, {0, -137}, {0, 0}};
	constexpr Point leaf[]{{0, 0}, {29, -33}, {63, -39}, {72, -59}, {64, -76},
							{40, -83}, {19, -79}, {0, -60}};
	constexpr Point rim[]{{0, 0}, {59, -19}, {79, -68}, {55, -112}, {0, -137}};
	const auto Trace = [&](span<const Point> line, f32_t direction, bool_t stars)
	{
		Point last = p;
		for (const Point v : line.subspan(1))
		{
			const Point q{p.x + direction * v.x, p.y + v.y * (.96f + .04f * pulse)};
			d.Line(last, q, 7, {.77f, .16f, .99f, .23f});
			d.Line(last, q, 1.5f, {1, .75f, 1, .98f});
			if (stars)
			{
				d.Star(q, 3.8f + pulse, {1, .68f, 1, .94f});
			}
			last = q;
		}
	};
	for (const auto side : {-1.f, 1.f})
	{
		Trace(rim, side, true);
		Trace(petal, side, false);
		Trace(leaf, side, false);
	}
	for (auto i = first; i < d.Out.size(); ++i)
	{
		d.Out[i].ground = true;
	}
}

static void Draw_StarMark(const Paint& d, Point p, f32_t age)
{
	const f32_t pulse = .5f + .5f * sinf(age * .33f);
	const Point center{p.x, p.y - 208};
	constexpr Point nodes[]{{-79, -51}, {-18, -19}, {0, 0}, {81, 17}, {5, 42}};
	for (int i : {0, 1, 3, 4})
	{
		const Point a{i ? center.x : center.x + nodes[1].x, i ? center.y : center.y + nodes[1].y};
		const Point q{center.x + nodes[i].x, center.y + nodes[i].y};
		d.Line(a, q, 3, {.01f, .01f, .09f, .97f});
		d.Shape(q, 23, 23, {.23f, .41f, 1, .14f + .26f * pulse});
		d.Shape(q, 12, 12, {.04f, .02f, .19f, .99f});
		d.Shape(q, 14, 14, {.28f, .85f, 1, 1}, 0, 2.4f);
		d.Shape(q, 16 + pulse * 7, 16 + pulse * 7, {.82f, .91f, 1, pulse}, 0, 1.5f);
	}
	d.Star(center, 5, {1, .44f, 1, 1});
	const Point waist{p.x, p.y - 78};
	const f32_t light = .88f * powf(pulse, 3);
	d.Shape(waist, 90, 90, {.81f, .21f, 1, .37f * light}, 0, 9);
	d.Shape(waist, 87, 87, {1, .74f, 1, light}, 0, 2);
	for (int i = 0; i < 4; ++i)
	{
		const f32_t a = Pi * (.25f + .5f * i) + age * .025f;
		d.Star({p.x + 50 * cosf(a), waist.y + 50 * sinf(a)}, 7, {1, .66f, 1, light});
	}
}

// 타격이 먼저 끝난 원은 다음 패킷에 없을 수 있다. 첫 번째 원의 유무와 무관하게 표식은 한 번만 그린다.
static void Draw_StarTarget(const Paint& d, optional<Point> feet, f32_t age)
{
	Draw_Narcissus(d, Area_Center(Shared::VenusStars[2]), age);
	if (feet)
	{
		Draw_StarMark(d, *feet, age);
	}
}

// 발밑의 원은 전장 좌표에 고정한다. 카메라 확대와 화면 가장자리 잘림은 월드 제출 때 한 번만 적용한다.
static void Draw_Spotlight(const Paint& d, Point p, Point boss, uint32_t iCircle, f32_t t, bool_t bReady, f32_t r)
{
	const f32_t fLight = bReady ? Ease(t * 7.f) : 1.f - Ease(t * 4.f);
	if (fLight <= .002f)
	{
		return;
	}

	const bool_t bSafe = iCircle == 1;
	const f32_t fPulse = bSafe ? (.68f + .32f * sinf(25.f * t)) * Ease(6.f * t) : 0.f;
	const Paint light{d.Out, d.Assets, d.alpha * fLight};
	if (iCircle == 0)
	{
		light.Shape({640, 360}, 1280, 720, {.074f, .037f, .014f, .82f}, 0, 0, true, false, Pass::COLOR);
		light.Out.back().canvas = true;
		light.Shape(boss, 226, 63, {1, .58f, .15f, .18f}, 0, 0, true);
		light.Shape(boss, 226, 63, {1, .73f, .25f, 1}, 0, 2, true);
		for (int i = 0; i < 5; ++i)
		{
			const f32_t x = boss.x + (i - 2) * 251.f;
			light.Shape({x, 105}, 173, 812, {1, .61f, .12f, .055f}, .035f * (i - 2), 0, true);
		}
	}

	// 금빛 외곽, 흰 심지와 동심원 맥동은 두 번째 링에서만 동시에 켜진다.
	for (int j = 0; j < 7; ++j)
	{
		const f32_t fAngle = (j - 3) * .042f + .013f * sinf(t * 7 + j);
		light.Shape({p.x - 324 * sinf(fAngle), p.y - 333}, 40.f + 8 * j, 700,
					{1, .62f, .17f, .046f + fPulse * .062f}, fAngle, 0, true);
	}
	light.Shape(p, 2 * r, 1.2f * r, {1, .56f, .09f, .09f + .33f * fPulse}, 0, 0, true);
	for (int j = 3; j > 0; --j)
	{
		light.Shape(p, 2 * r + 2 * j, 1.2f * r + 2 * j, {1, .47f, .08f, .19f / j}, 0, j * 4.f, true);
	}
	light.Shape(p, 2 * r, 1.2f * r, {1, .68f + fPulse * .28f, .25f + fPulse * .66f, .98f}, 0, 1.7f + fPulse * 3.f, true);
	if (bSafe)
	{
		const f32_t k = .66f + .32f * fmodf(3 * t, 1.f);
		light.Shape(p, 2 * r * k, 1.2f * r * k, {1, 1, .6f, fPulse}, 0, 2, true);
		Draw_Sparks(light, p, t, .71f);
	}
	for (int i = 0; i < 19; ++i)
	{
		const f32_t u = fmodf(t * .75f + i * .237f, 1.f);
		light.Shape({p.x + r * sinf(i * 2.4f + u) * (1.f - .69f * u), p.y - u * 481},
					2.8f, 2.8f, {1, .81f, .43f, sinf(Pi * u) * .84f});
	}
}

// 20Hz. 실패부터 피해까지는 상승 후 정지하고, 마지막 14틱 동안 착지한다.
static f32_t Bind_Lift(f32_t fAge, f32_t fHit, f32_t fEnd)
{
	return 166.f * Ease((fAge - 3.f) / min(19.f, max(1.f, fHit - 3.f))) *
		   (1.f - Ease((fAge - fHit) / max(1.f, fEnd - fHit)));
}

f32_t CEffect_Venus::Get_BindLift(const Shared::S2C_STATE& State, string_view strActor, f32_t fExtraTicks)
{
	if (State.venus.gate == 3 && State.phase == "battle")
	{
		for (const auto& Cue : State.bossCues)
		{
			if (Cue.effectId == "venus.bind" && Cue.occurrenceId == strActor &&
				State.tick >= Cue.startTick && State.tick < Cue.endTick)
			{
				return Bind_Lift(f32_t(State.tick - Cue.startTick) + fExtraTicks,
								 f32_t(Cue.hitTick - Cue.startTick), f32_t(Cue.endTick - Cue.startTick));
			}
		}
	}
	return 0.f;
}

static void Draw_Bind(const Paint& d, Point p, f32_t fAge, f32_t fHit, f32_t fEnd)
{
	if (fAge < 0.f || fAge >= fEnd)
	{
		return;
	}
	const auto fFall = Ease((fAge - fHit) / max(1.f, fEnd - fHit));
	const Paint ring{d.Out, d.Assets, 1.f - fFall};
	p.y -= 66.f + Bind_Lift(fAge, fHit, fEnd);
	const f32_t k = .76f + .24f * Ease(fAge / 6.f);
	ring.Shape(p, 164 * k, 159 * k, {.75f, .07f, 1, .24f});
	for (int i = 0; i < 3; ++i)
	{
		const f32_t a = sinf(fAge * .084f + 2.1f * i);
		ring.Shape(p, 168 * k, 57 * k, {.82f, .12f, 1, .53f}, a, 9);
		ring.Shape(p, 167 * k, 58 * k, {1, .74f, .24f, .96f}, a, 2);
		const auto u = fAge * .16f + i * 2.1f;
		ring.Star({p.x + 78 * k * cosf(u), p.y + 55 * k * sinf(u)}, 8, {1, .84f, .38f, 1});
	}
	if (fAge < 10.f || fAge >= fHit)
	{
		const auto t = fAge < fHit ? fAge * .1f : fFall;
		ring.Sheet(p, 2, t, 1.36f);
		ring.Star(p, 58 * (1.f - t), {1, .55f, .93f, 1});
		Draw_Sparks(ring, p, t, .86f);
	}
}

// 재단실은 x 전체에 걸친 띠다. y=5,6,7은 위아래 어느 띠에도 속하지 않는다.
static void Draw_Threads(const Paint& d, Point p, bool_t bCorridor, bool_t bReady, f32_t t, uint32_t iCircle)
{
	const f32_t h = bCorridor ? 150.f : 90.f;
	if (iCircle == 0 || (!bCorridor && iCircle == 1 && !bReady))
	{
		for (int i = 0; i < 9; ++i)
		{
			const f32_t x = 65.f + 150 * i;
			const f32_t a = .48f + .14f * sinf(13 * t + i);
			d.Line({x, -100}, {x, 806}, 6, {.58f, .73f, 1, .16f}, true);
			d.Line({x, -100}, {x, 806}, 1.4f, {.9f, .87f, 1, a}, true);
			d.Star({x, 700 * fmodf(t + i * .39f, 1.f)}, 4, {.7f, .84f, 1, a});
		}
	}
	d.Shape(p, 2048, h, {.96f, .04f, .15f, bReady ? .23f + .16f * t : .37f * (1 - t)}, 0, 0, true, false, Pass::COLOR);
	for (f32_t s : {-1.f, 1.f})
	{
		const f32_t y = p.y + h * .5f * s;
		d.Line({-310, y}, {1660, y}, 1.7f, {1, .86f, .89f, .95f}, true);
	}
	if (!bReady)
	{
		const f32_t x = -120 + (iCircle ? 1.f - t : t) * 1500.f;
		d.Line({x - 440, p.y}, {x + 440, p.y}, 21, {.93f, .12f, .57f, .42f});
		d.Line({x - 390, p.y}, {x + 390, p.y}, 4, {1, .98f, .93f, .94f});
		Draw_Sparks(d, {x, p.y}, t, .64f);
	}
}

// 원의 중심은 서버가 기록한 발 위치다. 적중 후에도 남는 빛은 판정을 늘리지 않는다.
static void Draw_FallingStar(const Paint& d, Point p, f32_t fBeforeHit, f32_t r, f32_t fSide)
{
	if (fBeforeHit > 0.f)
	{
		const f32_t t = 1.f - fBeforeHit / Shared::VENUS_STAR_WINDUP;
		d.Shape(p, 2 * r, 1.2f * r, {.26f, .1f, .82f, .23f}, 0, 0, true);
		d.Shape(p, 2 * r, 1.2f * r, {.64f, .61f, 1, .86f}, 0, 2, true);
		d.Shape(p, 2 * r * t, 1.2f * r * t, {.81f, .71f, 1, .92f}, 0, 2, true);
		Draw_StarRay(d, p, Ease(1.f - fBeforeHit / 7.f), 0, fSide);
		return;
	}

	const f32_t fAge = -fBeforeHit;
	Draw_StarRay(d, p, 1.f, fAge, fSide);
	const Paint Burst{d.Out, d.Assets, d.alpha * (1.f - Ease((fAge - 12.f) / 8.f))};
	// 새로 떨어지는 별과 이미 퍼진 반구의 크기를 구분한다. 판정 반경과 착탄점은 고정이다.
	const f32_t fBloom = .94f + 1.18f * Ease(fAge / 10.f);
	Draw_StarBurst(Burst, p, fAge * .8f, fBloom * r / 141.f);
}

static void Draw_StarLine(const Paint& d, f32_t y, f32_t r, f32_t fTick)
{
	if (fTick < Shared::VENUS_STAR_LINE_READY || fTick >= Shared::VENUS_STAR_TICKS)
	{
		return;
	}

	const auto X = [](f32_t t) { return 65.f + 50.f * f32_t(Shared::Venus_StarLineX(t)); };
	const Point p{X(fTick), y};
	if (fTick < Shared::VENUS_STAR_LINE_HIT)
	{
		Draw_FallingStar(d, p, Shared::VENUS_STAR_LINE_HIT - fTick, r, .24f);
		return;
	}

	// 가로로 움직이는 세로 열의 맨 앞만 판정 위치다. 지나간 자리는 시계에서 역산해 잔광만 남긴다.
	const f32_t fFade = 1.f - Ease((fTick - Shared::VENUS_STAR_LINE_END) / 10.f);
	const Paint Front{d.Out, d.Assets, d.alpha * fFade};
	for (int i = 2; i > 0; --i)
	{
		const f32_t fPast = fTick - i * 2.5f;
		if (fPast >= Shared::VENUS_STAR_LINE_HIT && fPast <= Shared::VENUS_STAR_LINE_END)
		{
			Draw_StarBurst({d.Out, d.Assets, Front.alpha * .34f}, {X(fPast), y}, 7.f + 3.f * i, r / 155.f);
		}
	}

	const f32_t fAge = fTick - Shared::VENUS_STAR_LINE_HIT;
	const f32_t fFrame = fTick < Shared::VENUS_STAR_LINE_END ? min(fAge, 3.f) + fmodf(fAge, 5.f)
															 : 4.f + fTick - Shared::VENUS_STAR_LINE_END;
	Draw_StarRay(Front, p, 1.f, fmodf(fAge, 5.f), .24f);
	Draw_StarBurst(Front, p, fFrame, r / 169.f);
	if (fTick < Shared::VENUS_STAR_LINE_END)
	{
		Front.Shape(p, r * 2, r * 1.2f, {.72f, .77f, 1, .82f}, 0, 2, true);
	}
}

// 시트의 16칸은 전조와 개별 적중을 각각 한 바퀴 돈다. 동시에 가는 빛과 궤적도 같은 t로 읽는다.
static void Draw_Formation(const Paint& d, const json& Row, Point p, Point boss,
						   uint32_t iCircle, bool_t bReady, f32_t t, f32_t fAge, f32_t fRadius)
{
	const auto& form = Row.at("formation").get_ref<const string&>();
	const auto& layer = Row.at(bReady ? "ready" : "impact");
	const f32_t windup = Row.at("windup").get<f32_t>();
	const auto fTick = bReady ? t * windup : windup + t * 8.f;
	const auto fScale = layer.at("size").get<f32_t>();
	const f32_t r = 50.f * fRadius;
	const Paint fx{d.Out, d.Assets, layer.at("alpha").get<f32_t>()};
	const Point anchor = layer.at("anchor") == "boss" ? boss : p;
	const Point offset{anchor.x + layer.at("x").get<f32_t>(), anchor.y + layer.at("y").get<f32_t>()};

	if (form == "spotlight")
	{
		Draw_Spotlight(d, p, boss, iCircle, t, bReady, r);
		// 보랏빛 구체는 구속 실패자에게만 나타난다.
		return;
	}

	if (form == "mirror")
	{
		const Paint door{fx.Out, fx.Assets, fx.alpha * (bReady ? Ease(t * 8) : 1.f - Ease(t * 1.8f))};
		if (!iCircle)
		{
			// 문턱 중심은 실제 대피 칸이다. 보스가 사라진 다음에도 문틀은 섬광까지 남겨 둔다.
			const f32_t s = fScale / (bReady ? 242.f : 329.f);
			Draw_Mirror(door, {offset.x, offset.y - 55 * s}, fAge / 100.f, s);
			Draw_Sparks(door, {p.x, p.y - 112}, fAge * .021f, 1.12f);
		}
		else
		{
			const f32_t x = p.x - (bReady ? 212 * t : 212 + 284 * t);
			Draw_Ribbon(fx, {x, p.y + 151}, fAge / 95.f, 1.61f, false);
			Draw_Ribbon(fx, {x + 216, p.y + 146}, fAge / 78.f, 1.42f, false);
			if (!bReady)
			{
				d.Shape({x + 135, 350}, 1160, 1150, {1, .51f, .67f, .61f * (1 - t)}, 0, 0, true);
				CEffect_Venus::Draw_Branch(Row, fTick, {x, p.y}, boss, iCircle, d.Out);
			}
		}
		return;
	}

	if (form == "prison" && bReady)
	{
		const f32_t w = 190.f - 94.f * Ease(t);
		fx.Shape(p, w * 2, w * .74f, {.42f, .07f, .62f, .45f}, 0, 0, true);
		fx.Shape(p, w * 2, w * .74f, {1, .67f, .11f, .95f}, 0, 2, true);
		for (int i = 0; i < 38; ++i)
		{
			const auto a = 2 * Pi * (t * .27f + i / 38.f);
			const Point q{p.x + (w - 9) * cosf(a), p.y + (w - 9) * .37f * sinf(a)};
			fx.Shape(q, w * .18f, 8, {.16f, .06f, .17f, 1}, a + Pi * .5f, 3, true);
			fx.Shape(q, w * .18f, 8, {.83f, .55f, .28f, 1}, a + Pi * .5f, 1, true);
		}
	}
	if (form == "prison" && !bReady)
	{
		// 가방 바닥, 자일, 플레이어, 스킬 순서다. 플레이어가 중앙에서 공격해도 가죽과 자물쇠에 가리지 않는다.
		Draw_Narcissus(fx, p, fAge);
		const auto iBegin = d.Out.size();
		const Point orb{offset.x, offset.y - 18 + 9 * sinf(fAge * .11f)};
		const f32_t w = fScale * .53f;
		// 원본 가죽과 끈의 빛은 검정 바탕에 저장된다. 무늬가 남도록 암부만 채운 뒤
		// 각각의 실제 지름에 맞춰 여백을 복원하고 RGB를 더한다.
		fx.Shape(orb, w, w, {.16f, .043f, .28f, .96f});
		const auto Glow = [&](const char* pTexture, f32_t fSize, f32_t fAngle)
		{
			d.Out.push_back({pTexture, {orb.x - fSize * .5f, orb.y - fSize * .5f, fSize, fSize},
							 {0, 0, 1, 1}, {fx.alpha, fx.alpha, fx.alpha, fx.alpha}, Pass::ADDITIVE});
			d.Out.back().rotation = fAngle;
		};
		Glow(LeatherTexture, w * (368.f / 290.f), 0);
		const f32_t fTurn = fAge * .006f;
		const f32_t fWeave = w * (308.f / 298.f);
		d.Out.push_back({WeaveTexture, {orb.x - fWeave * .5f, orb.y - fWeave * .5f, fWeave, fWeave},
						 {0, 0, 1, 1}, {1, 1, 1, fx.alpha}, Pass::ALPHA_BLEND, false, false, fTurn});
		Glow(RopeTexture, w * (326.f / 298.f), fTurn);

		const auto iLock = d.Out.size();
		CEffect_Venus::Draw_Branch(Row, (.28f + .18f * sinf(fAge * .1f)) * windup,
								 {orb.x, orb.y + 84}, boss, 0, d.Out);
		if (d.Out.size() > iLock)
		{
			auto& lock = d.Out.back();
			lock.color.w *= fx.alpha;
			lock.color.x = 1.23f;
			lock.color.y = 1.16f;
		}
		for (auto i = iBegin; i < d.Out.size(); ++i)
		{
			d.Out[i].ground = true;
		}
		return;
	}

	if (form == "threads" || form == "corridor")
	{
		Draw_Threads(d, p, form == "corridor", bReady, t, iCircle);
		p.x = bReady ? boss.x : -120 + (iCircle ? 1.f - t : t) * 1500.f;
	}
	else if (form == "gemArc")
	{
		if (bReady)
		{
			// 보석은 도착 전에만 움직인다. 지면 판정 중심은 처음부터 확정된 좌표에 남긴다.
			const f32_t u = Ease(t * 3.1f);
			const Point vGem{boss.x + (offset.x - boss.x) * u,
							  boss.y - 96 + (offset.y - boss.y + 66) * u - 53 * sinf(Pi * u) + 7 * sinf(t * 10 + iCircle)};
			const int iFrame = min(39, int(t * 40.f));
			const auto uv = CSprite::Atlas_UV({320.f * (iFrame % 8), 280.f * (iFrame / 8), 320, 280}, {2560, 1400}, false);
			const f32_t w = fScale * (.62f + .34f * u);
			d.Out.push_back({GemTexture, {vGem.x - w * .5f, vGem.y - w * .4375f, w, w * .875f},
							 uv, {1, 1, 1, fx.alpha}, Pass::ALPHA_BLEND});
			fx.Star({vGem.x + w * .18f, vGem.y - 14}, 4.f + 3 * sinf(t * 18 + iCircle), {1, .91f, 1, 1});
			return;
		}
		fx.Sheet({p.x, p.y - 59}, 2, t, .97f, false, .81f);
		fx.Star({p.x, p.y - 69}, 46.f * (1 - t), {1, .59f, .98f, 1});
		Draw_Sparks(fx, {p.x, p.y - 56}, t * .63f, .74f);
	}
	else if (form == "constellation")
	{
		if (iCircle >= Shared::VENUS_STAR_LINE_INDEX)
		{
			Draw_StarLine(fx, p.y, r, fAge);
		}
		else
		{
			const f32_t fBeforeHit = bReady ? (1.f - t) * Shared::VENUS_STAR_WINDUP : -t * Shared::VENUS_STAR_TAIL;
			Draw_FallingStar(fx, p, fBeforeHit, r, iCircle % 2 ? -1.f : 1.f);
		}
		return;
	}
	else if (form == "gemini")
	{
		const auto pulse = fmodf(fAge + iCircle * 10.f, 40.f) / 40.f;
		Draw_StarBurst(fx, p, pulse * 20.f, r / 155.f);
		fx.Shape(p, r * 2, r * 1.2f, {.57f, .78f, 1, .9f}, 0, 2, true);
	}
	else if (form == "vortex")
	{
		for (int i = 0; i < 6; ++i)
		{
			const f32_t u = fmodf(.043f * fAge + i / 6.f, 1.f);
			const f32_t w = r * (2.7f - 2.5f * u);
			fx.Shape(p, w, w * .45f, {.72f, .38f + .55f * u, 1, .82f * sinf(Pi * u)},
					 .12f * sinf(i + fAge * .1f), 4, true);
			fx.Star({p.x + w * .5f * cosf(6 * u + i), p.y + w * .22f * sinf(6 * u + i)}, 6, {.89f, .79f, 1, 1});
		}
	}
	else if (form == "stomp" && !bReady)
	{
		fx.Shape(p, 2 * r * t, 1.2f * r * t, {1, .83f, .29f, 1 - t}, 0, 6, true);
		Draw_Sparks(fx, p, t, 1.3f);
	}
	const auto iBegin = d.Out.size();
	CEffect_Venus::Draw_Branch(Row, fTick, p, boss, iCircle, d.Out);
	if ((form == "constellation" || form == "gemini") && d.Out.size() > iBegin)
	{
		d.Out.back().ground = true;
	}
}

bool_t CEffect_Venus::Draw_Preview(const json& Row, f32_t fTick, Point vTarget, Point vBoss,
								 const CSpriteAsset& Assets, vector<FIELD_VISUAL>& Out, size_t* pLineStart)
{
	if (pLineStart)
	{
		*pLineStart = SIZE_MAX;
	}
	const string form = Row.value("formation", "");
	const auto areas = Shared::Venus_Areas(form);
	if (areas.empty() && form != "hearts")
	{
		return false;
	}
	const int iWindup = Row.at("windup").get<int>();
	const int iDuration = Row.at("logicDuration").get<int>();
	const int iEnd = iWindup + max(8, iDuration);
	if (fTick < 0 || fTick >= iEnd)
	{
		return true;
	}

	const Paint d{Out, Assets, 1.f};
	if (form == "constellation")
	{
		// 편집기는 서버의 이동 표본이 없으므로 커서에 상대적인 네 걸음을 기록 위치로 사용한다.
		constexpr Point Trail[]{{0, 0}, {-195, 90}, {125, 60}, {280, -30}};
		static_assert(size(Trail) == Shared::VENUS_STAR_COUNT);
		const auto fRadius = Row.at("radius").get<f32_t>();
		for (uint32_t i = 0; i < size(Trail); ++i)
		{
			const f32_t fAge = fTick - i * Shared::VENUS_STAR_STEP;
			if (fAge < 0 || fAge >= iWindup + Shared::VENUS_STAR_TAIL)
			{
				continue;
			}

			const Point p{vTarget.x + Trail[i].x, vTarget.y + Trail[i].y};
			const bool_t bReady = fAge < iWindup;
			const auto t = bReady ? fAge / iWindup : (fAge - iWindup) / Shared::VENUS_STAR_TAIL;
			Draw_Formation(d, Row, p, vBoss, i, bReady, t, fTick, fRadius);
		}
		Draw_StarTarget(d, vTarget, fTick);
		if (fTick >= Shared::VENUS_STAR_LINE_READY)
		{
			if (pLineStart)
			{
				*pLineStart = Out.size();
			}
			for (int y : Shared::VENUS_STAR_LINE_Y)
			{
				Draw_Formation(d, Row, {0, 265.f + 30.f * y}, vBoss, Shared::VENUS_STAR_LINE_INDEX,
							   fTick < Shared::VENUS_STAR_LINE_HIT, 0.f, fTick,
							   fRadius * f32_t(Shared::VENUS_STAR_LINE_RADIUS_SCALE));
			}
		}
		return true;
	}
	const auto Draw = [&](Point pos, uint32_t i, int delay, int length)
	{
		const int hit = iWindup + min(delay, iDuration - 1);
		const int end = length ? min(iEnd, hit + max(8, length)) : iEnd;
		if (fTick >= end)
		{
			return;
		}
		const bool_t ready = fTick < hit;
		const auto t = ready ? fTick / hit : (fTick - hit) / (end - hit);
		const auto radius = form == "spotlight" ? 2.f : Row.at("radius").get<f32_t>();
		if (ready && form != "spotlight" && form != "mirror" && form != "threads" &&
			form != "corridor" && form != "prison" && form != "constellation" && form != "gemini")
		{
			d.Shape(pos, 100 * radius, 60 * radius, {.75f, .02f, .18f, .28f}, 0, 0, true);
			d.Shape(pos, 100 * radius, 60 * radius, {1, .92f, 1, 1}, 0, 2, true);
			d.Shape(pos, 100 * radius * t, 60 * radius * t, {.96f, .01f, .13f, .34f}, 0, 0, true);
		}
		Draw_Formation(d, Row, pos, vBoss, i, ready, t, fTick, radius);
	};
	if (form == "hearts")
	{
		Draw(vTarget, 0, 0, 8);
		Draw({vTarget.x - 150, vTarget.y}, 1, 12, 8);
		Draw({vTarget.x + 150, vTarget.y}, 2, 12, 8);
	}
	for (size_t i = 0; i < areas.size(); ++i)
	{
		Draw(Area_Center(areas[i]), uint32_t(i), areas[i].delay, areas[i].duration);
	}
	if (form == "spotlight" && fTick >= iWindup)
	{
		Draw_Bind(d, vTarget, fTick - iWindup, f32_t(iDuration - 14), f32_t(iDuration));
	}
	if (form == "constellation" || form == "gemini")
	{
		Draw_StarTarget(d, vTarget, fTick);
	}
	return true;
}

void CEffect_Venus::Evaluate(const Shared::S2C_STATE& State, f32_t fExtraTicks, const CSpriteAsset& Assets,
							const CEffect&, vector<FIELD_VISUAL>& Out, optional<Point> vFeet)
{
	if (!State.venus.gate || State.phase != "battle")
	{
		return;
	}

	const auto boss = find_if(State.enemies.begin(), State.enemies.end(), [](const auto& actor)
	{
		return actor.kind == "warden" && actor.hp > 0;
	});

	if (boss == State.enemies.end())
	{
		return;
	}

	const Point pos{65.f + 50.f * boss->x, 265.f + 30.f * boss->y};
	optional<f32_t> starAge;

	for (const auto& event : State.bossCues)
	{
		f32_t tick{};
		const Point target{65.f + 50.f * event.x, 265.f + 30.f * event.y};
		const auto* pRow = Find_Branch(Assets, event, State.venus.gate);
		if (event.effectId == "venus.shatter")
		{
			// 유리 파편은 전장 전환을 담당하는 레벨에서 한 번만 그린다.
			continue;
		}
		if (event.effectId == "venus.bind")
		{
			if (State.tick >= event.startTick && State.tick < event.endTick)
			{
				Draw_Bind({Out, Assets, 1.f}, target, f32_t(State.tick - event.startTick) + fExtraTicks,
						  f32_t(event.hitTick - event.startTick), f32_t(event.endTick - event.startTick));
			}
			continue;
		}
		if (pRow)
		{
			if (CEffect::Boss_Time(event, State.tick, fExtraTicks, tick))
			{
				const bool_t bReady = event.stage == "telegraph";
				const auto iLength = bReady ? event.hitTick - event.startTick : event.endTick - event.hitTick;
				f32_t t = min(.99999f, tick / max(1.f, f32_t(iLength)));
				if (bReady && pRow->at("formation") == "constellation")
				{
					// startTick은 연출 전체의 시작이다. 개인 원은 자기 착탄 직전 20틱 동안만 채운다.
					t = clamp(1.f - (f32_t(iLength) - tick) / Shared::VENUS_STAR_WINDUP, 0.f, .99999f);
				}
				const f32_t fAge = bReady ? tick : tick + f32_t(event.hitTick - event.startTick);
				if (!starAge && (pRow->at("formation") == "constellation" || pRow->at("formation") == "gemini"))
				{
					starAge = fAge;
				}
				Draw_Formation({Out, Assets, 1.f}, *pRow, target, pos, event.circleIndex, bReady, t, fAge, f32_t(event.radius));
			}
			continue;
		}

		// 예전 녹화 표본과 공통 전조는 관문별 기본 연출로 재생한다.
		const auto* pPattern = Find_Pattern(State.venus.gate, event.patternId);
		if (!pPattern || !Sample(event, State.tick, fExtraTicks, pPattern->fWindup, tick))
		{
			continue;
		}

		for (const auto& cue : pPattern->Cues)
		{
			if (!cue.once || event.circleIndex == 0)
			{
				// 전조·타격 시트는 직후 CEffect::Evaluate가 패킷의 effectId로 한 번만 그린다.
				Draw_GateLayer(cue, tick - cue.start, target, pos, f32_t(event.radius), Assets, Out);
			}
		}
	}
	if (starAge)
	{
		Draw_StarTarget({Out, Assets, 1.f}, vFeet, *starAge);
	}
}

optional<CEffect_Venus::CUT_IN> CEffect_Venus::Get_CutIn(const Shared::S2C_STATE& State, f32_t fExtraTicks)
{
	if (!State.venus.gate || State.venus.gate > 3 || State.phase != "battle")
	{
		return nullopt;
	}

	for (const auto& event : State.bossCues)
	{
		f32_t tick{};
		const auto* pPattern = Find_Pattern(State.venus.gate, event.patternId);

		if (pPattern && event.circleIndex == 0 && event.stage == "telegraph" &&
			Sample(event, State.tick, fExtraTicks, pPattern->fWindup, tick))
		{
			// 남은 시간은 편집 표의 기본 길이가 아니라 실제 발생의 hitTick에서 계산한다.
			const auto i = State.venus.gate - 1;
			const f32_t fProgress = tick / pPattern->fWindup;
			const f32_t fLeft = max(0.f, f32_t(event.hitTick - State.tick) - clamp(fExtraTicks, 0.f, 1.99f));
			const auto iMs = static_cast<uint32_t>(ceilf(fLeft * 1000.f / Shared::TICKS_PER_SECOND));

			return CUT_IN{CutIns[i], Lines[i], Fade(fProgress), i == 1 ? 397.f : 270.f,
						  pPattern->pName, fProgress, iMs};
		}
	}

	return nullopt;
}

int CEffect_Venus::Get_WindupTicks(uint8_t iGate, string_view strPattern)
{
	const auto* pPattern = Find_Pattern(iGate, strPattern);

	return pPattern ? static_cast<int>(pPattern->fWindup) : 0;
}

span<const CEffect_Venus::CUE> CEffect_Venus::Get_Pattern(uint8_t iGate, string_view strPattern)
{
	const auto* pPattern = Find_Pattern(iGate, strPattern);

	return pPattern ? pPattern->Cues : span<const CUE>{};
}

void CEffect_Venus::Draw_Cue(const CUE& cue, f32_t fLocalTick, Point vTarget, Point vBoss, f32_t fRadius,
							const CSpriteAsset& Assets, const CEffect& Effects, vector<FIELD_VISUAL>& Out)
{
	// 편집기에서 한 행만 독립적으로 볼 때는 서버 패킷이 없다. 기존 단독 미리보기의 섬광을 유지한다.
	Draw_GateLayer(cue, fLocalTick, vTarget, vBoss, fRadius, Assets, Out);

	if (cue.type == Kind::BURST && fLocalTick >= 0.f && fLocalTick < cue.duration && cue.scale > 0.f)
	{
		Point vCenter = cue.anchor == Anchor::TARGET ? vTarget : vBoss;
		vCenter.x += cue.x;
		vCenter.y += cue.y;

		const f32_t fRadiusX = 50.f * fRadius * cue.scale;
		const f32_t fRadiusY = .58f * fRadiusX;
		Effects.Clip(Out, "boss.impact", {vCenter.x - fRadiusX, vCenter.y - fRadiusY, 2 * fRadiusX, 2 * fRadiusY},
					 .78f, fLocalTick / cue.duration * 8.f);
	}
}

static void Draw_GateLayer(const Cue& cue,
					f32_t fLocalTick,
					Point vTarget,
					Point vBoss,
					f32_t fRadius,
					const CSpriteAsset& Assets,
					vector<FIELD_VISUAL>& Out)
{
	if (fLocalTick < 0.f || fLocalTick >= cue.duration || cue.scale <= 0.f)
	{
		return;
	}

	const f32_t t = fLocalTick / cue.duration;
	const f32_t s = cue.scale;
	const bool_t flash = cue.type == Kind::BURST || cue.type == Kind::WAVE;
	const Paint draw{Out, Assets, flash ? min(1.f, (1 - t) * 3.f) : Fade(t)};
	Point p = cue.anchor == Anchor::TARGET ? vTarget : vBoss;
	p.x += cue.x;
	p.y += cue.y;

	switch (cue.type)
	{
	case Kind::MIRROR:
		Draw_Mirror(draw, p, t, s);
		break;
	case Kind::RIBBON:
		Draw_Ribbon(draw, p, t, s);
		break;
	case Kind::VENUS_GEM:
	{
		// 원본의 세 그림을 같은 중심에 합친 8×5 시트다. 발광을 다시 더하면 금테까지 하얗게 뜬다.
		const int iFrame = min(39, static_cast<int>(t * 40.f));
		const auto vUV = CSprite::Atlas_UV({320.f * (iFrame % 8), 280.f * (iFrame / 8), 320, 280},
										  {2560, 1400}, false);
		const f32_t fSize = .45f * s;
		const f32_t w = 320.f * fSize, h = 280.f * fSize;
		Out.push_back({GemTexture, {p.x - w * .5f, p.y - h * .5f, w, h}, vUV,
					   {1, 1, 1, draw.alpha}, Pass::ALPHA_BLEND});
		break;
	}
	case Kind::JEWEL:
		Draw_Jewel(draw, p, t, s);
		break;
	case Kind::SPARKS:
		Draw_Sparks(draw, p, t, s);
		break;
	case Kind::WAVE:
		Draw_Wave(draw, p, t, s, vTarget.x < vBoss.x ? -1.f : 1.f);
		break;
	case Kind::DOME:
		Draw_StarBurst(draw, p, t * 20.f, .37f * fRadius * s);
		break;
	case Kind::RIFT:
		Draw_Rift(draw, p, t, s);
		break;
	case Kind::BURST:
	{
		const f32_t r = 50 * fRadius * s;
		draw.Sheet(p, 2, t, r / 77.f);
		draw.Star(p, 20 * (1 - t) * s, {1, .91f, .56f, 1});
		break;
	}
	}
}

HRESULT CEffect_Venus::Ready_CutIns(CSpriteAsset& Assets)
{
	if (FAILED(Assets.Load_Texture(LeatherTexture, LeatherTexture)) ||
		FAILED(Assets.Load_Texture(WeaveTexture, WeaveTexture)) ||
		FAILED(Assets.Load_Texture(RopeTexture, RopeTexture)) ||
		FAILED(Assets.Load_Texture(MirrorTexture, MirrorTexture)) ||
		FAILED(Assets.Load_Texture(GemTexture, GemTexture)))
	{
		return E_FAIL;
	}

	for (int iGate = 1; iGate <= 3; ++iGate)
	{
		for (int iPhase = 1; iPhase <= (iGate == 3 ? 4 : 1); ++iPhase)
		{
			for (const auto* pID : {"tide", "sink"})
			{
				for (bool_t bReady : {true, false})
				{
					const auto strKey = Branch_Texture(iGate, iPhase, pID, bReady);
					if (FAILED(Assets.Load_Texture(strKey, strKey)))
					{
						return E_FAIL;
					}
				}
			}
		}
	}

	for (const auto* pTexture : CutIns)
	{
		if (FAILED(Assets.Load_Texture(pTexture, pTexture)))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

NS_END
