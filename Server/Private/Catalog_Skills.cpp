#include "CatalogReader.h"

#include <windows.h>

NS_BEGIN(Server::CatalogReader)

static bool Valid_Name(const Json& value)
{
	if (!value.is_string())
	{
		return false;
	}

	const auto& text = value.get_ref<const string&>();

	if (text.empty() || text.size() > 128)
	{
		return false;
	}

	// 기존 게시기의 길이 기준은 UTF-16 코드 단위다. 한글과 보조 평면 글자도 같은 길이로 센다.
	wchar_t chars[32];
	const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), chars, 32);

	for (int index = 0; index < length; ++index)
	{
		const wchar_t c = chars[index];

		if (!(c >= 9 && c <= 13) && c != 32 && c != 0xA0 && c != 0x1680 && !(c >= 0x2000 && c <= 0x200A) &&
			c != 0x2028 && c != 0x2029 && c != 0x202F && c != 0x205F && c != 0x3000 && c != 0xFEFF)
		{
			return true;
		}
	}

	return false;
}

static Shared::STATE_SKILL Read_Skill(const Json& Row, const string& strPath, bool bModern)
{
	Shared::STATE_SKILL Skill;

	if (Row.contains("id") && !Row.at("id").is_null())
	{
		Skill.id = Read_Text(Row, "id", strPath);
	}

	if (!Valid_Name(Require_Field(Row, "name", strPath)))
	{
		Reject(strPath + ".name", "스킬 이름은 공백만으로 작성할 수 없으며 UTF-16 기준 32자까지입니다.");
	}

	Skill.name = Read_Text(Row, "name", strPath);
	Skill.damage = Read_Integer(Row, "damage", strPath, {});
	Skill.cooldown = Read_Integer(Row, "cooldown", strPath, {});
	Skill.range = Read_Distance(Row, "range", strPath);

	// 구형 스킬에는 그림을 지정하는 키가 없었다. 키가 있으면 구형이어도 형식을 검사한다.
	// 잘못된 ID를 무시하면 판정은 일어났는데 공격 그림만 보이지 않는 원인을 추적하기 어렵다.
	if (bModern || Row.contains("iconId"))
	{
		Skill.iconId = Read_AssetID(Row, "iconId", strPath);
	}

	if (bModern || Row.contains("effectId"))
	{
		Skill.effectId = Read_AssetID(Row, "effectId", strPath);
	}

	return Skill;
}

static vector<Shared::STATE_SKILL> Read_List(const Json& Rows, const string& strPath,
	size_t iCount, bool bModern)
{
	if (!Rows.is_array() || Rows.size() != iCount)
	{
		Reject(strPath, "입력 슬롯에 대응하는 스킬 " + to_string(iCount) + "개가 필요합니다.");
	}

	vector<Shared::STATE_SKILL> Skills;

	for (size_t i = 0; i < Rows.size(); ++i)
	{
		Skills.push_back(Read_Skill(Rows.at(i), strPath + "[" + to_string(i) + "]", bModern));
	}

	return Skills;
}

