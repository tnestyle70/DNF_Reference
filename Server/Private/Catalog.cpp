#include "Catalog.h"
#include "CatalogReader.h"

NS_BEGIN(Server::CatalogReader)

static PATTERN_TARGET Read_Target(const Json& Row, const string& strPath)
{
	const auto strTarget = Read_Text(Row, "target", strPath);

	if (strTarget == "all")
	{
		return PATTERN_TARGET::ALL_LIVING;
	}

	if (strTarget == "first")
	{
		return PATTERN_TARGET::FIRST_LIVING;
	}

	Reject(strPath + ".target", "전조 중심을 남길 대상은 all 또는 first입니다.");
}

static string Read_PatternEffect(const Json& Row, const string& strKey,
	const string& strPath, const string& strDefaultEffectID)
{
	// 구형 문서는 두 효과 중 한쪽만 생략할 수도 있다. 빠진 키에만 해당 단계의 기본값을 쓴다.
	// 명시한 값이 빈 문자열이나 오타로 형식이 깨진 경우에는 수정할 경로를 보여 주고 로딩을 중단한다.
	if (!Row.contains(strKey))
	{
		return strDefaultEffectID;
	}

	return Read_AssetID(Row, strKey, strPath);
}

static BOSS_PATTERN Read_Pattern(const Json& Row, const string& strPath, int32_t iPeriodTicks)
{
	static const regex PatternID("[a-z0-9_-]{1,32}");
	BOSS_PATTERN Pattern;
	Pattern.strID = Read_Text(Row, "id", strPath);

	if (!regex_match(Pattern.strID, PatternID))
	{
		Reject(strPath + ".id", "소문자·숫자·밑줄·하이픈으로 1~32자의 패턴 ID를 작성하세요.");
	}

	// 이름이 없던 구형 문서도 패턴 ID로 식별할 수 있다. 표시 이름은 발생 ID에 넣지 않는다.
	Pattern.strName = Row.contains("name") ? Read_Text(Row, "name", strPath) : Pattern.strID;

	// 밀려오는 파문은 150틱 주기의 15틱에 시작한다. 38틱을 기다린 뒤 53틱부터 판정한다.
	// 판정이 다음 주기의 0틱으로 넘어가면 이번 회차 안에 끝낸다는 게시 계약을 지킬 수 없다.
	Pattern.iStartTick = Read_Integer(Row, "at", strPath, {0, iPeriodTicks - 1});
	Pattern.iWindupTicks = Read_Integer(Row, "windup", strPath, {1, iPeriodTicks});

	const int32_t iHitTick = Pattern.iStartTick + Pattern.iWindupTicks;

	if (iHitTick >= iPeriodTicks)
	{
		Reject(strPath + ".windup", Pattern.strName + "의 at + windup = " + to_string(iHitTick)
			+ "틱입니다. 판정 틱은 period " + to_string(iPeriodTicks) + "보다 작아야 합니다.");
	}

	// 판단 1. hit의 종료 틱은 포함하지 않는다. [53, 150)은 마지막 149틱까지 판정하므로 150틱 주기 안에 든다.
	// 길이를 쓰지 않던 게시본은 기존처럼 [53, 54)로 읽는다. 명시한 0이나 null은 오타로 보고 거절한다.
	if (Row.contains("logicDuration"))
	{
		const int32_t iRemainingTicks = iPeriodTicks - iHitTick;

		Pattern.iLogicDurationTicks = Read_Integer(Row, "logicDuration", strPath, {1, iRemainingTicks});
	}

	Pattern.eTarget = Read_Target(Row, strPath);
	Pattern.dRadius = Read_Distance(Row, "radius", strPath);
	Pattern.iDamage = Read_Integer(Row, "damage", strPath, {});
	Pattern.strTelegraphEffectID = Read_PatternEffect(Row, "telegraphEffect", strPath, "boss.warning");
	Pattern.strImpactEffectID = Read_PatternEffect(Row, "impactEffect", strPath, "boss.impact");

	return Pattern;
}

