#include "Effect_Vanitas.h"

NS_BEGIN(Client)

static constexpr const char* BodyImage = "Paradox/Vanitas/body.png";
static constexpr const char* MoteImage = "Paradox/Vanitas/mote.png";
static constexpr f32_t Tau = 6.2831853f;

// enhancedvanitasunit_m.img의 실제 시트 사각형과 발 기준 오프셋이다. 자세 번호는 출처 표와 같다.
static constexpr SPRITE_FRAME Idle{{0, 0, 78, 141}, -39, -141};
static constexpr SPRITE_FRAME Walk[] = {
	{{617, 0, 62, 139}, -31, -139}, {{680, 0, 66, 142}, -33, -142},
	{{747, 0, 68, 143}, -35, -143}, {{816, 0, 65, 144}, -34, -144},
	{{882, 0, 65, 142}, -35, -142}, {{948, 0, 65, 141}, -37, -141},
	{{0, 145, 64, 140}, -39, -140}, {{65, 145, 62, 141}, -31, -141}
};
static constexpr SPRITE_FRAME Scatter[] = {
	{{128, 145, 102, 129}, -41, -129}, {{231, 145, 95, 145}, -39, -145},
	{{327, 145, 141, 103}, -38, -103}, {{469, 145, 93, 106}, -39, -106},
	{{563, 145, 86, 122}, -36, -122}
};
static constexpr SPRITE_FRAME Front[] = {
	{{650, 145, 77, 127}, -42, -127}, {{728, 145, 80, 135}, -47, -135},
	{{809, 145, 93, 115}, -40, -115}, {{903, 145, 115, 97}, -36, -97},
	{{0, 291, 116, 98}, -36, -98}, {{117, 291, 116, 98}, -36, -98},
	{{234, 291, 116, 98}, -36, -98}
};

using Visuals = vector<FIELD_VISUAL>;
using Pass = VTXTEX_PASS;
using Cue = Shared::STATE_BOSS_CUE;

static void Shape(Visuals& Out, float2_t vCenter, f32_t w, f32_t h, float4_t vColor,
	Pass ePass, bool_t bGround, f32_t fAngle = 0, f32_t fStroke = 0)
{
	Out.push_back({{}, {vCenter.x - w * .5f, vCenter.y - h * .5f, w, h}, {0, 0, 1, 1},
		vColor, ePass, false, bGround, fAngle, fStroke});
}

static void Draw_Front(Visuals& Out, float2_t vFeet, bool_t bRight, f32_t fHalfHeight, f32_t t, bool_t bImpact)
{
	const f32_t fWidth = bRight ? 1240.f - vFeet.x : vFeet.x - 40.f;
	const f32_t fDir = bRight ? 1.f : -1.f;
	const float2_t vCenter{vFeet.x + fDir * fWidth * .5f, vFeet.y};

	if (!bImpact)
	{
		const f32_t fFill = max(1.f, fHalfHeight * t);

		Shape(Out, vCenter, fWidth, 2 * fFill, {1, .012f, .08f, .62f + .30f * t}, Pass::COLOR, true);

		for (const f32_t fSide : {-1.f, 1.f})
		{
			Shape(Out, {vCenter.x, vCenter.y + fSide * fHalfHeight}, fWidth, 1.5f,
				{1, .61f, .69f, .85f}, Pass::COLOR, true);
			Shape(Out, {vCenter.x, vCenter.y + fSide * fFill}, fWidth, 2,
				{1, .82f, .83f, .99f}, Pass::COLOR, true);
		}

		return;
	}

	const f32_t fFade = 1.f - t;

	Shape(Out, vCenter, fWidth, 2 * fHalfHeight, {.55f, .035f, .88f, .55f * fFade}, Pass::COLOR, true);

	for (int i = 0; i < 18; ++i)
	{
		const f32_t fX = vFeet.x + fDir * fWidth * ((i + .5f) / 18.f);
		const f32_t fY = vFeet.y + fHalfHeight * .76f * sinf(i * 2.4f);
		const f32_t fRise = (95 + 45 * sinf(i * 3.7f)) * (.7f + t);

		Shape(Out, {fX, fY}, 104, 39, {.51f, .03f, .86f, .62f * fFade}, Pass::ELLIPSE, true);
		Shape(Out, {fX, fY - .44f * fRise}, 17 * fFade + 1, fRise,
			{.74f, .13f, 1, .83f * fFade}, Pass::ELLIPSE, false, fDir * .38f);
		Shape(Out, {fX, fY - .44f * fRise}, 3, fRise, {1, .71f, 1, fFade}, Pass::COLOR, false, fDir * .38f);
	}
}

