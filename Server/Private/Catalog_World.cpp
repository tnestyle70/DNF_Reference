#include "CatalogReader.h"
#include "Navigation.h"

NS_BEGIN(Server::CatalogReader)

static void Read_Items(const Json& Rows, GAME_CATALOG& Catalog)
{
	static const regex ItemID("[a-z][a-z0-9_]{0,31}");

	if (!Rows.is_array())
	{
		Reject("items", "아이템 목록은 배열이어야 합니다.");
	}

	for (size_t i = 0; i < Rows.size(); ++i)
	{
		const auto& Row = Rows.at(i);

		const auto strPath = "items[" + to_string(i) + "]";
		const auto strID = Read_Text(Row, "id", strPath);

		if (!regex_match(strID, ItemID))
		{
			Reject(strPath + ".id", "소문자로 시작하고 소문자·숫자·밑줄만 32자까지 허용합니다.");
		}

		ITEM_DATA Item;
		Item.strName = Read_Text(Row, "name", strPath);
		Item.strKind = Row.contains("kind") ? Read_Text(Row, "kind", strPath) : "accessory";
		Item.iPower = Read_Integer(Row, "power", strPath, {0});
		Item.bUseSera = Item.strKind == "hair";

		// 구형 헤어에는 결제 통화가 없었다. 구형 가격을 골드로 잘못 차감하지 않도록 정가와 통화를 함께 복원한다.
		if (Item.bUseSera && !Row.contains("currency"))
		{
			Item.iPrice = 6200;
		}
		else
		{
			const auto Currency = Row.value("currency", Json(nullptr));

			if (Item.bUseSera && Currency != "sera")
			{
				Reject(strPath + ".currency", "헤어는 sera로 결제합니다.");
			}

			if (!Item.bUseSera && !Currency.is_null() && Currency != "gold")
			{
				Reject(strPath + ".currency", "헤어 외 아이템은 gold로 결제합니다.");
			}

			Item.iPrice = Read_Integer(Row, "price", strPath, {0});
		}

		if (Item.strKind == "weapon")
		{
			Item.iJob = Read_Integer(Row, "job", strPath, {0, 2});

			const auto strShop = Read_Text(Row, "shop", strPath);

			if ((Item.iPrice > 0 && strShop != "arms") || (Item.iPrice == 0 && strShop != "loot"))
			{
				Reject(strPath + ".shop", "상점 무기는 arms와 양수 가격, 전리품 무기는 loot와 0 가격을 사용하세요.");
			}
		}
		else if (Item.strKind == "hair")
		{
			Item.iJob = 0;
		}

		if (!Catalog.Items.emplace(strID, move(Item)).second)
		{
			Reject(strPath + ".id", strID + " 아이템 ID가 중복됩니다.");
		}
	}
}

static void Read_Enhancement(const Json& Rows, GAME_CATALOG& Catalog)
{
	// 단계는 가방 한 행과 패킷의 uint8_t에 함께 저장된다. 저장 가능한 최댓값을 넘는 게시본은 받지 않는다.
	if (!Rows.is_array() || Rows.empty() || Rows.size() > UINT8_MAX)
	{
		Reject("enhancement", "강화 단계를 1~255개 순서대로 입력하세요.");
	}

	for (size_t i = 0; i < Rows.size(); ++i)
	{
		const auto& Row = Rows.at(i);

		const auto strPath = "enhancement[" + to_string(i) + "]";
		ENHANCEMENT_STEP Step;
		Step.iCost = Read_Integer(Row, "cost", strPath, {});
		Step.iChance = Read_Integer(Row, "chance", strPath, {0, 10000});
		Step.iPower = Read_Integer(Row, "power", strPath, {0});

		if (!Catalog.Enhancement.empty() && Step.iPower < Catalog.Enhancement.back().iPower)
		{
			Reject(strPath + ".power", "강화 후 누적 공격력이 이전 단계보다 낮습니다.");
		}

		Catalog.Enhancement.push_back(Step);
	}
}

static void Read_BossRewards(const Json& Tables, GAME_CATALOG& Catalog)
{
	for (const string strBoss : {"michaela", "venus"})
	{
		const auto& Rows = Require_Field(Tables, strBoss, "bossRewards");

		const auto strList = "bossRewards." + strBoss;

		if (!Rows.is_array())
		{
			Reject(strList, "보상 후보를 배열에 넣으세요.");
		}

		set<string> Items;
		auto& Pools = Catalog.BossRewards[strBoss];

		for (size_t i = 0; i < Rows.size(); ++i)
		{
			const auto& Row = Rows.at(i);

			const auto strPath = strList + "[" + to_string(i) + "]";
			const auto strItem = Read_Text(Row, "item", strPath);
			const auto Item = Catalog.Items.find(strItem);

			if (Item == Catalog.Items.end() || Item->second.strKind != "weapon")
			{
				Reject(strPath + ".item", "items에 등록한 무기만 추첨할 수 있습니다.");
			}

			if (!Items.insert(strItem).second)
			{
				Reject(strPath + ".item", "같은 보스의 중복 무기는 한 행에 가중치를 합쳐 주세요.");
			}

			const auto iWeight = Read_Integer(Row, "weight", strPath, {});
			auto& Pool = Pools.at(*Item->second.iJob);
			Pool.Weapons.push_back({strItem, iWeight});
			Pool.iTotalWeight += iWeight;
		}

		// 직업 하나라도 후보가 없으면 해당 캐릭터만 클리어 순간 추첨할 수 없다.
		for (size_t iJob = 0; iJob < Pools.size(); ++iJob)
		{
			if (Pools[iJob].Weapons.empty())
			{
				Reject(strList, "직업 " + to_string(iJob) + "의 보상 무기가 필요합니다.");
			}
		}
	}
}

