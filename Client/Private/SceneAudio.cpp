#include "SceneAudio.h"
#include "GameInstance.h"
#include "GameSession.h"
#include "UIInputRouter.h"
#include "UIWindow.h"

NS_BEGIN(Client)

CSceneAudio& CSceneAudio::Get()
{
	static CSceneAudio Audio;

	return Audio;
}

void CSceneAudio::Begin_Frame()
{
	m_bCharacterCreation = false;
	m_bBridge = false;
	m_iVenusGate = 0;
}

void CSceneAudio::End_Frame()
{
	Update_Session();

	const auto eLevel = static_cast<LEVEL>(CGameInstance::Get().Get_CurrentLevelIndex());

	if (eLevel == LEVEL::LOADING)
	{
		// 로딩 중에는 아직 목적지의 배경이 정해지지 않았다.
		return;
	}

	const auto* pState = IGameSession::Get().Get_Replication().Get_State();

	if (!pState || eLevel == LEVEL::LOBBY || eLevel == LEVEL::CHARACTER_SELECT || eLevel == LEVEL::CREATION_MOVIE)
	{
		m_World.reset();
		m_BoardCleared.reset();
		m_iMistEndMs = 0;
		m_strWindow.clear();

		// 서버 응답을 받기 전에도 로비와 슬롯의 음악이 필요하다. 생성 영상에는 음악을 덧씌우지 않는다.
		if (eLevel == LEVEL::LOBBY)
		{
			Set_Background(L"", L"Lobby");
		}
		else if (eLevel == LEVEL::CHARACTER_SELECT)
		{
			Set_Background(L"", m_bCharacterCreation ? L"Creation" : L"Selection");
		}
		else
		{
			Set_Background(L"", L"");
		}

		return;
	}

	if (!m_bBridge || pState->phase != "town")
	{
		m_iMistEndMs = 0;
	}
	else if (m_iMistEndMs && GetTickCount64() >= m_iMistEndMs)
	{
		m_iMistEndMs = 0;
		Play(L"MistEnd");
	}

	Update_World(*pState);
}

void CSceneAudio::Reset()
{
	Set_Background(L"", L"");
	*this = CSceneAudio{};
}

void CSceneAudio::On_Hover()
{
	const auto iNow = GetTickCount64();

	if (iNow >= m_iHoverTime + 110)
	{
		m_iHoverTime = iNow;
		Play(L"Hover", .11f);
	}
}

void CSceneAudio::On_Click(UI_ACTION eAction)
{
	switch (eAction)
	{
	case UI_ACTION::WINDOW_BUTTON:
	case UI_ACTION::TOWN_SURFACE:
	case UI_ACTION::VENUS_PORTAL:
	case UI_ACTION::NONE:
		return;
	case UI_ACTION::SERVER_ROW:
		return Play(L"Server");
	case UI_ACTION::CONNECT:
	case UI_ACTION::ENTER:
		return Play(L"Connect");
	case UI_ACTION::SLOT:
	case UI_ACTION::CREATE:
	case UI_ACTION::SELECT_JOB:
		return Play(L"Character");
	case UI_ACTION::ADVANCEMENT:
	case UI_ACTION::SUBMIT_NAME:
		return Play(L"Advance");
	case UI_ACTION::BACK:
	case UI_ACTION::TOWN_CLOSE:
		return Play(L"Back");
	case UI_ACTION::VENUS_REWARDS:
		return Play(L"VenusLoot");
	default:
		return Play(L"Click", .23f);
	}
}

void CSceneAudio::On_Command(WINDOW_ACTION eAction)
{
	switch (eAction)
	{
	case WINDOW_ACTION::CLOSE_PANEL:
		if (m_strWindow == "venus")
		{
			Play(L"VenusClose");
		}
		return;
	// 미궁 상세창과 난이도 선택은 키와 클릭이 합쳐지는 지점에서 한 번만 재생한다.
	case WINDOW_ACTION::PARADOX_SELECT:
	case WINDOW_ACTION::PARADOX_ENTER:
	case WINDOW_ACTION::PARADOX_PAGE:
	case WINDOW_ACTION::PARADOX_BACK:
	case WINDOW_ACTION::VENUS_START:
	case WINDOW_ACTION::VENUS_TRAVEL:
	case WINDOW_ACTION::VENUS_RETURN:
	case WINDOW_ACTION::VENUS_PORTAL:
		return;
	case WINDOW_ACTION::CHANNEL:
	case WINDOW_ACTION::CHOOSE_CHANNEL:
		// 선택과 이동 승인은 구분한다. 실제 채널이 바뀐 스냅숏에서만 전환음을 낸다.
		return Play(L"Click", .22f);
	case WINDOW_ACTION::HAIR_PREVIEW:
		return Play(L"Avatar");
	case WINDOW_ACTION::AUCTION_ROW:
	case WINDOW_ACTION::TRADE_SET:
	case WINDOW_ACTION::MARKET_ITEM:
	case WINDOW_ACTION::SHOP_ADD_CART:
		return Play(L"Take", .25f);
	case WINDOW_ACTION::VENUS_DECLINE:
	case WINDOW_ACTION::DUEL_CANCEL:
		return Play(L"Back");
	default:
		return Play(L"Click", .22f);
	}
}

