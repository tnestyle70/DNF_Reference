#include "PlayerStore.h"
#include "PlayerSql.h"

NS_BEGIN(Server)

NS_BEGIN(PlayerSql)

static void Check(sqlite3* db, int code)
{
	if (code != SQLITE_OK)
	{
		throw runtime_error(db ? sqlite3_errmsg(db) : sqlite3_errstr(code));
	}
}

static void Execute(sqlite3* db, const char* sql)
{
	Check(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
}

// SQLite에 바인딩할 때 문자열을 복사한다. 호출자가 넘긴 임시 문자열보다 쿼리가 오래 살아도 된다.
CStatement::CStatement(sqlite3* pDatabase, const char* pSQL, initializer_list<Value> Values)
	: m_pDatabase(pDatabase)
{
	sqlite3_stmt* pStatement{};
	const int32_t iResult = sqlite3_prepare_v2(pDatabase, pSQL, -1, &pStatement, nullptr);

	m_pStatement.reset(pStatement);
	Check(pDatabase, iResult);

	int32_t iIndex{};

	for (const auto& Parameter : Values)
	{
		++iIndex;

		if (const auto* pText = get_if<string_view>(&Parameter))
		{
			Check(pDatabase, sqlite3_bind_text(pStatement, iIndex, pText->data(),
				static_cast<int32_t>(pText->size()), SQLITE_TRANSIENT));
		}
		else
		{
			Check(pDatabase, sqlite3_bind_int64(pStatement, iIndex, get<int64_t>(Parameter)));
		}
	}
}

bool CStatement::Next()
{
	const int32_t iResult = sqlite3_step(m_pStatement.get());

	if (iResult == SQLITE_ROW)
	{
		return true;
	}

	if (iResult != SQLITE_DONE)
	{
		throw runtime_error(sqlite3_errmsg(m_pDatabase));
	}

	return false;
}

string CStatement::Text(int32_t iColumn) const
{
	const auto* pText = sqlite3_column_text(m_pStatement.get(), iColumn);

	if (!pText)
	{
		return {};
	}

	return string(reinterpret_cast<const char*>(pText), sqlite3_column_bytes(m_pStatement.get(), iColumn));
}

int64_t CStatement::Int(int32_t iColumn) const
{
	return sqlite3_column_int64(m_pStatement.get(), iColumn);
}

bool Change(sqlite3* db, const char* sql, initializer_list<Value> values)
{
	CStatement command(db, sql, values);
	command.Next();

	return sqlite3_changes(db) > 0;
}

// 잔고를 읽기 전에 쓰기 권한을 확보해 한 주문의 확인과 차감 사이에 다른 주문이 끼어들지 않게 한다.
CTransaction::CTransaction(sqlite3* pDatabase) : m_pDatabase(pDatabase)
{
	Execute(pDatabase, "BEGIN IMMEDIATE");
}

CTransaction::~CTransaction()
{
	if (m_pDatabase && !sqlite3_get_autocommit(m_pDatabase))
	{
		sqlite3_exec(m_pDatabase, "ROLLBACK", nullptr, nullptr, nullptr);
	}
}

void CTransaction::Commit()
{
	Execute(m_pDatabase, "COMMIT");
	m_pDatabase = nullptr;
}

static string Wallet_Account(const string& owner)
{
	return owner.substr(0, owner.find_first_of(":/"));
}

NS_END

int Default_Job(int slotIndex)
{
	return slotIndex < 3 ? slotIndex : 0;
}

// 이전 판의 물약 GUID에는 하이픈과 대문자가 있다. 원장을 다시 쓰지 않고 기존 기본키로 함께 조회한다.
static string Dashed_Id(const string& id)
{
	if (id.size() != 32)
	{
		return id;
	}

	return id.substr(0, 8) + "-" + id.substr(8, 4) + "-" + id.substr(12, 4) + "-" +
		id.substr(16, 4) + "-" + id.substr(20);
}

void CPlayerStore::CloseDatabase::operator()(sqlite3* db) const
{
	sqlite3_close(db);
}

CPlayerStore::CPlayerStore(const filesystem::path& file, const GAME_CATALOG& Catalog)
	: m_Catalog(Catalog), m_bInMemory(file == ":memory:")
{
	if (file.has_parent_path())
	{
		filesystem::create_directories(file.parent_path());
	}

	const auto name = file.u8string();
	sqlite3* db = nullptr;
	const int result = sqlite3_open_v2(reinterpret_cast<const char*>(name.c_str()), &db,
		SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);

	m_Database.reset(db);
	PlayerSql::Check(db, result);
	Initialize_Schema();
}

CPlayerStore::~CPlayerStore() = default;

// 저장하는 배열은 Shared::STAT 순서다. 장비와 강화, 현재 HP를 적용한 표시값은 저장하지 않는다.
static void Insert_Stats(sqlite3* pDB, const string& strOwner, const Shared::CHARACTER_STATS& Base)
{
	const string strValues = Json(Base.values).dump();

	PlayerSql::Change(pDB, "INSERT INTO character_stats(owner,base_values,epic_mask) VALUES(?,?,?)",
		{strOwner, strValues, Base.epicMask});
}

static Shared::CHARACTER_STATS Load_Stats(sqlite3* pDB, const string& strOwner, uint8_t iJob)
{
	PlayerSql::CStatement Row(pDB, "SELECT base_values,epic_mask FROM character_stats WHERE owner=?", {strOwner});

	if (!Row.Next())
	{
		// 업데이트 전에 만든 캐릭터는 처음 로그인할 때만 추가한다. 기존 가방과 골드는 유지한다.
		const auto Base = Shared::Base_Stats(iJob);

		Insert_Stats(pDB, strOwner, Base);

		return Base;
	}

	Shared::CHARACTER_STATS Base{};
	const auto Values = Json::parse(Row.Text(0));

	if (!Values.is_array() || Values.size() != Base.values.size())
	{
		throw runtime_error("저장된 캐릭터 능력치 개수를 확인하세요.");
	}

	for (size_t i = 0; i < Base.values.size(); ++i)
	{
		const auto& Field = Values.at(i);

		// 양수는 JSON에서 부호 없는 64비트 정수로 읽힐 수 있다. 축소 변환 전에 범위를 확인한다.
		if (!Field.is_number_integer() || (Field.is_number_unsigned() && Field.get<uint64_t>() > INT32_MAX) ||
			Field.get<int64_t>() < INT32_MIN || Field.get<int64_t>() > INT32_MAX)
		{
			throw runtime_error("저장된 캐릭터 능력치 범위를 확인하세요.");
		}

		Base.values[i] = Field.get<int32_t>();
	}

	Base.epicMask = static_cast<uint16_t>(Row.Int(1));

	return Base;
}

Json CPlayerStore::Load(const string& owner, Shared::CHARACTER_STATS* pOutStats)
{
	auto* db = m_Database.get();

	const int slot = stoi(owner.substr(owner.rfind('/') + 1));
	Json profile = {{"created",false},{"name",""},{"slotIndex",slot},{"job",nullptr},{"gold",0},{"sera",0},
		{"equipped",""},{"weapon",""},{"hair",""},{"tree","base"},{"items",Json::object()}};
	PlayerSql::CStatement row(
		db,
		"SELECT name,gold,equipped,weapon,hair,tree,job FROM character WHERE owner=?",
		{owner});

	if (!row.Next() || row.Text(0).empty())
	{
		return profile;
	}

	profile["created"] = true;
	profile["name"] = row.Text(0);
	profile["gold"] = row.Int(1);
	profile["equipped"] = row.Text(2);
	profile["weapon"] = row.Text(3);
	profile["hair"] = row.Text(4);
	profile["tree"] = row.Text(5);
	profile["job"] = row.Int(6);

	PlayerSql::CStatement wallet(db, "SELECT sera FROM wallet WHERE account=?", {PlayerSql::Wallet_Account(owner)});

	profile["sera"] = wallet.Next() ? wallet.Int(0) : PlayerSql::StartingSera;

	PlayerSql::CStatement bag(db, "SELECT item,qty,enhancement FROM bag WHERE owner=?", {owner});

	while (bag.Next())
	{
		profile["items"][bag.Text(0)] = {{"quantity", bag.Int(1)}, {"enhancement", bag.Int(2)}};
	}

	if (pOutStats)
	{
		*pOutStats = Load_Stats(db, owner, profile.at("job").get<uint8_t>());
	}

	return profile;
}

int CPlayerStore::Count_Characters(const string& roster)
{
	PlayerSql::CStatement count(
		m_Database.get(),
		"SELECT count(*) FROM character WHERE owner GLOB ? AND name<>''",
		{roster + "/*"});
	count.Next();

	return static_cast<int>(count.Int(0));
}

static constexpr int32_t StarterPotionCount = 10;

static void Add_Potions(sqlite3* pDB, const string& strOwner, int32_t iCount)
{
	PlayerSql::Change(pDB, "INSERT INTO bag(owner,item,qty,enhancement) VALUES(?,'potion',?,0) "
		"ON CONFLICT(owner,item) DO UPDATE SET qty=bag.qty+excluded.qty", {strOwner, iCount});
}

bool CPlayerStore::Create(const string& owner, const string& name, const string& tree, int job)
{
	const string strWeapon = Shared::Starter_Weapon(job);
	const auto Starter = m_Catalog.Items.find(strWeapon);

	if (Starter == m_Catalog.Items.end() || Starter->second.strKind != "weapon" || Starter->second.iJob != job)
	{
		return false;
	}

	auto* db = m_Database.get();

	PlayerSql::CTransaction Creation(db);

	// IGNORE는 이름 중복을 false로 돌려주고, 슬롯 중복은 비어 있던 구형 행에만 갱신을 허용한다.
	if (!PlayerSql::Change(db, R"sql(
		INSERT OR IGNORE INTO character(owner,name,tree,job,starter_potions_granted)
		SELECT ?,?,?,?,1 WHERE NOT EXISTS(SELECT 1 FROM character WHERE name=? COLLATE NOCASE AND name<>'')
		ON CONFLICT(owner) DO UPDATE SET name=excluded.name,tree=excluded.tree,job=excluded.job,
			starter_potions_granted=1 WHERE character.name=''
	)sql", {owner, name, tree, job, name}))
	{
		return false;
	}

	Insert_Stats(db, owner, Shared::Base_Stats(static_cast<uint8_t>(job)));
	// 체험용 대여 무기는 저장하지 않는다. 캐릭터와 첫 장비, 기본 포션 지급을 한 번에 확정한다.
	Add_Item(owner, strWeapon);
	Add_Potions(db, owner, StarterPotionCount);

	if (!Equip(owner, strWeapon))
	{
		return false;
	}

	Creation.Commit();

	return true;
}

void CPlayerStore::Set_Tree(const string& owner, const string& node)
{
	PlayerSql::Change(m_Database.get(), "UPDATE character SET tree=? WHERE owner=?", {node, owner});
}

Shared::PARADOX_PROGRESS CPlayerStore::Load_Paradox(const Session& Player)
{
	// 옛 DB의 8비트 행은 첫 완료 전까지 그대로 둔다. 새 보조 행이 없고 진도가 있는 계정만 구 규칙이다.
	PlayerSql::CStatement Row(m_Database.get(), R"sql(
		SELECT p.cleared, COALESCE(r.fifth,0), COALESCE(r.last_gate,0), COALESCE(r.legacy_rules,p.cleared<>0)
		FROM paradox p LEFT JOIN paradox_route r USING(realm,account)
		WHERE p.realm=? AND p.account=?)sql", {Player.strServerID, Player.account});

	if (!Row.Next())
	{
		return {};
	}

	Shared::PARADOX_PROGRESS Progress{static_cast<uint8_t>(Row.Int(0)), Row.Int(1) != 0,
		static_cast<uint8_t>(Row.Int(2)), Row.Int(3) != 0};

	PlayerSql::CStatement Gates(m_Database.get(),
		"SELECT gate FROM paradox_individual WHERE realm=? AND account=?", {Player.strServerID, Player.account});

	while (Gates.Next())
	{
		const auto iGate = Gates.Int(0);
		if (iGate < 1 || iGate > Shared::PARADOX_GATE_COUNT)
		{
			throw runtime_error("미궁 개별 관문 저장 번호 오류");
		}

		Progress.individual[(iGate - 1) / 8] |= uint8_t(1u << ((iGate - 1) % 8));
	}

	if (!Shared::Valid_ParadoxProgress(Progress))
	{
		throw runtime_error("미궁 진행도 저장 순서 오류");
	}

	return Progress;
}

bool CPlayerStore::Pay_Paradox(Session& Player, uint8_t iGate)
{
	if (!Shared::Paradox_Page(iGate))
	{
		return false;
	}

	// 담당 월드가 입장 직전에 계정의 완료 상태를 확인한다. 비용은 현재 캐릭터 한 명의 잔액에서만 뺀다.
	auto* pDB = m_Database.get();
	PlayerSql::CTransaction Save(pDB);
	Player.ParadoxProgress = Load_Paradox(Player);
	const auto iCost = Shared::Paradox_EntryCost(iGate, *Player.ParadoxProgress);

	if (iCost && !PlayerSql::Change(pDB, "UPDATE character SET gold=gold-? WHERE owner=? AND gold>=?",
		{iCost, Player.owner, iCost}))
	{
		return false;
	}

	auto Profile = Load(Player.owner);
	Save.Commit();
	Player.profile = move(Profile);
	return true;
}

// 1·2구역의 ID는 화면 순서와 다르다. 앞쪽 빈 층을 채우면 그 뒤 개별 완료도 순차 진도로 합친다.
static Shared::PARADOX_PROGRESS Merge_Paradox(Shared::PARADOX_PROGRESS Progress, uint8_t iGate)
{
	if (Shared::Is_ParadoxCleared(iGate, Progress))
	{
		return Progress;
	}

	Progress.individual[(iGate - 1) / 8] |= uint8_t(1u << ((iGate - 1) % 8));
	for (uint8_t iPage = 1; iPage <= Shared::PARADOX_PAGE_COUNT; ++iPage)
	{
		for (uint8_t iFloor = 1; iFloor <= Shared::PARADOX_FLOOR_COUNT; ++iFloor)
		{
			const auto iID = Shared::Paradox_Id(iPage, iFloor);
			auto& iByte = Progress.individual[(iID - 1) / 8];
			const auto iMask = uint8_t(1u << ((iID - 1) % 8));

			if (!(iByte & iMask) || !Shared::Can_EnterParadox(iID, Progress))
			{
				continue;
			}

			iByte &= uint8_t(~iMask);
			if (iID <= 8)
			{
				Progress.legacy |= iMask;
			}
			else if (iID == 9)
			{
				Progress.fifth = true;
			}
			else
			{
				Progress.last = iID;
			}
		}
	}

	return Progress;
}

Shared::PARADOX_PROGRESS CPlayerStore::Clear_Paradox(const Session& Player, uint8_t iGate, const string& strEvent)
{
	auto* pDB = m_Database.get();

	PlayerSql::CTransaction Save(pDB);

	// 공용 진도와 개인 보상을 함께 커밋한다. 같은 방의 재시도는 관문 검사를 다시 할 필요가 없다.
	// 메모리 DB가 지정 층 입장을 위해 이전 층의 진도만 준비할 때는 승리한 방이 없다.
	if (strEvent.empty() && !Is_InMemory())
	{
		throw invalid_argument("미궁 보상에 방 ID가 필요합니다.");
	}

	if (!strEvent.empty() && !Save_Reward(Player.owner, strEvent, Shared::PARADOX_BOX, 0, {}))
	{
		return Load_Paradox(Player);
	}

	if (!Shared::Paradox_Page(iGate))
	{
		throw invalid_argument("미궁 관문 번호 오류");
	}

	const auto Before = Load_Paradox(Player);
	const auto Progress = Merge_Paradox(Before, iGate);

	PlayerSql::Change(pDB, R"sql(
		INSERT INTO paradox(realm,account,cleared) VALUES(?,?,?)
		ON CONFLICT(realm,account) DO UPDATE SET cleared = cleared | excluded.cleared)sql",
		{Player.strServerID, Player.account, Progress.legacy});
	PlayerSql::Change(pDB, R"sql(
		INSERT INTO paradox_route(realm,account,fifth,last_gate,legacy_rules) VALUES(?,?,?,?,?)
		ON CONFLICT(realm,account) DO UPDATE SET
			fifth = MAX(fifth,excluded.fifth), last_gate = MAX(last_gate,excluded.last_gate))sql",
		{Player.strServerID, Player.account, Progress.fifth ? 1 : 0, Progress.last, Progress.legacyRules ? 1 : 0});

	// 바뀐 개별 관문만 저장한다. 보상이나 진도 저장이 실패하면 같은 거래에서 모두 되돌아간다.
	if (Before.individual != Progress.individual)
	{
		for (uint8_t iID = 1; iID <= Shared::PARADOX_GATE_COUNT; ++iID)
		{
			const auto iByte = (iID - 1) / 8;
			const auto iMask = 1u << ((iID - 1) % 8);
			if ((Before.individual[iByte] ^ Progress.individual[iByte]) & iMask)
			{
				PlayerSql::Change(pDB, Progress.individual[iByte] & iMask ?
					"INSERT INTO paradox_individual(realm,account,gate) VALUES(?,?,?)" :
					"DELETE FROM paradox_individual WHERE realm=? AND account=? AND gate=?",
					{Player.strServerID, Player.account, iID});
			}
		}
	}

	const auto Saved = Load_Paradox(Player);

	Save.Commit();

	return Saved;
}