static void Read_Pilot(const Json& Data, const Json& Row, bool bModern,
	vector<Shared::STATE_SKILL>& Skills, const vector<Shared::STATE_SKILL>& Extras, JOB_DATA& Job)
{
	// W~G의 연출 교체는 첫 직업에만 적용한다. 구형 타 직업도 Extras를 쓰므로 원본을 변경하지 않는다.
	for (auto Skill : Extras)
	{
		const auto& strKey = Skill.id.value();

		if (Data.contains("skillEffects") && Data.at("skillEffects").contains(strKey))
		{
			const auto& Override = Data.at("skillEffects").at(strKey);

			if (Override.contains("asset"))
			{
				Skill.effectId = Read_AssetID(Override, "asset", "skillEffects." + strKey);
			}
		}

		Skills.push_back(move(Skill));
	}

	Skills.push_back(Read_Skill(Require_Field(Data, "neoAwakening", ""), "neoAwakening", bModern));

	if (bModern)
	{
		const auto& Rows = Require_Field(Row, "additionalSkills", "classes[0]");

		const auto Extra = Read_List(Rows, "classes[0].additionalSkills", 3, bModern);

		Skills.insert(Skills.end(), Extra.begin(), Extra.end());
	}

	// 분기에 따라 바뀌는 Q만 1번 슬롯에 넣는다. 이후 방은 선택된 분기의 완성된 배열을 읽는다.
	const auto& Tree = Require_Field(Data, "tree", "");

	for (const string strNode : {"base", "focus", "surge"})
	{
		const auto& Node = Require_Field(Tree, strNode, "tree");

		const auto strPath = "tree." + strNode;

		Skills.at(1) = Read_Skill(Require_Field(Node, "skill", strPath), strPath + ".skill", bModern);
		Job.SkillsByTree.emplace(strNode, Skills);
	}
}

static double Read_HitCell(const Json& Row, const char* pKey, const string& strPath, bool bSize)
{
	const auto& Field = Require_Field(Row, pKey, strPath);
	const double dValue = Field.is_number() ? Field.get<double>() : 65.;
	if (!(dValue <= 64. && (bSize ? dValue > 0. : dValue >= -64.)))
	{
		Reject(strPath + "." + pKey, bSize ? "크기는 0칸 초과 64칸 이하여야 합니다." : "위치는 -64~64칸이어야 합니다.");
	}
	return dValue;
}

// 브레이커 Q 분기와 W~G의 교체가 끝난 스킬 표를 기준으로 실제 판정 ID를 검사한다.
static void Read_PlayerHits(const Json& Rows, vector<JOB_DATA>& Jobs)
{
	if (!Rows.is_array())
	{
		Reject("playerHits", "플레이어 공격 판정 배열이 필요합니다.");
	}

	for (size_t i = 0; i < Rows.size(); ++i)
	{
		const auto& Row = Rows.at(i);
		const string strPath = "playerHits[" + to_string(i) + "]";
		const auto iJob = Read_Integer(Row, "job", strPath, {0, 2});
		auto& Job = Jobs.at(iJob);
		const string strID = Read_AssetID(Row, "effectId", strPath);
		const bool bKnown = ranges::any_of(Job.SkillsByTree, [&](const auto& Tree)
		{
			for (size_t iSlot = 0; iSlot < Tree.second.size(); ++iSlot)
			{
				if (JOB_DATA::Hit_Key(iJob, iSlot, Tree.second[iSlot]) == strID)
				{
					return true;
				}
			}
			return false;
		});
		if (!bKnown)
		{
			Reject(strPath + ".effectId", "이 직업의 시전 효과 ID가 아닙니다.");
		}

		auto& Boxes = Job.HitsByEffect[strID];
		if (Boxes.size() >= numeric_limits<uint32_t>::digits)
		{
			Reject(strPath, "한 시전 효과의 판정은 최대 32개입니다.");
		}

		PLAYER_HIT Box;
		Box.iStart = Read_Integer(Row, "start", strPath, {0, 11999});
		Box.iEnd = Read_Integer(Row, "end", strPath, {Box.iStart + 1, 12000});
		Box.iPercent = Read_Integer(Row, "percent", strPath, {1, 1000});
		Box.dX = Read_HitCell(Row, "dx", strPath, false);
		Box.dY = Read_HitCell(Row, "dy", strPath, false);
		Box.dWidth = Read_HitCell(Row, "width", strPath, true);
		Box.dHeight = Read_HitCell(Row, "height", strPath, true);
		const string strAnchor = Read_Text(Row, "anchor", strPath);
		if (strAnchor == "cast")
		{
			Box.eAnchor = PLAYER_HIT_ANCHOR::CAST;
		}
		else if (strAnchor == "actor")
		{
			Box.eAnchor = PLAYER_HIT_ANCHOR::ACTOR;
		}
		else if (strAnchor == "target")
		{
			Box.eAnchor = PLAYER_HIT_ANCHOR::TARGET;
		}
		else
		{
			Reject(strPath + ".anchor", "cast, actor, target 중 하나를 지정하세요.");
		}

		Boxes.push_back(Box);
	}
}

