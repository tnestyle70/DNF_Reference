#include "Effect_Breaker.h"

NS_BEGIN(Client)

// 서버의 시전 ID는 그대로 두고 브레이커 전용 아틀라스와 시퀀서에서 재생할 키만 선택한다.
SKILL_EFFECT_STYLE CEffect::Select_BreakerEffect(uint8_t iSlot, string& OutEffect) const
{
	SKILL_EFFECT_STYLE Style{};

	if (iSlot == BasicSlot)
	{
		OutEffect = "breaker.basic";
	}

	if (iSlot == CtrlSlot)
	{
		OutEffect = "breaker.seabane";
	}

	if (iSlot == AltSlot)
	{
		OutEffect = "g";
	}

	// W~G의 크기와 불투명도는 이펙트 이름을 바꿔도 그 슬롯의 설정을 유지한다.
	if (iSlot >= FirstExtraSlot)
	{
		const size_t iStyle = iSlot - FirstExtraSlot;

		if (iStyle < m_SkillStyle.size())
		{
			Style = m_SkillStyle[iStyle];
		}
	}

	return Style;
}

void CEffect::Draw_BreakerNeo(vector<FIELD_VISUAL>& draws, f32_t tick, f32_t opacity)
{
	const auto found = m_Actions.find("breaker.neo");

	if (found == m_Actions.end())
	{
		Clip(draws, "neo", {0, 0, 1280, 720}, opacity, tick, true);
		return;
	}

	// 반투명 그림은 먼저 그린 색을 사용한다. 배경 → 스킬 → 컷인 순서와 같은 종류 안의 트랙 순서를 보존한다.
	for (const auto layer : {CUE_KIND::BACKDROP, CUE_KIND::EFFECT, CUE_KIND::CINEMATIC})
	{
		for (const auto& cue : found->second)
		{
			if (cue.eKind != layer || tick < cue.fStartTick || tick >= cue.fEndTick)
			{
				continue;
			}

			if (cue.eKind == CUE_KIND::BACKDROP)
			{
				draws.push_back({cue.strAsset,
								 cue.CanvasRect,
								 {0, 0, 1, 1},
								 {1, 1, 1, opacity},
								 Engine::VTXTEX_PASS::POINT_SPRITE,
								 true});
			}
			else
			{
				Clip(draws, cue.strAsset, cue.CanvasRect, opacity, tick - cue.fStartTick, true);
			}
		}
	}
}

using TINT = Engine::float4_t;
static const TINT Cyan{.16f, 1.f, 1.36f, 1.f};
static const TINT Pink{1.55f, .16f, .53f, 1.f};
static const TINT Ice{.52f, .95f, 1.33f, 1.f};
static const TINT Ruby{1.68f, .065f, .16f, 1.f};
static const TINT Gold{1.35f, .78f, .35f, 1.f};

// 보조 시트는 모두 카탈로그의 0.4초 클립이다. 기술 안의 구간만 0~1로 바꿔 각 시트의 fps로 샘플링한다.
static f32_t Phase(f32_t t, f32_t begin, f32_t end)
{
	return (t - begin) / (end - begin);
}

// 사각형과 타원의 월드 좌표는 같은 발 기준점에서 구한다. 나무통과 판자는 별도 스크린샷을 읽지 않는다.
static void Shape(vector<FIELD_VISUAL>& draws, f32_t x, f32_t y, f32_t w, f32_t h, TINT color, f32_t angle,
		   bool_t oval = false, f32_t stroke = 0.f)
{
	draws.push_back({{}, {x - .5f * w, y - .5f * h, w, h}, {0, 0, 1, 1}, color,
					 oval ? Engine::VTXTEX_PASS::ELLIPSE : Engine::VTXTEX_PASS::COLOR,
					 false, false, angle, stroke});
}