Json CPlayerStore::Buy(const Session& player, const string& id, const string& item)
{
	auto* db = m_Database.get();

	PlayerSql::CTransaction order(db);
	Json answer = {{"op","receipt"},{"id",id},{"ok",false},{"message","상점 판매 품목이 아닙니다."}};
	const auto& account = player.account;
	const auto& owner = player.owner;

	if (const auto Prior = Find_Receipt(player, id, item, "buy"))
	{
		return *Prior;
	}

	auto itemIt = m_Catalog.Items.find(item);
	const Json profile = Load(owner);
	// 상자를 교환하는 주문도 같은 영수증 번호로 재전송한다. 서버는 지급받을 무기 ID를 입력받지 않는다.
	const bool bOwner = profile.at("created") == true && account == PlayerSql::Wallet_Account(owner);

	if (bOwner && (item == Shared::PARADOX_BOX || item == Shared::VENUS_BOX))
	{
		Try_OpenWeaponBox(owner, profile, item, answer);
	}
	else if (bOwner && itemIt != m_Catalog.Items.end())
	{
		const auto& definition = itemIt->second;

		const int price = definition.iPrice;

		if (price > 0 && (!definition.iJob || profile.at("job") == *definition.iJob))
		{
			const bool useSera = definition.bUseSera;
			bool paid;

			if (useSera)
			{
				PlayerSql::Change(
					db,
					"INSERT OR IGNORE INTO wallet(account,sera) VALUES(?,?)",
					{account, PlayerSql::StartingSera});
				paid = PlayerSql::Change(
					db,
					"UPDATE wallet SET sera=sera-? WHERE account=? AND sera>=?",
					{price, account, price});
			}
			else
			{
				paid = PlayerSql::Change(
					db,
					"UPDATE character SET gold=gold-? WHERE owner=? AND gold>=?",
					{price, owner, price});
			}

			if (paid)
			{
				Add_Item(owner, item);
				answer["ok"] = true;
				answer["message"] = definition.strName + " 구매 완료 (−" +
					to_string(price) + (useSera ? " 세라)" : " G)");
			}
			else
			{
				answer["message"] = useSera ? "세라가 부족합니다." : "골드가 부족합니다.";
			}
		}
	}

	Save_Receipt(player, id, item, "buy", answer);
	order.Commit();

	return answer;
}