void CSceneAudio::On_Window(string_view strKey)
{
	if (strKey == m_strWindow)
	{
		return;
	}

	const auto strLast = exchange(m_strWindow, string(strKey));

	if (strKey.empty())
	{
		if (strLast == "venus")
		{
			return;
		}

		return Play(strLast == "auction" ? L"AuctionBack" :
					strLast == "worldmap" || strLast == "paradox-channel" ? L"MapBack" : L"Back");
	}

	if (strKey == "auction")
	{
		return Play(L"Auction");
	}

	if (strKey == "worldmap" || strKey == "paradox-channel")
	{
		return Play(L"Map");
	}

	if (strKey == "inventory" || strKey == "avatar" || strKey == "armory")
	{
		return Play(L"Inventory");
	}

	if (strKey.starts_with("shop"))
	{
		return Play(L"Shop");
	}

	if (strKey == "tree")
	{
		return Play(L"Skill");
	}

	if (strKey == "venus")
	{
		return Play(L"VenusPopup");
	}

	Play(L"Open", .24f);
}

void CSceneAudio::On_CharacterCreation()
{
	m_bCharacterCreation = true;
}

void CSceneAudio::On_Bridge()
{
	m_bBridge = true;
}

void CSceneAudio::On_VenusGate(uint8_t iGate)
{
	// 같은 맵을 여러 보스가 쓴다. 현재 화면에서 선택한 관문만 한 프레임 동안 참고한다.
	if (iGate >= 1 && iGate <= 3)
	{
		m_iVenusGate = iGate;
	}
}

void CSceneAudio::On_Board(const Shared::PARADOX_PROGRESS& Cleared)
{
	// 녹화의 clear_blue는 전투 결과음이 아니라 지도에서 새 문이 드러날 때의 소리다.
	if (m_BoardCleared && *m_BoardCleared != Cleared)
	{
		for (uint8_t iGate = 1; iGate <= Shared::PARADOX_GATE_COUNT; ++iGate)
		{
			if (Shared::Is_ParadoxCleared(iGate, Cleared) && !Shared::Is_ParadoxCleared(iGate, *m_BoardCleared))
			{
				Play(L"GateClear");
				break;
			}
		}
	}

	m_BoardCleared = Cleared;
}

void CSceneAudio::On_AreaTransition(uint64_t iEndCueMs)
{
	Play(L"Mist");
	m_iMistEndMs = iEndCueMs;
}

void CSceneAudio::Play(wstring_view strCue, f32_t fVolume)
{
	// 같은 버튼을 빠르게 반복해도 앞 클릭의 꼬리가 계속 겹치지 않게 한다.
	auto& Game = CGameInstance::Get();

	const wstring strKey = L"scene/" + wstring(strCue);
	Game.Stop_Sound(strKey);
	Game.Play_Sound(strKey, L"Resource/SceneAudio/" + wstring(strCue) + L".wav", 0., 60000., fVolume);
}

void CSceneAudio::Update_Session()
{
	const auto& Replication = IGameSession::Get().Get_Replication();

	if (m_iChatRevision != Replication.Get_ChatRevision())
	{
		m_iChatRevision = Replication.Get_ChatRevision();

		if (!Replication.Get_ChatMessages().empty())
		{
			Play(L"Chat", .24f);
		}
	}

	if (m_iTradeRevision != Replication.Get_TradeRevision())
	{
		m_iTradeRevision = Replication.Get_TradeRevision();

		const auto& Trade = Replication.Get_Trade();
		const auto eNext = Trade ? Trade->state : Shared::TRADE_STATE::CLOSED;

		if (eNext != m_eTrade && eNext == Shared::TRADE_STATE::INCOMING)
		{
			Play(L"Notice");
		}

		if (eNext != m_eTrade && eNext == Shared::TRADE_STATE::OPEN)
		{
			Play(L"Trade");
		}

		m_eTrade = eNext;
	}

	// 동일 요청의 재전송은 같은 영수증을 돌려준다. 버튼을 누른 것만으로 구매음을 내지 않는다.
	const auto& Receipt = Replication.Get_Receipt();

	if (m_Receipt != Receipt)
	{
		m_Receipt = Receipt;

		if (Receipt && !Receipt->ok)
		{
			Play(L"Decline");
		}
		else if (Receipt && m_strWindow == "auction")
		{
			Play(L"Bid");
		}
		else if (Receipt && m_strWindow == "trade")
		{
			Play(L"Trade");
		}
	}
}

