#pragma once

#include "ServerTypes.h"
#include "Catalog.h"

struct sqlite3;

NS_BEGIN(Server)

int Default_Job(int slotIndex);

// 한 월드가 소유한 SQLite 연결이다. 게임 상태에는 커밋된 가방·장비·잔고만 전달한다.
class CPlayerStore
{
public:
	// 생성과 소멸
	CPlayerStore(const filesystem::path& file, const GAME_CATALOG& Catalog);
	~CPlayerStore();

public:
	// 로비의 캐릭터 조회와 생성
	// 슬롯 목록에는 기본 능력치가 필요 없다. 로그인·생성·장착 때만 세션에 읽어 둔다.
	Json Load(const string& owner, Shared::CHARACTER_STATS* pOutStats = nullptr);
	int Count_Characters(const string& roster);
	bool Create(const string& owner, const string& name, const string& tree, int job);
	void Set_Tree(const string& owner, const string& node);

	// 미궁은 같은 서버 안에서만 캐릭터 슬롯끼리 진행도를 공유한다.
	Shared::PARADOX_PROGRESS Load_Paradox(const Session& Player);
	bool Pay_Paradox(Session& Player, uint8_t iGate);
	Shared::PARADOX_PROGRESS Clear_Paradox(const Session& Player, uint8_t iGate, const string& strEvent);

	// 상점과 장비 변경
	Json Buy(const Session& player, const string& id, const string& item);
	Json Enhance(const Session& Player, const string& strID, const string& strItem);
	bool Equip(const string& owner, const string& item);
	int32_t Get_EquipmentPower(const Json& Profile, Shared::WEAPON_INFO* pInfo = nullptr) const;

private:
	// 재전송한 주문은 기존 영수증을 먼저 찾아 중복 차감과 재추첨을 막는다.
	bool Save_Reward(const string& strOwner, const string& strEvent, const string& strItem, int64_t iGold,
		const string& strMaterial);
	void Try_OpenWeaponBox(const string& strOwner, const Json& Profile, const string& strBox, Json& Answer);
	void Add_Item(const string& owner, const string& item);
	optional<Json> Find_Receipt(const Session& Player, const string& strID,
		const string& strItem, const string& strAction);
	void Save_Receipt(const Session& Player, const string& strID, const string& strItem,
		const string& strAction, const Json& Answer);
	void Try_Enhance(const Session& Player, const string& strItem, Json& Answer);

public:
	// 전투에서 소비하거나 획득한 아이템
	bool Use_Potion(const string& owner, const string& id);
	bool Collect(const string& strOwner, const string& strEvent, const string& strItem, int64_t iGold,
		const string& strMaterial = {});
	string Draw_Weapon(const string& strBoss, int32_t iJob);

	// 교환은 제안할 때 한 번, 확정 시 같은 DB 트랜잭션 안에서 다시 소유권과 잔액을 검사한다.
	vector<Shared::INVENTORY_ENTRY> Trade_Items(const Session& Player) const;
	string Check_Offer(const Session& From, const Session& To, Shared::TRADE_OFFER& Offer);
	string Exchange(const Session& First, const Shared::TRADE_OFFER& FirstOffer,
		const Session& Second, const Shared::TRADE_OFFER& SecondOffer);
	Shared::S2C_AUCTION List_Auction(const Session& Player, const Shared::C2S_AUCTION& Request) const;
	Json Order_Auction(const Session& Player, const Shared::C2S_AUCTION& Request, string& strPaidOwner);
	Json Gift(const Session& Player, const Session* pTarget, const Shared::C2S_GIFT& Request, bool& bDelivered);

	// 연습용 잔고 추가는 파일을 열지 않은 저장소에서만 허용한다.
	bool Is_InMemory() const;
	bool Grant_PracticeCurrency(const string& strOwner, int32_t iGold, int32_t iSera);

private:
	// 거래 검증과 아이템 및 골드 이전
	string Check_Give(const Session& Player, Shared::TRADE_OFFER& Offer);
	string Check_Receive(const Session& Player, const string& strItem, uint8_t iLevel);
	void Take_Item(const string& strOwner, const string& strItem);
	void Give_Item(const string& strOwner, const string& strItem, uint8_t iLevel);
	void Move_Gold(const string& strFrom, const string& strTo, int64_t iGold, int64_t iFee);
	void Register_Auction(const Session& Player, const Shared::C2S_AUCTION& Request, Json& Answer);
	void Finish_Auction(const Session& Player, const Shared::C2S_AUCTION& Request, Json& Answer,
		string& strPaidOwner);
	void Deliver_Gift(const Session& Player, const Session* pTarget, const string& strItem, Json& Answer);

private:
	// 저장소가 소유하는 자료구조
	struct CloseDatabase
	{
		void operator()(sqlite3* db) const;
	};
	unique_ptr<sqlite3, CloseDatabase> m_Database;
	// 저장소보다 먼저 만든 카탈로그를 빌린다. 이 연결과 추첨기는 월드 틱을 실행하는 스레드만 사용한다.
	const GAME_CATALOG& m_Catalog;
	random_device m_Random;
	const bool m_bInMemory;

private:
	// 테이블 생성과 기존 저장본 초기화
	void Initialize_Schema();
};

NS_END