static void Read_Monsters(const Json& Rows, GAME_CATALOG& Catalog)
{
	for (const string strKind : {"crab", "wisp", "warden"})
	{
		const auto& Row = Require_Field(Rows, strKind, "monsters");

		const auto strPath = "monsters." + strKind;
		MONSTER_DATA Monster;
		Monster.iMaxHP = Read_Integer(Row, "hp", strPath, {});
		Monster.iDamage = Read_Integer(Row, "damage", strPath, {});
		Monster.iGold = Read_Integer(Row, "reward", strPath, {0});
		Monster.strDropID = Read_Text(Row, "drop", strPath);

		if (!Catalog.Items.contains(Monster.strDropID))
		{
			Reject(strPath + ".drop", "보상 " + Monster.strDropID + "이 items에 없습니다.");
		}

		Catalog.Monsters.emplace(strKind, move(Monster));
	}
}

static vector<MONSTER_SPAWN> Read_Spawns(const string& strMap, const Json& Rows, const GAME_CATALOG& Catalog)
{
	// 시작점과 배치가 각각 빈 칸이어도 벽에 막혀 서로 갈 수 없으면 방을 끝낼 수 없다.
	// 실제 몬스터가 쓸 길 찾기로 게시 단계에서 도달 가능 여부까지 검증한다.
	const MapCell Start{3, 6};
	CNavigation Navigation;
	Navigation.Load(Catalog.RowsByMap.at(strMap));

	if (!Navigation.Walkable(Start))
	{
		Reject("maps." + strMap + ".rows[6]", "시작 칸 (3, 6)은 비워 두세요.");
	}

	const auto strList = "maps." + strMap + ".spawns";

	if (!Rows.is_array() || Rows.size() > 64)
	{
		Reject(strList, "몬스터 배치를 최대 64개까지 배열에 넣으세요.");
	}

	if ((strMap == "dock") != Rows.empty())
	{
		Reject(strList, "마을은 비워 두고 전투 맵은 적을 한 명 이상 배치하세요.");
	}

	vector<MONSTER_SPAWN> Spawns;
	set<pair<int, int>> Cells;
	int32_t iWardens = 0;

	for (size_t i = 0; i < Rows.size(); ++i)
	{
		const auto& Row = Rows.at(i);

		const auto strPath = strList + "[" + to_string(i) + "]";
		MONSTER_SPAWN Spawn;
		Spawn.strKind = Read_Text(Row, "kind", strPath);

		if (!Catalog.Monsters.contains(Spawn.strKind))
		{
			Reject(strPath + ".kind", Spawn.strKind + " 몬스터가 등록되어 있지 않습니다.");
		}

		Spawn.iX = Read_Integer(Row, "x", strPath, {0, Shared::g_iMapWidth - 1});
		Spawn.iY = Read_Integer(Row, "y", strPath, {0, Shared::g_iMapHeight - 1});

		if (!Cells.emplace(Spawn.iX, Spawn.iY).second)
		{
			Reject(strPath, "다른 몬스터와 위치가 겹칩니다.");
		}

		if (!Navigation.Next(Start, {Spawn.iX, Spawn.iY}))
		{
			Reject(strPath, "시작 칸에서 몬스터까지 이동할 수 없습니다.");
		}

		if (Spawn.strKind == "warden")
		{
			++iWardens;
		}

		Spawns.push_back(move(Spawn));
	}

	if (strMap == "vault" && iWardens != 1)
	{
		Reject(strList, "보스 방에는 warden을 한 명만 배치하세요.");
	}

	return Spawns;
}

void Read_World(const Json& Data, GAME_CATALOG& OutCatalog)
{
	// 뒤에서 참조할 정의를 먼저 읽는다. 보상은 아이템을, 배치는 몬스터와 통행 가능한 지형을 참조한다.
	Read_Items(Require_Field(Data, "items", ""), OutCatalog);
	Read_Enhancement(Require_Field(Data, "enhancement", ""), OutCatalog);
	Read_BossRewards(Require_Field(Data, "bossRewards", ""), OutCatalog);
	Read_Monsters(Require_Field(Data, "monsters", ""), OutCatalog);
	const auto& Maps = Require_Field(Data, "maps", "");

	OutCatalog.RowsByMap = Shared::Read_MapRows(Maps);

	// 실제 전환 코드가 이 네 맵을 이름으로 찾는다. 누락된 맵은 첫 입장 전에 거절한다.
	for (const string strMap : {"dock", "reef", "ruins", "vault"})
	{
		const auto& Map = Require_Field(Maps, strMap, "maps");
		const auto& Spawns = Require_Field(Map, "spawns", "maps." + strMap);

		OutCatalog.SpawnsByMap.emplace(strMap, Read_Spawns(strMap, Spawns, OutCatalog));
	}
}

NS_END
