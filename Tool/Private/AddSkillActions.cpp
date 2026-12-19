#include "Cook.h"

#include <iostream>
#include <unordered_set>

namespace Cook
{
using namespace std;

struct SKILL_PRACTICE
{
	int iTotal;
	vector<int> HitTicks;
	string strClip;
	string strName;
};

static constexpr array<const char*, 15> SlotKeys{
	"basic", "q", "ctrl", "w", "e", "r", "a", "s", "d", "f", "g", "alt", "t", "y", "h"
};

// 최초 배치에만 사용한다. REP에서 피격음이 시작된 직후의 20Hz 틱을 고르고 같은 틱은 합쳤다.
// 편집한 트랙이 있는 액션은 이 표를 다시 적용하지 않는다.
static SKILL_PRACTICE Initial_Timing(const string& strJob, int iSlot)
{
	static const map<string, SKILL_PRACTICE> Practice = {
		// pilot
		{"pilot.q", {59, {8, 18, 27, 35}, "practiceQ", "언바운드 템페스트"}},
		{"pilot.w", {31, {10}, "practiceW", "선체 파괴"}},
		{"pilot.e", {22, {6}, "practiceE", "피어스 임팩트"}},
		{"pilot.r", {36, {4, 14}, "practiceR", "웨이브 브레이커"}},
		{"pilot.t", {37, {1, 2, 5, 7, 9, 10, 13}, "practiceT", "마엘스트롬"}},
		{"pilot.y", {30, {8}, "practiceY", "타이드 바운드"}},
		{"pilot.a", {42, {4, 8, 18}, "practiceA", "역조연격"}},
		{"pilot.s", {13, {3}, "practiceS", "타이드 피어서"}},
		{"pilot.d", {43, {6, 8, 9, 12, 14, 16, 24, 26, 28}, "practiceD", "교룡아"}},
		{"pilot.f", {36, {4, 12}, "practiceF", "게일 슬래시"}},
		{"pilot.g", {45, {21}, "practiceG", "드레드폴 배러지"}},
		{"pilot.h", {88, {11, 48, 52, 53, 55}, "practiceH", "딥 워터 콜"}},
		{"pilot.ctrl", {119, {52, 53, 55, 88, 89, 91, 92, 94}, "practiceCtrl", ""}},
		{"pilot.alt", {134, {57, 86, 122}, "", ""}},
		// diver
		{"diver.q", {15, {1, 3, 4, 7}, "practiceChargeCrash", ""}},
		{"diver.w", {92, {22, 24, 25, 26, 28, 29, 30, 31, 33, 34, 35, 36, 37, 38, 41, 42, 45, 46, 47, 48, 49, 52, 53, 54, 55, 56, 58, 59, 60, 61, 62, 67}, "meteorSword", ""}},
		{"diver.e", {37, {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 25, 31}, "practiceIllusionSlash", ""}},
		{"diver.r", {38, {8, 11, 14, 17, 20, 23, 28}, "practiceSwordOfMind", ""}},
		{"diver.t", {37, {8, 20, 22, 24, 26, 28, 30}, "practiceFlashCut", ""}},
		{"diver.y", {58, {4, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 39}, "invisibleSwordCut", ""}},
		{"diver.a", {32, {0}, "practiceFlowMindPowerUp", ""}},
		{"diver.s", {18, {2, 3, 5, 6, 10, 11}, "practiceWeaponCombo", ""}},
		{"diver.d", {36, {1, 7, 14, 20, 26}, "practiceTripleSlash", ""}},
		{"diver.f", {23, {8, 13}, "practiceMomentarySlash", ""}},
		{"diver.g", {28, {6, 10, 11}, "practiceMomentarySlashEx", ""}},
		{"diver.ctrl", {120, {13, 31, 46, 47, 48, 49, 50, 51, 57, 59, 60, 61, 63, 106}, "", ""}},
		// keeper
		{"keeper.basic", {8, {3}, "speedSlashFirst", ""}},
		{"keeper.q", {37, {4, 14}, "ghostDecollation", ""}},
		{"keeper.w", {30, {5, 8, 15, 22}, "", ""}},
		{"keeper.e", {22, {0, 2, 3}, "oneSlashVS", ""}},
		{"keeper.r", {13, {1}, "swordDanceBS", ""}},
		{"keeper.t", {51, {8, 12, 14, 17, 18, 20}, "windSpiritVS", ""}},
		{"keeper.y", {51, {5, 7, 9, 11, 12, 15, 16, 19, 22, 29, 30}, "unlimitedSpeedSlashBVS", ""}},
		{"keeper.a", {33, {22, 24, 26}, "spiritMove", ""}},
		{"keeper.s", {42, {2, 8, 12, 21, 22, 23}, "practiceSpeedSlashUpper", ""}},
		{"keeper.d", {24, {6}, "ghostPierce", ""}},
		{"keeper.f", {27, {6}, "practiceWhiteGhostSlash", ""}},
		{"keeper.g", {23, {7}, "moonSpiritSlash", ""}},
		{"keeper.h", {33, {10}, "hellSlash", ""}},
		{"keeper.ctrl", {74, {18, 32, 44, 61}, "", ""}},
		{"keeper.alt", {64, {10, 14, 15, 16, 17, 18, 19, 23, 24, 26, 27, 29, 31, 32, 45, 50, 56}, "", ""}},
	};

	const auto iter = Practice.find(strJob + "." + SlotKeys.at(iSlot));
	if (iter != Practice.end())
	{
		return iter->second;
	}

	const Json Base = Cast_Timing(iSlot);
	return {Base.at("total").get<int>(), {Base.at("hitDelay").get<int>()}, "", ""};
}

static Json Make_Cue(
	const string& strID,
	const string& strKind,
	const string& strLabel,
	const string& strAsset,
	int iStart,
	int iEnd,
	int x,
	int y,
	int iSize)
{
	return {
		{"id", strID}, {"kind", strKind}, {"role", ""}, {"label", strLabel}, {"asset", strAsset},
		{"start", iStart}, {"end", iEnd}, {"x", x}, {"y", y}, {"size", iSize},
		{"radius", 2}, {"damage", 0}, {"target", "all"}
	};
}

static void Append_Strikes(Json& Tracks, const string& strID, const vector<int>& Ticks)
{
	// R과 각성은 막타의 비중을 유지한다. 나머지는 누적 백분율의 차로 나눠 합계를 100%로 맞춘다.
	static const map<string, vector<int>> Weights = {
		{"breaker.r", {40, 60}},
		{"weaponmaster.ctrl", {10, 10, 3, 3, 3, 3, 3, 3, 3, 3, 2, 2, 2, 50}},
		{"ghostblade.ctrl", {20, 20, 20, 40}}
	};
	const auto weights = Weights.find(strID);
	const auto Cumulative = [&](size_t i)
	{
		return static_cast<int>((100 * i + Ticks.size() / 2) / Ticks.size());
	};

	for (size_t i = 0; i < Ticks.size(); ++i)
	{
		const auto strIndex = to_string(i + 1);
		const string strSuffix = i == 0 ? "" : strIndex;
		const string strGroup = "strike" + strIndex;
		const string strCollider = "contact" + strSuffix;
		const int iStart = Ticks[i];

		auto Hit = Make_Cue("hit" + strSuffix, "stage", strIndex + "타", "", iStart, iStart + 1, 395, 240, 100);
		Hit["group"] = strGroup;
		Hit["colliderId"] = strCollider;
		Hit["percent"] = weights != Weights.end() ? weights->second.at(i) : Cumulative(i + 1) - Cumulative(i);
		Tracks.push_back(move(Hit));

		auto Area = Make_Cue(strCollider, "collider", strIndex + "타 · 접촉 범위", "", iStart, iStart + 1, 395, 240, 76);
		Area["group"] = strGroup;
		Area["quad"] = {{"anchor", "target"}, {"dx", 0}, {"dy", 0}, {"width", 4}, {"height", 3}};
		Tracks.push_back(move(Area));
	}
}

static string Action_SlotKey(bool bBreaker, int iSlot)
{
	if (bBreaker)
	{
		switch (iSlot)
		{
		case 0:
			return "pulse";
		case 2:
			return "awakening";
		case 11:
			return "neo";
		}
	}
	return SlotKeys.at(iSlot);
}

static int Add_MissingSkills(const Json& Game, Json& Book)
{
	auto& Actions = Book.at("actions");
	unordered_set<string> Existing;
	for (const auto& Action : Actions)
	{
		Existing.insert(Action.at("id").get<string>());
	}

	const auto Motions = Read_Json("Data/actorMotions.json");
	const auto Catalog = Read_Json("Data/effectCatalog.json");
	unordered_set<string> Effects;
	for (const auto& Effect : Catalog.at("effects"))
	{
		Effects.insert(Effect.at("id").get<string>());
	}

	int iAdded = 0;
	for (const auto& Job : Game.at("classes"))
	{
		const string strJob = Job.at("id");
		const bool bBreaker = strJob == "pilot";
		const string strOwner = bBreaker ? "character/breaker" : "character/" + strJob;
		const string strPrefix = bBreaker ? "breaker." : strJob == "diver" ? "weaponmaster." : "ghostblade.";
		const auto Add = [&](int iSlot, const Json& Skill, const string& strKey)
		{
			if (!Skill.contains("effectId") || Skill.at("effectId").is_null() || Skill.at("effectId") == "")
			{
				return;
			}

			const auto strID = strPrefix + strKey;
			if (Existing.contains(strID))
			{
				return;
			}

			const string strEffect = Skill.at("effectId");
			Require(Effects.contains(strEffect), strEffect + " 이펙트 정의를 찾을 수 없습니다.");
			const auto Timing = Initial_Timing(strJob, iSlot);
			const string strClip = Timing.strClip.empty() ?
				Motions.at(strJob).at("slots").at(iSlot).get<string>() : Timing.strClip;
			const string strName = Timing.strName.empty() ? Skill.at("name").get<string>() : Timing.strName;

			Json Tracks = Json::array();
			Tracks.push_back(Make_Cue("scene", "scene", "장면 프로필", "Map/training-room.png", 0, Timing.iTotal, 320, 180, 640));
			Tracks.push_back(Make_Cue("actor", "actor", "배우 애니메이션", "motion/field/" + strJob + "/" + strClip,
				0, Timing.iTotal, 320, 240, 130));
			if (bBreaker && (iSlot == 2 || iSlot == 11))
			{
				Tracks.push_back(Make_Cue("skill", "cinematic", strName, strEffect, 0, Timing.iTotal, 320, 180, 640));
			}
			else
			{
				Tracks.push_back(Make_Cue("skill", "effect", strName, strEffect, 0, Timing.iTotal, 395, 240, 160));
			}
			Append_Strikes(Tracks, strID, Timing.HitTicks);

			Actions.push_back(Json{
				{"id", strID}, {"owner", strOwner}, {"name", strName}, {"patternId", ""},
				{"skillEffectId", bBreaker ? strKey : strID}, {"duration", Timing.iTotal}, {"tracks", move(Tracks)}
			});
			Existing.insert(strID);
			++iAdded;
		};

		int iSlot = 0;
		const auto AddSlot = [&](const Json& Skill)
		{
			Add(iSlot, Skill, Action_SlotKey(bBreaker, iSlot));
			++iSlot;
		};
		for (const auto& Skill : Job.at("skills"))
		{
			AddSlot(Skill);
		}
		if (bBreaker)
		{
			for (const auto& Skill : Game.at("extraSkills"))
			{
				AddSlot(Skill);
			}
			AddSlot(Game.at("neoAwakening"));
			if (Job.contains("additionalSkills"))
			{
				for (const auto& Skill : Job.at("additionalSkills"))
				{
					AddSlot(Skill);
				}
			}

			// 두 Q 분기는 첫 슬롯의 8틱 동작을 쓴다. 기본 Q의 네 타격을 복제하지 않는다.
			for (const auto* pKey : {"focus", "surge"})
			{
				const auto& Branch = Game.at("tree").at(pKey);
				Json Skill = Branch.at("skill");
				Skill["name"] = Skill.at("name").get<string>() + " · " + Branch.at("name").get<string>();
				Add(0, Skill, pKey);
			}
		}
	}
	return iAdded;
}

void Add_SkillActions(const vector<string>& Args)
{
	const string strGame = "Tool/Documents/game.json";
	const string strActions = "Tool/Documents/actionSequences.json";
	const string GameBytes = Read_Bytes(strGame);
	const string ActionBytes = Read_Bytes(strActions);
	Json Book = Json::parse(ActionBytes);
	const int iAdded = Add_MissingSkills(Json::parse(GameBytes), Book);
	const bool bSave = iAdded > 0 && find(Args.begin(), Args.end(), "--save") != Args.end();
	if (bSave)
	{
		fs::create_directories("Tool/.local");
		const auto Candidate = fs::path("Tool/.local") / (Unique_Id() + ".json");
		Write_Bytes(Candidate, Encode(Book));
		try
		{
			// 두 저작본의 최초 해시를 전달해 읽은 뒤 다른 편집자가 저장한 문서는 덮어쓰지 않는다.
			Studio_Store("save", {strGame, Utf8(Candidate), Hash(GameBytes), Hash(ActionBytes)});
		}
		catch (...)
		{
			error_code Error;
			fs::remove(Candidate, Error);
			throw;
		}
		fs::remove(Candidate);
	}

	const Json Result{{"added", iAdded}, {"actions", Book.at("actions").size()}, {"saved", bSave}};
	cout << Result.dump() << '\n';
}
}
