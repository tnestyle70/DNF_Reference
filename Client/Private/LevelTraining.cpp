#include "LevelTraining.h"
#include "CharacterSelection.h"
#include "GameInstance.h"
#include "LevelCharacterSelect.h"
#include "LevelCreationMovie.h"
#include "PlayerController.h"
#include "UIInputRouter.h"
#include <dinput.h>

NS_BEGIN(Client)

CLevelTraining::CLevelTraining(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CLevelCombat(pDevice, pContext, LEVEL::TRAINING)
{
}

CLevelTraining::~CLevelTraining()
{
	if (m_Entering)
	{
		CUIInputRouter::Get().Enable_Text(false);
	}
}

void CLevelTraining::On_StateRoute(const Shared::S2C_STATE& State)
{
	if (m_CreateNoticeRevision &&
		(!State.trial || *m_CreateNoticeRevision != IGameSession::Get().Get_Replication().Get_NoticeRevision()))
	{
		// 생성 거절은 새 안내로 돌아온다. 이름을 유지한 채 수정과 재시도를 허용한다.
		m_CreateNoticeRevision.reset();
	}

	// 캐릭터 생성 성공 표본에는 체험 여부가 남지 않는다. 직전 체험의 전직을 기억해 생성 영상을 한 번만 연다.
	if (State.trial && State.job == 0)
	{
		m_BreakerTrial = true;
	}

	if (!m_Changing && m_BreakerTrial && State.profile.created && Get_WorldLevel(State) == LEVEL::VILLAGE)
	{
		Request_Level(LEVEL::CREATION_MOVIE, CLevelCreationMovie::Create(m_pDevice, m_pContext));
		return;
	}

	CLevelCombat::On_StateRoute(State);
}

bool_t CLevelTraining::Accepts_GameInput() const
{
	return !m_Entering && !m_Guide && CLevelCombat::Accepts_GameInput();
}

void CLevelTraining::Draw_CombatHUD(const Shared::S2C_STATE& State, f64_t fNowMs)
{
	if (State.practice)
	{
		Draw_Practice(State, fNowMs);
	}
	else
	{
		Draw_HUD(State);
	}

	if (State.phase != "battle")
	{
		Draw_Result(State);
	}

	if (m_Entering)
	{
		Draw_Name();
	}
}

void CLevelTraining::Handle_CombatKeys(const Shared::S2C_STATE& State)
{
	auto& game = Engine::CGameInstance::Get();

	auto& ui = CUIInputRouter::Get();

	if (m_Entering)
	{
		if (ui.Take_Submit())
		{
			Activate(State, {COMBAT_ACTION::CONFIRM});
		}
		else if (game.Is_KeyDown(DIK_ESCAPE))
		{
			Activate(State, {COMBAT_ACTION::CANCEL_NAME});
		}

		return;
	}

	if (m_Guide)
	{
		if (game.Is_KeyDown(DIK_ESCAPE) || game.Is_KeyDown(DIK_RETURN) || game.Is_KeyDown(DIK_SPACE))
		{
			Activate(State, {COMBAT_ACTION::GUIDE});
		}

		return;
	}

	if (State.phase == "battle" && State.practice)
	{
		if (game.Is_KeyDown(DIK_INSERT))
		{
			Activate(State, {COMBAT_ACTION::TARGETS, 1});
		}

		if (game.Is_KeyDown(DIK_DELETE))
		{
			Activate(State, {COMBAT_ACTION::TARGETS, 0});
		}
	}

	CLevelCombat::Handle_CombatKeys(State);
}

// 이름 입력창의 UTF-16을 서버의 생성 명령에서 쓰는 UTF-8로 변환한다.
static string Name_Utf8(const wstring& text)
{
	if (text.empty())
	{
		return {};
	}

	const int n =
		WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);

	if (n <= 0)
	{
		return {};
	}

	string result(n, '\0');

	if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), int(text.size()), result.data(), n, nullptr,
							 nullptr))
	{
		return {};
	}

	return result;
}