Json CPlayerStore::Enhance(const Session& Player, const string& strID, const string& strItem)
{
	// 등급·골드 조회부터 결과 영수증까지 같은 트랜잭션이다. SQL 실패는 CTransaction이 모두 취소한다.
	PlayerSql::CTransaction Order(m_Database.get());

	if (const auto Prior = Find_Receipt(Player, strID, strItem, "enhance"))
	{
		return *Prior;
	}

	Json Answer{{"op","receipt"}, {"id",strID}, {"ok",false}, {"message","강화할 수 없는 무기입니다."}};

	Try_Enhance(Player, strItem, Answer);
	Save_Receipt(Player, strID, strItem, "enhance", Answer);
	Order.Commit();

	return Answer;
}

bool CPlayerStore::Equip(const string& owner, const string& item)
{
	// 가방 수량은 장착 상태와 독립적이다. 늦게 도착한 해제 요청이 새 장비를 벗기지 못하게 한다.
	struct SLOT
	{
		string_view Prefix;
		string_view Kind;
		const char* pQuery;
	};
	static constexpr SLOT Slots[]{
		{Shared::UNEQUIP_WEAPON, "weapon", "UPDATE character SET weapon='' WHERE owner=? AND weapon=?"},
		{Shared::UNEQUIP_ACCESSORY, "accessory", "UPDATE character SET equipped='' WHERE owner=? AND equipped=?"},
		{Shared::UNEQUIP_HAIR, "hair", "UPDATE character SET hair='' WHERE owner=? AND hair=?"}};

	for (const auto& Slot : Slots)
	{
		if (!item.starts_with(Slot.Prefix))
		{
			continue;
		}

		const string strItem = item.substr(Slot.Prefix.size());
		const auto Found = m_Catalog.Items.find(strItem);
		return Found != m_Catalog.Items.end() && Found->second.strKind == Slot.Kind &&
			PlayerSql::Change(m_Database.get(), Slot.pQuery, {owner, strItem});
	}

	if (item.starts_with("dragon:"))
	{
		// 기본 지급 11부위는 거래 가능한 가방과 분리한다. 서버가 확인한 한 비트만 바꾼다.
		for (size_t i = 0; i < Shared::EPIC_COUNT; ++i)
		{
			if (item == "dragon:" + to_string(i))
			{
				const int64_t iBit = int64_t{1} << i;

				return PlayerSql::Change(m_Database.get(), R"sql(
					UPDATE character_stats SET epic_mask = CASE WHEN (epic_mask & ?1) = 0
						THEN epic_mask + ?1 ELSE epic_mask - ?1 END WHERE owner = ?2
				)sql", {iBit, owner});
			}
		}

		return false;
	}

	const auto it = m_Catalog.Items.find(item);

	if (it == m_Catalog.Items.end() || it->second.strKind == "potion")
	{
		return false;
	}

	const auto& kind = it->second.strKind;

	const string column = kind == "weapon" ? "weapon" : kind == "hair" ? "hair" : "equipped";
	const string sql = "UPDATE character SET " + column + "=? WHERE owner=? AND (job=? OR ?='equipped') "
		"AND EXISTS(SELECT 1 FROM bag WHERE owner=? AND item=?)";

	return PlayerSql::Change(
		m_Database.get(),
		sql.c_str(),
		{item, owner, it->second.iJob.value_or(-1), column, owner, item});
}