static void Draw_Scatter(Visuals& Out, const Cue& Event, float2_t vFeet, float2_t vPoint, f32_t t, bool_t bImpact)
{
	const f32_t fRadius = static_cast<f32_t>(Event.radius);

	if (!bImpact)
	{
		const f32_t fTravel = clamp((t - .13f) / .68f, 0.f, 1.f);
		const f32_t fX = vFeet.x + (vPoint.x - vFeet.x) * fTravel;
		const f32_t fY = vFeet.y + (vPoint.y - vFeet.y) * fTravel -
			139.f * (1.f - fTravel) - 125.f * sinf(fTravel * Tau * .5f);

		// 원 중심이 착탄 지점이다. 공중의 원은 투척물과 함께 이동한다.
		Shape(Out, vPoint, 100 * fRadius, 60 * fRadius, {.88f, .97f, 1, .36f + .52f * t},
			Pass::ELLIPSE, true, 0, 1.6f);

		if (t >= .13f)
		{
			Shape(Out, {fX, fY}, 114, 114, {1, 1, 1, .58f + .37f * cosf(t * 8 * Tau)},
				Pass::ELLIPSE, false, 0, 1.8f);
			Out.push_back({MoteImage, {fX - 11, fY - 10, 22, 20}, {0, 0, 1, 1}, {1, 1, 1, 1},
				Pass::POINT_SPRITE, false, false, t * 10});
		}

		return;
	}

	const f32_t fFade = 1 - t;

	for (int i = 0; i < 10; ++i)
	{
		const f32_t fAngle = i * Tau / 10 + Event.circleIndex;
		const float2_t vRay{vPoint.x + (24 + 45 * t) * cosf(fAngle), vPoint.y - 23 + (24 + 38 * t) * sinf(fAngle)};

		Shape(Out, vRay, 70, 55, {.012f, .09f, .095f, .51f * fFade}, Pass::ELLIPSE, false);
		Shape(Out, vRay, 53, 36, {.01f, .86f, .72f, .4f * fFade * fFade}, Pass::ELLIPSE, false);
		Shape(Out, vRay, 86, 2, {.49f, 1, .96f, fFade * fFade}, Pass::COLOR, false, fAngle);
	}

	Shape(Out, {vPoint.x, vPoint.y - 23}, 21, 21, {.81f, 1, 1, fFade}, Pass::ELLIPSE, false);
}

bool_t CEffect_Vanitas::Is_Active(const Shared::S2C_STATE& State)
{
	return State.paradox && Shared::Paradox_Template(State.paradox->gate) == 5 &&
		(State.enemies.empty() || State.enemies.front().kind == "warden");
}

SPRITE_LAYER CEffect_Vanitas::Body(const Shared::S2C_STATE& State, f32_t fExtraTicks,
	float2_t vFeet, bool_t bFlip, bool_t bWalk)
{
	auto Frame = bWalk ? Walk[State.tick / 2 % size(Walk)] : Idle;

	if (!State.bossCues.empty())
	{
		const auto& Event = State.bossCues.front();
		f32_t fElapsed{};

		if (CEffect::Boss_Time(Event, State.tick, fExtraTicks, fElapsed))
		{
			if (Event.patternId == "vanitas.front")
			{
				Frame = Event.stage == "impact" ? Front[2 + min(4, int(fElapsed * .5f))] : Front[fElapsed >= 4];
			}
			else if (Event.patternId == "vanitas.scatter" && Event.stage == "telegraph")
			{
				Frame = Scatter[min(4, int(fElapsed * .5f))];
			}
		}
	}

	SPRITE_LAYER Body;
	Body.strTexture = BodyImage;
	Body.Rect = CSprite::Frame_Rect(Frame, vFeet, 1.60f, bFlip);
	Body.vUV = CSprite::Atlas_UV(Frame.Source, {1018, 389}, bFlip);

	return Body;
}