void CLevelTraining::Activate(const Shared::S2C_STATE& State, const COMBAT_CLICK& Hit)
{
	auto& net = IGameSession::Get();

	auto& ui = CUIInputRouter::Get();

	switch (Hit.action)
	{
	case COMBAT_ACTION::TARGETS:
		net.Send(Shared::C2S_PRACTICE_TARGETS{Hit.index != 0});
		break;
	case COMBAT_ACTION::CLEAR:
		net.Send(Shared::C2S_PRACTICE_RESET{});
		break;
	case COMBAT_ACTION::RESET_ENTRY:
		// 서버가 대기시간과 표적을 복원한다. 시작 칸까지의 이동도 서버 경로를 따라가며 방향키로 취소할 수 있다.
		if (State.practice && State.phase == "battle" && net.Send(Shared::C2S_PRACTICE_RESET{}) &&
			net.Send(Shared::C2S_PRACTICE_TARGETS{true}))
		{
			net.Send(Shared::C2S_WALK{3, 6});
		}
		break;
	case COMBAT_ACTION::GUIDE:
		m_Guide = !m_Guide;
		break;
	case COMBAT_ACTION::NAME:
		if (State.trial)
		{
			m_Guide = false;
			m_Entering = true;
			m_iNameNoticeRevision = net.Get_Replication().Get_NoticeRevision();
			m_bNameInvalid = false;
			ui.Enable_Text(true);
		}
		break;
	case COMBAT_ACTION::CONFIRM:
		if (State.trial && m_Entering && !m_CreateNoticeRevision)
		{
			// 마우스로 바로 생성하면 마지막 한글이 아직 조합 중일 수 있다. 화면에 보이는 이름을 그대로 보낸다.
			const auto strDisplay = ui.Get_Text() + ui.Get_Composition();

			m_bNameInvalid = strDisplay.size() < 2 || strDisplay.size() > 10;

			if (m_bNameInvalid)
			{
				break;
			}

			const auto iRevision = net.Get_Replication().Get_NoticeRevision();
			const auto strName = Name_Utf8(strDisplay);

			if (!strName.empty() && net.Send(Shared::C2S_CREATE_CHARACTER{strName}))
			{
				m_CreateNoticeRevision = iRevision;
			}
		}
		break;
	case COMBAT_ACTION::CANCEL_NAME:
		if (m_CreateNoticeRevision)
		{
			break;
		}
		m_Entering = false;
		ui.Enable_Text(false);
		break;
	case COMBAT_ACTION::RESELECT_JOB:
	case COMBAT_ACTION::BACK_TO_SELECT:
	{
		// 체험 중에는 저작·캐릭터 저장 없이 세션을 닫고 동일 계정 슬롯을 새로 읽는다.
		auto& Selection = CCharacterSelection::Get();
		Selection.createAfterTrial = false;

		const bool_t bReselect = State.trial && Hit.action == COMBAT_ACTION::RESELECT_JOB;

		if (!net.Connect_Default())
		{
			break;
		}

		Request_Level(LEVEL::CHARACTER_SELECT, CLevelCharacterSelect::Create(m_pDevice, m_pContext));
		Selection.bReselectJob = m_Changing && bReselect;
		break;
	}
	default:
		CLevelCombat::Activate(State, Hit);
		break;
	}
}