static void Debris(vector<FIELD_VISUAL>& draws, f32_t t, f32_t x, f32_t y, f32_t size, f32_t opacity, bool_t wood)
{
	if (t < 0.f || t >= 1.f)
	{
		return;
	}

	const f32_t alpha = opacity * clamp((1.f - t) * 4, 0.f, 1.f);

	// 같은 스냅샷에서 파편이 순간이동하지 않게 판자의 길이와 초기 속도는 번호로 고정한다.
	for (int i = 0; i < 11; ++i)
	{
		const f32_t speed = (i % 2 ? 1.f : -1.f) * (68.f + (i * 67) % 313);
		const f32_t flight = t * (1.f + .043f * i);
		const f32_t height = (114.f + (i * 73) % 202) * 4.f * flight * (1.f - flight);

		if (height < 0)
		{
			continue;
		}

		const f32_t px = x + speed * flight * size;
		const f32_t py = y - size * height;
		const f32_t angle = i * .88f + flight * (i % 2 ? 7.f : -9.f);
		const f32_t w = size * ((wood ? 19.f : 7.f) + (i * 29) % (wood ? 50 : 15));
		const f32_t h = size * (4.f + (i * 5) % 9);

		Shape(draws, px, py, w + 3, h + 3, {.085f, .062f, .06f, alpha}, angle);

		const f32_t value = .31f + .065f * (i % 4);

		Shape(draws, px, py, w, h, wood ? TINT{value, value * .71f, value * .48f, alpha}
										 : TINT{value, value, value + .03f, alpha}, angle);
	}
}

struct BREAKER_LAYERS
{
	const CEffect& effect;
	vector<FIELD_VISUAL>& draws;
	const BREAKER_CAST_VIEW& view;
	f32_t facing;

	// 원본 아틀라스 경로와 이펙트 스타일은 Clip에서 처리한다. 빛을 더하는 잔상에만 가산 패스를 쓴다.
	void Play(const char* id, f32_t t, f32_t x, f32_t y, f32_t w, f32_t h, TINT tint, f32_t opacity = 1.f,
			  f32_t rotation = 0.f, bool_t light = false) const
	{
		if (t < 0.f || t >= 1.f || opacity <= 0.f || w <= 0 || h <= 0)
		{
			return;
		}

		w *= view.scale;
		h *= view.scale;

		const size_t count = draws.size();
		const f32_t fade = min(1.f, (1.f - t) * 4.f);
		effect.Clip(draws, id, {x - .5f * w, y - .5f * h, w, h}, view.alpha * opacity * fade, t * 8.f);

		if (draws.size() == count)
		{
			return;
		}

		auto& layer = draws.back();

		if (view.mirror)
		{
			layer.uv.x += layer.uv.z;
			layer.uv.z *= -1.f;
		}

		layer.rotation += facing * rotation;

		if (light)
		{
			layer.pass = Engine::VTXTEX_PASS::ADDITIVE;
		}

		// BS_Additive는 ONE + ONE이다. 잔광의 소멸과 파티원 투명도는 RGB에도 곱한다.
		const f32_t intensity = layer.pass == Engine::VTXTEX_PASS::ADDITIVE ? layer.color.w : 1.f;
		layer.color.x *= tint.x * intensity;
		layer.color.y *= tint.y * intensity;
		layer.color.z *= tint.z * intensity;
	}

	void Splash(f32_t t, f32_t x, f32_t y, f32_t width) const
	{
		Play("g", t, x, y - .13f * width, width, .5f * width, Ice, .96f);
		Play("focus", t, x, y, width * (1.f + .25f * t), .29f * width, Cyan, .92f, 0, true);
	}

	void Dust(f32_t t, f32_t x, f32_t y) const
	{
		for (int i = 0; i < 5; ++i)
		{
			const f32_t u = Phase(t, .037f * i, 1.f);
			const f32_t w = 238.f + 57.f * u;

			Play("pulse", u * .69f, x + (i - 2) * (52.f + 81.f * u), y - 22.f - u * (25 + i * 6),
				 w, w * .56f, {1.95f, 1.32f, 1.14f, 1}, .87f);
		}
	}

	// 넓은 수평 원 위를 도는 적·청 궤적이다. 두 끝에 붙은 흰 물보라가 회전 횟수와 방향을 보여 준다.
	void Spin(f32_t t, f32_t x, f32_t y, int turns, f32_t width) const
	{
		if (t < 0.f || t >= 1.f)
		{
			return;
		}

		const f32_t phase = t * turns;
		const f32_t u = phase - floor(phase);
		const f32_t angle = u * 6.2831853f;
		const f32_t tilt = -.12f + .08f * sin(angle);
		const f32_t radius = width * .42f * view.scale;

		Play("focus", u * .52f, x, y, width, width * .33f, Cyan, .98f, tilt);
		Play("surge", u * .61f, x, y, width * .93f, width * .36f, Pink, .94f, tilt);

		for (int side : {-1, 1})
		{
			const f32_t px = x + facing * side * radius * cos(angle);
			const f32_t py = y + side * radius * .24f * sin(angle);

			Play("y", u * .32f, px, py, width * .47f, width * .17f, side == 1 ? Cyan : Ice,
				 .94f, tilt + .20f * sin(angle), true);
		}
	}

