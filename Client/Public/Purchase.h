#pragma once

#include "GameSession.h"

NS_BEGIN(Client)

// 거래 ID는 첫 전송 전에 저장한다. 같은 캐릭터로 돌아오면 저장된 ID를 다시 보내 영수증 하나로 끝낸다.
class CPurchase final
{
public:
	// 영수증의 번호가 일치하면 주문을 지우고 응답이 늦으면 같은 요청을 다시 보낸다.
	void Update();

	bool_t Select(const Shared::S2C_STATE& state, string realm);
	bool_t Buy(string item);
	bool_t Enhance(string item);
	bool_t Gift(string strTarget, string strItem);
	bool_t Register(string strItem, uint32_t iPrice);
	bool_t Buy_Listing(uint64_t iListing);
	bool_t Cancel_Listing(uint64_t iListing);

	bool_t Pending() const;

private:
	// 영수증을 받을 때까지 주문 종류와 요청 번호를 함께 저장한다. 재접속 뒤 강화가 구매로 바뀌면 안 된다.
	enum class ORDER_KIND
	{
		BUY,
		ENHANCE,
		GIFT,
		REGISTER,
		BUY_LISTING,
		CANCEL_LISTING
	};
	struct ORDER
	{
		ORDER_KIND kind{};
		Shared::REQUEST_ID requestId{};
		string item;
		string target;
		uint64_t listing{};
		uint32_t price{};
	};

private:
	static const char* Operation_Name(ORDER_KIND eKind);
	bool_t Submit(ORDER request);
	bool_t Save_Order(const ORDER& request) const;
	bool_t Send_Order(const ORDER& request) const;

private:
	filesystem::path m_Path;
	// 미결 주문은 한 건만 둔다. 응답을 기다리는 동안 같은 창에서 중복 주문을 막는다.
	optional<ORDER> m_Pending;
	uint64_t m_RetryAt{};
	bool_t m_Ready{};
};

NS_END