void CLevelTraining::Draw_Practice(const Shared::S2C_STATE& State, f64_t fNowMs)
{
	const Shared::STATE_ACTOR* player = nullptr;

	for (const auto& actor : State.players)
	{
		if (actor.id == State.me)
		{
			player = &actor;
		}
	}

	const Shared::STATE_ACTOR* nearby = nullptr;
	f64_t shortest = numeric_limits<f64_t>::max();

	if (player)
	{
		for (const auto& enemy : State.enemies)
		{
			const f64_t dx = enemy.World_X() - player->World_X();
			const f64_t dy = enemy.World_Y() - player->World_Y();
			const f64_t squared = dx * dx + dy * dy;

			if (enemy.hp > 0 && squared < shortest)
			{
				nearby = &enemy;
				shortest = squared;
			}
		}
	}

	const string frame = to_string(static_cast<uint64_t>(fNowMs / 155) % 4);
	constexpr f32_t dot = 4.f / 3;

	Queue_Sprite(RENDERGROUP::WORLD, 333, {219 - 83.5f * dot, 333 - 271 * dot, 167 * dot, 274 * dot},
				 "trial/Sparring" + frame);
	Queue_Sprite(RENDERGROUP::WORLD, 250, {644 - 34.5f * dot, 250 - 107 * dot, 69 * dot, 110 * dot},
				 "trial/Student" + frame);
	Queue_Sprite(RENDERGROUP::WORLD, 354, {929 - 36.5f * dot, 354 - 132 * dot, 73 * dot, 135 * dot},
				 "trial/Master" + frame);

	for (const auto& enemy : State.enemies)
	{
		if (enemy.hp <= 0)
		{
			continue;
		}

		const auto floor = Sample_ActorFeet(enemy, fNowMs);
		const Engine::SPRITE_RECT r{floor.x - 65 * dot, floor.y - 241 * dot, 130 * dot, 244 * dot};

		if (&enemy == nearby)
		{
			Queue_Sprite(RENDERGROUP::WORLD, floor.y, r, "trial/BagOutline" + frame);
		}

		Queue_Sprite(RENDERGROUP::WORLD, floor.y, r, "trial/Bag" + frame);
	}

	if (nearby && player)
	{
		// 몸과 같은 시각의 발 위치를 사용해 화살표가 한 칸씩 앞서 움직이지 않도록 한다.
		const auto from = Sample_ActorFeet(*player, fNowMs);
		const auto to = Sample_ActorFeet(*nearby, fNowMs);
		const f32_t dx = to.x - from.x, dy = to.y - from.y;
		const int marks = min(40, int(hypot(dx, dy) / 26));

		for (int j = 0; j < marks; ++j)
		{
			const f32_t t = (j + .5f) / marks;
			const f32_t alpha = .68f + .22f * cos(6.2831853f * (t - f32_t(fmod(fNowMs, 800.) / 800.)));

			Queue_Sprite(RENDERGROUP::PRIORITY, 0, {from.x + dx * t - 16, from.y + dy * t - 6, 32, 12},
						 dx < 0 ? "trial/GuideLeft" : "trial/GuideRight", {0, 0, 1, 1}, {1, 1, 1, alpha});
		}

		Draw_Sandbag(*nearby);
	}

	Draw_HUD(State);
	Draw_PracticePanel(State);

	if (State.phase != "battle")
	{
		return;
	}

	if (m_fEnteredMs < 0.)
	{
		m_fEnteredMs = fNowMs;
	}

	if (CCharacterSelection::Get().createAfterTrial)
	{
		CCharacterSelection::Get().createAfterTrial = false;
		Activate(State, {COMBAT_ACTION::NAME});
	}

	if (!m_Entering)
	{
		if (State.trial && !m_Guide && m_bPortraitReady)
		{
			Draw_TrialPortrait(State.job, fNowMs - m_fEnteredMs);
		}

		Draw_PracticeGuide(fNowMs - m_fEnteredMs);
	}
}

void CLevelTraining::Draw_Sandbag(const Shared::STATE_ACTOR& Target)
{
	// 연습 표적은 체력이 소진될 때마다 서버에서 회복한다. 무한 표시는 반복 횟수이며
	// 열 칸의 길이와 백분율은 현재 강조한 표적의 같은 표본에서 읽는다.
	const f32_t fHealth = Target.maxHp > 0 ? clamp(f32_t(Target.hp) / Target.maxHp, 0.f, 1.f) : 0.f;
	constexpr SPRITE_RECT Bar{53.333f, 54.f, 613.333f, 11.333f};

	Image("trial/target-frame", {13.333f, 28.f, 656.25f, 64.5f});
	Image("trial/target-sandbag", {18.f, 39.f, 30.f, 28.5f}, 71);
	Gauge("trial/target-fill", Bar, fHealth, 71);

	// 캡처에서 첫 칸의 보라색 띠와 상태 아이콘만 사용한다. 표적의 배경이나 글자는 포함하지 않는다.
	const f32_t fFirst = min(fHealth * 10.f, 1.f);

	if (fFirst > 0.f)
	{
		Queue_CanvasSprite(72, {Bar.x, Bar.y, Bar.w * .1f * fFirst, Bar.h}, "trial/TargetHUD",
						   {80.f / 1054.f, 81.f / 154.f, 92.f * fFirst / 1054.f, 17.f / 154.f});
	}

	Queue_CanvasSprite(72, {56.f, 71.333f, 24.f, 21.333f}, "trial/TargetHUD",
					   {84.f / 1054.f, 107.f / 154.f, 36.f / 1054.f, 32.f / 154.f});
	Image("trial/target-cap", {567.f, 66.f, 102.5f, 19.f}, 72);
	constexpr float4_t vGold{1.f, .73f, .14f, 1.f};

	Queue_CanvasSprite(73, {595.f, 68.f, 17.5f, 14.f}, "trial/target-mark", {0, 0, 1, 1}, vGold);
	Queue_CanvasLabel(74, {627.f, 67.f}, to_wstring(lround(fHealth * 100.f)) + L"%", 12, vGold);

	// 밝은 배경과 타격 효과 위에서도 흰 글자를 읽을 수 있게 외곽선을 먼저 그린다.
	const auto Heading = [&](const wchar_t* pText, float2_t vPoint, int iSize)
	{
		constexpr float2_t Offsets[]{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};

		for (const auto& vOffset : Offsets)
		{
			Queue_CanvasLabel(74, {vPoint.x + vOffset.x, vPoint.y + vOffset.y}, pText, iSize, {0, 0, 0, 1});
		}

		Queue_CanvasLabel(75, vPoint, pText, iSize, {1, 1, 1, 1});
	};

	Heading(L"Lv115 샌드백", {99.f, 30.f}, 15);
	Heading(L"×", {627.f, 32.f}, 14);
	Heading(L"∞", {653.f, 17.f}, 36);
}