	void Thrust(f32_t t, f32_t x, f32_t y, f32_t length) const
	{
		Play("d", t * .88f, x, y, length, 247, Cyan);
		Play("w", t, x + facing * 40, y, length, 105, Ice, .93f, 0, true);
		Play("t", t, x, y + 21, length * .84f, 80, Pink, .89f, 0, true);
	}
};

void Draw_BreakerBarrel(vector<FIELD_VISUAL>& draws, Engine::float2_t feet, f32_t scale, f32_t alpha, f32_t angle)
{
	if (alpha <= 0 || scale <= 0)
	{
		return;
	}

	const f32_t c = cos(angle), s = sin(angle);
	const auto part = [&](f32_t x, f32_t y, f32_t w, f32_t h, TINT color, bool_t oval = false, f32_t stroke = 0.f)
	{
		color.w *= alpha;
		Shape(draws, feet.x + (x * c - y * s) * scale, feet.y + (x * s + y * c) * scale,
			  w * scale, h * scale, color, angle, oval, stroke * scale);
	};
	const TINT rim{.14f, .11f, .095f, 1};
	const TINT iron{.42f, .43f, .48f, 1};

	part(0, -7, 78, 23, rim, true);
	part(0, -46, 80, 82, rim);
	part(0, -46, 88, 82, rim, true);

	for (int i = -3; i <= 3; ++i)
	{
		const f32_t shade = .55f - .055f * abs(i + 1);

		part(11.f * i, -45, 10, 80, {shade, shade * .71f, shade * .46f, 1});
	}

	for (f32_t band : {-69.f, -22.f})
	{
		part(0, band, 85, 12, rim);
		part(0, band, 84, 8, iron);
		part(-12, band - 1, 24, 3, {.77f, .76f, .72f, 1});

		for (f32_t bolt : {-25.f, 25.f})
		{
			part(bolt, band, 4, 4, rim, true);
		}
	}

	part(0, -86, 81, 25, rim, true);
	part(0, -86, 76, 21, iron, true);
	part(0, -86, 66, 15, {.34f, .23f, .16f, 1}, true);
	part(0, -86, 60, 2, rim);
	part(0, -85, 27, 10, {.55f, .37f, .22f, 1}, true, 2);
}