void CEffect_Vanitas::Evaluate(const Shared::S2C_STATE& State, f32_t fExtraTicks, Visuals& Out)
{
	if (!Is_Active(State) || State.phase != "battle" || State.enemies.empty())
	{
		return;
	}

	const auto& Boss = State.enemies.front();
	const float2_t vFeet{65.f + 50.f * Boss.x, 265.f + 30.f * Boss.y};

	Shape(Out, vFeet, 260, 80, {.03f, .92f, 1, .88f}, Pass::ELLIPSE, true, 0, 3);
	Shape(Out, vFeet, 228, 70, {.95f, .05f, .28f, .73f}, Pass::ELLIPSE, true, 0, 2);

	for (const auto& Event : State.bossCues)
	{
		f32_t fElapsed{};

		if (Event.hitTick <= Event.startTick || Event.endTick <= Event.hitTick ||
			!CEffect::Boss_Time(Event, State.tick, fExtraTicks, fElapsed))
		{
			continue;
		}

		const bool_t bImpact = Event.stage == "impact";
		const auto iDuration = bImpact ? Event.endTick - Event.hitTick : Event.hitTick - Event.startTick;
		const auto t = clamp(fElapsed / static_cast<f32_t>(iDuration), 0.f, 1.f);
		const float2_t vPoint{65.f + 50.f * Event.x, 265.f + 30.f * Event.y};

		if (Event.patternId == "vanitas.front")
		{
			Draw_Front(Out, vPoint, Boss.facing > 0, static_cast<f32_t>(30 * Event.radius), t, bImpact);
		}
		else if (Event.patternId == "vanitas.scatter")
		{
			Draw_Scatter(Out, Event, vFeet, vPoint, t, bImpact);
		}
	}
}

HRESULT CEffect_Vanitas::Ready(CSpriteAsset& Assets)
{
	if (FAILED(Assets.Load_Texture(BodyImage, BodyImage)))
	{
		return E_FAIL;
	}

	return Assets.Load_Texture(MoteImage, MoteImage);
}

HRESULT CEffect::Load_VanitasSounds()
{
	// 다른 레벨의 시퀀서와 독립된 네 구간이다. 원본 파일과 구간을 전부 확인한 뒤 한 번에 등록한다.
	try
	{
		const string Folder = "Paradox/Vanitas/";
		const auto Root = m_Root / "Resource" / Folder;
		ifstream Input(Root / "audio.json", ios::binary);
		const auto Audio = json::parse(Input);
		const auto& Tracks = Audio.at("tracks");

		if (Audio.at("version") != 1 || !Tracks.is_array() || Tracks.size() != 4)
		{
			return E_INVALIDARG;
		}

		map<string, vector<ACTION_CUE>> SoundsByStage;

		for (const auto& Track : Tracks)
		{
			ACTION_CUE Sound;
			Sound.eKind = CUE_KIND::SOUND;
			Track.at("stage").get_to(Sound.strID);

			const auto& ID = Sound.strID;

			if ((ID != "vanitas.scatter.telegraph" && ID != "vanitas.scatter.impact" &&
				 ID != "vanitas.front.telegraph" && ID != "vanitas.front.impact") ||
				SoundsByStage.contains(ID) || m_Actions.contains(ID))
			{
				return E_INVALIDARG;
			}

			const auto File = Track.at("file").get<string>();

			if ((File != "throw.wav" && File != "impact.wav" && File != "cast.wav") ||
				!filesystem::is_regular_file(Root / File))
			{
				return E_INVALIDARG;
			}

			Sound.strAsset = Folder + File;
			Track.at("startTick").get_to(Sound.fStartTick);
			Track.at("endTick").get_to(Sound.fEndTick);

			if (!(0 <= Sound.fStartTick && Sound.fStartTick < Sound.fEndTick && Sound.fEndTick <= 40))
			{
				return E_INVALIDARG;
			}

			SoundsByStage[ID].push_back(move(Sound));
		}

		m_Actions.merge(SoundsByStage);
		return S_OK;
	}
	catch (const exception&)
	{
		return E_INVALIDARG;
	}
}

NS_END
