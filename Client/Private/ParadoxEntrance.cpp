#include "ParadoxEntrance.h"
#include "ImperialKnight.h"
#include "SpriteAsset.h"
#include "SceneAudio.h"
#include "PlayerController.h"

NS_BEGIN(Client)

static constexpr auto Center = TEXT_ALIGN::CENTER;
static constexpr f32_t Scale = 1.5f;
static const float2_t Gate{42.f, 500.f};

static string Entrance_Image(const string& strName, int iFrame)
{
	return "Paradox/Entrance/" + strName + to_string(iFrame) + ".png";
}

bool_t CParadoxEntrance::Allows_Chat() const
{
	return m_bBridgeInput && m_ePage == PAGE::BRIDGE;
}

bool_t CParadoxEntrance::Draw_Entrance()
{
	m_bBridgeInput = m_ePage == PAGE::BRIDGE;

	if (m_ePage == PAGE::TOWN_CHANNEL)
	{
		Draw_Channels();
	}
	else if (m_ePage == PAGE::CHANNEL)
	{
		Draw_Channels(m_iChannel);
	}
	else if (m_ePage == PAGE::BOARDING)
	{
		Draw_Boarding();
	}
	else if (m_bBridgeInput)
	{
		Draw_Bridge(GetTickCount64() - m_iArrival);
	}

	return m_ePage != PAGE::WORLD;
}

bool_t CParadoxEntrance::Command_Entrance(WINDOW_ACTION eAction, int iIndex)
{
	if (m_ePage == PAGE::TOWN_CHANNEL)
	{
		Command_TownChannel(eAction, iIndex);
		return true;
	}

	if (eAction == WINDOW_ACTION::CHANNEL)
	{
		if (m_ePage == PAGE::WORLD)
		{
			m_ePage = PAGE::TOWN_CHANNEL;
		}
		else
		{
			Switch("channel");
		}

		return true;
	}

	if (eAction == WINDOW_ACTION::PARADOX_OPEN)
	{
		Select_ParadoxChannel();
		return true;
	}

	if (m_ePage == PAGE::WORLD)
	{
		return false;
	}

	if (m_ePage == PAGE::BOARDING)
	{
		const auto& Party = State().venus;
		if (eAction == WINDOW_ACTION::HARBOR_ENTER && State().phase == "town" && !State().trial &&
			Party.harborLobby && Party.inviteFrom.empty() && (Party.leader.empty() || Party.leader == State().me))
		{
			if (IGameSession::Get().Send(Shared::C2S_VENUS{Shared::VENUS_ACTION::START, {}, 1}))
			{
				Switch({});
			}
			else
			{
				Show_Notice(L"레이드 입장 요청을 보내지 못했습니다.");
			}
		}
		else if (eAction == WINDOW_ACTION::VENUS_PARTY)
		{
			Switch("party");
		}
		else if (eAction == WINDOW_ACTION::PARADOX_BACK || eAction == WINDOW_ACTION::CLOSE_PANEL)
		{
			Switch({});
		}
	}
	else if (eAction == WINDOW_ACTION::PARADOX_BACK)
	{
		m_ePage = m_ePage == PAGE::BRIDGE ? PAGE::CHANNEL : PAGE::WORLD;
		m_iLastClick = 0;
	}
	else if (eAction == WINDOW_ACTION::WORLD_MAP)
	{
		m_ePage = PAGE::WORLD;
	}
	else if (eAction == WINDOW_ACTION::CLOSE_PANEL)
	{
		Switch({});
	}
	else if (m_ePage == PAGE::CHANNEL)
	{
		if (eAction == WINDOW_ACTION::CHOOSE_CHANNEL && FirstChannel <= iIndex && iIndex <= LastChannel)
		{
			const uint64_t iNow = GetTickCount64();

			if (m_iChannel == iIndex && m_iLastClick && iNow - m_iLastClick <= GetDoubleClickTime())
			{
				Enter_Bridge();
			}
			else
			{
				m_iChannel = iIndex;
				m_iLastClick = iNow;
			}
		}
		else if (eAction == WINDOW_ACTION::PARADOX_ENTER)
		{
			Enter_Bridge();
		}
	}
	else if (eAction == WINDOW_ACTION::MENU_PICK)
	{
		// 마우스는 이미 1280 × 720 UI 좌표다. 지면 클릭만 카메라의 역변환을 적용한다.
		m_vTarget = iIndex == 1 ? Gate : float2_t{
			clamp((m_Mouse.x + m_vCamera.x) / Scale, Gate.x, 1526.f),
			clamp((m_Mouse.y + m_vCamera.y) / Scale, 470.f, 566.f)};
	}

	return true;
}