// 시전 순간의 저장된 장비를 읽는다. 가방 수량과 관계없이 착용한 무기 한 개의 최종 단계만 반영한다.
int32_t CPlayerStore::Get_EquipmentPower(const Json& Profile, Shared::WEAPON_INFO* pInfo) const
{
	if (pInfo)
	{
		*pInfo = {};
	}

	const auto Accessory = m_Catalog.Items.find(Profile.at("equipped").get_ref<const string&>());
	int32_t iPower = Accessory != m_Catalog.Items.end() && Accessory->second.strKind == "accessory"
		? Accessory->second.iPower : 0;
	const auto& strWeapon = Profile.at("weapon").get_ref<const string&>();

	const auto Weapon = m_Catalog.Items.find(strWeapon);
	const auto& Items = Profile.at("items");

	if (Weapon == m_Catalog.Items.end() || Weapon->second.strKind != "weapon" ||
		!Weapon->second.iJob || Profile.at("job") != *Weapon->second.iJob || !Items.contains(strWeapon))
	{
		return iPower;
	}

	iPower += Weapon->second.iPower;

	const size_t iLevel = Items.at(strWeapon).at("enhancement").get<size_t>();

	if (pInfo)
	{
		*pInfo = Shared::Weapon_Info(strWeapon, static_cast<int32_t>(iLevel));
	}

	if (iLevel > 0 && !m_Catalog.Enhancement.empty())
	{
		// 운영 중 게시본의 상한을 낮춰도 원래 등급은 저장해 두고 정의가 있는 단계까지만 적용한다.
		iPower += m_Catalog.Enhancement.at(min(iLevel, m_Catalog.Enhancement.size()) - 1).iPower;
	}

	return iPower;
}

