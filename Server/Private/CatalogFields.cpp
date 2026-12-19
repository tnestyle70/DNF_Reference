#include "CatalogReader.h"

NS_BEGIN(Server::CatalogReader)

[[noreturn]] void Reject(const string& strPath, const string& strReason)
{
	throw runtime_error("게시 데이터 오류 · " + strPath + " · " + strReason);
}

static string Field_Path(const string& strParent, const string& strKey)
{
	if (strParent.empty())
	{
		return strKey;
	}

	return strParent + "." + strKey;
}

const Json& Require_Field(const Json& Object, const string& strKey, const string& strParent)
{
	const auto Field = Object.find(strKey);

	if (Field == Object.end())
	{
		Reject(Field_Path(strParent, strKey), "필수 값이 없습니다.");
	}

	return *Field;
}

string Read_Text(const Json& Object, const string& strKey, const string& strParent)
{
	const auto& Field = Require_Field(Object, strKey, strParent);

	if (!Field.is_string())
	{
		Reject(Field_Path(strParent, strKey), "문자열을 입력하세요.");
	}

	return Field.get<string>();
}

int32_t Read_Integer(const Json& Object, const string& strKey, const string& strParent, INTEGER_RANGE Range)
{
	const auto& Field = Require_Field(Object, strKey, strParent);

	if (!Field.is_number())
	{
		Reject(Field_Path(strParent, strKey), "정수를 입력하세요.");
	}

	// 구형 게시기가 15.0으로 저장한 틱도 허용한다. 15.5를 잘라 15틱에 실행하면 편집 결과와 달라진다.
	const double dNumber = Field.get<double>();

	if (dNumber != floor(dNumber) || dNumber < Range.iMin || dNumber > Range.iMax)
	{
		Reject(Field_Path(strParent, strKey),
			to_string(Range.iMin) + " 이상 " + to_string(Range.iMax) + " 이하의 정수가 필요합니다.");
	}

	return static_cast<int32_t>(dNumber);
}

double Read_Distance(const Json& Object, const string& strKey, const string& strParent)
{
	const auto& Field = Require_Field(Object, strKey, strParent);

	if (!Field.is_number())
	{
		Reject(Field_Path(strParent, strKey), "거리를 숫자로 입력하세요.");
	}

	const double dDistance = Field.get<double>();

	if (!(dDistance > 0 && dDistance <= 32))
	{
		Reject(Field_Path(strParent, strKey), "거리는 0칸보다 크고 32칸 이하여야 합니다.");
	}

	return dDistance;
}

// Server 패키지는 그림을 포함하지 않는다. 여기서 ID 형식을 검사하고 실제 아틀라스 연결은 게시기가 검사한다.
string Read_AssetID(const Json& Object, const string& strKey, const string& strParent)
{
	static const regex AssetID("[a-z][a-z0-9_.-]{0,63}");
	const string strID = Read_Text(Object, strKey, strParent);

	if (!regex_match(strID, AssetID))
	{
		Reject(Field_Path(strParent, strKey), "영문 소문자로 시작하고 소문자·숫자·점·밑줄·하이픈만 64자까지 허용합니다.");
	}

	return strID;
}

NS_END
