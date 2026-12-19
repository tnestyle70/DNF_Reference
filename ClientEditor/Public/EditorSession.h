#pragma once

#include "EditorCommands.h"
#include "GameSession.h"
#include "PlayerStore.h"
#include "World.h"

NS_BEGIN(Client)
class CSpriteAsset;
NS_END

NS_BEGIN(DnfStudio)

// F1 이동 한 번에 한 월드를 만든다. 소켓과 실제 계정 DB를 열지 않고 제품 월드의 명령·판정·스냅샷을 이용한다.
// CEditorLevels가 소유한다. 레벨은 IGameSession을 통해 일반 접속과 같은 CReplication을 읽는다.
class CEditorSession final : public Client::IGameSession
{
public:
	CEditorSession(const EDITOR_COMMANDS& Command, Server::GAME_CATALOG Catalog);
	CEditorSession(const CEditorSession&) = delete;
	CEditorSession& operator=(const CEditorSession&) = delete;

public:
	// 경과 시간을 60 Hz 프레임으로 적립하고 월드가 확정한 응답을 한 번만 반영한다.
	void Update(float fDeltaSeconds);

private:
	void Update_Raid();
	void Update_DuelPartner();
	void Update_Partner();

	// 요청은 일반 서버와 같은 메시지로 쓴다. 응답은 각 플레이어 전용 큐에서 읽는다.
public:
	bool Send(const Shared::TCP_MESSAGE& Message) override;
	bool Send_Move(int iX, int iY) override;
	const Client::CReplication& Get_Replication() const override;
	STATUS Get_Status() const override;
	bool Is_WaitingForLogin() const override;
	const wstring& Get_Error() const override;

private:
	void Handle(const Shared::TCP_MESSAGE& Message);
	void Handle(Server::Session& Player, const Shared::TCP_MESSAGE& Message);
	void Read_Replies();

	// 연습 상대, 재화, 관문 보상은 현재 메모리 DB에만 남긴다.
public:
	bool Can_PracticeTown() const;
	bool Grant_Currency(int32_t iGold, int32_t iSera);
	bool Join_Partner();
	bool Can_StartDuel() const;
	bool Start_Duel();
	bool Has_Partner() const;
	bool Market_Prepared() const;

	RAID_PLAY Get_Mode() const;
	bool Uses_RaidPreset() const;
	int Get_BossIndex() const;
	const string& Get_Reward() const;
	void Apply_VenusPatterns(Client::CSpriteAsset& Assets) const;

private:
	void Grant_ClearReward();

	// 저장소는 아이템 정의를, 월드는 저장소와 플레이어를 참조한다. 선언의 역순으로 방부터 제거한다.
	Server::GAME_CATALOG m_Catalog;
	Server::CPlayerStore m_Store;
	// Session의 응답 함수가 참조하는 두 큐를 먼저 만들고 세션을 먼저 파괴한다.
	vector<Shared::TCP_MESSAGE> m_PlayerReplies;
	vector<Shared::TCP_MESSAGE> m_PartnerReplies;
	Server::Session m_Player{m_PlayerReplies};
	// 연습 상대도 실제 서버 월드의 Session이다. F1 입장 버튼을 누를 때만 가입하고, 월드가 먼저 소멸한다.
	Server::Session m_Partner{m_PartnerReplies};
	Server::CWorld m_World;
	Client::CReplication m_Replication;
	// 렌더 프레임이 끝나도 다음 결투 프레임에 못 미친 소수 부분은 이어서 사용한다.
	double m_dPendingFrames{};
	int64_t m_iPartnerNextTick{};
	bool m_bPartnerLaunch{};
	// 최초 거래 연습 요청으로 매물 등록이 승인되었는지 기억한다. 결투나 귀환으로 다시 지급하지 않는다.
	bool m_bMarketPrepared{};
	uint32_t m_iSequence{};
	RAID_PLAY m_eMode{RAID_PLAY::DEFAULT};
	int m_iBossIndex{};
	// 레벨 초기화가 시작되기 전에 이동 요청이 지워진다. 실행 버튼을 누른 순간의 시각 설정만 보관한다.
	Json m_VenusPatterns;
	string m_strReward;
	bool m_bPracticeTown{};

	// 슬롯으로 돌아갈 때 방과 토큰만 교체하고 연습 계정은 보존한다.
public:
	bool Connect_Default() override;

private:
	void Ready_Stage(const EDITOR_COMMANDS& Command);
	void Ready_Dungeon(const EDITOR_COMMANDS& Command);
	void Ready_Raid(const EDITOR_COMMANDS& Command);
	bool Ready_Partner();
};

NS_END