// 이 레이어는 시전자의 위치·시선과 서버가 보낸 목표점만 사용한다. 기본 시트와 스킬 트리 분기는 Cast에서 유지한다.
void Draw_BreakerLayers(const CEffect& effects, vector<FIELD_VISUAL>& draws, uint8_t slot, const BREAKER_CAST_VIEW& view)
{
	if (view.alpha <= 0 || view.scale <= 0)
	{
		return;
	}

	const f32_t dir = view.mirror ? -1.f : 1.f;
	const BREAKER_LAYERS layer{effects, draws, view, dir};
	const f32_t t = view.progress;
	const f32_t x = view.target.x, y = view.target.y, ground = y + 68.f;
	const f32_t hand = view.origin.x + dir * 54.f, chest = view.origin.y;

	// 무기 잔광은 발사 지점에 둔다. 멀리 있는 적에게 시전해도 캐릭터가 든 오디세이의 색을 유지한다.
	if (view.odyssey && slot != 0)
	{
		layer.Play("breaker.basic", t, hand, chest, 226, 165, Gold, .62f, -.34f, true);
	}

	switch (slot)
	{
	case 0: // 기본 공격 · 전방의 청록 반월 아래로 부서지는 물결
		layer.Play("w", .67f * t, hand, chest, 398, 262, Cyan, .91f, -.32f);
		layer.Play("g", .74f * t, hand, chest + 67, 314, 95, Cyan);
		break;
	case 1: // Q · 시전자 주변으로 지면을 네 번 휩쓴다.
		layer.Spin(t, view.origin.x, chest + 27, 4, 1055);
		layer.Dust(t, view.origin.x, chest + 71);
		break;
	case 3: // W · 전방에 통을 떨어뜨린다. 낙하 후에는 같은 위치에 남아 E의 연계 대상이 된다.
	{
		if (view.combo)
		{
			break;
		}

		const f32_t bx = view.barrel.y ? view.barrel.x : view.origin.x + dir * 211;
		const f32_t by = view.barrel.y ? view.barrel.y : chest + 70;
		const f32_t fall = min(1.f, t / .36f);
		const f32_t hit = Phase(t, .36f, 1.f);
		const f32_t bounce = hit > 0 ? 22.f * max(0.f, sin(hit * 6.2831853f)) : 0.f;
		layer.Play("focus", hit, bx, by, 545, 162, Ice);
		layer.Play("surge", hit, bx, by, 448, 132, Cyan);
		Draw_BreakerBarrel(draws, {bx, by - 310 * (1 - fall * fall) - bounce}, view.scale, view.alpha,
						   .28f - .66f * (1.f - fall));
		layer.Dust(hit, bx, by);
		Debris(draws, hit, bx, by - 13, .61f * view.scale, view.alpha, true);
		break;
	}
	case 4: // E · 수평으로 찌른다. 앞서 본인이 떨어뜨린 W만 깨뜨린다.
	{
		const auto tip = view.combo ? view.barrel : Engine::float2_t{x, ground};
		const f32_t span = max(459.f, abs(tip.x - hand) * 1.57f);
		layer.Thrust(t, (hand + tip.x) * .5f, chest + 6, span);
		layer.Play("w", .67f * t, hand - dir * 85, chest, 317, 526, Cyan, .88f, 2.97f);

		if (view.combo)
		{
			const f32_t impact = Phase(t, .18f, 1.f);

			if (impact < 0)
			{
				Draw_BreakerBarrel(draws, tip, view.scale, view.alpha, .28f);
			}

			layer.Play("s", impact, tip.x, tip.y - 68, 268, 280, Gold);
			layer.Dust(impact, tip.x, tip.y);
			Debris(draws, impact, tip.x, tip.y - 62, 1.24f * view.scale, view.alpha, true);
		}

		break;
	}
	case 5: // R · 시전자 양옆으로 갈라져 나가는 거대한 백청색 파도
		for (int side : {-1, 1})
		{
			const f32_t waveX = view.origin.x + side * (102 + 408 * t);
			layer.Play("y", .43f * t, waveX, chest, 733, 301, Cyan, .95f, side * -.13f);
			layer.Play("breaker.seabane", t, waveX, chest - 18, 791, 291, Ice, .95f, .12f * side, true);
			layer.Splash(Phase(t, .14f, 1.f), waveX, chest + 69, 581);
		}
		break;
	case 6: // A · 내려베기, 올려베기, 가로베기를 세 구간으로 나눈다.
		for (int i = 0; i < 3; ++i)
		{
			const f32_t u = Phase(t, .28f * i, .44f + .28f * i);
			const f32_t angle = i == 0 ? -.71f : i == 1 ? .64f : -.12f;
			layer.Play("breaker.basic", u, hand + dir * 70, chest - 18 + i * 12, 458, 297,
					   i == 1 ? Pink : Cyan, 1.f, angle);
			layer.Play("surge", u, hand + dir * 84, chest, 461, 226, Ice, .83f, angle, true);
		}
		break;
	case 7: // S · 발끝 높이에서 시작해 정면 한 점으로 찌르기
		layer.Thrust(t, hand + dir * (46 + t * 74), chest + 12, 436);
		break;
	case 8: // D · 편집한 구형 시트의 회전과 물보라
		layer.Spin(t / .61f, hand, chest + 31, 3, 712);
		layer.Splash(Phase(t, .68f, 1.f), x, ground, 552);
		break;
	case 9: // F 퀵 바이섹션 · 몸의 앞뒤로 돌며 엇갈리는 잔상
		for (int i = 0; i < 3; ++i)
		{
			const f32_t angle = t * 5.7f + i * 2.094395f;
			layer.Play("f", t, hand + dir * 70 * cos(angle), chest + 30 * sin(angle),
					   393, 453, i == 0 ? Pink : Cyan, .94f - .15f * i, angle);
		}
		break;
	case 10: // G 딥 워터 콜 · 아래에서 위로 좁아지는 청록색 소용돌이
		for (int i = 0; i < 4; ++i)
		{
			const f32_t u = Phase(t, i * .07f, 1);
			const f32_t angle = 7.f * u + i * .92f;
			const f32_t w = 470.f - 53.f * i;
			layer.Play("y", u * .52f, x + 46.f * cos(angle), ground - 55.f - i * 48.f,
					   w, w * .39f, Cyan, .88f, -.18f + sin(angle) * .16f, true);
			layer.Play("focus", u * .6f, x - 31.f * sin(angle), ground - 31.f - i * 48.f,
					   w, w * .26f, Ice, .84f, -.16f);
		}
		layer.Splash(Phase(t, .26f, 1), x, ground, 599);
		break;
	case 12: // T · 큰 흰 물고리 위의 적청 회전이 끝나면 바닥에 얇은 잔광이 남는다.
	{
		const f32_t w = 667 + t * 209;
		layer.Play("focus", t * .54f, view.origin.x, chest + 55, w, w * .31f, Ice);
		layer.Play("y", t * .44f, view.origin.x, chest + 63, w, w * .29f, Ice, .93f, 0, true);
		layer.Spin(t / .73f, view.origin.x, chest + 14, 2, 791);
		layer.Play("r", Phase(t, .58f, 1.f), hand, chest + 19, 673, 248, Pink, .98f, -.21f);
		break;
	}
	case 13: // Y 웨이브 브레이커 · 수면에 닿는 물보라
		layer.Splash(Phase(t, .32f, 1), x, ground, 548);
		break;
	case 14: // H 역조연격 · 높이와 방향을 바꿔 내려치는 세 번의 역조
		for (int i = 0; i < 3; ++i)
		{
			const f32_t u = Phase(t, .18f * i, .61f + .19f * i);
			layer.Play("h", u, x + dir * (u - .5f) * 127, y - 64 + 47.f * i, 391, 181, Pink, 1.f, .23f - i * .29f);
			layer.Play("breaker.basic", u, x, y - 23 + i * 23.f, 368, 179, Cyan, .8f, -.44f + i * .35f);
		}
		break;
	case 2: // Ctrl · 적·청 아치가 반구를 만들고 18틱에 지면을 내려친다.
	{
		const f32_t charge = Phase(t, .05f, .79f);

		for (int i = -2; i <= 2; ++i)
		{
			const f32_t u = charge - abs(i) * .035f;
			layer.Play("breaker.basic", .58f * u, x + i * 57.f, y - 44, 618, 566,
					   i % 2 ? Pink : Cyan, .80f, i * .41f - 1.4f * u);
			layer.Play("w", .44f * u, x + i * 64.f, y - 61, 463, 563, i % 2 ? Ruby : Ice,
					   .48f, i * .37f - 1.46f, true);
		}

		const f32_t hit = Phase(t, 18.f / 30.f, 1.f);
		layer.Splash(hit, x, ground, 841);
		layer.Play("breaker.seabane", hit, x, y, 1042, 360, Ice, .63f);
		layer.Dust(hit, x, ground);
		Debris(draws, hit, x, ground, view.scale, view.alpha, false);
		break;
	}
	case 11: // Alt 해신낙연 · 적색 고리와 44틱에 솟는 물결
	{
		const f32_t charge = Phase(t, .39f, .95f);

		if (charge >= 0.f && charge < 1.f)
		{
			const f32_t radius = (168.f + 98.f * min(1.f, charge * 1.92f)) * view.scale;
			const f32_t opacity = view.alpha * min(1.f, (1.f - charge) * 5.f);
			draws.push_back({{}, {x - radius, ground - radius * .31f, radius * 2, radius * .62f},
							 {0, 0, 1, 1}, {1, .05f, .18f, .88f * opacity}, Engine::VTXTEX_PASS::ELLIPSE,
							 false, true, 0.f, 3.f});
		}

		layer.Play("focus", charge * .69f, x, ground, 573, 157, Ruby, .97f);
		layer.Play("focus", charge * .57f, x, ground, 511, 141, Pink, .78f, -.035f, true);

		const f32_t impact = Phase(t, 44.f / 64.f, 1.f);
		layer.Splash(impact, x, ground, 942);
		break;
	}
	}
}

NS_END