vector<JOB_DATA> Read_Jobs(const Json& Data)
{
	const auto& Classes = Require_Field(Data, "classes", "");
	const char* IDs[] = {"pilot", "diver", "keeper"};

	if (!Classes.is_array() || Classes.size() != size(IDs))
	{
		Reject("classes", "pilot, diver, keeper 순서의 직업 세 개가 필요합니다.");
	}

	// 직업별 15칸을 도입하기 전에는 세 직업 모두 3칸과 공용 W~G만 기록했다.
	const bool bModern = Classes[0].contains("additionalSkills")
		|| Require_Field(Classes[1], "skills", "classes[1]").size() == 15
		|| Require_Field(Classes[2], "skills", "classes[2]").size() == 15;

	const char* Keys[] = {"w", "e", "r", "a", "s", "d", "f", "g"};

	const auto Extras = Read_List(Require_Field(Data, "extraSkills", ""), "extraSkills", size(Keys), bModern);

	for (size_t i = 0; i < Extras.size(); ++i)
	{
		if (Extras[i].id != Keys[i])
		{
			Reject("extraSkills[" + to_string(i) + "].id", string("이 슬롯의 키는 ") + Keys[i] + "입니다.");
		}
	}

	vector<JOB_DATA> Jobs;

	for (size_t i = 0; i < Classes.size(); ++i)
	{
		const auto& Row = Classes.at(i);

		const string strPath = "classes[" + to_string(i) + "]";

		if (Read_Text(Row, "id", strPath) != IDs[i])
		{
			Reject(strPath + ".id", string("이 슬롯의 직업은 ") + IDs[i] + "입니다.");
		}

		if (bModern)
		{
			Read_Integer(Row, "level", strPath, {115, 115});
		}

		JOB_DATA Job;
		Job.iMaxHP = Read_Integer(Row, "hp", strPath, {});

		const size_t iCount = i == 0 || !bModern ? 3 : 15;
		auto Skills = Read_List(Require_Field(Row, "skills", strPath), strPath + ".skills", iCount, bModern);

		if (i == 0)
		{
			Read_Pilot(Data, Row, bModern, Skills, Extras, Job);
		}
		else
		{
			if (Row.contains("additionalSkills"))
			{
				Reject(strPath + ".additionalSkills", "첫 직업만 별도의 추가 슬롯을 사용합니다.");
			}

			if (!bModern)
			{
				Skills.insert(Skills.end(), Extras.begin(), Extras.end());
			}

			Job.SkillsByTree.emplace("base", move(Skills));
		}

		Jobs.push_back(move(Job));
	}

	if (Data.contains("playerHits"))
	{
		Read_PlayerHits(Data.at("playerHits"), Jobs);
	}
	return Jobs;
}

NS_END

NS_BEGIN(Server)

// 첫 직업의 W~G는 시각 효과를 교체해도 같은 판정과 연결한다. Q는 분기별 효과가 서로 다르다.
string JOB_DATA::Hit_Key(size_t iJob, size_t iSkill, const Shared::STATE_SKILL& Skill)
{
	if (iJob == 0 && iSkill >= 3 && iSkill <= 10 && Skill.id)
	{
		return *Skill.id;
	}
	return Skill.effectId.value_or("");
}

const vector<Shared::STATE_SKILL>& GAME_CATALOG::Get_Skills(size_t iJob, const string& strTree) const
{
	const auto& Branches = Jobs.at(iJob).SkillsByTree;

	if (Branches.size() == 1)
	{
		return Branches.at("base");
	}

	return Branches.at(strTree);
}

NS_END