void CPlayerStore::Try_OpenWeaponBox(const string& strOwner, const Json& Profile, const string& strBox, Json& Answer)
{
	const auto iJob = Profile.at("job").get<int32_t>();
	const string strName = strBox == Shared::PARADOX_BOX ? "미궁 레전더리 무기 상자" : "베누스 에픽 무기 상자";

	Answer["message"] = strName + "가 없습니다.";

	if (!Profile.at("items").contains(strBox))
	{
		return;
	}

	Answer["message"] = "직업 무기 정보를 확인할 수 없어 상자를 보존했습니다.";

	const auto Weapon = m_Catalog.Items.find(Shared::Box_Weapon(strBox, iJob));

	if (Weapon == m_Catalog.Items.end() || Weapon->second.strKind != "weapon" || Weapon->second.iJob != iJob)
	{
		return;
	}

	// 호출자가 시작한 주문 안에서만 차감한다. 지급이나 영수증 저장 실패 시 상자도 돌아온다.
	Take_Item(strOwner, strBox);
	Add_Item(strOwner, Weapon->first);
	Answer["ok"] = true;
	Answer["message"] = strName + " 개봉 · " + Weapon->second.strName;
}

void CPlayerStore::Add_Item(const string& owner, const string& item)
{
	// 상점 구매와 보스 보상은 항상 기본 한 개다. 교환·경매 취소와 같은 경로로 넣어 기존 강화품을 보존한다.
	Give_Item(owner, item, 0);
}

// 동일 계정에서 한 번호는 캐릭터·아이템·작업 하나만 가리킨다. 응답을 잃고 같은 요청을 다시 보낸 경우
// 첫 결과 그대로 돌려줘야 두 번째 결제나 실패한 강화의 재추첨이 일어나지 않는다.
optional<Json> CPlayerStore::Find_Receipt(const Session& Player, const string& strID,
	const string& strItem, const string& strAction)
{
	const auto strDashed = Dashed_Id(strID);
	PlayerSql::CStatement Prior(m_Database.get(),
		"SELECT item,owner,action,result FROM receipt WHERE account=? AND id IN (?,upper(?),?,upper(?))",
		{Player.account, strID, strID, strDashed, strDashed});

	if (!Prior.Next())
	{
		return nullopt;
	}

	if (Prior.Text(0) != strItem || Prior.Text(1) != Player.owner || Prior.Text(2) != strAction)
	{
		return Json{{"op","receipt"}, {"id",strID}, {"ok",false}, {"message","이미 다른 주문에 사용한 번호입니다."}};
	}

	return Json::parse(Prior.Text(3));
}

