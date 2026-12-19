#pragma once

#include "Catalog.h"

NS_BEGIN(Server::CatalogReader)

// 서버 로딩 중에만 사용하는 읽기 함수다. 오류는 게시본에서 수정할 위치와 거절 이유를 함께 전달한다.
struct INTEGER_RANGE final
{
	int32_t iMin{1};
	int32_t iMax{1000000};
};

[[noreturn]] void Reject(const string& strPath, const string& strReason);
const Json& Require_Field(const Json& Object, const string& strKey, const string& strParent);
string Read_Text(const Json& Object, const string& strKey, const string& strParent);
int32_t Read_Integer(const Json& Object, const string& strKey, const string& strParent, INTEGER_RANGE Range);
double Read_Distance(const Json& Object, const string& strKey, const string& strParent);
string Read_AssetID(const Json& Object, const string& strKey, const string& strParent);

vector<JOB_DATA> Read_Jobs(const Json& Data);
void Read_World(const Json& Data, GAME_CATALOG& OutCatalog);

NS_END
