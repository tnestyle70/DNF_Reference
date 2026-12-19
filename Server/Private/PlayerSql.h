#pragma once

#include <winsqlite/winsqlite3.h>

#include "Server_Defines.h"

NS_BEGIN(Server::PlayerSql)

inline constexpr int StartingSera = 12400;

// 분할된 저장소 구현에서도 같은 매개변수 바인딩과 SQL 실패 규칙을 쓴다.
bool Change(sqlite3* db, const char* sql, initializer_list<Value> values);

// CPlayerStore가 소유한 연결을 빌려 SQL 문장 하나만 관리한다. 문장이 사라지면 커서와 잠금도 해제된다.
class CStatement final
{
public:
	CStatement(sqlite3* pDatabase, const char* pSQL, initializer_list<Value> Values = {});
	CStatement(const CStatement&) = delete;
	CStatement& operator=(const CStatement&) = delete;

public:
	// Next가 한 행을 준비한 뒤 현재 행의 열 값을 호출자에게 복사한다.
	bool Next();
	string Text(int32_t iColumn) const;
	int64_t Int(int32_t iColumn) const;

private:
	sqlite3* m_pDatabase{};
	unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> m_pStatement{nullptr, &sqlite3_finalize};
};

// 한 주문이나 장비 변경을 처리하는 동안만 활성화한다. Commit 전에 반환하거나 예외가 발생하면 되돌린다.
class CTransaction final
{
public:
	explicit CTransaction(sqlite3* pDatabase);
	CTransaction(const CTransaction&) = delete;
	CTransaction& operator=(const CTransaction&) = delete;
	~CTransaction();

public:
	// COMMIT에 성공한 뒤에만 연결을 놓는다. 남은 연결은 소멸자가 롤백한다.
	void Commit();

private:
	sqlite3* m_pDatabase{};
};

NS_END
