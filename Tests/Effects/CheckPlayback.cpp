#include "Effect.h"
#include "Effect_Venus.h"
#include "EffectShowcase.h"
#include "RaidResources.h"
#include "DuelFrames.h"
#include "SpriteAnimation.h"
#include "Resources.h"
#include "Camera.h"
#include "GameInstance.h"
#include "json.hpp"
#include "../Test_Defines.h"

// 게임과 같은 발생 키를 실제 재생 요청 시점에 센다. 검사 중에는 오디오 장치를 열지 않는다.
NS_BEGIN(Engine)
struct CPlaybackProbe final
{
	static CPlaybackProbe& Get()
	{
		static CPlaybackProbe Probe;
		return Probe;
	}

	HRESULT Play_Sound(wstring_view strID, const wstring&, f64_t, f64_t, f32_t)
	{
		Calls.emplace_back(strID);
		return S_OK;
	}

	void Stop_Sound(wstring_view) {}
	vector<wstring> Calls;
};
NS_END

#define CGameInstance CPlaybackProbe
#include "../../Client/Private/Effect.cpp"
#undef CGameInstance

using Client::CEffect;
using Client::FIELD_VISUAL;
using Json = Client::json;

static void Check(bool bPassed, const char* pReason)
{
	if (!bPassed)
	{
		throw std::runtime_error(pReason);
	}
}

// 실제 아틀라스 헤더에서 얻은 크기와 게시 프레임의 픽셀 사각형으로 기존 UV를 다시 계산한다.
static void Check_UV(const Json& Clip, size_t iFrame, const FIELD_VISUAL& Visual, bool bFlip)
{
	std::ifstream File(std::filesystem::path("Resource") / Clip.at("atlas").get<std::string>(), std::ios::binary);
	unsigned char Bytes[8]{};
	File.seekg(16);
	Check(bool(File.read(reinterpret_cast<char*>(Bytes), sizeof(Bytes))), "PNG header");

	const Engine::float2_t Size{float(Bytes[2] * 256 + Bytes[3]), float(Bytes[6] * 256 + Bytes[7])};
	const auto& R = Clip.at("frames").at(iFrame).at("rect");
	const Engine::SPRITE_RECT Rect{R.at(0), R.at(1), R.at(2), R.at(3)};
	const auto UV = Engine::CSprite::Atlas_UV(Rect, Size, bFlip);
	Check(UV.x == Visual.uv.x && UV.y == Visual.uv.y && UV.z == Visual.uv.z && UV.w == Visual.uv.w, "UV");
}

// 필드와 편집기에서 같은 시각으로 되돌아왔을 때 반복 경계와 단발 연출의 마지막 장을 구분한다.
static void Check_SpriteAnimation()
{
	using Engine::CSpriteAnimation;
	using Engine::SPRITE_PLAYBACK;
	Check(CSpriteAnimation::Sample_Frame(-1., 8, SPRITE_PLAYBACK::LOOP) == 0, "before start");
	Check(CSpriteAnimation::Sample_Frame(7.99, 8, SPRITE_PLAYBACK::LOOP) == 7, "before wrap");
	Check(CSpriteAnimation::Sample_Frame(8., 8, SPRITE_PLAYBACK::LOOP) == 0, "walk loop");
	Check(CSpriteAnimation::Sample_Frame(8., 8, SPRITE_PLAYBACK::HOLD_LAST) == 7, "hold last");
	Check(CSpriteAnimation::Sample_Frame(17.5, 8, SPRITE_PLAYBACK::LOOP) == 1, "two loops");
	Check(CSpriteAnimation::Sample_Frame(2.9, 8, SPRITE_PLAYBACK::LOOP) == 2, "rewind");
	Check(CSpriteAnimation::Sample_Frame(3., 1, SPRITE_PLAYBACK::LOOP) == 0, "still");
	Check(CSpriteAnimation::Sample_Progress(-.1f, 8) == 0, "early progress");
	Check(CSpriteAnimation::Sample_Progress(.5f, 8) == 4, "half progress");
	Check(CSpriteAnimation::Sample_Progress(1.f, 8) == 7, "end progress");
	Check(CSpriteAnimation::Sample_Progress(2.f, 8) == 7, "late progress");
	std::cout << "sprite loop, hold, rewind and progress OK\n";
}

static void Check_Frames(CEffect& Effect)
{
	const auto Catalog = Json::parse(std::ifstream("Data/effectCatalog.json"));
	const auto& Clips = Catalog.at("effects");
	Check(Effect.Clip_Count() == Clips.size(), "clip count");

	std::vector<FIELD_VISUAL> Draws;
	size_t iFrames = 0;

	for (const auto& Clip : Clips)
	{
		const auto strID = Clip.at("id").get<std::string>();
		const auto ePass = Clip.value("blend", "alpha") == "additive" ? Engine::VTXTEX_PASS::ADDITIVE
																	  : Engine::VTXTEX_PASS::ALPHA_BLEND;

		for (size_t i = 0; i < Clip.at("frames").size(); ++i)
		{
			Draws.clear();

			const float fTick = (float(i) + .25f) * Shared::TICKS_PER_SECOND / Clip.at("fps").get<float>();
			Effect.Clip(Draws, strID, {0, 0, 20, 10}, .7f, fTick);
			Check(
				Draws.size() == 1 && Draws[0].key == "effect/" + strID && Draws[0].pass == ePass &&
					Draws[0].color.w == .7f,
				"frame");
			Check_UV(Clip, i, Draws[0], false);
			++iFrames;
		}
	}

	Shared::S2C_STATE State{};
	State.me = "player";
	State.tick = 30;

	auto& Cast = State.casts.emplace_back();
	Cast.id = State.me;
	Cast.job = 0;
	Cast.skill = 1; // Read_Pilot가 Q 분기를 넣는 자리다. 3번은 W다.
	Cast.total = 20;
	Cast.left = 10;
	Cast.effectId = "q";

	for (int32_t iFacing : {-1, 1})
	{
		Draws.clear();
		Cast.facing = iFacing;
		Effect.Evaluate(State, 0, Draws);
		Check(
			Draws.size() == 2 && Draws[0].key == "effect/focus" && Draws[1].key == "effect/breaker.hookshot",
			"Q order");

		for (const auto& Clip : Clips)
		{
			if (Clip.at("id") == "breaker.hookshot" || Clip.at("id") == "focus")
			{
				Check_UV(Clip, Clip.at("frames").size() / 2, Draws[Clip.at("id") == "focus" ? 0 : 1], iFacing < 0);
			}
		}
	}

	std::cout << Clips.size() << " clips, " << iFrames << " UV, Q order and flip OK\n";
}

// 제국기사는 서버의 조립 순서로 읽는다. 다른 두 직업은 skills 자체가 슬롯 순서다.
static Json Read_Slots(const Json& Runtime, uint8_t iJob)
{
	const auto& Job = Runtime.at("classes").at(iJob);
	auto Skills = Job.at("skills");

	if (iJob == 0)
	{
		Skills.at(1) = Runtime.at("tree").at("base").at("skill");

		for (const auto& Extra : Runtime.at("extraSkills"))
		{
			const auto Key = Extra.at("id").get<std::string>();
			Skills.push_back(Extra);
			Skills.back()["effectId"] = Runtime.at("skillEffects").at(Key).at("asset");
		}

		Skills.push_back(Runtime.at("neoAwakening"));

		for (const auto& Skill : Job.at("additionalSkills"))
		{
			Skills.push_back(Skill);
		}
	}

	Check(Skills.size() == 15, "15 slots per job");

	return Skills;
}

static void Check_SwordSample(
	const Json& Track, const std::string& ID, float fProgress, bool bFlip, const std::vector<FIELD_VISUAL>& Draws)
{
	const auto& Runs = Track.at("runs");
	const float fTime = Runs.back().at(1).get<float>() * fProgress;
	static const auto Layers = Json::parse(std::ifstream("Resource/Effect/SwordLayers/tracks.json")).at("tracks");
	size_t iOffset{};

	if (Layers.contains(ID))
	{
		const auto& Layer = Layers.at(ID);

		for (const auto& Run : Layer.at("runs"))
		{
			if (Run.at(0).get<float>() <= fTime && fTime < Run.at(1).get<float>())
			{
				Check(
					!Draws.empty() && Draws.front().key == "effect/layers/" + ID && !Draws.front().canvas,
					"supplement under sword");
				Check_UV(Layer, Run[2][0].get<size_t>(), Draws.front(), bFlip);
				iOffset = 1;
			}
		}
	}

	std::vector<int> Cells;

	for (const auto& Run : Runs)
	{
		if (Run.at(0).get<float>() <= fTime && fTime < Run.at(1).get<float>())
		{
			for (const int iSource : Run.at(2).get<std::vector<int>>())
			{
				if (std::find(Cells.begin(), Cells.end(), iSource) == Cells.end())
				{
					Cells.push_back(iSource);
				}
			}
		}
	}

	Check(Draws.size() == Cells.size() + iOffset, "source layers and gaps");

	const Json Clip = {{"frames", Track.at("frames")}, {"atlas", "Effect/Atlas/" + ID + ".png"}};
	const auto& Frames = Clip.at("frames");

	for (size_t i = 0; i < Cells.size(); ++i)
	{
		const auto Frame = std::find_if(
			Frames.begin(),
			Frames.end(),
			[&](const Json& Row)
			{
				return Row.at("sourceFrame") == Cells[i];
			});

		Check(
			Frame != Frames.end() && Draws[i + iOffset].key == "effect/" + ID &&
				Draws[i + iOffset].pass == Engine::VTXTEX_PASS::ALPHA_BLEND,
			"source layer and blend");
		Check_UV(Clip, static_cast<size_t>(Frame - Frames.begin()), Draws[i + iOffset], bFlip);
	}
}