bool_t CParadoxEntrance::Key_Entrance(int iKey)
{
	if (m_ePage == PAGE::TOWN_CHANNEL)
	{
		Key_TownChannel(iKey);
		return true;
	}

	if (m_ePage == PAGE::WORLD)
	{
		return iKey == 'P' && Command_Entrance(WINDOW_ACTION::PARADOX_OPEN, 0);
	}

	if (iKey == VK_ESCAPE || iKey == VK_BACK)
	{
		return Command_Entrance(WINDOW_ACTION::PARADOX_BACK, 0);
	}

	if (m_ePage == PAGE::BOARDING && (iKey == VK_RETURN || iKey == VK_SPACE))
	{
		return Command_Entrance(WINDOW_ACTION::HARBOR_ENTER, 0);
	}

	if (iKey == 'N')
	{
		m_ePage = PAGE::WORLD;
	}
	else if (m_ePage == PAGE::CHANNEL)
	{
		m_iLastClick = 0;

		if (iKey == VK_UP || iKey == VK_DOWN)
		{
			m_iChannel = clamp(m_iChannel + (iKey == VK_UP ? -1 : 1), FirstChannel, LastChannel);
		}
		else if (iKey == VK_RETURN || iKey == VK_SPACE)
		{
			Enter_Bridge();
		}
	}

	// 채널 또는 다리에서 누른 Enter가 월드맵의 베누스 이동을 실행하지 않게 한다.
	return true;
}

// 기존 여덟 문의 ID와 화면의 층 순서는 다르다. 첫 관문에 실제로 입장할 수 있는 가장 먼 구역을 찾는다.
uint8_t CParadoxEntrance::Progress_Page() const
{
	const auto& Progress = State().paradox;

	if (Progress)
	{
		for (uint8_t iPage = Shared::PARADOX_PAGE_COUNT; iPage > 1; --iPage)
		{
			if (Shared::Can_EnterParadox(Shared::Paradox_Id(iPage, 1), Progress->cleared))
			{
				return iPage;
			}
		}
	}

	return 1;
}

void CParadoxEntrance::Select_ParadoxChannel()
{
	if (State().phase != "town" || State().trial || State().venus.lobby || State().venus.harborLobby)
	{
		Show_Notice(L"일반 마을에서 역설의 미궁을 선택할 수 있습니다.");
		return;
	}

	m_ePage = PAGE::CHANNEL;
	m_iLastClick = 0;
}

int CParadoxEntrance::Get_BridgeChannel() const
{
	return m_iChannel;
}

void CParadoxEntrance::Return_ToBridge(int iChannel)
{
	m_iChannel = clamp(iChannel, FirstChannel, LastChannel);
	Enter_Bridge();
	m_bWaitRelease = true;
}

void CParadoxEntrance::Enter_Bridge()
{
	if (State().phase != "town" || State().trial || State().venus.lobby || State().venus.harborLobby)
	{
		Show_Notice(L"일반 마을에서만 몰락의 다리로 이동할 수 있습니다.");
		return;
	}

	// 지역 번호로 기존 마을 채널 변경 패킷을 보내지 않는다.
	m_ePage = PAGE::BRIDGE;
	CSceneAudio::Get().Play(L"Portal");
	m_iLastClick = 0;
	m_iArrival = GetTickCount64();
	m_iLastStep = m_iArrival;
	m_vFeet = {748.f, 500.f};
	m_vTarget.reset();
	m_bLeft = true;
	m_bWaitRelease = false;
	m_bMoving = false;
}

void CParadoxEntrance::Open_Boarding()
{
	m_ePage = PAGE::BOARDING;
	CSceneAudio::Get().Play(L"GateDetail");
}