void CLevelTraining::Draw_PracticePanel(const Shared::S2C_STATE& State)
{
	// 498×868 캡처의 게임 영역은 우측 x=489, 상단 y=5에서 끝난다. 그림과 클릭에 같은 캔버스 변환을 쓴다.
	const auto Canvas = [](SPRITE_RECT Rect)
	{
		constexpr f32_t fScale = g_iCanvasSizeX / 1920.f;

		return SPRITE_RECT{g_iCanvasSizeX + (Rect.x - 489.f) * fScale, (Rect.y - 5.f) * fScale,
						   Rect.w * fScale, Rect.h * fScale};
	};
	const auto vMouse = CGameInstance::Get().Get_MouseCanvasPos();

	const bool_t bActive = State.phase == "battle" && Accepts_GameInput() && !UIWindow_Open();
	const auto Register = [&](SPRITE_RECT Source, COMBAT_CLICK Command)
	{
		if (!bActive)
		{
			return false;
		}

		const auto Rect = Canvas(Source);

		Bind(Rect, Command, 76);
		return UI_RECT{Rect.x, Rect.y, Rect.w, Rect.h}.Contains(vMouse);
	};

	// 글자가 찍힌 부분은 옆의 빈 배경만 늘린다. 양 끝의 테두리와 모래주머니·초기화 아이콘은 그대로 둔다.
	const auto Artwork = [&](SPRITE_RECT Source, bool_t bHover, f32_t fLeft = 0.f, f32_t fRight = 0.f)
	{
		const f32_t fLight = bHover ? 1.32f : 1.f;
		const auto Strip = [&](f32_t x, f32_t w, f32_t fSampleWidth)
		{
			const float4_t vUV{x / 498.f, Source.y / 868.f, fSampleWidth / 498.f, Source.h / 868.f};
			Queue_CanvasSprite(74, Canvas({x, Source.y, w, Source.h}), "trial/TrialPanel", vUV, {fLight, fLight, fLight, 1.f});
		};

		if (fLeft == 0.f)
		{
			Strip(Source.x, Source.w, Source.w);
			return;
		}

		Strip(Source.x, fLeft, fLeft);
		Strip(Source.x + fLeft, Source.w - fLeft - fRight, 2.f);
		Strip(Source.x + Source.w - fRight, fRight, fRight);
	};
	const auto Shade = [&](f32_t x, f32_t y, f32_t w, f32_t h, float4_t vColor)
	{
		Queue_CanvasSprite(70, Canvas({x, y, w, h}), "trial/panel-shade", {0, 0, .5f, 1}, vColor);
		Fill(Canvas({x + w, y, 489.f - x - w, h}), vColor, 70);
	};
	const auto Caption = [&](f32_t x, f32_t y, const wstring& strText, int32_t iSize, float4_t vColor,
							 TEXT_ALIGN eAlign = TEXT_ALIGN::LEFT)
	{
		const auto Rect = Canvas({x, y, 0, 0});

		Queue_CanvasLabel(75, {Rect.x + 1, Rect.y + 1}, strText, iSize, {0, 0, 0, 1}, eAlign);
		Queue_CanvasLabel(76, {Rect.x, Rect.y}, strText, iSize, vColor, eAlign);
	};

	Shade(134, 5, 182, 104, {.01f, .01f, .01f, .69f});
	Caption(230, 13, L"깨달음의 시간", 12, {.64f, .56f, .39f, 1});
	Artwork({356, 16, 26, 21}, false);

	const bool_t bExit = Register({275, 27, 187, 42}, {State.trial ? COMBAT_ACTION::BACK_TO_SELECT : COMBAT_ACTION::TOWN});
	const bool_t bGuide = Register({275, 70, 187, 50}, {COMBAT_ACTION::GUIDE});
	constexpr float4_t vGold{.78f, .63f, .43f, 1};
	constexpr float4_t vLight{1.f, .88f, .57f, 1};
	const auto Action = [&](SPRITE_RECT Source, COMBAT_CLICK Command, const wchar_t* pTitle, int32_t iSize,
							const wchar_t* pSecond = nullptr)
	{
		const bool_t bHover = Register(Source, Command);
		const f32_t fLeft = pSecond ? 60.f : 10.f;
		Artwork(Source, bHover, fLeft, 10.f);

		const auto vColor = bHover ? vLight : Command.action == COMBAT_ACTION::NAME ? float4_t{1.f, .83f, .27f, 1} : vGold;
		const f32_t x = Source.x + (Source.w + fLeft - 10.f) * .5f;
		const f32_t y = Source.y + Source.h * .5f - iSize - (pSecond ? 11.f : 0.f);
		Caption(x, y, pTitle, iSize, vColor, TEXT_ALIGN::CENTER);

		if (pSecond)
		{
			Caption(x, y + 22.f, pSecond, iSize, vColor, TEXT_ALIGN::CENTER);
		}
	};

	Caption(283, 31, L"×", 17, bExit ? vLight : vGold);
	Caption(317, 34, State.trial ? L"체험하기 종료" : L"수련장 종료", 13, bExit ? vLight : vGold);
	Artwork({280, 81, 29, 27}, bGuide);
	Caption(315, 79, L"체험하기 가이드", 13, bGuide ? vLight : vGold);

	Shade(68, 321, 120, 141, {.055f, .045f, .05f, .81f});
	Shade(68, 462, 120, 331, {.033f, .025f, .031f, .94f});
	Bind(Canvas({149, 321, 340, 472}), {COMBAT_ACTION::SURFACE}, 71);

	if (State.job == 0)
	{
		Image("trial/breaker-portrait", Canvas({262, 286, 227, 175}), 72);
	}
	else if (m_bPortraitReady)
	{
		// 전신 일러스트의 얼굴과 어깨만 보여 준다. 검귀는 왼쪽의 전직 이름을 향하도록 뒤집는다.
		const float4_t vUV = State.job == 1 ? float4_t{342.f / 1067, 42.f / 600, 296.f / 1067, 242.f / 600}
											: float4_t{710.f / 1067, 53.f / 600, -296.f / 1067, 242.f / 600};

		Queue_CanvasSprite(72, Canvas({279, 289, 210, 172}), "trial/portrait", vUV, {1, 1, 1, 1}, VTXTEX_PASS::ALPHA_BLEND);
		Queue_CanvasSprite(73, Canvas({279, 289, 70, 172}), "trial/panel-shade", {.5f, 0, .5f, 1}, {.055f, .045f, .05f, 1});
	}
	else
	{
		Image(State.job == 1 ? "job/diver" : "job/keeper", Canvas({316, 289, 172, 172}), 72);
	}

	const auto& Job = m_Assets->Catalog().at("classes").at(State.job);

	Caption(153, 335, State.job == 0 ? L"제국기사" : L"귀검사", 20, {.83f, .65f, .34f, 1});
	Caption(153, 371, L"眞 " + CSpriteAsset::To_Wide(Job.at("name").get<string>()), 12, vGold);

	if (State.trial)
	{
		Action({152, 411, 131, 40}, {COMBAT_ACTION::RESELECT_JOB}, L"전직 재선택", 13);
		Action({188, 716, 272, 69}, {COMBAT_ACTION::NAME}, L"캐릭터 생성", 19);
	}
	else
	{
		Button(Canvas({152, 411, 131, 40}), L"캐릭터 선택", {COMBAT_ACTION::BACK_TO_SELECT});
		Button(Canvas({188, 716, 272, 69}), L"마을 입장", {COMBAT_ACTION::TOWN});
	}

	Artwork({163, 461, 326, 39}, false, 90, 158);
	Caption(293, 469, L"몬스터", 13, vGold, TEXT_ALIGN::CENTER);
	Artwork({166, 505, 314, 65}, false, 62, 184);
	Caption(233, 524, L"샌드백", 13, {1, .95f, .76f, 1});
	Action({196, 577, 126, 39}, {COMBAT_ACTION::TARGETS, 1}, L"소환(Ins)", 13);
	Action({328, 577, 126, 39}, {COMBAT_ACTION::TARGETS, 0}, L"제거(Del)", 13);
	Fill(Canvas({164, 626, 325, 83}), {.16f, .14f, .105f, .62f}, 71);
	Action({168, 634, 156, 67}, {COMBAT_ACTION::CLEAR}, L"쿨타임", 12, L"초기화");
	Action({328, 634, 156, 67}, {COMBAT_ACTION::RESET_ENTRY}, L"입장상태", 12, L"초기화");
}