static CHAT_RULES Read_Chat(const Json& Data)
{
	const auto& Source = Require_Field(Data, "chat", "");
	CHAT_RULES Rules;
	Rules.iMaxCharacters = Read_Integer(Source, "maxCharacters", "chat", {1, 96});
	Rules.iCooldownTicks = Read_Integer(Source, "cooldownTicks", "chat", {0, 200});

	return Rules;
}

static void Read_VenusPatterns(const Json& Data, GAME_CATALOG& Catalog)
{
	if (!Data.contains("venusPatterns"))
	{
		return;
	}

	const auto& Rows = Data.at("venusPatterns");
	if (!Rows.is_array() || Rows.size() != 12)
	{
		Reject("venusPatterns", "세레이나, 루디스, 베누스의 여섯 외형에 전조와 타격 두 쌍씩이 필요합니다.");
	}

	set<string> IDs;
	for (size_t i = 0; i < Rows.size(); ++i)
	{
		const auto& Row = Rows.at(i);
		const auto strPath = "venusPatterns[" + to_string(i) + "]";
		const auto iGate = Read_Integer(Row, "gate", strPath, {1, 3});
		const auto iPhase = Read_Integer(Row, "phase", strPath, {1, iGate == 3 ? 4 : 1});
		const auto iPeriod = Read_Integer(Row, "period", strPath, {10, 1200});
		auto Pattern = Read_Pattern(Row, strPath, iPeriod);
		Pattern.iPeriodTicks = iPeriod;
		Pattern.strSequenceID = "venus." + to_string(iGate) + "." + to_string(iPhase) + "." + Pattern.strID;
		Pattern.strFormation = Read_Text(Row, "formation", strPath);
		if ((Pattern.strID != "tide" && Pattern.strID != "sink") || !IDs.insert(Pattern.strSequenceID).second)
		{
			Reject(strPath, "관문과 외형마다 tide와 sink를 한 번씩 등록하세요.");
		}

		// 같은 tide/sink라도 관문과 외형이 바뀌면 이동, 안전 지대, 판정 순서가 다르다.
		static constexpr const char* Forms[][2]{
			{"hearts", "prison"}, {"threads", "corridor"}, {"gemArc", "spotlight"},
			{"gemArc", "mirror"}, {"constellation", "gemini"}, {"vortex", "stomp"}
		};
		if (Pattern.strFormation != Forms[iGate + iPhase - 2][Pattern.strID == "sink"])
		{
			Reject(strPath + ".formation", "해당 관문, 외형과 패턴의 판정 배치가 일치하지 않습니다.");
		}

		if ((Pattern.strFormation == "prison" && Pattern.iLogicDurationTicks <= 18) ||
			(Pattern.strFormation == "spotlight" && Pattern.iLogicDurationTicks <= 14))
		{
			Reject(strPath + ".logicDuration", "감금 또는 구속 해제에 필요한 잔광보다 길어야 합니다.");
		}

		Catalog.VenusPatterns[{iGate, iPhase}].push_back(move(Pattern));
	}
}