bool_t CParadoxEntrance::Pointer()
{
	if (!m_bBridgeInput || m_ePage != PAGE::BRIDGE)
	{
		return false;
	}

	const uint64_t iNow = GetTickCount64();
	const f32_t fSeconds = static_cast<f32_t>(min(iNow - m_iLastStep, uint64_t{100})) * .001f;

	m_iLastStep = iNow;
	float2_t vMove = CPlayerController::Get().Read_Movement();

	m_bMoving = false;

	if (m_bWaitRelease)
	{
		// 관문 창을 닫을 때 아직 왼쪽 키가 눌려 있어도 포탈이 다시 열리지 않아야 한다.
		m_bWaitRelease = vMove.x < 0;

		if (m_bWaitRelease)
		{
			return false;
		}
	}

	const f32_t fStride = 320.f * fSeconds;

	if (vMove.x != 0 || vMove.y != 0)
	{
		m_vTarget.reset();
	}
	else if (m_vTarget)
	{
		vMove = {m_vTarget->x - m_vFeet.x, m_vTarget->y - m_vFeet.y};
	}

	const f32_t fDistance = hypot(vMove.x, vMove.y);

	if (fDistance > 0.f)
	{
		const f32_t fStep = m_vTarget ? min(fStride, fDistance) : fStride;

		const auto vBefore = m_vFeet;
		m_vFeet.x = clamp(m_vFeet.x + vMove.x / fDistance * fStep, Gate.x, 1526.f);
		m_vFeet.y = clamp(m_vFeet.y + vMove.y / fDistance * fStep, 470.f, 566.f);
		m_bMoving = m_vFeet.x != vBefore.x || m_vFeet.y != vBefore.y || fSeconds == 0.f;

		if (vMove.x != 0)
		{
			m_bLeft = vMove.x < 0;
		}
	}

	if (fDistance <= fStride)
	{
		m_vTarget.reset();
	}

	if (m_vFeet.x <= Gate.x + 32 && abs(m_vFeet.y - Gate.y) <= 27)
	{
		m_vFeet.x = 128;
		m_vTarget.reset();
		m_bBridgeInput = false;
		m_bWaitRelease = true;
		m_bMoving = false;
		Open_Paradox();
		return true;
	}

	return false;
}