void CPlayerStore::Save_Receipt(const Session& Player, const string& strID, const string& strItem,
	const string& strAction, const Json& Answer)
{
	PlayerSql::Change(m_Database.get(), "INSERT INTO receipt(account,id,owner,item,action,result) VALUES(?,?,?,?,?,?)",
		{Player.account, strID, Player.owner, strItem, strAction, Answer.dump()});
}

void CPlayerStore::Try_Enhance(const Session& Player, const string& strItem, Json& Answer)
{
	// 판단 1. 요청은 ID만 지정한다. 보유 여부와 등급은 저장소, 직업·비용·확률은 서버 정의로 확인한다.
	const auto Item = m_Catalog.Items.find(strItem);

	if (Item == m_Catalog.Items.end() || Item->second.strKind != "weapon" ||
		Player.account != PlayerSql::Wallet_Account(Player.owner))
	{
		return;
	}

	auto* pDB = m_Database.get();

	// 판매 중인 무기는 취소 시 가방으로 돌아온다. 그 사이 중복 강화품이 생기지 않게 동일 품목의 강화는 보류한다.
	if (PlayerSql::CStatement(pDB, "SELECT 1 FROM auction WHERE owner=? AND item=?", {Player.owner, strItem}).Next())
	{
		Answer["message"] = "같은 무기를 판매 중입니다. 등록을 취소한 뒤 강화하세요.";
		return;
	}

	size_t iLevel{};

	{
		PlayerSql::CStatement Weapon(pDB, "SELECT bag.enhancement FROM bag JOIN character USING(owner) "
			"WHERE owner=? AND item=? AND job=? AND name<>''", {Player.owner, strItem, *Item->second.iJob});

		if (!Weapon.Next())
		{
			Answer["message"] = "가방에서 현재 직업의 무기를 선택하세요.";
			return;
		}

		iLevel = static_cast<size_t>(Weapon.Int(0));
	}

	if (iLevel >= m_Catalog.Enhancement.size())
	{
		Answer["message"] = "더 이상 강화할 수 없습니다.";
		return;
	}

	// 판단 2. 잔액 부족은 추첨 전에 거절한다. 유효한 시도는 실패해도 비용을 지불하고 단계는 보존한다.
	const auto& Step = m_Catalog.Enhancement.at(iLevel);

	if (!PlayerSql::Change(pDB, "UPDATE character SET gold=gold-? WHERE owner=? AND gold>=?",
		{Step.iCost, Player.owner, Step.iCost}))
	{
		Answer["message"] = "강화에 필요한 골드가 부족합니다.";
		return;
	}

	const bool bSuccess = uniform_int_distribution<int32_t>(1, 10000)(m_Random) <= Step.iChance;

	if (bSuccess)
	{
		if (!PlayerSql::Change(
			pDB,
			"UPDATE bag SET enhancement=enhancement+1 WHERE owner=? AND item=?",
			{Player.owner, strItem}))
		{
			throw runtime_error("강화할 장비를 갱신하지 못했습니다.");
		}

		++iLevel;
	}

	Answer["ok"] = bSuccess;
	Answer["message"] = Item->second.strName + (bSuccess ? " 강화 성공 +" : " 강화 실패 · 단계 유지 +") +
		to_string(iLevel) + " (−" + to_string(Step.iCost) + " G)";
}

bool CPlayerStore::Use_Potion(const string& owner, const string& id)
{
	auto* db = m_Database.get();

	PlayerSql::CTransaction use(db);
	const auto dashed = Dashed_Id(id);
	PlayerSql::CStatement prior(db, "SELECT 1 FROM potion_use WHERE owner=? AND request IN (?,upper(?),?,upper(?))",
		{owner, id, id, dashed, dashed});

	if (prior.Next())
	{
		return false;
	}

	// 마지막 한 개는 행을 지워 bag.qty>0을 지킨다. 수량과 사용 원장을 같은 트랜잭션에 넣는다.
	if (!PlayerSql::Change(db, "DELETE FROM bag WHERE owner=? AND item='potion' AND qty=1", {owner}) &&
		!PlayerSql::Change(db, "UPDATE bag SET qty=qty-1 WHERE owner=? AND item='potion' AND qty>1", {owner}))
	{
		return false;
	}

	PlayerSql::Change(db, "INSERT INTO potion_use(owner,request) VALUES(?,?)", {owner, id});
	use.Commit();

	return true;
}

bool CPlayerStore::Collect(const string& strOwner, const string& strEvent,
	const string& strItem, int64_t iGold, const string& strMaterial)
{
	auto* db = m_Database.get();

	PlayerSql::CTransaction pickup(db);
	const bool added = Save_Reward(strOwner, strEvent, strItem, iGold, strMaterial);

	pickup.Commit();

	return added;
}

bool CPlayerStore::Save_Reward(const string& strOwner, const string& strEvent,
	const string& strItem, int64_t iGold, const string& strMaterial)
{
	auto* db = m_Database.get();

	// 같은 이벤트를 재시도할 때만 중복으로 취급한다. 예외가 난 가방과 골드는 원장과 함께 되돌린다.
	const bool added = PlayerSql::Change(db, "INSERT INTO reward(owner,event,item,amount) VALUES(?,?,?,?) "
		"ON CONFLICT(owner,event) DO NOTHING", {strOwner, strEvent, strItem, iGold});

	if (added)
	{
		Add_Item(strOwner, strItem);

		if (!strMaterial.empty())
		{
			// 최종 보상은 전부 같은 거래에 넣는다. 하나라도 실패하면 상자와 원장도 되돌린다.
			PlayerSql::Change(db, "INSERT INTO reward(owner,event,item,amount) VALUES(?,?,?,0)",
				{strOwner, "material." + strEvent, strMaterial});
			Add_Item(strOwner, strMaterial);
		}

		const int32_t iPotions = strItem == Shared::PARADOX_BOX ? Shared::PARADOX_POTIONS :
			strItem == Shared::VENUS_BOX ? Shared::VENUS_POTIONS : 0;

		if (iPotions)
		{
			Add_Potions(db, strOwner, iPotions);
		}

		PlayerSql::Change(db, "UPDATE character SET gold=gold+? WHERE owner=?", {iGold, strOwner});
	}

	return added;
}