static void Check_ReplaySample(
	const std::string& ID, float fProgress, bool bFlip, const std::vector<FIELD_VISUAL>& Draws)
{
	const bool bBreaker = ID.starts_with("breaker.practice.");
	static std::map<std::string, Json> Books;

	if (!Books.contains(ID))
	{
		const std::string Folder = bBreaker                          ? "Breaker"
								   : ID.starts_with("weaponmaster.") ? "WeaponMaster"
																	 : "GhostBlade";

		Books[ID] =
			Json::parse(std::ifstream("Resource/Effect/" + Folder + "/" + ID.substr(ID.rfind('.') + 1) + ".json"));
	}

	const auto& Book = Books.at(ID);
	const auto& Samples = Book.at("samples");
	const auto iBegin = Book.at("beginMs").get<int>();
	const int iMs = iBegin + int((Book.at("endMs").get<int>() - iBegin) * fProgress);
	const auto& Sample = *std::prev(
		std::upper_bound(
			Samples.begin(),
			Samples.end(),
			iMs,
			[](int iTime, const Json& Frame)
			{
				return iTime < Frame.at("ms");
			}));
	const bool bTarget = Sample.at("target");
	const bool bExpectedTarget = (ID == "weaponmaster.w" && iMs >= 1267) || (ID == "ghostblade.ctrl" && iMs >= 1616) ||
								 (ID == "ghostblade.alt" && iMs >= 1833);

	Check(bTarget == bExpectedTarget, "ghost cast origin and arrival");

	// 다른 플레이어의 고정 배경과 전면 섬광은 제외하고 발 기준 명령만 비교한다.
	auto Expected = Sample.at("draws");

	for (auto It = Expected.begin(); It != Expected.end();)
	{
		if (Book.at("cells").at(It->at(0).get<size_t>()).value("canvas", false))
		{
			It = Expected.erase(It);
		}
		else
		{
			++It;
		}
	}

	Check(Draws.size() == Expected.size(), "ghost layers and gaps");

	const bool bTravel = bBreaker || ID == "ghostblade.e" || ID == "ghostblade.t" || ID == "weaponmaster.q" ||
						 ID == "weaponmaster.r" || ID == "weaponmaster.s" || ID == "weaponmaster.t" ||
						 ID == "weaponmaster.d" || ID == "weaponmaster.f";
	const float fDistance = ID == "weaponmaster.t" || ID == "weaponmaster.d" ? 420.f : 300.f;
	Check(bTravel == Sample.contains("travel"), "moving casts use the target path");

	bool bSpirit = false;

	for (size_t i = 0; i < Draws.size(); ++i)
	{
		const auto& Draw = Draws[i];
		const auto& Row = Expected.at(i);
		const auto& Cell = Book.at("cells").at(Row[0].get<size_t>());
		const auto& Region = Cell.at("region");
		const auto Page = std::to_string(Region[0].get<int>());
		const auto Pass = Row[7].get<bool>() ? Engine::VTXTEX_PASS::REPLAY_LIGHT : Engine::VTXTEX_PASS::REPLAY_ALPHA;
		const float fX = Row[1].get<float>(), fWidth = Row[3].get<float>();
		const float fTravel = bTravel ? Sample.at("travel").at(i).get<float>() : 0.f;
		const float fLeft = (bTarget ? 565.f : 265.f) + (bFlip ? -fX - fWidth : fX);
		const float fTop = (bTarget ? 535.f : 355.f) + Row[2].get<float>();

		if (Cell.at("img") == "bladespiritdot/vengeancespirit" && Draw.ground != bTravel &&
			Draw.pass == Engine::VTXTEX_PASS::REPLAY_ALPHA && Draw.color.w > 0)
		{
			bSpirit = true;
		}

		Check(
			!Draw.canvas && Draw.key == "effect/rep/" + ID + "." + Page &&
				CEffect::Default_CastID(Draw.key.substr(7)) == (bBreaker ? ID.substr(ID.size() - 1) : ID) &&
				Draw.pass == Pass && Draw.ground == Cell.value("ground", false) &&
				Draw.rect.x == fLeft + (bFlip ? -fDistance : fDistance) * fTravel &&
				Draw.rect.y == fTop + 180.f * fTravel && Draw.rect.w == fWidth && Draw.rect.h == Row[4].get<float>() &&
				Draw.rotation == (bFlip ? -1.f : 1.f) * Row[5].get<float>() &&
				(Draw.uv.z < 0) == (bFlip != Row[8].get<bool>()) && (Draw.uv.w < 0) == Row[9].get<bool>(),
			"ghost pivot, orientation, rotation and pass");
	}

	if (ID.starts_with("ghostblade.") && fProgress == .5f && (bTravel || ID == "ghostblade.y"))
	{
		Check(bSpirit, "the spirit attacks in front of the target or behind the caster");
	}

	if ((fProgress == .5f && ID == "ghostblade.basic") || (fProgress == .25f && ID == "ghostblade.s"))
	{
		// 기본 베기는 첫 검격까지만, S는 두 번째와 마지막 올려베기까지 이어진다.
		const auto Has_Slash = [&](const char* pImage)
		{
			return std::any_of(
				Expected.begin(),
				Expected.end(),
				[&](const Json& Row)
				{
					return Book.at("cells").at(Row.at(0).get<size_t>()).at("img") == pImage;
				});
		};

		Check(
			Has_Slash("speedslashbs/bsspeedslash01") &&
				Has_Slash("speedslashbs/bsspeedslash02") == (ID == "ghostblade.s"),
			"first and chained slash");
	}
}

static void Check_PracticeSlots(CEffect& Effect)
{
	Shared::S2C_STATE State{};
	State.me = "observer";
	State.practice = true;
	State.tick = 120;

	auto& Cast = State.casts.emplace_back();
	Cast.id = "caster";
	Cast.originX = 4;
	Cast.originY = 3;
	Cast.x = 10;
	Cast.y = 9;

	for (const auto& Skill : Shared::g_BreakerPractice)
	{
		Cast.skill = uint8_t(Skill.iSlot);
		Cast.effectId = Skill.pKey;
		Cast.total = Skill.iDuration;

		const std::string ID = std::string("breaker.practice.") + Skill.pKey;
		const auto Book = Json::parse(std::ifstream(std::string("Resource/Effect/Breaker/") + Skill.pKey + ".json"));
		Check(Book.at("endMs").get<int>() - Book.at("beginMs").get<int>() == Cast.total * 50, "practice timing");

		for (int iFacing : {-1, 1})
		{
			// 같은 자세 표를 전직 체험과 일반 던전 양쪽에서 검증한다.
			State.practice = iFacing < 0;
			Cast.facing = iFacing;

			for (int i = 0; i < Cast.total; ++i)
			{
				Cast.left = Cast.total - i;

				std::vector<FIELD_VISUAL> Draws;
				Effect.Evaluate(State, .5f, Draws);
				Check_ReplaySample(ID, (i + .5f) / Cast.total, iFacing < 0, Draws);
			}
		}
	}

	State.me = Cast.id;
	State.practice = true;
	Cast.skill = 2;
	Cast.effectId = "awakening";
	Cast.total = Shared::BREAKER_CTRL_TICKS;

	const std::string Prefix = "effect/rep/breaker.practice.ctrl.";

	for (int tick : {16, 60, 103})
	{
		Cast.left = Cast.total - tick;

		std::vector<FIELD_VISUAL> Draws;
		Effect.Evaluate(State, 0.f, Draws);
		Check(
			std::any_of(
				Draws.begin(),
				Draws.end(),
				[&](const FIELD_VISUAL& Draw)
				{
					return Draw.key.starts_with(Prefix) && Draw.canvas == (tick < 103);
				}),
			"Sea Bane must return from the full-screen scene to the battlefield");
	}

	State.me = "observer";
	Cast.left = 15;

	std::vector<FIELD_VISUAL> Draws;
	Effect.Evaluate(State, 0.f, Draws);
	Check(
		std::none_of(
			Draws.begin(),
			Draws.end(),
			[&](const FIELD_VISUAL& Draw)
			{
				return Draw.key.starts_with(Prefix);
			}),
		"party member cannot take over the camera");
	std::puts("12 Breaker PvE replays, Sea Bane entrance, return and spectator OK");
}

