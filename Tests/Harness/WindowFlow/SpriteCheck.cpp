#include "WindowFlowFixture.h"
#include "ImperialKnight.h"
#include "Slayer.h"
#include "../../Test_Defines.h"

using namespace Client;
using namespace Engine;

#define REQUIRE(expr)                                                                                                  \
	do                                                                                                                 \
	{                                                                                                                  \
		if (!(expr))                                                                                                   \
		{                                                                                                              \
			std::printf("Sprite failure line %d: %s\n", __LINE__, #expr);                                              \
			return false;                                                                                              \
		}                                                                                                              \
	} while (false)

// 기기 시계와 입력 상태를 건드리지 않고 수신한 칸과 표시 시각만 지정한다.
static bool Check_ActorMotion()
{
	constexpr ACTOR_POSITION A{22, 4}, B{23, 4}, C{23, 5};

	// 한 칸 안의 두 축이 동시에 변한다. 새 표본이 빨리 도착해도 이전 방향을 마저 걷지 않는다.
	CActorMotion Free;
	constexpr ACTOR_POSITION Diagonal{22.175f, 4.175f}, Reverse{22.f, 4.35f};
	Free.Accept(A, Diagonal, 0, 1, 0., 1, true);

	const auto Middle = Free.Sample(Diagonal, 25.);
	REQUIRE(Middle.walking && Middle.x > A.x && Middle.x < Diagonal.x && Middle.y > A.y && Middle.y < Diagonal.y);
	Free.Accept(Diagonal, Reverse, 1, 1, 25., 1, true);
	REQUIRE(Free.Sample(Reverse, 25.).x == Middle.x && Free.Sample(Reverse, 25.).y == Middle.y);
	REQUIRE(Free.Sample(Reverse, 40.).x < Middle.x && Free.Sample(Reverse, 40.).y > Middle.y);
	Free.Accept(Reverse, Reverse, 2, 3, 75., 1, true);
	REQUIRE(!Free.Sample(Reverse, 75.).walking && Free.Sample(Reverse, 500.).y == Reverse.y);

	CActorMotion Local, Peer;
	Local.Accept(A, B, 0, 1, 0., 4, true);
	Peer.Accept(A, B, 0, 1, 0., 4);
	REQUIRE(Local.Sample(B, 0.).walking && Local.Sample(B, 0.).x == 22.f);
	REQUIRE(Local.Sample(B, 50.).x == 22.25f && Local.Sample(B, 100.).x == 22.5f);

	// 경계에서 같은 칸만 도착해도 걸음이 다시 시작되거나 마지막 칸 밖으로 나가면 안 된다.
	Local.Accept(B, B, 1, 3, 100., 4, true);
	REQUIRE(!Local.Sample(B, 200.).walking && Local.Sample(B, 200.).x == 23.f);
	Local.Accept(B, B, 3, 5, 200., 4, true);
	REQUIRE(!Local.Sample(B, 900.).walking && Local.Sample(B, 900.).x == 23.f);
	REQUIRE(Peer.Sample(B, 200.).walking && !Peer.Sample(B, 240.).walking);

	// 늦은 표본 뒤 직각 회전이 일찍 들어와도 현재 위치와 모서리를 보존하고 제때 멈춘다.
	CActorMotion Turn;
	Turn.Accept(A, B, 0, 1, 0., 4, true);

	const auto Before = Turn.Sample(B, 75.);
	Turn.Accept(B, C, 1, 5, 75., 4, true);

	const auto After = Turn.Sample(C, 75.);
	REQUIRE(Before.x == After.x && Before.y == After.y && Before.progress == After.progress);
	REQUIRE(Turn.Sample(C, 174.).x < 23.f && Turn.Sample(C, 174.).y == 4.f);
	REQUIRE(Turn.Sample(C, 175.).x == 23.f && Turn.Sample(C, 175.).y == 4.f);
	REQUIRE(Turn.Sample(C, 225.).x == 23.f && Turn.Sample(C, 225.).y == 4.5f);
	REQUIRE(!Turn.Sample(C, 275.).walking && Turn.Sample(C, 275.).y == 5.f);

	CActorMotion Jump;
	Jump.Accept(A, B, 0, 1, 0., 4, true);
	Jump.Accept(B, C, 1, 6, 20., 4, true);
	REQUIRE(!Jump.Sample(C, 20.).walking && Jump.Sample(C, 20.).y == 5.f);
	Jump.Accept(C, A, 6, 7, 30., 4, true);
	REQUIRE(!Jump.Sample(A, 30.).walking && Jump.Sample(A, 30.).x == 22.f);
	std::printf(
		"PASS actor interpolation continuous=30Hz diagonal, turn, stop, path=200ms peer=240ms corner, blocked, discontinuity\n");

	return true;
}

// 같은 발에서 두 직업이 기본 베기를 절반 재생한 순간을 실제 레벨 원형과 게시 시트로 확인한다.
bool CWindowFlowFixture::Check_Sprites(
	CLevelWorld& field, ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context)
{
	REQUIRE(Check_ActorMotion());

	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = 1280;
	desc.Height = 720;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET;

	ComPtr<ID3D11Texture2D> target, staging;
	ComPtr<ID3D11RenderTargetView> rtv;
	REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &target)));
	REQUIRE(SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, &rtv)));
	desc.BindFlags = 0;
	desc.Usage = D3D11_USAGE_STAGING;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)));
	context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);

	const D3D11_VIEWPORT viewport{0, 0, 1280, 720, 0, 1};
	context->RSSetViewports(1, &viewport);

	Shared::S2C_STATE state{};
	state.map = "training-room";

	Shared::STATE_ACTOR actor{};
	actor.id = "test";
	actor.x = 10;
	actor.y = 5;
	actor.hp = 100;

	{
		auto Moving = field.Clone_Character(actor);
		REQUIRE(Moving);

		auto Player = actor;
		Player.stepTicks = 4;
		Moving->Accept(Player, 1, 0., "ruins/1/paradox/5", true);
		++Player.x;
		Moving->Accept(Player, 2, 50., "ruins/1/paradox/5", true);
		REQUIRE(Moving->Sample(150.).x == 10.5f);

		// 같은 격자를 공유하는 다음 관문에서 이전 관문의 발 위치를 이어 쓰지 않는다.
		Moving->Accept(Player, 3, 150., "ruins/1/paradox/6", true);
		REQUIRE(!Moving->Sample(150.).walking && Moving->Sample(150.).x == 11.f);
		++Player.y;
		Moving->Accept(Player, 4, 200., "ruins/1/paradox/6", true);
		REQUIRE(Moving->Sample(250.).walking);
		Player.hp = 0;
		Moving->Accept(Player, 5, 250., "ruins/1/paradox/6", true);
		REQUIRE(!Moving->Sample(250.).walking && Moving->Sample(250.).y == 6.f);
		Player.hp = 100;
		Player.stepTicks = 1;
		Moving->Accept(Player, 6, 300., "training-room", true);
		Player.offsetX = .125;
		Player.offsetY = -.125;
		Moving->Accept(Player, 7, 350., "training-room", true);
		REQUIRE(Moving->Sample(350. + 1000. / 60.).x == 11.0625f && Moving->Sample(350. + 1000. / 60.).y == 5.9375f);
		REQUIRE(Moving->Sample(383.).walking && !Moving->Sample(384.).walking);
		REQUIRE(Moving->Sample(400.).x == 11.125f && Moving->Sample(400.).y == 5.875f);
		REQUIRE(!Moving->Sample(400.).walking);
	}

	auto& cast = state.casts.emplace_back();
	cast.id = actor.id;
	cast.total = 8;
	cast.left = 4;
	cast.effectId = "edited";

	const auto nearValue = [](float a, float b)
	{
		return std::abs(a - b) < .001f;
	};

	for (const int job : {0, 2})
	{
		const bool breaker = job == 0;
		cast.job = static_cast<uint8_t>(job);
		actor.slot = cast.job;

		auto object = field.Clone_Character(actor);
		REQUIRE(
			object && (breaker ? dynamic_cast<CImperialKnight*>(object.get()) != nullptr
							   : dynamic_cast<CSlayer*>(object.get()) != nullptr));
		object->Accept(actor, 1, 0., state.map);

		for (const int facing : {1, -1})
		{
			cast.facing = facing;
			object->Compose(state, 0., 0.f);

			const auto& layers = object->m_Quads;
			REQUIRE(layers.size() == (breaker ? 4u : 2u) && layers[0].ePass == VTXTEX_PASS::ELLIPSE);
			REQUIRE(
				object->m_Anchor.bEnabled && object->m_Anchor.vFeet.x == 565 && object->m_Anchor.vFeet.y == 415 &&
				object->Feet_Y() == 415);

			const auto pos = object->Get_Transform()->Get_State(STATE::POSITION);
			REQUIRE(DirectX::XMVectorGetX(pos) == -75 && DirectX::XMVectorGetY(pos) == -55);

			const auto& body = layers[1];
			REQUIRE(body.ePass == VTXTEX_PASS::POINT_SPRITE && (body.vUV.z < 0) == (facing < 0));

			if (breaker)
			{
				REQUIRE(body.strTexture == "Actor/Motion/pilot/base.png");
				REQUIRE(layers[2].strTexture == "Actor/Motion/pilot/default.png");
				REQUIRE(layers[3].strTexture == "Actor/Motion/pilot/anchor.png");
				REQUIRE(nearValue(body.Rect.x, 565.f - (facing > 0 ? 19.f : 70.f) * 4.f / 3.f));
			}
			else
			{
				REQUIRE(body.strTexture == "Actor/Motion/keeper/body.png");

				// 별도 연출로 바꾼 슬롯은 원래 베기를 유지한다. 기본 공격 시연은 아래에서 따로 확인한다.
				const auto& Motion = field.m_Assets->Motion("keeper");
				const auto& Part = Motion.Parts.at("body");
				const auto iFrame = Motion.Clips.at("slash").at(3);
				REQUIRE(Motion.SourceFrames.at(iFrame) == 14);

				const auto& Source = Part.Frames.at(iFrame).Source;
				REQUIRE(nearValue(body.Rect.x, 565.f - (facing > 0 ? 93.f : 40.f) * 4.f / 3.f));
				REQUIRE(nearValue(body.vUV.x, (Source.x + (facing > 0 ? 0.f : Source.w)) / Part.vSheetSize.x));
				REQUIRE(nearValue(body.vUV.y, Source.y / Part.vSheetSize.y));
			}

			const float clear[4]{};
			context->ClearRenderTargetView(rtv.Get(), clear);
			REQUIRE(SUCCEEDED(object->Render()));
			context->CopyResource(staging.Get(), target.Get());

			D3D11_MAPPED_SUBRESOURCE mapped{};
			REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));

			// 발 그림자가 닿지 않는 영역에서 실제 출력도 확인한다.
			int covered = 0;

			for (int y = 250; y < 400; ++y)
			{
				const auto* row = static_cast<const unsigned char*>(mapped.pData) + y * mapped.RowPitch;

				for (int x = 365; x < 765; ++x)
				{
					covered += row[x * 4 + 3] > 127;
				}
			}

			context->Unmap(staging.Get(), 0);
			REQUIRE(covered > 500);
			std::printf("PASS sprite job=%d facing=%d layers=%zu covered=%d\n", job, facing, layers.size(), covered);
		}
	}

	// 아이템 표의 직업으로 복제한다. 같은 키라도 다른 직업으로 조회하면 장비 효과를 주지 않는다.
	REQUIRE(!field.m_Assets->Find_WeaponLook("pilot", "missing"));
	REQUIRE(!field.m_Assets->Find_WeaponLook("diver", "odyssey"));

	const auto& catalog = field.m_Assets->Catalog();
	int weapons = 0;

	for (const auto& item : catalog.at("items"))
	{
		if (item.value("kind", "") != "weapon")
		{
			continue;
		}

		++weapons;

		const auto job = item.at("job").get<uint8_t>();
		const auto id = item.at("id").get<string>();
		const auto actorID = catalog.at("classes").at(job).at("id").get<string>();
		const auto* look = field.m_Assets->Find_WeaponLook(actorID, id);
		REQUIRE(look && look->bGlow == (id == "odyssey" || id == "tide_anchor"));

		if (job == 0)
		{
			REQUIRE(CImperialKnight::Get_AnchorPart(id) == look->strPart);
		}

		actor.slot = job;
		actor.weapon = id;
		actor.hp = 100;
		actor.facing = -1;
		actor.x = 10;
		actor.stepTicks = 4;

		auto object = field.Clone_Character(actor);
		REQUIRE(object);
		object->Accept(actor, 1, 0., state.map);

		Shared::S2C_STATE pose{};
		pose.map = state.map;

		// 마을 대기·보행 → 전투 대기·달리기 → 반대쪽 시전. 장비 교체가 모든 자세에 반영돼야 한다.
		constexpr double Times[]{0., 65., 400., 515., 550.};

		for (int step = 0; step < 5; ++step)
		{
			pose.phase = step < 2 ? "town" : "battle";

			if (step == 1 || step == 3)
			{
				++actor.x;
				object->Accept(actor, step == 1 ? 2 : 3, Times[step] - 15., state.map);
			}

			if (step == 4)
			{
				auto& skill = pose.casts.emplace_back();
				skill.id = actor.id;
				skill.job = job;
				skill.total = 8;
				skill.left = 4;
				skill.facing = 1;
				skill.effectId = "edited";
			}

			object->Compose(pose, Times[step], 0.f);

			const auto& layers = object->m_Quads;
			REQUIRE(layers.size() >= 3 && layers[1].strTexture == "Effect/focus.png");
			REQUIRE(nearValue(layers[1].vColor.x, look->vAura.x) && nearValue(layers[1].vColor.y, look->vAura.y));

			const auto& base = layers[layers.size() - (look->bGlow ? 2 : 1)];
			REQUIRE((base.vUV.z < 0) == (step != 4));

			// 마을에서만 대기용 단일 그림을 쓴다. 전투 대기는 세 직업 모두 장비별 동작 시트다.
			if (step == 0)
			{
				const auto strIdle = job == 0 ? "Appearance/" + look->strPart + "0.png"
											  : "Actor/" + CSpriteAsset::Equipped_IdleID(actorID, id) + ".png";

				REQUIRE(base.strTexture == strIdle);
			}
			else
			{
				REQUIRE(base.strTexture == "Actor/Motion/" + actorID + "/" + look->strPart + ".png");

				const auto& Motion = field.m_Assets->Motion(actorID);
				const auto& Part = Motion.Parts.at(look->strPart);
				const string strClip = step == 1 && job != 0 ? "townWalk" : step == 2 ? "idle" : "walk";
				const auto& Slash = Motion.Clips.at("slash");
				const auto iFrame =
					step == 4 ? Slash.at(Slash.size() / 2) : Motion.Sample_Loop(strClip, Times[step] / 1000.);
				const auto& Source = Part.Frames.at(iFrame).Source;
				REQUIRE(nearValue(base.vUV.x, (Source.x + (step == 4 ? 0.f : Source.w)) / Part.vSheetSize.x));
				REQUIRE(nearValue(base.vUV.y, Source.y / Part.vSheetSize.y));
			}

			if (look->bGlow)
			{
				const auto& light = layers.back();
				REQUIRE(light.ePass == VTXTEX_PASS::ADDITIVE && light.strTexture == base.strTexture);
				REQUIRE(
					light.Rect.x == base.Rect.x && light.Rect.y == base.Rect.y && light.Rect.w == base.Rect.w &&
					light.Rect.h == base.Rect.h && light.fRotation == base.fRotation);
				REQUIRE(
					light.vUV.x == base.vUV.x && light.vUV.y == base.vUV.y && light.vUV.z == base.vUV.z &&
					light.vUV.w == base.vUV.w);
			}

			REQUIRE(SUCCEEDED(object->Render()));
		}

		actor.hp = 0;
		object->Accept(actor, 4, 600., state.map);
		object->Compose(pose, 610., 0.f);
		REQUIRE(object->m_Quads.size() == (job == 0 ? 4u : 2u));
		REQUIRE(nearValue(object->m_Quads.back().vColor.w, .35f));
	}

	REQUIRE(weapons == 14);

	// 시트의 같은 137번이라도 선체 파괴와 드레드폴 배러지의 중심과 방향이 다르다.
	// 실제 첫 효과 페이지를 실어 시연 클립을 선택하고 몸·머리·무기 중심을 양방향으로 대조한다.
	struct REPLAY_CHECK
	{
		uint8_t job, slot;
		const char* key;
		const char* clip;
		int step;
		uint32_t original;
		uint32_t echo{};
	};
	constexpr REPLAY_CHECK Checks[]{
		{0, 1, "q", "practiceQ", 105, 101},
		{0, 3, "w", "practiceW", 23, 137},
		{0, 4, "e", "practiceE", 23, 88},
		{0, 5, "r", "practiceR", 23, 103},
		{0, 10, "g", "practiceG", 31, 62},
		{0, 10, "g", "practiceG", 33, 137},
		{1, 1, "q", "practiceChargeCrash", 11, 83},
		{1, 3, "w", "meteorSword", 58, 98},
		{1, 4, "e", "practiceIllusionSlash", 2, 39},
		{1, 5, "r", "practiceSwordOfMind", 8, 21},
		{1, 5, "r", "practiceSwordOfMind", 9, 21, 21},
		{1, 5, "r", "practiceSwordOfMind", 14, 117, 26},
		{1, 5, "r", "practiceSwordOfMind", 18, 118, 117},
		{1, 5, "r", "practiceSwordOfMind", 31, 118, 118},
		{1, 5, "r", "practiceSwordOfMind", 32, 39},
		{1, 6, "a", "practiceFlowMindPowerUp", 48, 165},
		{1, 7, "s", "practiceWeaponCombo", 27, 123},
		{1, 8, "d", "practiceTripleSlash", 27, 108},
		{1, 9, "f", "practiceMomentarySlash", 38, 8},
		{1, 10, "g", "practiceMomentarySlashEx", 29, 31},
		{1, 12, "t", "practiceFlashCut", 55, 108},
		{1, 13, "y", "invisibleSwordCut", 23, 163},
		{2, 0, "basic", "speedSlashFirst", 9, 17},
		{2, 7, "s", "practiceSpeedSlashUpper", 11, 18},
		{2, 7, "s", "practiceSpeedSlashUpper", 68, 121},
		{2, 5, "r", "swordDanceBS", 9, 163},
		{2, 9, "f", "practiceWhiteGhostSlash", 13, 150}};

	for (const auto& check : Checks)
	{
		const bool breaker = check.job == 0;
		const bool master = check.job == 1;
		const string effect = string(
								  breaker  ? "breaker.practice."
								  : master ? "weaponmaster."
										   : "ghostblade.") +
							  check.key;
		const string page = string(
								breaker  ? "Effect/Breaker/"
								: master ? "Effect/WeaponMaster/"
										 : "Effect/GhostBlade/") +
							check.key + "0.png";

		REQUIRE(SUCCEEDED(field.m_Assets->Load_Texture("effect/rep/" + effect + ".0", page)));

		const auto& motion = field.m_Assets->Motion(breaker ? "pilot" : master ? "diver" : "keeper");
		const auto& clip = motion.Clips.at(check.clip);
		REQUIRE(SPRITE_MOTION::Get_FrameRate(check.clip) == 60.);

		const auto index = clip.at(check.step);
		REQUIRE(motion.SourceFrames.at(index) == check.original);

		MOTION_TRANSFORM step{};

		// 유성락과 무형참은 시트의 원래 발 기준을 그대로 쓴다.
		if (master && (check.slot == 3 || check.slot == 13))
		{
			REQUIRE(!motion.Transforms.contains(check.clip));
		}
		else
		{
			const auto& steps = motion.Transforms.at(check.clip);
			REQUIRE(clip.size() == steps.size());
			step = steps.at(check.step);
		}

		Shared::STATE_ACTOR caster{};
		caster.id = cast.id;
		caster.hp = 100;
		caster.x = cast.originX = 10;
		caster.y = cast.originY = 5;
		caster.slot = cast.job = check.job;

		auto object = field.Clone_Character(caster);
		REQUIRE(object);
		object->Accept(caster, 1, 0., state.map);
		state.practice = true;
		cast.skill = check.slot;
		cast.effectId = breaker ? string(check.key) : effect;
		cast.x = 14;
		cast.y = 6;
		cast.total = static_cast<int>(clip.size());
		cast.left = cast.total - check.step;

		const vector<string> parts = breaker ? vector<string>{"base", "default", "anchor"} : vector<string>{"body"};

		for (const int facing : {1, -1})
		{
			cast.facing = facing;
			object->Compose(state, 0., .25f);
			REQUIRE(object->m_Quads.size() == parts.size() + (check.echo ? 5u : 1u));
			REQUIRE(nearValue(object->Feet_Y(), 415.f + 30.f * step.fTravel));

			const bool flip = (facing < 0) != step.bFlip;
			const float angle = step.fRotation * facing;
			constexpr float scale = 4.f / 3.f;
			const float distance = master && (check.slot == 8 || check.slot == 12) ? 320.f : 200.f;
			const float x = 565.f + facing * (step.vOffset.x * scale + distance * step.fTravel);
			const float y = 415.f + step.vOffset.y * scale + 30.f * step.fTravel;
			REQUIRE(nearValue(object->Label_Position().x, x));
			REQUIRE(nearValue(object->m_Quads.front().Rect.x + 28.f, x));

			if (check.echo)
			{
				// 심검 분신은 위 두 장, 본체, 아래 두 장 순서다. 본체와 다른 시각의 UV도 양방향으로 본다.
				const auto& part = motion.Parts.at("body");
				const auto iter = find(motion.SourceFrames.begin(), motion.SourceFrames.end(), check.echo);
				REQUIRE(iter != motion.SourceFrames.end());

				const auto& frame = part.Frames.at(static_cast<size_t>(iter - motion.SourceFrames.begin()));
				const auto uv = CSprite::Atlas_UV(frame.Source, part.vSheetSize, flip);

				for (const size_t layer : {1u, 2u, 4u, 5u})
				{
					const auto& ghost = object->m_Quads.at(layer);
					const float left = flip ? -frame.fLeft - frame.Source.w : frame.fLeft;
					REQUIRE(ghost.strTexture == part.strTexture && ghost.ePass == VTXTEX_PASS::SPRITE_DESATURATE);
					REQUIRE(nearValue(ghost.vColor.w, (layer == 1 || layer == 4 ? 50.f : 30.f) / 255.f));
					REQUIRE(nearValue(ghost.Rect.x, x + (left - facing * 70.f) * scale));
					REQUIRE(nearValue(ghost.Rect.y, y + (frame.fTop + (layer < 3 ? -50.f : 50.f)) * scale));
					REQUIRE(
						nearValue(ghost.vUV.x, uv.x) && nearValue(ghost.vUV.y, uv.y) && nearValue(ghost.vUV.z, uv.z));
				}
			}

			for (size_t i = 0; i < parts.size(); ++i)
			{
				const auto& layer = object->m_Quads.at(i + (check.echo ? 3u : 1u));
				const auto& part = motion.Parts.at(parts[i]);
				const auto& frame = part.Frames.at(index);
				const auto& src = frame.Source;
				const float dx = (frame.fLeft + src.w * .5f) * (flip ? -scale : scale);
				const float dy = (frame.fTop + src.h * .5f) * scale;
				REQUIRE(layer.strTexture == part.strTexture && nearValue(layer.fRotation, angle));
				REQUIRE(nearValue(layer.Rect.x + layer.Rect.w * .5f, x + dx * cos(angle) - dy * sin(angle)));
				REQUIRE(nearValue(layer.Rect.y + layer.Rect.h * .5f, y + dx * sin(angle) + dy * cos(angle)));
				REQUIRE(nearValue(layer.vUV.x, (src.x + (flip ? src.w : 0.f)) / part.vSheetSize.x));
				REQUIRE(nearValue(layer.vUV.y, src.y / part.vSheetSize.y) && (layer.vUV.z < 0) == flip);
			}

			REQUIRE(SUCCEEDED(object->Render()));
		}
	}

	state.practice = false;
	std::printf("PASS replay poses breaker=6 weaponmaster=16 ghostblade=5 facings=2\n");

	// 직업이 같은 두 명도 장비와 머리는 각 사본에 남아야 한다. 네 자세를 모두 조립한 뒤 차례로 그린다.
	const uint8_t jobs[] = {0, 0, 1, 2};
	const char* gear[] = {"anchor", "odyssey", "prime_beam", "prime_katana"};
	shared_ptr<CCharacter> party[4];
	state.phase = "town";
	state.map = "dock";
	state.casts.clear();

	for (int i = 0; i < 4; ++i)
	{
		actor.id = "party-" + to_string(i);
		actor.hp = 100;
		actor.x = 5 + 5 * i;
		actor.slot = jobs[i];
		actor.weapon = gear[i];
		actor.hair = i == 1 ? "pony_a" : "default";
		party[i] = field.Clone_Character(actor);
		REQUIRE(party[i]);
		party[i]->Accept(actor, 1, 0., state.map);
		party[i]->Compose(state, 0., 0.f);
	}

	REQUIRE(party[0]->m_Quads.back().strTexture == "Appearance/anchor0.png");
	REQUIRE(party[1]->m_Quads.back().strTexture == "Appearance/odyssey0.png");
	REQUIRE(party[1]->m_Quads.at(party[1]->m_Quads.size() - 3).strTexture == "Appearance/pony_a0.png");
	REQUIRE(party[2]->m_Quads.back().strTexture == "Actor/diver.png");
	REQUIRE(party[3]->m_Quads.back().strTexture == "Actor/keeper.png");

	for (const auto& member : party)
	{
		REQUIRE(SUCCEEDED(member->Render()));
	}

	std::printf("PASS equipment weapons=%d poses=5 death=1 party=4\n", weapons);
	context->OMSetRenderTargets(0, nullptr, nullptr);

	auto reused = field.Acquire_Sprite();
	reused->Begin_Sprite(415, {true, {565, 415}});
	reused->Set_Label({}, L"test", L"font", {});
	REQUIRE(reused->Is_Text());
	reused->Begin_Sprite(120);
	REQUIRE(!reused->Is_Text() && !reused->m_Anchor.bEnabled && reused->m_Quads.empty());

	return true;
}