string CPlayerStore::Draw_Weapon(const string& strBoss, int32_t iJob)
{
	const auto& Pool = m_Catalog.BossRewards.at(strBoss).at(iJob);

	// 합계가 10000일 필요는 없다. 각 무기 구간의 길이가 가중치이므로 확률은 weight / 직업별 합계다.
	int64_t iTicket = uniform_int_distribution<int64_t>(1, Pool.iTotalWeight)(m_Random);

	for (const auto& Weapon : Pool.Weapons)
	{
		if (iTicket <= Weapon.iWeight)
		{
			return Weapon.strItem;
		}

		iTicket -= Weapon.iWeight;
	}

	throw logic_error("보상 무기 가중치 합계가 맞지 않습니다.");
}

// 메모리 DB의 연습 캐릭터만 대상으로 한다. 골드는 선택 슬롯, 세라는 계정 지갑에 함께 반영한다.
bool CPlayerStore::Grant_PracticeCurrency(const string& strOwner, int32_t iGold, int32_t iSera)
{
	if (!m_bInMemory || iGold < 0 || iSera < 0 || (iGold == 0 && iSera == 0))
	{
		return false;
	}

	auto* pDB = m_Database.get();

	PlayerSql::CTransaction Grant(pDB);

	if (!PlayerSql::Change(pDB, "UPDATE character SET gold=gold+? WHERE owner=? AND name<>'' AND gold<=?",
		{iGold, strOwner, INT64_MAX - iGold}))
	{
		return false;
	}

	if (iSera > 0)
	{
		const auto strAccount = PlayerSql::Wallet_Account(strOwner);

		PlayerSql::Change(
			pDB,
			"INSERT OR IGNORE INTO wallet(account,sera) VALUES(?,?)",
			{strAccount, PlayerSql::StartingSera});

		if (!PlayerSql::Change(pDB, "UPDATE wallet SET sera=sera+? WHERE account=? AND sera<=?",
			{iSera, strAccount, INT64_MAX - iSera}))
		{
			return false;
		}
	}

	Grant.Commit();

	return true;
}