static void Check_CastSlots(CEffect& Effect)
{
	const auto Runtime = Json::parse(std::ifstream("Data/runtime.json"));
	const auto Sword = Json::parse(std::ifstream("Resource/Effect/sword-timelines.json")).at("tracks");
	Check(Sword.size() == 28, "two sword jobs without borrowed basic attacks");

	Shared::S2C_STATE State{};
	State.me = "observer";
	State.tick = 99;

	auto& Cast = State.casts.emplace_back();
	Cast.id = "caster";
	Cast.originX = 4;
	Cast.originY = 3;
	Cast.x = 10;
	Cast.y = 9;

	std::vector<FIELD_VISUAL> Draws;
	const auto Sample = [&]()
	{
		const auto Before = Cast;
		Draws.clear();
		Effect.Evaluate(State, 0.f, Draws);
		Check(Cast == Before, "read-only cast");
	};

	for (uint8_t iJob = 0; iJob < 3; ++iJob)
	{
		Cast.job = iJob;

		const auto Skills = Read_Slots(Runtime, iJob);

		for (uint8_t iSlot = 0; iSlot < 15; ++iSlot)
		{
			Cast.skill = iSlot;
			Cast.total = iSlot == 2 ? 30 : iSlot == 11 ? 64 : 8;
			Cast.left = Cast.total / 2;

			const auto ID = Skills.at(iSlot).at("effectId").get<std::string>();
			const bool bReplay = (iJob == 1 && iSlot != 0 && iSlot != 2 && iSlot != 11 && iSlot != 14) || iJob == 2;
			constexpr const char* BreakerBodies[]{
				"breaker.basic",
				"breaker.hookshot",
				"breaker.seabane",
				"breaker.thrust",
				"breaker.tide",
				"breaker.gale",
				"breaker.uppercut",
				"breaker.cannonkick",
				"breaker.pierce",
				"breaker.bisection",
				"breaker.deepwater",
				"g",
				"breaker.hull",
				"breaker.wave",
				"breaker.riptide"};
			const std::string Body = iJob != 0 ? ID : BreakerBodies[iSlot];
			const bool bTarget =
				iSlot == 2 || iSlot == 11 || (iJob == 0 && (iSlot == 4 || iSlot == 10 || iSlot == 13)) ||
				(iJob == 1 && (iSlot == 3 || iSlot == 5)) || (iJob == 2 && (iSlot == 4 || iSlot == 12));

			for (int iFacing : {-1, 1})
			{
				Cast.facing = iFacing;

				for (int iCase = 0; iCase < 3; ++iCase)
				{
					Cast.effectId = iCase == 0 ? ID : "missing.clip";

					if (iCase == 2)
					{
						Cast.effectId.reset();
					}

					Sample();

					if (bReplay)
					{
						Check_ReplaySample(ID, .5f, iFacing < 0, Draws);
						continue;
					}

					if (iJob && iSlot)
					{
						Check_SwordSample(Sword.at(ID), ID, .5f, iFacing < 0, Draws);
					}

					const std::string Prefix = ID == "weaponmaster.h" ? "effect/layers/" : "effect/";
					Check(!Draws.empty() && Draws.back().key == Prefix + Body, "slot primary and fallback");

					const auto& Rect = Draws.back().rect;
					Check(
						std::abs(Rect.x + Rect.w * .5f - (bTarget ? 565.f : 265.f + 66.f * iFacing)) < .001f &&
							std::abs(Rect.y + Rect.h * .5f - (bTarget ? 467.f : 285.f)) < .001f,
						"slot position");

					if (iJob != 0 && iSlot == 0)
					{
						Check(
							Draws.size() == 2 && Draws.front().key == Draws.back().key && Draws.front().color.w > 0 &&
								Draws.front().color.w < Draws.back().color.w && Draws.front().rect.w < Rect.w,
							"delayed echo under primary");

						const auto eTrail =
							iJob == 1 ? Engine::VTXTEX_PASS::SPRITE_TRAIL : Engine::VTXTEX_PASS::SPRITE_GHOST;

						Check(
							Draws.front().pass == eTrail && Draws.back().pass == Engine::VTXTEX_PASS::ALPHA_BLEND,
							"job trail pass and intact primary");
					}
				}
			}

			if (iJob == 0)
			{
				continue;
			}

			Cast.effectId = ID;
			Cast.left = Cast.total;
			Sample();

			if (bReplay)
			{
				// 양쪽 방향으로 60Hz 전 구간을 돈다. 원거리 적이 있어도 W 첫 장은 출발점에 남는다.
				constexpr int weaponTicks[]{8, 15, 30, 92, 37, 38, 32, 18, 36, 23, 28, 64, 37, 58, 8};
				constexpr int ghostTicks[]{8, 37, 30, 30, 22, 13, 33, 42, 24, 27, 23, 64, 51, 51, 33};
				Cast.total = iJob == 1 ? weaponTicks[iSlot] : ghostTicks[iSlot];
				Cast.targetId = "far";

				for (const int iFacing : {-1, 1})
				{
					Cast.facing = iFacing;

					for (int i = 0; i < Cast.total * 3; ++i)
					{
						Cast.left = Cast.total - i / 3;

						const float fRest = (i % 3) / 3.f;
						Draws.clear();
						Effect.Evaluate(State, fRest, Draws);
						Check_ReplaySample(ID, (float(i / 3) + fRest) / Cast.total, iFacing < 0, Draws);
					}
				}

				Cast.targetId.clear();
				Cast.left = Cast.total / 2;
			}
			else if (iSlot)
			{
				// 시연이 없는 기술도 시작·중간·끝에서 원본 행과 아틀라스 첨자를 따로 대조한다.
				Check_SwordSample(Sword.at(ID), ID, 0.f, false, Draws);
				Cast.left = 1;
				Sample();
				Check_SwordSample(Sword.at(ID), ID, float(Cast.total - 1) / Cast.total, false, Draws);
				Cast.left = Cast.total / 2;
			}
			else
			{
				Check(Draws.size() == 1, "no trail at start");
				Cast.left /= 2;
				Sample();

				const auto Echo = Draws.front();
				State.warnings.emplace_back();
				Sample();
				Check(Draws.front().color.w < Echo.color.w, "warning dims echo");
				State.warnings.clear();
				Sample();
				Check(
					Draws.front().rect.x == Echo.rect.x && Draws.front().rect.y == Echo.rect.y &&
						Draws.front().rotation == Echo.rotation && Draws.front().color.w == Echo.color.w,
					"repeat cast");
			}

			Cast.effectId = "pulse";
			Sample();
			Check(Draws.size() == 1 && Draws.front().key == "effect/pulse", "preserve valid override");

			const auto& Skill = Shared::Get_DuelSkill(iJob, iSlot);
			State.map = "arena";
			State.duel.emplace();
			Cast.effectId = ID;
			Cast.total = Cast.left = Skill.Duration();
			Sample();
			Check(Draws.empty(), "duel startup");
			Cast.left = Skill.active + Skill.recovery;
			Sample();
			Check(Draws.size() == 1 && Draws.front().key == "effect/" + ID, "duel contact");
			Cast.left = 1;
			Sample();
			Check(Draws.size() == 1, "no duel echo");
			State.duel.reset();
			State.map.clear();
		}
	}

	Cast.job = 0;
	Cast.skill = 1;
	Cast.effectId.reset();
	Cast.total = 8;
	Cast.left = 4;

	for (const auto* pNode : {"focus", "surge"})
	{
		Cast.node = pNode;
		Sample();
		Check(Draws.size() == 1 && Draws.front().key == "effect/" + Cast.node, "Q branch fallback");
	}

	std::cout << "45 slots x 2 directions x 3 ID cases, 30 trails, duel guards and Q branches OK\n";
}

// 매 틱을 세 번 샘플링한다. 진 각성의 32장 모두 첫 장부터 타격 뒤 마지막 장까지 필드와 섞이지 않아야 한다.
static void Check_HandlingSwords(CEffect& Effect)
{
	Shared::S2C_STATE State{};
	State.phase = "battle";
	State.me = "master";

	auto& Actor = State.players.emplace_back();
	Actor.id = State.me;
	Actor.hp = 1;
	Actor.slot = uint8_t{1};
	Actor.facing = -1;

	auto& Cast = State.casts.emplace_back();
	Cast.id = Actor.id;
	Cast.job = 1;
	Cast.skill = 11;
	Cast.total = 64;
	Cast.left = 34;
	Cast.effectId = "weaponmaster.alt";

	std::vector<FIELD_VISUAL> Layers;
	const auto Sample = [&](uint64_t tick)
	{
		State.tick = tick;
		Layers.clear();
		Effect.Evaluate(State, 0, Layers);
		Layers.clear();
		Effect.Draw_HandlingSwords(Layers, State, Actor, {565, 475}, 0.f);
	};

	Sample(130);
	Check(Layers.size() == 5 && Layers[0].uv.z < 0 && Layers[0].ground, "fan behind left-facing caster");
	State.casts.clear();
	Actor.facing = 1;
	Sample(170);
	Check(Layers.size() == 5 && Layers[0].uv.z > 0 && Layers[0].rect.x < 500.f, "fan after cast and turn");

	auto& Strike = State.casts.emplace_back();
	Strike.id = Actor.id;
	Strike.job = 1;
	Strike.skill = 7;
	Strike.total = 8;
	Strike.left = 8;
	Strike.originX = 10;
	Strike.originY = 7;
	Strike.x = 14;
	Strike.y = 7;
	Strike.facing = 1;
	Sample(176);
	const auto TopBlade = [&]()
	{
		const auto It = std::find_if(Layers.begin(), Layers.end(), [](const auto& Item)
		{
			return Item.ground && Item.pass == Engine::VTXTEX_PASS::ALPHA_BLEND && Item.uv.x == 0.f;
		});
		Check(It != Layers.end(), "launch retains the first blade");
		return It->rect;
	};
	const auto AtBack = TopBlade();
	Strike.left = 6;
	Sample(178);
	const auto Rising = TopBlade();
	Check(Rising.x < AtBack.x && Rising.y < AtBack.y, "sword departs diagonally from the back");
	Strike.left = 4;
	Sample(180);
	Check(TopBlade().y < Rising.y - 80.f, "swords accelerate upward before descent");
	Strike.left = 1;
	Sample(183);
	State.casts.clear();
	Sample(185);

	const auto Count = Layers.size();
	Check(
		Count > 10 && std::any_of(
						  Layers.begin(),
						  Layers.end(),
						  [](const auto& Item)
						  {
							  return !Item.ground && Item.pass == Engine::VTXTEX_PASS::ALPHA_BLEND &&
									 Item.rect.x > 650.f;
						  }),
		"swords drop at attack target");
	Sample(185);
	Check(Layers.size() == Count, "no second volley on same tick");
	Sample(195);
	Check(Layers.size() == 5, "fan returns after impact");
	Sample(700);
	Check(Layers.empty(), "handling swords expire");
	Effect.Stop();
	std::cout << "HandlingSword fan, facing, volley, recovery and expiry OK\n";
}