static void Read_HarborPatterns(const Json& Data, GAME_CATALOG& Catalog)
{
	// 기존 게시본은 공용 기본표를 유지한다. ID로 값을 덮어써서 JSON 순서가 진행 순서를 바꾸지 않게 한다.
	if (!Data.contains("harborPatterns"))
	{
		return;
	}

	const auto& Rows = Data.at("harborPatterns");
	auto& Patterns = Catalog.HarborPatterns;
	if (!Rows.is_array() || Rows.size() != Patterns.size())
	{
		Reject("harborPatterns", "루브라와 셀게이퍼의 패턴 여섯 개씩을 등록하세요.");
	}

	set<string> IDs;
	for (size_t i = 0; i < Rows.size(); ++i)
	{
		const auto& Row = Rows.at(i);
		const auto strPath = "harborPatterns[" + to_string(i) + "]";
		const auto strID = Read_Text(Row, "id", strPath);
		const auto* pFixed = Shared::Find_HarborPattern(strID);
		if (!pFixed || !IDs.insert(strID).second)
		{
			Reject(strPath + ".id", "정의된 항구 패턴 ID를 한 번씩만 등록하세요.");
		}

		auto& Pattern = Patterns[pFixed - Shared::HarborPatterns];
		Pattern.start = Read_Integer(Row, "start", strPath, {0, Pattern.period - 1});
		Pattern.windup = Read_Integer(Row, "windup", strPath, {12, 120});
		Pattern.tail = Read_Integer(Row, "tail", strPath, {4, 60});
		Pattern.damage = Read_Integer(Row, "damage", strPath, {1, 200});
		Pattern.radius = Read_Distance(Row, "radius", strPath);
		if (Pattern.radius < 0.5 || Pattern.radius > 8.)
		{
			Reject(strPath + ".radius", "반경은 0.5칸 이상 8칸 이하여야 합니다.");
		}
	}

	if (!Shared::Valid_HarborPatterns(Patterns))
	{
		Reject("harborPatterns", "관문별 순서대로 마지막 연쇄의 잔상까지 다음 패턴 시작과 주기 끝을 넘지 않게 하세요.");
	}
}

static MARKET_RULES Read_Market(const Json& Data)
{
	const auto& Source = Require_Field(Data, "market", "");
	MARKET_RULES Rules;
	Rules.iMaxPrice = Read_Integer(Source, "maxPrice", "market", {1, 100000000});
	Rules.iFeePercent = Read_Integer(Source, "feePercent", "market", {0, 20});
	Rules.iListingLimit = Read_Integer(Source, "listingLimit", "market", {1, 100});
	Rules.iTradeTimeoutTicks = Read_Integer(Source, "tradeTimeoutTicks", "market", {100, 12000});

	return Rules;
}

static BOSS_SEQUENCE Read_Sequence(const Json& Data)
{
	BOSS_SEQUENCE Sequence;
	Sequence.iPeriodTicks = Read_Integer(Data, "period", "", {1, 1200});

	const auto& Rows = Require_Field(Data, "patterns", "");

	if (!Rows.is_array() || Rows.empty() || Rows.size() > 12)
	{
		Reject("patterns", "한 주기에 실행할 패턴 1~12개를 배열에 넣으세요.");
	}

	// 같은 틱에 시작하는 서로 다른 패턴은 허용한다. 같은 ID를 재사용하면 Client가 두 발생을 구분할 수 없다.
	set<string> IDs;

	for (size_t iRow = 0; iRow < Rows.size(); ++iRow)
	{
		const string strPath = "patterns[" + to_string(iRow) + "]";
		auto Pattern = Read_Pattern(Rows.at(iRow), strPath, Sequence.iPeriodTicks);

		if (!IDs.insert(Pattern.strID).second)
		{
			Reject(strPath + ".id", Pattern.strID + " 패턴 ID가 중복됩니다.");
		}

		Sequence.Patterns.push_back(move(Pattern));
	}

	return Sequence;
}