void CSceneAudio::Update_World(const Shared::S2C_STATE& State)
{
	const auto& Profile = State.profile;
	const auto& Venus = State.venus;
	const bool_t bParadox = State.paradox && State.paradox->gate != 0;
	const bool_t bTown = State.phase == "town" || State.phase == "duel_queue" ||
						 (State.phase == "queue" && State.map == "dock");

	if (State.trial || State.practice)
	{
		Set_Background(L"", L"Training");
	}
	else if (m_bBridge && bTown && !Venus.lobby)
	{
		Set_Background(L"Bridge", L"Bridge");
	}
	else if (bTown)
	{
		Set_Background(Venus.lobby ? L"Sanctuary" : L"Town", Venus.lobby ? L"Sanctuary" : L"Town");
	}
	else if (State.map == "arena")
	{
		Set_Background(L"Arena", L"");
	}
	else if (Venus.gate || (State.map == "vault" && m_iVenusGate))
	{
		Set_Background(L"Church", L"Venus");
	}
	else
	{
		Set_Background(bParadox ? L"Ruins" : L"", bParadox ? L"Paradox" : L"");
	}

	const uint8_t iParadoxGate = bParadox ? State.paradox->gate : 0;
	const WORLD Next{State.me, State.map, State.phase, Venus.inviteFrom, Profile.equipped, Profile.gold,
					 Profile.sera, State.drops.size(), Venus.members.size(), State.channel, Venus.gate,
					 iParadoxGate, Venus.lobby, Venus.rewarded};

	if (m_World && m_World->strPlayer == State.me)
	{
		const auto& Last = *m_World;

		if (Last.iGate != Next.iGate || Last.bLobby != Next.bLobby)
		{
			// 보라색 포탈을 실제로 통과한 뒤에만 재생한다. 난이도 창 취소나 거절은 이동이 아니다.
			const bool_t bEntering = Next.iGate || (Next.bLobby && !Last.iGate);

			Play(bEntering ? L"VenusIn" : L"VenusOut", .28f);
		}
		else if (Last.strMap != Next.strMap || Last.iParadoxGate != Next.iParadoxGate)
		{
			Play(L"Travel");
		}
		else if (Last.iChannel != Next.iChannel)
		{
			Play(L"Channel");
		}
		else if (Next.iDrops > Last.iDrops && !(bParadox && Next.strPhase == "victory"))
		{
			Play(L"Drop");
		}

		if (Next.strPhase != Last.strPhase)
		{
			if (Next.strPhase == "battle" && (Venus.gate == 1 || Venus.gate == 3))
			{
				Play(Venus.gate == 1 ? L"SereinaIn" : L"VenusBossIn", .24f);
			}
			else if (Next.strPhase == "roomClear" && (Venus.gate == 1 || Venus.gate == 2))
			{
				Play(Venus.gate == 1 ? L"SereinaDeath" : L"LudisDeath", .28f);
			}
			else if (Next.strPhase == "victory" || Next.strPhase == "win")
			{
				Play(bParadox ? L"ResultList" : Venus.gate ? L"VenusClear" : L"Reward");
			}
			else if (Next.strPhase == "defeat" || Next.strPhase == "lose")
			{
				Play(L"Decline");
			}
		}

		if (!Next.strInvite.empty() && Last.strInvite != Next.strInvite)
		{
			Play(L"Notice");
		}

		if (Next.iParty > Last.iParty)
		{
			Play(L"Party");
		}

		if (Next.bRewarded && !Last.bRewarded)
		{
			Play(L"Epic");
		}

		if (Next.strEquipped != Last.strEquipped)
		{
			Play(L"Equip", .28f);
		}

		if (m_strWindow.starts_with("shop") && (Next.iGold < Last.iGold || Next.iSera < Last.iSera))
		{
			Play(L"Purchase");
		}
	}
	else
	{
		m_BoardCleared.reset();
	}

	m_World = Next;
}

void CSceneAudio::Set_Background(wstring_view strAmbience, wstring_view strMusic)
{
	Set_Loop(m_Ambience, L"SceneAudio", strAmbience, .16f);
	Set_Loop(m_Music, L"Music", strMusic, .24f);
}

void CSceneAudio::Set_Loop(LOOP& Loop, wstring_view strGroup, wstring_view strCue, f32_t fVolume)
{
	if (Loop.strCue == strCue)
	{
		Loop.strFailedCue.clear();
		return;
	}

	auto& Game = CGameInstance::Get();

	const wstring strPrefix = strGroup == L"Music" ? L"music/" : L"ambience/";

	if (!strCue.empty())
	{
		// 누락된 파일을 매 프레임 다시 열지 않는다. 다른 장면으로 전환할 때는 즉시 재생한다.
		const auto iNow = GetTickCount64();

		if (Loop.strFailedCue == strCue && iNow < Loop.iRetryAfter)
		{
			return;
		}

		const auto strFile = L"Resource/" + wstring(strGroup) + L"/" + wstring(strCue) + L".wav";
		const auto hr = Game.Play_Sound(strPrefix + wstring(strCue), strFile, 0., 600000., fVolume, true);

		if (hr != S_OK)
		{
			Loop.strFailedCue = strCue;
			Loop.iRetryAfter = iNow + 1000;
			return;
		}
	}

	if (!Loop.strCue.empty())
	{
		Game.Stop_Sound(strPrefix + Loop.strCue);
	}

	Loop.strFailedCue.clear();
	Loop.strCue = strCue;
}

NS_END