void CParadoxEntrance::Draw_Bridge(uint64_t iElapsed)
{
	CSceneAudio::Get().On_Bridge();

	// 가로 일곱 타일을 원본 순서대로 둔다. 먼 배경은 느리게, 폐허와 발은 같은 속도로 움직인다.
	m_vCamera.x = clamp(m_vFeet.x * Scale - 555.f, 0.f, 1568.f * Scale - 1280.f);
	m_vCamera.y = 325.f - min(m_vCamera.x / 567.f, 1.f) * 125.f;

	const f32_t x = -m_vCamera.x;
	const f32_t y = -m_vCamera.y;

	Sprite(Entrance_Image("bridge/sky", 0), {x * .47f, 0, 1776 * Scale, 346 * Scale});

	for (int i = 0; i < 7; ++i)
	{
		const f32_t fTileX = x + i * 224 * Scale;

		if (fTileX < 1280 && fTileX + 224 * Scale > 0)
		{
			Sprite(Entrance_Image("bridge/tile", i), {fTileX, y, 224 * Scale, 600 * Scale});
			Sprite(Entrance_Image("bridge/floor", i), {fTileX, y + 600 * Scale, 224 * Scale, 120 * Scale});
		}
	}

	// 녹화에서 같은 자세를 유지한 시간으로 각각의 시계를 계산한다. IMG 번호는 자세별로 독립적이다.
	const int iNoa = static_cast<int>(iElapsed / 150 % 15);
	const int iBonoz = static_cast<int>(iElapsed / 100 % 36);

	Sprite(Entrance_Image("bridge/noa", iNoa), {x + 162, y + 465, 143, 190});
	Text(L"용병단 상점", {x + 112, y + 414, 250, 24}, 15, 0xDCC8A5, Center);
	Text(L"날아오르는 자, 노아", {x + 112, y + 436, 250, 24}, 15, 0xF8D777, Center);
	Sprite(Entrance_Image("bridge/bonoz", 9 + iBonoz), {x + 885, y + 439, 259, 217});
	Text(L"여행 중인 보노즈", {x + 890, y + 408, 250, 25}, 15, 0xF8D777, Center);

	// 오른쪽 세리아 문은 배경이다. 관문 조회는 왼쪽의 붉은 포탈에만 연결한다.
	Sprite(Entrance_Image("bridge/arch", 26), {x + 1222, y + 389, 229, 226});
	Sprite(Entrance_Image("bridge/blue", static_cast<int>(iElapsed / 120 % 9)),
		{x + 1207, y + 424, 277, 160}, 1, VTXTEX_PASS::ADDITIVE);

	const f32_t fGateX = x + Gate.x * Scale;
	const f32_t fGateY = y + Gate.y * Scale;
	const int iPulse = static_cast<int>(iElapsed / 60 % 50);

	Sprite(Entrance_Image("bridge/ring", iPulse), {fGateX - 66, fGateY - 24, 132, 48}, 1, VTXTEX_PASS::ADDITIVE);
	Sprite(Entrance_Image("bridge/flame", iPulse % 25), {fGateX - 61, fGateY - 263, 122, 263}, 1, VTXTEX_PASS::ADDITIVE);
	Draw_Adventurer(x + m_vFeet.x * Scale, y + m_vFeet.y * Scale, iElapsed);
	Sprite(Entrance_Image("bridge/border", 0), {x, y + 545 * Scale, 1568 * Scale, 176 * Scale});

	m_Buttons.push_back({{0, y + 460 * Scale, 1280, 165}, WINDOW_ACTION::MENU_PICK});
	m_Buttons.push_back({{fGateX - 65, fGateY - 220, 131, 246}, WINDOW_ACTION::MENU_PICK, 1});
	Fill({1062, 3, 210, 21}, 0x171515, .92f);
	Text(L"ch" + to_wstring(m_iChannel) + L". 역설의 미궁", {1078, 3, 190, 21}, 13, 0xD9C498);
	Sprite("Paradox/Board/mini/0.png", {1047, 25, 228, 120});
	Text(L"역설의 미궁 : 제 " + to_wstring(Progress_Page()) + L"구역", {1048, 26, 225, 32}, 15, 0x81EBDC, Center);

	// 상태 패킷에 재료별 수량이 없으므로 영상의 계정 보유량을 그대로 쓰지 않는다.
	Sprite("Paradox/Board/mini/4.png", {1063, 68, 25, 29});
	Sprite("Paradox/Board/mini/2.png", {1137, 68, 28, 30});
	Sprite("Paradox/Board/mini/3.png", {1212, 68, 28, 30});

	for (int i = 0; i < 3; ++i)
	{
		Text(L"–", {1088 + 75.f * i, 68, 30, 30}, 16, 0xE6D4B6, Center);
	}

	if (iElapsed < 2400)
	{
		const f32_t fAlpha = min(1.f, static_cast<f32_t>(2400 - iElapsed) * .002f);

		Text(L"몰락의 다리", {389, 344, 504, 53}, 40, 0x050508, Center, fAlpha);
		Text(L"몰락의 다리", {387, 342, 504, 53}, 40, 0xFFFDF7, Center, fAlpha);
		Fill({390, 398, 500, 2}, 0x16191D, fAlpha);
		Text(L"Bridge of Ruin", {655, 401, 205, 26}, 17, 0xFFFFFF, Center, fAlpha);
	}
}

void CParadoxEntrance::Draw_Boarding()
{
	const auto& Party = State().venus;
	if (State().phase != "town" || !Party.harborLobby)
	{
		Switch({});
		return;
	}

	if (!Party.inviteFrom.empty())
	{
		Switch("party");
		return;
	}

	const bool_t bSolo = Party.leader.empty();
	const bool_t bStart = bSolo || Party.leader == State().me;
	Fill({414, 197, 452, 326}, 0x11131A, .98f);
	Frame({414, 197, 452, 326}, 0xA88B54, 2);
	Text(L"디레지에 레이드", {416, 213, 448, 43}, 24, 0xF6D091, Center);
	const auto strInfo = bSolo ? L"혼자 도전하거나 파티를 결성할 수 있습니다." :
		to_wstring(Party.members.size()) + (bStart ? L"인 파티   ·   전원이 함께 입장합니다." : L"인 파티   ·   파티장 입장 대기 중");
	Text(strInfo, {416, 256, 448, 31}, 15, 0xD6D7DE, Center);
	for (int i = 0; i < 2; ++i)
	{
		const f32_t top = 302 + 66.f * i;
		Fill({444, top, 392, 59}, 0x20222F);
		Sprite(i ? "Harbor/selgeiper/portrait.png" : "Harbor/rubra/portrait.png", {457, top + 7, 44, 44});
		Text(i ? L"2관문    비정의 셀게이퍼" : L"1관문    왜곡된 욕신, 루브라",
			{519, top, 308, 59}, 18, 0xF4D394);
	}

	Draw_Button({444, 456, 128, 42}, bStart ? L"입장 [Enter]" : L"파티장 대기", WINDOW_ACTION::HARBOR_ENTER, 1, true, bStart);
	Draw_Button({578, 456, 124, 42}, bSolo ? L"파티 결성" : L"파티 관리", WINDOW_ACTION::VENUS_PARTY);
	Draw_Button({708, 456, 128, 42}, L"취소 [Esc]", WINDOW_ACTION::PARADOX_BACK);
}