void CLevelTraining::Draw_TrialPortrait(uint8_t iJob, f64_t fElapsedMs)
{
	// 웨펀마스터 녹화 23.08초 입장. 짧은 암전 뒤 중앙에 빛이 열리고 초상이 위로 올라간다.
	// 배경 수련생의 깊이는 250이고 플레이어의 첫 칸 중심은 265다. 둘 사이에만 초상을 놓는다.
	if (fElapsedMs < 1000. * 2. / 60.)
	{
		Fill({0, 0, 1280, 720}, {0, 0, 0, 1}, 90);
		return;
	}

	if (fElapsedMs >= 1100.)
	{
		return;
	}

	using Engine::VTXTEX_PASS;
	const f32_t fTime = static_cast<f32_t>(fElapsedMs);
	const f32_t fOpen = min(1.f, fTime / 140.f);
	const f32_t fClose = min(1.f, (1100.f - fTime) / 190.f);
	const f32_t fAlpha = fOpen * fClose;
	const f32_t fWidth = 544.f * fAlpha;
	const auto vMin = m_Camera.Canvas_ToWorld({640.f - .5f * fWidth, 0});
	const auto vMax = m_Camera.Canvas_ToWorld({640.f + .5f * fWidth, 720});

	// 전직별 얼굴 중심을 기준으로 원본 비율을 유지한다. 녹화의 웨펀마스터는 오른쪽을 바라본다.
	constexpr float2_t Centers[]{{.48f, .13f}, {.505f, .126f}, {.52f, .15f}};
	const auto& vAnchor = Centers[iJob];
	const f32_t fScale = 1.42f;
	const f32_t fSpan = (iJob == 1 ? -fWidth : fWidth) / (1067.f * fScale);
	const f32_t fRise = 1.f - min(1.f, fTime / 390.f);
	const f32_t fTop = vAnchor.y - .46f * fRise * fRise + .043f * (fTime / 1100.f);

	Queue_Sprite(RENDERGROUP::WORLD, 251.f, {vMin.x, vMin.y, vMax.x - vMin.x, vMax.y - vMin.y}, "trial/portrait",
				 {vAnchor.x - fSpan * .5f, fTop, fSpan, 720.f / (600.f * fScale)},
				 {1.f, 1.f, 1.f, .95f * fAlpha}, VTXTEX_PASS::TRIAL_PORTRAIT);
}