static VANITAS_PATTERN Read_Vanitas(const filesystem::path& Folder, const string& strKey)
{
	const string strPath = "vanitas." + strKey;
	ifstream Input(Folder / (strKey + ".json"), ios::binary);

	if (!Input)
	{
		Reject(strPath, "관문 패턴을 열 수 없습니다.");
	}

	const auto Row = Json::parse(Input);
	VANITAS_PATTERN Pattern;
	Pattern.strID = Read_AssetID(Row, "id", strPath);

	if (Pattern.strID != strPath || Read_Text(Row, "name", strPath).empty())
	{
		Reject(strPath, "패턴 ID 또는 이름을 확인하세요.");
	}

	Pattern.iPeriod = Read_Integer(Row, "periodTicks", strPath, {1, 1200});
	Pattern.iStart = Read_Integer(Row, "startTick", strPath, {0, Pattern.iPeriod - 1});
	Pattern.iWindup = Read_Integer(Row, "windupTicks", strPath, {1, Pattern.iPeriod});
	Pattern.iTail = Read_Integer(Row, "afterglowTicks", strPath, {1, 80});
	Pattern.iDamage = Read_Integer(Row, "damage", strPath, {1, 10000});

	const bool bScatter = strKey == "scatter";

	Pattern.dRadius = Read_Distance(Row, bScatter ? "radiusCells" : "halfWidthCells", strPath);

	if (bScatter)
	{
		const auto& Rows = Require_Field(Row, "landings", strPath);

		if (!Rows.is_array() || Rows.empty() || Rows.size() > 16)
		{
			Reject(strPath, "착탄 지점은 1~16개로 지정하세요.");
		}

		set<pair<int, int>> Centers;

		for (const auto& Point : Rows)
		{
			const auto Local = strPath + ".landings[" + to_string(Pattern.Landings.size()) + "]";
			const auto iX = Read_Integer(Point, "dx", Local, {-11, 11});
			const auto iY = Read_Integer(Point, "dy", Local, {-5, 5});
			const auto iDelay = Read_Integer(Point, "delayTicks", Local, {0, 40});

			if (!Centers.emplace(iX, iY).second)
			{
				Reject(Local, "착탄 지점이 겹칩니다.");
			}

			Pattern.Landings.push_back({iX, iY, iDelay});
		}
	}

	return Pattern;
}

NS_END

NS_BEGIN(Server)

GAME_CATALOG Load_Catalog(const filesystem::path& File)
{
	ifstream Input(File, ios::binary);

	if (!Input)
	{
		throw runtime_error("게시 데이터 파일을 열 수 없습니다.");
	}

	auto Catalog = Read_Catalog(Json::parse(Input));
	// 제품 설치본은 두 패턴을 모두 요구한다. 단독 테스트용 임시 runtime.json에는 리소스 트리가 없다.
	const auto Directory = filesystem::absolute(File).lexically_normal().parent_path();

	if (Directory.filename() == L"Data")
	{
		const auto Folder = Directory.parent_path() / "Resource" / "Paradox" / "Vanitas";
		auto Scatter = CatalogReader::Read_Vanitas(Folder, "scatter");
		auto Front = CatalogReader::Read_Vanitas(Folder, "front");
		int32_t iDelay{};

		for (const auto& Point : Scatter.Landings)
		{
			iDelay = max(iDelay, Point.iDelay);
		}

		if (Scatter.iPeriod != Front.iPeriod ||
			Scatter.iStart + Scatter.iWindup + iDelay + Scatter.iTail > Front.iStart ||
			Front.iStart + Front.iWindup + Front.iTail > Front.iPeriod)
		{
			CatalogReader::Reject("vanitas", "전조·착탄·잔상이 겹치거나 주기를 벗어납니다.");
		}

		Catalog.Vanitas.push_back(move(Scatter));
		Catalog.Vanitas.push_back(move(Front));
	}

	return Catalog;
}

// 원본은 읽는 동안만 유지한다. 뒤쪽 패턴 한 행이 잘못돼도 앞에서 읽은 직업이나 맵을 공개하지 않는다.
GAME_CATALOG Read_Catalog(const Json& Data)
{
	if (CatalogReader::Require_Field(Data, "version", "") != 1)
	{
		CatalogReader::Reject("version", "버전 1 게시본이 필요합니다.");
	}

	GAME_CATALOG Catalog;
	Catalog.Jobs = CatalogReader::Read_Jobs(Data);
	CatalogReader::Read_World(Data, Catalog);
	Catalog.Boss = CatalogReader::Read_Sequence(Data);
	CatalogReader::Read_VenusPatterns(Data, Catalog);
	CatalogReader::Read_HarborPatterns(Data, Catalog);
	Catalog.Chat = CatalogReader::Read_Chat(Data);
	Catalog.Market = CatalogReader::Read_Market(Data);

	return Catalog;
}

NS_END