static void Check_SwordCutins(CEffect& Effect)
{
	const auto Tracks = Json::parse(std::ifstream("Resource/Effect/SwordCutins/tracks.json")).at("tracks");
	const auto Runtime = Json::parse(std::ifstream("Data/runtime.json"));
	struct Expected
	{
		uint8_t Job, Slot;
		size_t Count;
		int Start, End;
	};
	constexpr Expected Cases[]{{1, 2, 24, 470, 1500}, {1, 11, 16, 11, 650}, {2, 2, 74, 0, 1500}, {2, 11, 60, 0, 3200}};

	for (const auto& Row : Cases)
	{
		Shared::S2C_STATE State{};
		State.phase = "battle";
		State.me = "caster";

		auto& Cast = State.casts.emplace_back();
		Cast.id = State.me;
		Cast.job = Row.Job;
		Cast.skill = Row.Slot;
		Cast.facing = -1;
		Cast.total = Row.Slot == 2 ? 30 : 64;

		const auto ID = Read_Slots(Runtime, Row.Job).at(Row.Slot).at("effectId").get<std::string>();
		Cast.effectId = ID;

		const auto& Clip = Tracks.at(ID);
		const auto& Frames = Clip.at("frames");
		const auto& Runs = Clip.at("runs");
		Check(Runs.size() == Row.Count && Runs.front()[0] == Row.Start && Runs.back()[1] == Row.End, "cut-in span");

		std::vector<FIELD_VISUAL> Draws;
		const auto Sample = [&](float fMillis)
		{
			const float fTick = fMillis / 50.f;
			State.tick = 100 + static_cast<uint64_t>(fTick);
			Cast.left = Cast.total - static_cast<int>(fTick);
			Draws.clear();
			Effect.Evaluate(State, fTick - static_cast<int>(fTick), Draws);
			std::erase_if(
				Draws,
				[](const FIELD_VISUAL& Item)
				{
					return !Item.canvas || !Item.key.starts_with("effect/cutin/");
				});
		};

		const auto Check_Frame = [&](float fMillis, const Json& Number)
		{
			Sample(fMillis);
			Check(Draws.size() == 1 && Draws.front().key == "effect/cutin/" + ID, "single local cut-in");

			const auto& Visual = Draws.front();
			const float fHeight = ID == "weaponmaster.alt" ? 312.f : 720.f;
			Check(
				Visual.rect.x == 0 && Visual.rect.y == (720 - fHeight) / 2 && Visual.rect.w == 1280 &&
					Visual.rect.h == fHeight && Visual.pass == Engine::VTXTEX_PASS::ALPHA_BLEND,
				"cut-in canvas");

			const auto Frame = std::find_if(
				Frames.begin(),
				Frames.end(),
				[&](const Json& F)
				{
					return F.at("sourceFrame") == Number;
				});

			Check(Frame != Frames.end(), "cut-in source frame");
			Check_UV(Clip, static_cast<size_t>(Frame - Frames.begin()), Visual, false);
		};

		for (const auto& Run : Runs)
		{
			Check_Frame((Run[0].get<float>() + Run[1].get<float>()) * .5f, Run[2][0]);
		}

		if (ID == "ghostblade.alt")
		{
			Sample(1200.f);
			Check(Draws.empty(), "Ghostblade Alt gap between source frame 15 occurrences");
		}

		if (Row.Start > 0)
		{
			Sample(0.f);
			Check(Draws.empty(), "before cut-in");
		}

		Sample(static_cast<float>(Row.End));
		Check(Draws.empty(), "cut-in excludes end");

		if (Row.Slot == 2)
		{
			// 기존 30틱 구간과 별도로 원본 시연에서 초상이 나온 모든 구간을 확인한다.
			const auto& Source = Clip.at("sourceRuns");
			const bool bWeapon = Row.Job == 1;
			const int iBegin = bWeapon ? 916 : 1016;
			const int iEnd = bWeapon ? 6925 : 4733;
			const int iFirst = bWeapon ? 5143 : 1016;
			const int iLast = bWeapon ? 6173 : 4200;
			Cast.total = bWeapon ? Shared::WEAPON_MASTER_CTRL_TICKS : Shared::GHOST_BLADE_CTRL_TICKS;
			Check(Source.size() == Row.Count && Source.front()[0] == iFirst && Source.back()[1] == iLast,
				  "original PvE Ctrl cut-in span");
			const auto To_CastMs = [&](float fClock)
			{
				return (fClock - iBegin) * (Cast.total * 50.f) / (iEnd - iBegin);
			};

			for (const auto& Run : Source)
			{
				Check_Frame(To_CastMs((Run[0].get<float>() + Run[1].get<float>()) * .5f), Run[2]);
			}

			if (iFirst > iBegin)
			{
				Sample(To_CastMs(iFirst - 1.f));
				Check(Draws.empty(), "no early PvE Ctrl portrait");
			}

			Sample(To_CastMs(iLast + 1.f));
			Check(Draws.empty(), "PvE Ctrl portrait clears before the last effects");
			Cast.total = 30;
		}

		const auto fPoint = Row.Start + 1.f;
		State.warnings.emplace_back();
		Sample(fPoint);
		Check(Draws.size() == 1 && Draws.front().color.w == .38f, "warning remains visible");
		State.me = "observer";
		Sample(fPoint);
		Check(Draws.empty(), "no remote cut-in");
		State.me = Cast.id;
		Cast.effectId = "pulse";
		Sample(fPoint);
		Check(Draws.empty(), "no cut-in on custom skill");
		Cast.effectId = ID;
		State.map = "arena";
		State.duel.emplace();
		Cast.total = Shared::Get_DuelSkill(Row.Job, Row.Slot).Duration();
		Sample(fPoint);
		Check(Draws.empty(), "no duel cut-in");
	}

	std::cout << "Sword Ctrl/Alt: 174 original slots and 98 long PvE Ctrl runs, aspect and ownership OK\n";
}

static void Check_SwordCtrl(CEffect& Effect)
{
	const auto Book = Json::parse(std::ifstream("Resource/Effect/WeaponMaster/ctrl.json"));
	const auto& Samples = Book.at("samples");
	Check(Book.at("beginMs") == 916 && Book.at("endMs") == 6925 && Shared::WEAPON_MASTER_CTRL_TICKS == 120,
		  "Certain Extermination clock");

	Shared::S2C_STATE State{};
	State.phase = "battle";
	State.me = "caster";
	auto& Cast = State.casts.emplace_back();
	Cast.id = State.me;
	Cast.job = 1;
	Cast.skill = 2;
	Cast.effectId = "weaponmaster.ctrl";
	Cast.total = Shared::WEAPON_MASTER_CTRL_TICKS;
	Cast.originX = 4;
	Cast.originY = 3;
	Cast.x = 10;
	Cast.y = 9;
	Cast.facing = -1;

	std::vector<FIELD_VISUAL> Draws;
	const auto Sample = [&](int iTick)
	{
		State.tick = 100 + iTick;
		Cast.left = Cast.total - iTick;
		Draws.clear();
		Effect.Evaluate(State, 0.f, Draws);
		std::erase_if(Draws, [](const FIELD_VISUAL& Draw) { return Draw.key.starts_with("effect/cutin/"); });
	};

	// 왼쪽을 본 상태에서 월드의 준비 자세만 뒤집고, 고정 무대의 본체와 검광은 원래 방향을 유지한다.
	for (int iTick : {0, 12, 13, 85, 105, 106, 119})
	{
		Sample(iTick);
		const int iMs = 916 + iTick * (6925 - 916) / 120;
		const auto It = std::upper_bound(Samples.begin(), Samples.end(), iMs,
			[](int iTime, const Json& Frame) { return iTime < Frame.at("ms"); });
		const auto& Rows = std::prev(It)->at("draws");
		const bool bStage = iTick >= 13;
		if (bStage)
		{
			Check(!Draws.empty(), "Weapon Master Ctrl stage has a backdrop");
			const auto& Backdrop = Draws.front();
			Check(Backdrop.canvas && !Backdrop.ground && Backdrop.pass == Engine::VTXTEX_PASS::COLOR &&
					  Backdrop.rect.x == 0.f && Backdrop.rect.y == 0.f && Backdrop.rect.w == 1280.f && Backdrop.rect.h == 720.f &&
					  Backdrop.color.x == 0.f && Backdrop.color.y == 0.f && Backdrop.color.z == 0.f && Backdrop.color.w == 1.f,
				  "Weapon Master Ctrl black backdrop covers the entire stage");
			Draws.erase(Draws.begin());
		}

		Check(Rows.size() == Draws.size(), "one Weapon Master Ctrl scene");
		int iBodies = 0, iSlashes = 0;

		for (size_t i = 0; i < Draws.size(); ++i)
		{
			const auto& Draw = Draws[i];
			const auto& Row = Rows.at(i);
			const auto& Cell = Book.at("cells").at(Row[0].get<size_t>());
			const auto& Region = Cell.at("region");
			const auto Page = std::to_string(Region[0].get<int>());
			const float x = Row[1].get<float>(), y = Row[2].get<float>(), w = Row[3].get<float>();
			Check(Draw.canvas == bStage && Draw.key == "effect/rep/weaponmaster.ctrl." + Page &&
					  Draw.rect.x == (bStage ? x : 265.f + (-x - w)) && Draw.rect.y == (bStage ? y : 355.f + y) &&
					  (Draw.uv.z < 0) == (!bStage != Row[8].get<bool>()),
				  "Weapon Master Ctrl world to screen transition");

			const bool bBody = Cell.at("img") == "certainextermination/awakebody_weaponmaster_0000";
			const bool bSlash = Cell.at("img") == "certainextermination/2121" || Cell.at("img") == "certainextermination/2222";
			if (bBody || bSlash)
			{
				const Json Frame = {{"rect", {Region[1], Region[2], Region[3], Region[4]}}};
				const Json Clip = {{"atlas", "Effect/WeaponMaster/ctrl" + Page + ".png"}, {"frames", {Frame}}};
				Check_UV(Clip, 0, Draw, !bStage);
			}
			if (bBody)
			{
				++iBodies;
				Check((iTick != 0 || Cell.at("frame") == 37) && (iTick != 106 || Cell.at("frame") == 46) &&
						  (iTick != 119 || Cell.at("frame") == 49), "Weapon Master Ctrl body pose");
				Check(Draw.color.w == (iBodies == 1 ? 1.f : .4f), "Weapon Master Ctrl last afterimage");
			}
			if (bSlash)
			{
				++iSlashes;
				Check(iTick != 106 || Cell.at("frame") == 0, "Weapon Master Ctrl impact starts on frame zero");
			}
		}

		Check(iBodies == (iTick == 119 ? 2 : 1) && iSlashes == (iTick >= 106 ? 2 : 0),
			  "Weapon Master Ctrl impact and return");
	}

	State.warnings.emplace_back();
	Sample(106);
	Check(!Draws.empty() && Draws.front().pass == Engine::VTXTEX_PASS::COLOR && Draws.front().color.w == .38f,
		  "Weapon Master Ctrl backdrop leaves danger visible");
	State.warnings.clear();
	State.me = "observer";
	Sample(85);
	Check(Draws.empty(), "no remote Weapon Master Ctrl stage");
	Sample(106);
	Check(!Draws.empty() && !Draws.front().canvas && Draws.front().key == "effect/weaponmaster.ctrl",
		  "remote Weapon Master Ctrl final slash");

	State.me = Cast.id;
	Cast.job = 2;
	Cast.effectId = "ghostblade.ctrl";
	Cast.total = Shared::GHOST_BLADE_CTRL_TICKS;
	Check(Cast.total == 74, "Terrible Killing clock");
	for (int iTick : {0, 11, 12, 61, 62, 73})
	{
		Sample(iTick);
		Check_ReplaySample(*Cast.effectId, float(iTick) / Cast.total, true, Draws);
	}

	std::puts("PvE Sword Ctrl world, stage, impact and afterimage OK");
}