// 제목만 보일 때는 첫 프레임부터 이동할 수 있다. 가이드 버튼을 누르면 제목이 끝나기 전에도
// 안내와 닫기 버튼을 함께 그려 뒤쪽 훈련 버튼으로 클릭이 넘어가지 않게 한다.
void CLevelTraining::Draw_PracticeGuide(f64_t fElapsedMs)
{
	constexpr f64_t titleDurationMs = 1300.;

	// 첫 프레임에는 펼쳐질 제목 배경의 너비가 0이라 사각형을 제출하지 않는다.
	if (!m_Guide && fElapsedMs > 0. && fElapsedMs < titleDurationMs)
	{
		const f32_t enter = min(1.f, static_cast<f32_t>(fElapsedMs / 250.));
		const f32_t exit = min(1.f, static_cast<f32_t>((titleDurationMs - fElapsedMs) / 300.));
		const f32_t width = 416.f * enter * (2.f - enter);

		Fill({640.f - width * .5f, 333.f + (1.f - enter) * 12.f, width, 53.f}, {.09f, .07f, .08f, .76f * enter * exit},
			 85);
		Label(L"깨달음의 시간", {430, 334, 420, 53}, 30, 86, {1, 1, 1, enter * exit});
	}

	if (!m_Guide)
	{
		return;
	}

	Bind({0, 0, 1280, 720}, {COMBAT_ACTION::SURFACE}, 97);
	Fill({0, 0, 1280, 720}, {.02f, .02f, .04f, .8f}, 97);
	Image("trial/training-stick", {579, 171, 124, 137}, 98);

	const auto& keys = CPlayerController::Get().Get_Bindings();

	Label(keys.Get_KeyName(4) + L"   기본 공격      " + keys.Get_KeyName(6) + L"   각성", {435, 34, 412, 55}, 20, 99);
	Label(keys.Get_KeyName(0) + L"    " + keys.Get_KeyName(1) + L"    " + keys.Get_KeyName(2) + L"    " +
			  keys.Get_KeyName(3) + L"    이동",
		  {435, 95, 412, 52}, 20, 99);
	Label(L"체험하기에 입장하신 것을 환영합니다!", {211, 324, 859, 66}, 33, 99);
	Label(L"115레벨 전직으로 연습 몬스터에게 스킬을 사용해 보세요.", {249, 402, 784, 39}, 19, 99);
	Button({462, 556, 356, 48}, L"가이드 닫기   Esc", {COMBAT_ACTION::GUIDE}, 100);
}