void CParadoxEntrance::Draw_Adventurer(f32_t x, f32_t y, uint64_t iElapsed)
{
	const auto& Current = State();
	const auto strJob = m_Data.at("classes").at(Current.job).at("id").get<string>();
	const int iStep = static_cast<int>(iElapsed / 155 % 4);

	// 거울 굴절을 쓰면 같은 높이의 모든 도트가 휜다. 왼쪽은 발 원점과 U축만 반전한다.
	const float4_t vUV = m_bLeft ? float4_t{1, 0, -1, 1} : float4_t{0, 0, 1, 1};

	// 다리의 NPC와 같은 도트 배율을 쓴다. 직업별 대기 그림의 여백과 발 위치를 적용한다.
	// 반전해도 발과 그림자, 이름의 기준 X는 이동 좌표에 남아야 한다.
	struct BRIDGE_POSE
	{
		f32_t fSide, fFootX, fFootY, fNameHeight;
	};
	const BRIDGE_POSE Pose = strJob == "pilot" ? BRIDGE_POSE{165, 94, 136, 136} :
							 strJob == "diver" ? BRIDGE_POSE{131, 67, 130, 130} :
							 BRIDGE_POSE{129, 64, 128, 128};
	const f32_t fFootX = m_bLeft ? Pose.fSide - Pose.fFootX : Pose.fFootX;
	const WINDOW_RECT Actor{x - fFootX * Scale, y - Pose.fFootY * Scale, Pose.fSide * Scale, Pose.fSide * Scale};

	Ellipse({x - 32 * Scale, y - 6 * Scale, 64 * Scale, 12 * Scale}, 0x090607, .54f);

	if (m_bMoving)
	{
		Draw_PlayerWalk(strJob, {x, y}, Scale, m_bLeft, iElapsed);
	}
	else if (strJob == "pilot")
	{
		const auto& Hair = Current.profile.hair;
		static const array<string, 8> Hairs{"pony_a", "pony_b", "pony_c", "pony_d", "layer_a", "layer_b", "layer_c", "layer_d"};
		const bool_t bKnown = find(Hairs.begin(), Hairs.end(), Hair) != Hairs.end();
		const string strFrame = to_string(iStep);

		Sprite("appearance/base" + strFrame, Actor, 1, VTXTEX_PASS::POINT_SPRITE, vUV);
		Sprite("appearance/" + (bKnown ? Hair : "default") + strFrame, Actor, 1, VTXTEX_PASS::POINT_SPRITE, vUV);

		const auto strAnchor = CImperialKnight::Get_AnchorPart(Current.profile.weapon);

		if (!strAnchor.empty())
		{
			Sprite("appearance/" + strAnchor + strFrame, CImperialKnight::Get_AnchorRect(Actor, strAnchor), 1, VTXTEX_PASS::POINT_SPRITE, vUV);
		}
	}
	else
	{
		const auto strIdle = CSpriteAsset::Equipped_IdleID(strJob, Current.profile.weapon);

		Sprite(iStep ? strIdle + "_" + to_string(iStep) : strIdle, Actor, 1, VTXTEX_PASS::POINT_SPRITE, vUV);
	}

	for (const auto& Player : Current.players)
	{
		if (Player.id == Current.me && Player.name)
		{
			const f32_t fNameY = y - Pose.fNameHeight * Scale - 23.f;

			Text(To_Wide(*Player.name), {x - 125, fNameY, 250, 23}, 14, 0xFFFAEE, Center);
			break;
		}
	}
}

NS_END