void CPlayerStore::Initialize_Schema()
{
	auto* db = m_Database.get();

	PlayerSql::Execute(
		db,
		"PRAGMA busy_timeout=200; PRAGMA foreign_keys=ON; PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL;");

	PlayerSql::CTransaction migration(db);

	PlayerSql::Execute(db, R"sql(
		CREATE TABLE IF NOT EXISTS paradox (
			realm TEXT NOT NULL, account TEXT NOT NULL, cleared INTEGER NOT NULL CHECK(cleared BETWEEN 0 AND 255),
			PRIMARY KEY(realm,account)) STRICT;
		CREATE TABLE IF NOT EXISTS paradox_route (
			realm TEXT NOT NULL, account TEXT NOT NULL,
			fifth INTEGER NOT NULL CHECK(fifth IN (0,1)),
			last_gate INTEGER NOT NULL CHECK(last_gate = 0 OR last_gate BETWEEN 10 AND 250),
			legacy_rules INTEGER NOT NULL CHECK(legacy_rules IN (0,1)),
			PRIMARY KEY(realm,account),
			FOREIGN KEY(realm,account) REFERENCES paradox(realm,account) ON DELETE CASCADE) STRICT;
		CREATE TABLE IF NOT EXISTS paradox_individual (
			realm TEXT NOT NULL, account TEXT NOT NULL, gate INTEGER NOT NULL CHECK(gate BETWEEN 1 AND 250),
			PRIMARY KEY(realm,account,gate),
			FOREIGN KEY(realm,account) REFERENCES paradox(realm,account) ON DELETE CASCADE) STRICT;
		CREATE TABLE IF NOT EXISTS character (
			owner TEXT PRIMARY KEY, gold INTEGER NOT NULL DEFAULT 500 CHECK(gold>=0),
			equipped TEXT NOT NULL DEFAULT '', tree TEXT NOT NULL DEFAULT 'base',
			job INTEGER NOT NULL DEFAULT 0 CHECK(job BETWEEN 0 AND 2)) STRICT;
		CREATE TABLE IF NOT EXISTS character_stats (
			owner TEXT PRIMARY KEY REFERENCES character(owner) ON DELETE CASCADE,
			base_values TEXT NOT NULL, epic_mask INTEGER NOT NULL CHECK(epic_mask BETWEEN 0 AND 2047)) STRICT;
		CREATE TABLE IF NOT EXISTS wallet (account TEXT PRIMARY KEY, sera INTEGER NOT NULL CHECK(sera>=0)) STRICT;
		CREATE TABLE IF NOT EXISTS bag (owner TEXT REFERENCES character(owner), item TEXT NOT NULL,
			qty INTEGER NOT NULL CHECK(qty>0), enhancement INTEGER NOT NULL DEFAULT 0 CHECK(enhancement BETWEEN 0 AND 255),
			PRIMARY KEY(owner,item)) STRICT;
		CREATE TABLE IF NOT EXISTS receipt (account TEXT, id TEXT, owner TEXT NOT NULL, item TEXT NOT NULL,
			result TEXT NOT NULL, action TEXT NOT NULL DEFAULT 'buy', PRIMARY KEY(account,id)) STRICT;
		CREATE TABLE IF NOT EXISTS potion_use (owner TEXT NOT NULL REFERENCES character(owner),
			request TEXT NOT NULL, PRIMARY KEY(owner,request)) STRICT;
		CREATE TABLE IF NOT EXISTS reward (owner TEXT REFERENCES character(owner), event TEXT,
			item TEXT NOT NULL, amount INTEGER NOT NULL, PRIMARY KEY(owner,event)) STRICT;
		CREATE TABLE IF NOT EXISTS auction (
			listing INTEGER PRIMARY KEY AUTOINCREMENT, server TEXT NOT NULL,
			owner TEXT NOT NULL REFERENCES character(owner), item TEXT NOT NULL,
			enhancement INTEGER NOT NULL CHECK(enhancement BETWEEN 0 AND 255),
			price INTEGER NOT NULL CHECK(price BETWEEN 1 AND 100000000)) STRICT;
		CREATE INDEX IF NOT EXISTS ix_auction_server ON auction(server,listing);
		CREATE INDEX IF NOT EXISTS ix_auction_owner ON auction(owner,item);
	)sql");

	// 무기 한 종류에 강화품은 최대 한 개다. 예를 들어 qty=3, enhancement=5는 +5 한 개와 기본 두 개다.
	// 구형 가방의 무기는 모두 기본으로 승계한다. 기존 영수증은 구매로 구분해 강화와 중복되지 않게 한다.
	if (!PlayerSql::CStatement(db, "SELECT 1 FROM pragma_table_info('bag') WHERE name='enhancement'").Next())
	{
		PlayerSql::Execute(
			db,
			"ALTER TABLE bag ADD COLUMN enhancement INTEGER NOT NULL DEFAULT 0 CHECK(enhancement BETWEEN 0 AND 255)");
	}

	if (!PlayerSql::CStatement(db, "SELECT 1 FROM pragma_table_info('receipt') WHERE name='action'").Next())
	{
		PlayerSql::Execute(db, "ALTER TABLE receipt ADD COLUMN action TEXT NOT NULL DEFAULT 'buy'");
	}

	set<string> columns;

	{
		PlayerSql::CStatement table(db, "PRAGMA table_info(character)");

		while (table.Next())
		{
			columns.insert(table.Text(1));
		}
	}

	if (!columns.contains("weapon"))
	{
		PlayerSql::Execute(db, "ALTER TABLE character ADD COLUMN weapon TEXT NOT NULL DEFAULT ''");
	}

	if (!columns.contains("hair"))
	{
		PlayerSql::Execute(db, "ALTER TABLE character ADD COLUMN hair TEXT NOT NULL DEFAULT ''");
	}

	if (!columns.contains("tree"))
	{
		PlayerSql::Execute(db, "ALTER TABLE character ADD COLUMN tree TEXT NOT NULL DEFAULT 'base'");
	}

	// 초기 버전은 미리보기만 해도 빈 행을 만들었다. 장비·경제 이력이 있는 행만 이름 있는 슬롯으로 승계한다.
	if (!columns.contains("name"))
	{
		PlayerSql::Execute(db, R"sql(
			ALTER TABLE character ADD COLUMN name TEXT NOT NULL DEFAULT '';
			UPDATE character SET name='모험가'||replace(owner,'/','슬롯')
				WHERE gold<>500 OR equipped<>'' OR tree<>'base'
				OR EXISTS(SELECT 1 FROM bag WHERE bag.owner=character.owner)
				OR EXISTS(SELECT 1 FROM reward WHERE reward.owner=character.owner)
				OR EXISTS(SELECT 1 FROM receipt WHERE receipt.owner=character.owner);
		)sql");
	}

	PlayerSql::Execute(
		db,
		"CREATE UNIQUE INDEX IF NOT EXISTS uq_character_name ON character(name COLLATE NOCASE) WHERE name<>''");

	if (!columns.contains("job"))
	{
		PlayerSql::Execute(db, R"sql(
			ALTER TABLE character ADD COLUMN job INTEGER NOT NULL DEFAULT 0 CHECK(job BETWEEN 0 AND 2);
			UPDATE character SET job=CASE substr(owner,instr(owner,'/')+1) WHEN '1' THEN 1 WHEN '2' THEN 2 ELSE 0 END;
		)sql");
	}

	if (!columns.contains("starter_potions_granted"))
	{
		PlayerSql::Execute(db, "ALTER TABLE character ADD COLUMN starter_potions_granted "
			"INTEGER NOT NULL DEFAULT 0 CHECK(starter_potions_granted IN (0,1))");
	}

	// 구버전의 실제 캐릭터만 한 번 보충한다. 소비·거래로 수량이 0이 되어도 지급 기록은 남는다.
	PlayerSql::Change(db, R"sql(
		INSERT INTO bag(owner,item,qty,enhancement)
		SELECT owner,'potion',?,0 FROM character WHERE name<>'' AND starter_potions_granted=0
		ON CONFLICT(owner,item) DO UPDATE SET qty=bag.qty+excluded.qty
	)sql", {StarterPotionCount});
	PlayerSql::Execute(db, "UPDATE character SET starter_potions_granted=1 WHERE name<>'' AND starter_potions_granted=0");

	migration.Commit();
}

bool CPlayerStore::Is_InMemory() const
{
	return m_bInMemory;
}

NS_END