static void Check_BreakerNeo(CEffect& Effect)
{
	const auto Clips = Json::parse(std::ifstream("Data/effectCatalog.json")).at("effects");
	const auto Neo = std::find_if(
		Clips.begin(),
		Clips.end(),
		[](const Json& Clip)
		{
			return Clip.at("id") == "neo";
		});

	Check(Neo != Clips.end() && Neo->at("frames").size() == 32 && Neo->at("fps") == 10, "neo catalog");

	Shared::S2C_STATE State{};
	State.phase = "battle";
	State.me = "player";

	auto& Owner = State.players.emplace_back();
	Owner.id = State.me;
	Owner.hp = 1;

	auto& Cast = State.casts.emplace_back();
	Cast.id = Owner.id;
	Cast.job = 0;
	Cast.skill = 11;
	Cast.effectId = "neo";
	Cast.total = Shared::BREAKER_ALT_TICKS;

	std::vector<FIELD_VISUAL> Draws;
	const auto IsNeo = [](const FIELD_VISUAL& Visual)
	{
		return Visual.canvas && (Visual.key.starts_with("effect/rep/neo") || Visual.key == "effect/neo");
	};
	const auto Book = Json::parse(std::ifstream("Resource/Effect/Breaker/Neo.json"));
	const auto& Samples = Book.at("samples");
	Check(Samples.size() > 192 && Book.at("encoding") == "premultiplied", "native replay samples");

	const auto At = [&](int iMs) -> const Json&
	{
		return std::prev(
				   std::upper_bound(
					   Samples.begin(),
					   Samples.end(),
					   iMs,
					   [](int iTime, const Json& Sample)
					   {
						   return iTime < Sample.at("ms");
					   }))
			->at("draws");
	};
	const auto IsPortrait = [&](const Json& Row)
	{
		return Book.at("cells").at(Row[0].get<size_t>()).at("img") == "cutin/imperialknight_breaker_neo";
	};

	for (const bool bWarning : {false, true})
	{
		std::array<bool, 24> Seen{};

		if (bWarning)
		{
			State.warnings.emplace_back();
		}

		for (int i = 0; i < Cast.total * 3; ++i)
		{
			State.tick = 100 + i / 3;
			Cast.left = Cast.total - i / 3;
			Draws.clear();
			Effect.Evaluate(State, static_cast<float>(i % 3) / 3.f, Draws);

			// 같은 시간에 배경은 시전 길이, 초상은 원속도로 진행한다. 400ms에도 초상이 남아야 한다.
			auto Expected = Json::array();

			for (const auto& Row : At(723 + 6707 * i / (Cast.total * 3)))
			{
				if (!IsPortrait(Row))
				{
					Expected.push_back(Row);
				}
			}

			const auto iSceneLayers = Expected.size();

			for (const auto& Row : At(723 + 1000 * i / 60))
			{
				if (IsPortrait(Row))
				{
					Expected.push_back(Row);
				}
			}

			Check(Expected.size() == iSceneLayers + (i < 49 ? 1u : 0u), "portrait lasts 816ms");
			Check(
				!Draws.empty() && Draws.size() == Expected.size() && State.warnings.size() == size_t(bWarning),
				"one local replay with intact warning");

			for (size_t k = 0; k < Draws.size(); ++k)
			{
				const auto& Draw = Draws[k];
				const auto& Row = Expected[k];
				const auto& Region = Book.at("cells").at(Row[0].get<size_t>()).at("region");

				if (IsPortrait(Row))
				{
					// 여러 표정이 같은 페이지와 위치를 쓰므로 실제 UV까지 비교한다.
					const auto iFrame = Book.at("cells").at(Row[0].get<size_t>()).at("frame").get<size_t>();
					Seen.at(iFrame) = true;

					const auto Path = "Effect/Breaker/Neo" + std::to_string(Region[0].get<int>()) + ".png";
					const Json Rect = {Region[1], Region[2], Region[3], Region[4]};
					const Json Clip = {{"atlas", Path}, {"frames", Json::array({Json{{"rect", Rect}}})}};
					Check_UV(Clip, 0, Draw, false);
				}

				const auto Pass =
					Row[7].get<bool>() ? Engine::VTXTEX_PASS::REPLAY_LIGHT : Engine::VTXTEX_PASS::REPLAY_ALPHA;

				Check(
					Draw.canvas && Draw.key == "effect/rep/neo" + std::to_string(Region[0].get<int>()) &&
						Draw.pass == Pass && Draw.color.w == (Row[6].get<uint32_t>() >> 24) / 255.f &&
						Draw.rect.x == Row[1].get<float>() && Draw.rect.y == Row[2].get<float>() &&
						Draw.rotation == Row[5].get<float>() && (Draw.uv.z < 0) == Row[8].get<bool>() &&
						(Draw.uv.w < 0) == Row[9].get<bool>(),
					"replay order, placement, opacity and blend");
			}
		}

		Check(
			std::all_of(
				Seen.begin(),
				Seen.end(),
				[](bool bSeen)
				{
					return bSeen;
				}),
			"all 24 portrait frames");
	}

	Draws.clear();
	Effect.Evaluate(State, 1.f, Draws);
	Check(std::none_of(Draws.begin(), Draws.end(), IsNeo), "neo excludes the end tick");
	Cast.left = 20;
	State.me = "other";
	Draws.clear();
	Effect.Evaluate(State, 0.f, Draws);
	Check(!Draws.empty() && std::none_of(Draws.begin(), Draws.end(), IsNeo), "remote neo stays in world");
	State.me = Owner.id;
	State.map = "arena";
	State.duel.emplace();

	const auto& Skill = Shared::Get_DuelSkill(0, 11);
	Cast.total = Skill.Duration();
	Cast.left = Skill.active + Skill.recovery;
	Draws.clear();
	Effect.Evaluate(State, 0.f, Draws);
	Check(!Draws.empty() && std::none_of(Draws.begin(), Draws.end(), IsNeo), "duel neo stays in world");
	std::cout << "Breaker Alt: 24 portrait frames at native speed, 402 scene samples, warnings and duel guards OK\n";
}

static void Check_VenusBranches(const Json& Rows)
{
	using Client::CEffect_Venus;
	Check(Rows.size() == 12, "twelve Venus branches");
	for (const auto& Row : Rows)
	{
		const auto Gate = Row.at("gate").get<uint8_t>();
		const auto Phase = Row.at("phase").get<uint8_t>();
		const auto Windup = Row.at("windup").get<float>();
		Shared::STATE_BOSS_CUE Cue{};
		Cue.patternId = Row.at("id").get<std::string>();
		Cue.sequenceId = "venus." + std::to_string(Gate) + "." + std::to_string(Phase) + "." + Cue.patternId;
		Check(CEffect_Venus::Get_Phase(Cue, Gate) == Phase && !CEffect_Venus::Get_Phase(Cue, Gate % 3 + 1),
			  "Venus sequence ID");
		Cue.sequenceId += "x";
		Check(!CEffect_Venus::Get_Phase(Cue, Gate), "Venus mismatched pattern");

		for (const bool Ready : {true, false})
		{
			const float Begin = Ready ? 0.f : Windup;
			const float End = Ready ? Windup : Windup + 8.f;
			std::vector<FIELD_VISUAL> Draws;
			for (const float Tick : {Begin, End - .001f})
			{
				CEffect_Venus::Draw_Branch(Row, Tick, {101, 221}, {310, 441}, 0, Draws);
			}
			Check(Draws.size() == 2 && Draws[0].key == Draws[1].key &&
				Draws[0].key.ends_with(Cue.patternId + (Ready ? "-ready.png" : ".png")) &&
				Draws[0].uv.x < .001f && Draws[0].uv.y < .001f &&
				Draws[1].uv.x >= .749f && Draws[1].uv.y >= .749f, "Venus first and last atlas cells");

			auto Edited = Row;
			auto& Layer = Edited.at(Ready ? "ready" : "impact");
			Layer["once"] = true;
			Layer["anchor"] = "boss";
			Layer["x"] = -5;
			Layer["y"] = -30;
			Layer["size"] = 200;
			Layer["alpha"] = .4;
			Draws.clear();
			for (const auto Index : {1u, 0u})
			{
				CEffect_Venus::Draw_Branch(Edited, Begin, {101, 221}, {310, 441}, Index, Draws);
			}
			CEffect_Venus::Draw_Branch(Edited, Windup + 8.f, {}, {}, 0, Draws);
			Layer["alpha"] = 0;
			CEffect_Venus::Draw_Branch(Edited, Begin, {}, {}, 0, Draws);
			Check(Draws.size() == 1 && Draws.front().rect.x == 205 && Draws.front().rect.y == 311 &&
				Draws.front().rect.w == 200 && Draws.front().color.w == .4f, "Venus editor placement and lifetime");
		}
	}
}

