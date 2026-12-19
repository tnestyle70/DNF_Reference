#pragma once

#include "Client_Defines.h"
#include "PacketMessages.h"

NS_BEGIN(Client)

enum class UI_ACTION;
enum class WINDOW_ACTION;

// 화면과 서버 응답의 변화만 기억한다. 실제 음원과 재생 보이스는 엔진이 소유한다.
class CSceneAudio final
{
public:
	static CSceneAudio& Get();
	void Begin_Frame();
	void End_Frame();
	void Reset();

public:
	void On_Hover();
	void On_Click(UI_ACTION eAction);
	void On_Command(WINDOW_ACTION eAction);
	void On_Window(string_view strKey);
	void On_CharacterCreation();
	void On_Bridge();
	void On_VenusGate(uint8_t iGate);
	void On_Board(const Shared::PARADOX_PROGRESS& Cleared);
	void On_AreaTransition(uint64_t iEndCueMs);
	void Play(wstring_view strCue, f32_t fVolume = .35f);

private:
	// 다음 곡의 재생이 성공하기 전까지 지금 들리는 보이스를 유지한다.
	struct LOOP
	{
		wstring strCue;
		wstring strFailedCue;
		uint64_t iRetryAfter{};
	};

	void Update_Session();
	void Update_World(const Shared::S2C_STATE& State);
	void Set_Background(wstring_view strAmbience, wstring_view strMusic);
	void Set_Loop(LOOP& Loop, wstring_view strGroup, wstring_view strCue, f32_t fVolume);

private:
	bool_t m_bCharacterCreation{};
	bool_t m_bBridge{};
	uint8_t m_iVenusGate{};
	optional<Shared::PARADOX_PROGRESS> m_BoardCleared;
	uint64_t m_iMistEndMs{};
	uint64_t m_iHoverTime{};
	uint64_t m_iChatRevision{};
	uint64_t m_iTradeRevision{};
	Shared::TRADE_STATE m_eTrade{Shared::TRADE_STATE::CLOSED};
	optional<Shared::S2C_RECEIPT> m_Receipt;
	string m_strWindow;
	LOOP m_Ambience;
	LOOP m_Music;

	// 첫 스냅숏을 기준으로 삼고 다음부터 실제 변화에만 소리를 낸다.
	struct WORLD
	{
		string strPlayer;
		string strMap;
		string strPhase;
		string strInvite;
		string strEquipped;
		uint64_t iGold{};
		uint64_t iSera{};
		size_t iDrops{};
		size_t iParty{};
		uint8_t iChannel{};
		uint8_t iGate{};
		uint8_t iParadoxGate{};
		bool_t bLobby{};
		bool_t bRewarded{};
	};
	optional<WORLD> m_World;
};

NS_END