void CLevelTraining::Draw_Name()
{
	// 이름창이 포인터를 먼저 받는다. 생성 요청이 진행 중일 때는 중복 제출과 취소를 동시에 막는다.
	Bind({0, 0, 1280, 720}, {COMBAT_ACTION::SURFACE}, 110);
	Fill({0, 0, 1280, 720}, {.01f, .008f, .016f, .64f}, 110);
	Fill({447, 258, 390, 212}, {0, 0, 0, .61f}, 111);
	Fill({446, 255, 388, 210}, {.05f, .035f, .02f, 1}, 111);
	Fill({447, 256, 386, 208}, {.57f, .44f, .24f, 1}, 112);
	Fill({448, 257, 384, 206}, {.055f, .059f, .071f, 1}, 113);
	Queue_CanvasSprite(114, {448, 257, 384, 29}, "button", {.12f, .09f, .76f, .82f});
	Fill({448, 257, 384, 1}, {.17f, .39f, .60f, 1}, 115);
	Fill({448, 286, 384, 1}, {.43f, .33f, .20f, 1}, 115);
	constexpr float4_t vGold{.91f, .77f, .49f, 1};

	Label(L"캐릭터 이름 입력", {448, 254, 384, 30}, 15, 116, vGold);
	Label(L"생성할 캐릭터의 이름을 입력해 주세요.", {457, 297, 366, 26}, 14, 116, {1, .95f, .84f, 1});

	const auto& Input = CUIInputRouter::Get();

	auto strName = Input.Get_Text() + Input.Get_Composition();
	const bool_t bWaiting = m_CreateNoticeRevision.has_value();

	// 커서는 입력 버퍼에 넣지 않는다. 조합 중인 글자까지 한 문자열로 배치해 글자 폭에 맞춰 따라간다.
	if (!bWaiting && (GetTickCount64() / 500) % 2 == 0)
	{
		strName += L'|';
	}

	Fill({490, 329, 300, 30}, {.012f, .012f, .016f, 1}, 114);
	Queue_CanvasSprite(115, {490, 329, 300, 30}, "trial/name-input", {0, 0, 1, 1}, {.79f, .68f, .57f, 1});
	Queue_CanvasLabel(116, {500, 334}, strName, 16, {1, 1, .97f, 1}, TEXT_ALIGN::LEFT);

	const auto& Replication = IGameSession::Get().Get_Replication();

	const bool_t bNotice = m_iNameNoticeRevision != Replication.Get_NoticeRevision() && !Replication.Get_Notice().empty();
	const bool_t bError = !bWaiting && (m_bNameInvalid || bNotice);
	wstring strNotice = L"한글, 영문, 숫자 2~10자";

	if (bWaiting)
	{
		strNotice = L"캐릭터를 생성하고 있습니다.";
	}
	else if (m_bNameInvalid)
	{
		strNotice = L"이름은 2~10자로 입력해 주세요.";
	}
	else if (bNotice)
	{
		strNotice = CSpriteAsset::To_Wide(Replication.Get_Notice());
	}

	Label(strNotice, {451, 366, 378, 21}, 13, 116, bError ? float4_t{1, .47f, .32f, 1} : vGold);
	Fill({465, 399, 350, 1}, {.34f, .28f, .19f, .72f}, 114);
	Button({534, 414, 98, 32}, L"생성", {COMBAT_ACTION::CONFIRM}, 117);
	Button({648, 414, 98, 32}, L"취소", {COMBAT_ACTION::CANCEL_NAME}, 117);
	Label(L"×", {801, 254, 29, 30}, 18, 116, vGold);
	Bind({801, 257, 29, 29}, {COMBAT_ACTION::CANCEL_NAME}, 117);

	if (bWaiting)
	{
		Bind({446, 255, 388, 210}, {COMBAT_ACTION::SURFACE}, 119);
		Fill({534, 414, 212, 32}, {0, 0, 0, .55f}, 119);
	}
}