static void Check_VenusSounds()
{
	CEffect Effect;
	Check(SUCCEEDED(Effect.Load(std::filesystem::current_path(), true)), "boss sound tracks");
	const auto Runtime = Json::parse(std::ifstream("Data/runtime.json"));
	auto& Calls = Engine::CPlaybackProbe::Get().Calls;
	std::vector<FIELD_VISUAL> Draws;

	for (const auto& Row : Runtime.at("venusPatterns"))
	{
		const auto Gate = Row.at("gate").get<uint8_t>();
		if (Gate != 1 && Gate != 2)
		{
			continue;
		}

		Effect.Stop();
		Calls.clear();
		Shared::S2C_STATE State{};
		State.phase = "battle";
		State.venus.gate = Gate;
		auto& Boss = State.enemies.emplace_back();
		Boss.id = "test";
		Boss.kind = "warden";
		Boss.hp = Boss.maxHp = 100;

		auto& Cue = State.bossCues.emplace_back();
		Cue.patternId = Row.at("id").get<std::string>();
		Cue.sequenceId = "venus." + std::to_string(Gate) + ".1." + Cue.patternId;
		Cue.occurrenceId = "raid";
		Cue.startTick = 100;
		Cue.hitTick = Cue.startTick + Row.at("windup").get<uint64_t>();
		Cue.endTick = Cue.hitTick + std::max(8, Row.value("logicDuration", 1));

		// 서버는 적중 판정 내내 strike를 유지한다. 한 표본을 여럿 그려도 전조와 타격은 각각 한 번이다.
		for (State.tick = Cue.startTick; State.tick < Cue.endTick; ++State.tick)
		{
			const bool bHit = State.tick >= Cue.hitTick;
			State.bossAction = bHit ? "strike" : "idle";
			Cue.stage = bHit ? "impact" : "telegraph";
			Effect.Evaluate(State, 0.f, Draws);
			Effect.Evaluate(State, .5f, Draws);
		}

		const std::wstring Prefix = Gate == 1 ? L"raid/boss.sereina." : L"raid/boss.ludis.";
		const auto Pattern = Prefix + std::wstring(Cue.patternId.begin(), Cue.patternId.end());
		Check(Calls.size() == 2 && Calls[0] == Pattern + L".telegraph" && Calls[1] == Pattern + L".impact",
			  "one telegraph and impact without repeated melee");

		// 먼저 장판이 사라져도 남아 있는 타격 자세에서 평타를 시작하면 안 된다.
		State.bossCues.clear();
		Effect.Evaluate(State, 0.f, Draws);
		Check(Calls.size() == 2, "held raid strike");
		for (int i = 0; i < 2; ++i)
		{
			State.bossAction = "recover";
			++State.tick;
			Effect.Evaluate(State, 0.f, Draws);
			State.bossAction = "strike";
			for (int j = 0; j < 4; ++j)
			{
				++State.tick;
				Effect.Evaluate(State, 0.f, Draws);
			}
		}
		Check(Calls.size() == 4 && Calls[2] != Calls[3] && Calls[2].ends_with(L".strike") &&
			  Calls[3].ends_with(L".strike"), "one sound per standalone melee");
	}
	Effect.Stop();
	std::cout << "Sereina and Ludis pattern and melee sound counts OK\n";
}

static void Check_BossEffects(CEffect& Effect)
{
	using Client::CEffect_Venus;
	const auto Runtime = Json::parse(std::ifstream("Data/runtime.json"));

	Check_VenusBranches(Runtime.at("venusPatterns"));

	// CPU 검사에서는 관문별 장식과 패킷 시트의 중복만 비교한다. 실제 외형 로드는 WindowFlow에서 검사한다.
	Client::CSpriteAsset Assets(nullptr, nullptr);
	Shared::S2C_STATE State{};
	State.phase = "battle";

	auto& Boss = State.enemies.emplace_back();
	Boss.kind = "warden";
	Boss.hp = 100;

	auto& Cue = State.bossCues.emplace_back();
	std::vector<FIELD_VISUAL> Draws;

	for (uint8_t iGate = 0; iGate <= 3; ++iGate)
	{
		State.venus.gate = iGate;

		for (const auto& Pattern : Runtime.at("patterns"))
		{
			Cue.patternId = Pattern.at("id").get<std::string>();
			Cue.radius = Pattern.at("radius").get<double>();
			Cue.startTick = Pattern.at("at").get<uint64_t>();
			Cue.hitTick = Cue.startTick + Pattern.at("windup").get<uint64_t>();
			Cue.endTick = Cue.hitTick + 8;

			for (const bool bImpact : {false, true})
			{
				Cue.stage = bImpact ? "impact" : "telegraph";
				Cue.effectId = Pattern.at(bImpact ? "impactEffect" : "telegraphEffect").get<std::string>();
				State.tick = bImpact ? Cue.hitTick : Cue.hitTick - 1;

				const auto Before = Cue;
				Draws.clear();
				CEffect_Venus::Evaluate(State, 0.f, Assets, Effect, Draws);
				Check(Draws.empty() == (iGate == 0), "only raid has gate ornaments");
				Check(CEffect_Venus::Get_CutIn(State, 0.f).has_value() == (iGate != 0 && !bImpact), "gate cut-in");
				Effect.Evaluate(State, 0.f, Draws);
				Check(
					Cue == Before && Draws.back().key == "effect/" + Cue.effectId && Draws.back().ground == !bImpact,
					"server boss sheet and layer");
				Check(
					std::count_if(
						Draws.begin(),
						Draws.end(),
						[](const auto& Visual)
						{
							return Visual.key.starts_with("effect/boss.");
						}) == 1,
					"one sheet per circle");
				State.tick = bImpact ? Cue.endTick : Cue.hitTick;
				Draws.clear();
				CEffect_Venus::Evaluate(State, 0.f, Assets, Effect, Draws);
				Effect.Evaluate(State, 0.f, Draws);
				Check(Draws.empty(), "exclude stage end");
			}
		}
	}

	// 표를 38틱으로 저작해도 실서버의 전조 길이가 80틱이면 그 80틱에 맞춰 40장을 모두 재생한다.
	Cue.patternId = "tide";
	Cue.stage = "telegraph";
	Cue.startTick = 100;
	Cue.hitTick = 180;
	Cue.endTick = 188;

	for (int i = 0; i < 40; ++i)
	{
		State.tick = 101 + 2 * i;
		Draws.clear();
		CEffect_Venus::Evaluate(State, 0.f, Assets, Effect, Draws);

		const auto Cut = CEffect_Venus::Get_CutIn(State, 0.f);
		Check(Cut && Cut->iRemainingMs == (Cue.hitTick - State.tick) * 50, "cue uses server hit tick");

		const auto Gem = std::find_if(
			Draws.begin(),
			Draws.end(),
			[](const auto& Draw)
			{
				return Draw.key == "Raid/venus2/jewel.png";
			});

		Check(
			Gem != Draws.end() && Gem->pass == Engine::VTXTEX_PASS::ALPHA_BLEND &&
				std::abs(Gem->uv.x - (i % 8) / 8.f) < .0001f && std::abs(Gem->uv.y - (i / 8) / 5.f) < .0001f &&
				Gem->color.w > 0.f && Gem->color.w <= 1.f,
			"venus gem atlas, blend and fade");
	}

	Draws.clear();
	Cue.patternId = "venus_bloom";
	Cue.stage = "telegraph";
	State.tick = Cue.startTick + 5;
	CEffect_Venus::Evaluate(State, 0.f, Assets, Effect, Draws);
	Check(
		CEffect_Venus::Get_Pattern(3, Cue.patternId).empty() && Draws.empty() && !CEffect_Venus::Get_CutIn(State, 0.f),
		"draft does not borrow tide");
	std::cout << "4 boss settings x 2 patterns x 2 stages, single sheet, exclusive ends and draft isolation OK\n";
}