HRESULT CLevelTraining::Ready_Combat(const Shared::S2C_STATE& State)
{
	if (!State.practice)
	{
		return S_OK;
	}

	if (FAILED(m_Assets->Load_Texture("trial/TrialPanel", "UI/Training/TrialPanel.png")) ||
		FAILED(m_Assets->Load_Texture("trial/panel-shade", "UI/Classes/shade.png")) ||
		FAILED(m_Assets->Load_Texture("trial/name-input", "UI/Chat/input-focus.png")))
	{
		return E_FAIL;
	}

	// 두 귀검사의 우측 얼굴과 입장 연출은 같은 일러스트를 쓴다. 없으면 배우 그림으로 대체한다.
	constexpr const char* Portraits[]{"UI/Advancement/neo-breaker.png", "UI/Classes/weapon100.png",
									  "UI/Classes/ghost100.png"};

	m_bPortraitReady = (State.trial || State.job != 0) && State.job < size(Portraits) &&
					   SUCCEEDED(m_Assets->Load_Texture("trial/portrait", Portraits[State.job]));

	for (const string actor : {"Bag", "BagOutline", "Master", "Student", "Sparring"})
	{
		for (int i = 0; i < 4; ++i)
		{
			const auto id = actor + to_string(i);

			if (FAILED(m_Assets->Load_Texture("trial/" + id, "Trial/" + id + ".png")))
			{
				return E_FAIL;
			}
		}
	}

	for (const string id : {"GuideLeft", "GuideRight"})
	{
		if (FAILED(m_Assets->Load_Texture("trial/" + id, "Trial/" + id + ".png")))
		{
			return E_FAIL;
		}
	}

	for (const string id : {"target-frame", "target-fill", "target-cap", "target-mark", "target-sandbag", "TargetHUD",
							"breaker-portrait", "training-stick"})
	{
		if (FAILED(m_Assets->Load_Texture("trial/" + id, "UI/Training/" + id + ".png")))
		{
			return E_FAIL;
		}
	}

	for (const string job : {"diver", "keeper"})
	{
		if (FAILED(m_Assets->Load_Texture("job/" + job, CSpriteAsset::Idle_Path(job))))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

unique_ptr<CLevelTraining> CLevelTraining::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	return unique_ptr<CLevelTraining>(new CLevelTraining(pDevice, pContext));
}

NS_END