// 실제 W 시트의 앞 두 장으로 1초짜리 클립을 만든다. 제품 파일은 읽기만 하고 모든 변경은 Check_Reload의 임시 폴더에 쓴다.
static void Check_EffectStyle(const std::filesystem::path& Root, Json Document, Json Runtime)
{
	const auto Data = Root / "Data";
	auto& Row = Document.at("effects").at(0);
	const auto Frames = Row.at("frames");
	Row["frames"] = Json::array({Frames.at(0), Frames.at(1)});
	Row["fps"] = 2;
	Row["blend"] = "alpha";
	std::ofstream(Data / "effectCatalog.json") << Document;
	std::ofstream(Data / "actionSequences.json") << R"({"version":1,"actions":[]})";

	auto& Style = Runtime["effectStyles"]["w"];
	Style = Json::parse(R"({
		"x":7, "y":-5, "rotation":90, "scaleX":2, "scaleY":0.5,
		"velocityX":4, "velocityY":-8, "delay":0.25, "lifetime":0.5, "dissolve":0.5,
		"color":[0.25,0.75,0.5,0.5], "pass":"additive"
	})");
	std::ofstream(Data / "runtime.json") << Runtime;

	CEffect Effect;
	Check(SUCCEEDED(Effect.Load(Root)), "load per-clip style");

	const Engine::SPRITE_RECT Rect{10, 20, 20, 10};
	constexpr float ticks = static_cast<float>(Shared::TICKS_PER_SECOND);
	std::vector<FIELD_VISUAL> Draws;
	Effect.Clip(Draws, "w", Rect, .8f, .125f * ticks);
	Check(Draws.empty(), "delay hides first frame");

	// 0.5초의 UV는 두 번째 장이다. 이동만 표시 후 0.25초를 기준으로 계산해 중심 (20,25)가 (28,18)이 된다.
	Effect.Clip(Draws, "w", Rect, .8f, .5f * ticks, true);
	Check(Draws.size() == 1, "visible half-second clip");

	const auto& Visual = Draws.front();
	Check(
		Visual.rect.x == 8.f && Visual.rect.y == 15.5f && Visual.rect.w == 40.f && Visual.rect.h == 5.f &&
			std::abs(Visual.rotation - 1.57079633f) < .00001f && Visual.canvas,
		"centered TRS and velocity");
	Check(
		Visual.pass == Engine::VTXTEX_PASS::ADDITIVE && Visual.color.x == .25f && Visual.color.y == .75f &&
			Visual.color.z == .5f && Visual.color.w == .4f,
		"additive override and RGBA");
	Check_UV(Row, 1, Visual, false);

	Draws.clear();
	Effect.Clip(Draws, "w", Rect, .8f, .625f * ticks);
	Check(Draws.size() == 1 && Draws.front().color.w == .2f, "dissolve midpoint");
	Draws.clear();
	Effect.Clip(Draws, "w", Rect, .8f, .75f * ticks);
	Check(Draws.empty(), "lifetime excludes end");

	// E 슬롯의 두 배 크기와 25% 알파를 W 클립 설정에 곱한다. 캐릭터 방향은 UV만 뒤집는다.
	Shared::S2C_STATE State{};
	auto& Cast = State.casts.emplace_back();
	Cast.total = 20;
	Cast.left = 10;
	Cast.effectId = "w";
	Cast.skill = 4;
	Cast.facing = -1;

	const auto Before = Cast;
	Effect.Evaluate(State, 0.f, Draws);
	Check(Cast == Before && Draws.size() == 1, "presentation preserves cast");

	const auto& Combat = Draws.front();
	Check(
		Combat.rect.x == -207.f && Combat.rect.y == 120.f && Combat.rect.w == 560.f && Combat.rect.h == 140.f &&
			Combat.color.w == .125f && Combat.pass == Engine::VTXTEX_PASS::ADDITIVE,
		"slot times clip style");
	Check_UV(Row, 1, Combat, true);

	// 실패한 문서가 기존 배율과 합성 방식을 일부라도 덮어쓰는지 다시 평가해서 확인한다.
	for (const auto& Bad : {Json{{"scaleX", 0}}, Json{{"color", {1, 1, 1}}}, Json{{"pass", "unknown"}}})
	{
		Style = Bad;
		std::ofstream(Data / "runtime.json") << Runtime;
		Check(Effect.Load(Root) == E_INVALIDARG, "reject invalid effect style");
		Draws.clear();
		Effect.Evaluate(State, 0.f, Draws);
		Check(
			Draws.size() == 1 && Draws.front().rect.w == 560.f && Draws.front().color.w == .125f &&
				Draws.front().pass == Engine::VTXTEX_PASS::ADDITIVE,
			"failed style reload preserves prior values");
	}

	Row["blend"] = "additive";
	std::ofstream(Data / "effectCatalog.json") << Document;
	Style = Json{{"pass", "alpha"}, {"lifetime", 0}};
	std::ofstream(Data / "runtime.json") << Runtime;
	Check(SUCCEEDED(Effect.Load(Root)), "load alpha override");
	Draws.clear();
	Effect.Clip(Draws, "w", Rect, 1.f, 2.f * ticks);
	Check(
		Draws.size() == 1 && Draws.front().pass == Engine::VTXTEX_PASS::ALPHA_BLEND && Draws.front().rotation == 0.f &&
			Draws.front().rect.x == Rect.x,
		"zero lifetime keeps final frame");
	Check_UV(Row, 1, Draws.front(), false);

	Style = Json{{"visible", false}};
	std::ofstream(Data / "runtime.json") << Runtime;
	Check(SUCCEEDED(Effect.Load(Root)), "load hidden effect");
	Draws.clear();
	Effect.Evaluate(State, 0.f, Draws);
	Check(Draws.empty(), "hidden combat clip");
	std::cout << "per-clip TRS, RGBA, pass, delay, lifetime, dissolve and rollback OK\n";
}

// 기본 슬롯의 새 시트가 없는 구형 게시본과 기존 클립을 직접 편집한 문서를 각각 읽어 본다.
static void Check_BreakerOverrides(const std::filesystem::path& Root, const Json& Catalog)
{
	namespace fs = std::filesystem;
	const auto Data = Root / "Data";
	const auto Skills = Read_Slots(Json::parse(std::ifstream("Data/runtime.json")), 0);
	constexpr uint8_t Slots[]{1, 3, 4, 5, 6, 7, 8, 9, 10, 12, 13, 14};
	const char* IDs[]{"q", "w", "e", "r", "a", "s", "d", "f", "g", "t", "y", "h"};
	const char* Replays[]{
		"breaker.hookshot",
		"breaker.thrust",
		"breaker.tide",
		"breaker.gale",
		"breaker.uppercut",
		"breaker.cannonkick",
		"breaker.pierce",
		"breaker.bisection",
		"breaker.deepwater",
		"breaker.hull",
		"breaker.wave",
		"breaker.riptide"};
	Json Runtime = Json::parse(R"({"patterns":[],"extraSkills":[]})");
	Json Document{{"version", 1}, {"effects", Json::array()}};
	Shared::S2C_STATE State{};
	auto& Cast = State.casts.emplace_back();
	Cast.job = 0;
	Cast.total = 8;
	Cast.left = 4;

	CEffect Effect;
	std::vector<FIELD_VISUAL> Draws;

	for (bool bEdited : {false, true})
	{
		for (size_t i = 0; i < std::size(Slots); ++i)
		{
			Check(Skills.at(Slots[i]).at("effectId") == IDs[i], "Breaker skill binding");

			const auto& Clips = Catalog.at("effects");
			const auto Entry = std::find_if(
				Clips.begin(),
				Clips.end(),
				[&](const Json& Row)
				{
					return Row.at("id") == (bEdited ? Replays[i] : IDs[i]);
				});

			Check(Entry != Clips.end(), "Breaker atlas entry");

			const auto Atlas = fs::path("Resource") / Entry->at("atlas").get<std::string>();
			fs::copy_file(Atlas, Root / Atlas, fs::copy_options::overwrite_existing);
			Document["effects"].push_back(*Entry);

			if (bEdited)
			{
				Runtime["effectStyles"][IDs[i]]["color"] = {1, 1, 1, .5};
			}
		}

		std::ofstream(Data / "runtime.json") << Runtime;
		std::ofstream(Data / "effectCatalog.json") << Document;
		Check(SUCCEEDED(Effect.Load(Root, false)), "load Breaker defaults and overrides");

		for (size_t i = 0; i < std::size(Slots); ++i)
		{
			Cast.skill = Slots[i];
			Cast.effectId = IDs[i];
			Draws.clear();
			Effect.Evaluate(State, 0.f, Draws);
			Check(
				Draws.size() == 1 && Draws.back().key == std::string("effect/") + IDs[i] &&
					Draws.back().color.w == (bEdited ? .5f : 1.f),
				"preserve original Breaker clip and color");
		}
	}

	Cast.skill = 1;
	Cast.effectId = "g";
	Draws.clear();
	Effect.Evaluate(State, 0.f, Draws);
	Check(Draws.size() == 1 && Draws.back().key == "effect/g", "preserve Q replacement");
	std::cout << "12 Breaker original clips, edited styles and replacement OK\n";
}

// 원본과 분리된 최소 게시본에서 일부 설정을 생략하고, 마지막 단계에서 실패한 교체도 확인한다.
static void Check_Reload()
{
	namespace fs = std::filesystem;
	const fs::path Root = fs::path("out/Effects/Playback") / std::to_string(GetCurrentProcessId());
	const auto Data = Root / "Data";
	fs::create_directories(Data);
	fs::create_directories(Root / "Resource/Effect/Atlas");

	const auto Catalog = Json::parse(std::ifstream("Data/effectCatalog.json"));
	Json Row;

	for (const auto& Entry : Catalog.at("effects"))
	{
		if (Entry.at("id") == "w")
		{
			Row = Entry;
		}
	}

	Row.erase("nativeExtent");
	Row.erase("blend");

	const auto Atlas = fs::path("Resource") / Row.at("atlas").get<std::string>();
	fs::copy_file(Atlas, Root / Atlas, fs::copy_options::overwrite_existing);

	const Json Runtime = Json::parse(R"({
		"patterns": [], "extraSkills": [{"id":"w"},{"id":"e"}],
		"skillEffects": {"e":{"asset":"w","size":2,"opacity":0.25}}
	})");

	std::ofstream(Data / "runtime.json") << Runtime;

	Json Document{{"version", 1}, {"effects", Json::array({Row})}};
	std::ofstream(Data / "effectCatalog.json") << Document;
	std::ofstream(Data / "actionSequences.json") << R"({"version":1,"actions":[]})";

	CEffect Effect;
	Check(SUCCEEDED(Effect.Load(Root)), "partial settings");

	// E가 W 그림을 사용해도 E의 배율과 불투명도가 유지된다.
	Shared::S2C_STATE State{};
	auto& Cast = State.casts.emplace_back();
	Cast.total = 20;
	Cast.left = 10;
	Cast.effectId = "w";
	Cast.skill = 3;

	std::vector<FIELD_VISUAL> Draws;
	Effect.Evaluate(State, 0, Draws);
	Check(
		Draws.size() == 1 && Draws.front().rect.w == 140 && Draws.front().color.w == 1 &&
			Draws.front().pass == Engine::VTXTEX_PASS::ALPHA_BLEND,
		"default W");
	Cast.skill = 4;
	Draws.clear();
	Effect.Evaluate(State, 0, Draws);
	Check(Draws.size() == 1 && Draws.front().rect.w == 280 && Draws.front().color.w == .25f, "E style");

	// 클립 단계와 마지막 액션 단계에서 각각 실패해도 이전에 로드한 W의 표와 재생 설정이 남는다.
	auto Invalid = Document;
	Invalid["effects"][0]["frames"][0]["rect"] = {0, 0, 1.5, 1};
	std::ofstream(Data / "effectCatalog.json") << Invalid;
	Check(Effect.Load(Root) == E_INVALIDARG, "fractional rect");
	Document["effects"][0]["blend"] = "additive";
	std::ofstream(Data / "effectCatalog.json") << Document;
	std::ofstream(Data / "actionSequences.json") << R"({"version":1,"actions":[
		{"id":"breaker.neo","tracks":[{"id":"bad","kind":"effect","asset":"missing",
		 "start":0,"end":1,"size":10,"x":320,"y":180}]}]})";
	Check(Effect.Load(Root) == E_INVALIDARG, "unknown clip");
	Draws.clear();
	Effect.Evaluate(State, 0, Draws);
	Check(
		Draws.size() == 1 && Draws.front().pass == Engine::VTXTEX_PASS::ALPHA_BLEND && Draws.front().rect.w == 280,
		"reload preserves old data");
	std::cout << "style defaults, slot mapping and failed reload OK\n";
	Check_EffectStyle(Root, Document, Runtime);
	Check_BreakerOverrides(Root, Catalog);
}

static void Check_Editor()
{
	Microsoft::WRL::ComPtr<ID3D11Device> Device;
	Check(
		SUCCEEDED(D3D11CreateDevice(
			nullptr,
			D3D_DRIVER_TYPE_WARP,
			nullptr,
			0,
			nullptr,
			0,
			D3D11_SDK_VERSION,
			&Device,
			nullptr,
			nullptr)),
		"WARP device");

	DnfStudio::Studio Studio;
	Studio.device = Device.Get();
	Studio.game = Json::parse(std::ifstream("Tool/Documents/game.json"));
	Studio.effects = Json::parse(std::ifstream("Data/effectCatalog.json"));
	Studio.actions = Json::parse(std::ifstream("Tool/Documents/actionSequences.json"));
	Studio.raidActions = Json::parse(std::ifstream("Tool/Documents/raidActions.json"));
	Studio.raids = DnfStudio::LoadRaidResources();
	DnfStudio::BuildAssets(Studio);

	const auto Original = Studio.raidActions;
	const auto Game = Studio.game;
	const auto Takes = Studio.actions;
	DnfStudio::Check_Showcase(Studio);
	Check(
		Studio.raidActions == Original && Studio.actions == Takes && Studio.game == Game && !Studio.dirtyActions &&
			!Studio.dirtyRaids && !Studio.dirtyGame,
		"showcase preserves documents");
	std::cout << "WARP showcase, Play All, Solo and read-only authoring documents OK\n";

	const auto& Clips = Studio.resourceIndex->clips;

	for (const auto& Entry : Studio.effects.at("effects"))
	{
		const auto& Clip = Clips.at(Entry.at("id").get<std::string>());
		Check(Clip.frames.size() == Entry.at("frames").size(), "editor frame count");
	}

	const auto Parts = Json::parse(std::ifstream("Assets/EffectParts/parts.json"));

	for (const auto& Part : Parts)
	{
		const auto& Clip = Clips.at(Part.at("id").get<std::string>());
		const auto& Parent = Clips.at(Part.at("parent").get<std::string>());
		Check(Clip.owner == Parent.owner && Clip.frames.size() == Parent.frames.size(), "part owner");

		for (size_t i = 0; i < Clip.frames.size(); ++i)
		{
			const auto& Source = Part.at("frames").at(i);
			Check(Clip.frames[i].source == (Source.is_null() ? -1 : Source.get<int>()), "source index");
		}
	}

	auto& Skill = Studio.game.at("skillEffects").at("w");
	Json Updated = Skill;
	Updated["asset"] = "e";
	Check(
		Apply_EffectBinding(Studio, "w", Skill, "asset", "e") && Skill == Updated && Studio.dirtyGame &&
			!Studio.dirtyActions,
		"skill binding");

	Studio.dirtyGame = false;

	auto& Pattern = Studio.game.at("patterns").at(0);
	const auto ID = Pattern.at("id").get<std::string>();
	const auto Before = Pattern;
	const auto Actions = Studio.actions;
	const auto Impact = Pattern.at("impactEffect").get<std::string>();
	const auto Warning = Pattern.at("telegraphEffect").get<std::string>();
	Check(
		Apply_EffectBinding(Studio, ID, Pattern, "telegraphEffect", Impact) && Studio.dirtyGame &&
			Studio.dirtyActions && Studio.actions != Actions,
		"boss binding");

	// 첫 트랙 수정 후 다음 트랙에서 충돌하면 양쪽 문서 모두 보존해야 한다.
	Pattern = Before;

	for (auto& Action : Studio.actions.at("actions"))
	{
		if (Action.at("patternId") != ID)
		{
			continue;
		}

		auto& Tracks = Action.at("tracks");
		Json Matching{{"kind", "effect"}, {"role", "warning"}, {"asset", Warning}};
		Tracks.insert(Tracks.begin(), Matching);
	}

	const auto Pending = Studio.actions;
	Studio.dirtyGame = false;
	Studio.dirtyActions = false;
	Check(
		!Apply_EffectBinding(Studio, ID, Pattern, "telegraphEffect", Impact) && Studio.actions == Pending &&
			Pattern == Before && !Studio.dirtyGame && !Studio.dirtyActions,
		"preserve pending edit");
	std::cout << Parts.size() << " editor layers, skill binding and pending boss edits OK\n";
}

static void Check_Visibility()
{
	Engine::CCamera Camera({1280, 720});
	Check(Camera.Set_Zoom(1.5f), "zoom");
	Camera.Follow({1215, 595}, {640, 430}, {40, 250, 1240, 610});

	const auto A = Camera.Canvas_ToWorld({-1, -1});
	const auto B = Camera.Canvas_ToWorld({1281, 721});
	const Engine::SPRITE_RECT Bounds{A.x, A.y, B.x - A.x, B.y - A.y};
	Check(!CEffect::Is_Visible({0, 250, 100, 120}, Bounds), "hidden world");
	Check(CEffect::Is_Visible({0, 250, A.x + 1, 120}, Bounds), "crossing edge");
	Check(CEffect::Is_Visible({0, 0, 1800, 1000}, Bounds), "oversized");

	const Engine::SPRITE_RECT Outside{-15, 20, 10, 40};
	Check(
		!CEffect::Is_Visible(Outside, {0, 0, 100, 100}) && CEffect::Is_Visible(Outside, {0, 0, 100, 100}, 1.57079633f),
		"rotated corner enters canvas");
	Check(CEffect::Is_Visible({0, 250, 100, 120}, {0, 0, 1280, 720}), "fixed canvas");

	Shared::STATE_BOSS_CUE Cue{};
	Cue.startTick = 10;
	Cue.hitTick = 15;
	Cue.endTick = 20;
	Cue.stage = "telegraph";

	float fTick{};
	Check(CEffect::Boss_Time(Cue, 14, .5f, fTick) && fTick == 4.5f, "warning time");
	Check(!CEffect::Boss_Time(Cue, 15, 0, fTick), "warning end");
	Cue.stage = "impact";
	Check(CEffect::Boss_Time(Cue, 15, 0, fTick) && fTick == 0, "impact start");
	Check(!CEffect::Boss_Time(Cue, 20, 0, fTick), "impact end");
	std::cout << "camera, canvas and boss timing OK\n";
}

int main()
{
	const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

	try
	{
		Check_SpriteAnimation();
		Check_VenusSounds();

		CEffect Effect;
		Check(SUCCEEDED(Effect.Load(std::filesystem::current_path(), false)), "load");
		Check_Frames(Effect);
		Check_CastSlots(Effect);
		Check_PracticeSlots(Effect);
		Check_HandlingSwords(Effect);
		Check_SwordCutins(Effect);
		Check_SwordCtrl(Effect);
		Check_BreakerNeo(Effect);
		Check_BossEffects(Effect);
		Check_Reload();
		Check_Editor();
		Check_Visibility();
	}
	catch (const std::exception& Error)
	{
		std::cerr << Error.what() << '\n';

		if (SUCCEEDED(hr))
		{
			CoUninitialize();
		}

		return 1;
	}

	if (SUCCEEDED(hr))
	{
		CoUninitialize();
	}
}
