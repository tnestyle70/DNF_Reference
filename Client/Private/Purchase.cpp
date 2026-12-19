#include "Purchase.h"
#include <windows.h>
#include <objbase.h>

NS_BEGIN(Client)

void CPurchase::Update()
{
	if (!m_Pending)
	{
		return;
	}

	auto& network = IGameSession::Get();

	const auto& receipt = network.Get_Replication().Get_Receipt();

	if (receipt && receipt->requestId == m_Pending->requestId)
	{
		error_code error;

		if (!m_Path.empty())
		{
			filesystem::remove(m_Path, error);
		}

		if (!error)
		{
			m_Pending.reset();
		}

		return;
	}

	auto now = GetTickCount64();

	if (now < m_RetryAt)
	{
		return;
	}

	if (Send_Order(*m_Pending))
	{
		m_RetryAt = now + 2000;
	}
}

bool_t CPurchase::Select(const Shared::S2C_STATE& state, string realm)
{
	m_Pending.reset();
	m_RetryAt = 0;
	m_Ready = false;

	// 메모리 월드는 이동할 때 DB도 사라진다. 다음 연습 월드에서 이전 주문을 재실행하지 않는다.
	if (IGameSession::Is_Local())
	{
		m_Path.clear();
		m_Ready = true;
		return true;
	}

	if (state.me.size() != 2 || state.me[0] != 'p' || state.me[1] < '1' || state.me[1] > '4' || realm.empty() ||
		realm.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789") != string::npos)
	{
		return false;
	}

	m_Path = filesystem::path("Save") / ("Buy-" + state.me + (realm == "cain" ? "" : "-" + realm) + "-" +
										 to_string(state.profile.slotIndex) + ".json");
	error_code error;
	const bool_t existing = filesystem::exists(m_Path, error);

	if (error)
	{
		return false;
	}

	m_Ready = !existing;

	if (!existing)
	{
		return true;
	}

	try
	{
		ifstream file(m_Path, ios::binary);
		const auto doc = json::parse(file);

		// 판단 1. 알 수 없는 주문을 구매로 간주하면 다른 자산을 차감할 수 있다.
		ORDER request;
		bool_t bFound = false;

		for (const auto eKind : {ORDER_KIND::BUY, ORDER_KIND::ENHANCE, ORDER_KIND::GIFT, ORDER_KIND::REGISTER,
								 ORDER_KIND::BUY_LISTING, ORDER_KIND::CANCEL_LISTING})
		{
			if (doc.at("op") == Operation_Name(eKind))
			{
				request.kind = eKind;
				bFound = true;
				break;
			}
		}

		if (!bFound)
		{
			return false;
		}

		const auto id = doc.at("id").get<string>();

		if (id.size() != 32)
		{
			return false;
		}

		for (size_t i = 0; i < 16; ++i)
		{
			const auto start = id.data() + 2 * i;
			auto parsed = from_chars(start, start + 2, request.requestId.Bytes[i], 16);

			if (parsed.ec != errc{} || parsed.ptr != start + 2)
			{
				return false;
			}
		}

		// 판단 2. 기존 구매·강화 파일에는 대상과 가격이 없다. 주문별로 필요한 필드만 복구한다.
		request.item = doc.at("item").get<string>();

		if (request.kind == ORDER_KIND::BUY_LISTING || request.kind == ORDER_KIND::CANCEL_LISTING)
		{
			if (!doc.at("listing").is_number_unsigned() || doc.at("listing") == 0)
			{
				return false;
			}

			request.listing = doc.at("listing").get<uint64_t>();
		}
		else if (request.item.empty() || request.item.size() > Shared::MAX_MARKET_FIELD_BYTES)
		{
			return false;
		}

		if (request.kind == ORDER_KIND::GIFT)
		{
			request.target = doc.at("target").get<string>();

			if (request.target.empty() || request.target.size() > Shared::MAX_MARKET_FIELD_BYTES)
			{
				return false;
			}
		}

		if (request.kind == ORDER_KIND::REGISTER)
		{
			if (!doc.at("price").is_number_unsigned() || doc.at("price") == 0 || doc.at("price") > UINT32_MAX)
			{
				return false;
			}

			request.price = doc.at("price").get<uint32_t>();
		}

		m_Pending = move(request);
		m_Ready = true;
		return true;
	}
	catch (const json::exception&)
	{
		return false;
	}
}

bool_t CPurchase::Buy(string item)
{
	return Submit({ORDER_KIND::BUY, {}, move(item)});
}

bool_t CPurchase::Enhance(string item)
{
	return Submit({ORDER_KIND::ENHANCE, {}, move(item)});
}

bool_t CPurchase::Gift(string strTarget, string strItem)
{
	return Submit({ORDER_KIND::GIFT, {}, move(strItem), move(strTarget)});
}

bool_t CPurchase::Register(string strItem, uint32_t iPrice)
{
	return Submit({ORDER_KIND::REGISTER, {}, move(strItem), {}, 0, iPrice});
}

bool_t CPurchase::Buy_Listing(uint64_t iListing)
{
	return Submit({ORDER_KIND::BUY_LISTING, {}, {}, {}, iListing});
}

bool_t CPurchase::Cancel_Listing(uint64_t iListing)
{
	return Submit({ORDER_KIND::CANCEL_LISTING, {}, {}, {}, iListing});
}

bool_t CPurchase::Pending() const
{
	return m_Pending.has_value() || !m_Ready;
}

const char* CPurchase::Operation_Name(ORDER_KIND eKind)
{
	switch (eKind)
	{
	case ORDER_KIND::BUY:
		return "buy";
	case ORDER_KIND::ENHANCE:
		return "enhance";
	case ORDER_KIND::GIFT:
		return "gift";
	case ORDER_KIND::REGISTER:
		return "register";
	case ORDER_KIND::BUY_LISTING:
		return "buyListing";
	case ORDER_KIND::CANCEL_LISTING:
		return "cancelListing";
	}

	return "";
}

// 최초 전송 전에 저장한다. 응답이 늦어도 같은 ID로만 재전송해야 비용 차감과 난수 판정이 한 번으로 끝난다.
bool_t CPurchase::Submit(ORDER request)
{
	if (Pending())
	{
		return false;
	}

	GUID id{};

	if (FAILED(CoCreateGuid(&id)))
	{
		return false;
	}

	memcpy(request.requestId.Bytes.data(), &id, sizeof(id));

	if (!m_Path.empty() && !Save_Order(request))
	{
		return false;
	}

	m_Pending = move(request);
	m_RetryAt = 0;
	Update();

	return true;
}

bool_t CPurchase::Save_Order(const ORDER& request) const
{
	string hex;

	for (const auto byte : request.requestId.Bytes)
	{
		constexpr char digits[] = "0123456789abcdef";
		hex += digits[byte >> 4];
		hex += digits[byte & 15];
	}

	error_code error;
	filesystem::create_directories(m_Path.parent_path(), error);

	if (error)
	{
		return false;
	}

	auto temporary = m_Path;
	temporary += L".tmp-" + to_wstring(GetCurrentProcessId());
	{
		ofstream out(temporary, ios::binary | ios::trunc);
		const json Document{
			{"op", Operation_Name(request.kind)},
			{"item", request.item},
			{"id", hex},
			{"target", request.target},
			{"price", request.price},
			{"listing", request.listing}};

		out << Document.dump();
		out.close();

		if (!out)
		{
			return false;
		}
	}

	if (!MoveFileExW(temporary.c_str(), m_Path.c_str(), MOVEFILE_WRITE_THROUGH))
	{
		filesystem::remove(temporary, error);
		return false;
	}

	return true;
}

// 매물 구매와 취소는 등록 번호만 보낸다. 가격과 강화 단계는 서버가 보관한 원본에서 결정한다.
bool_t CPurchase::Send_Order(const ORDER& request) const
{
	auto& network = IGameSession::Get();

	Shared::C2S_AUCTION auction;
	auction.requestId = request.requestId;
	auction.listing = request.listing;

	switch (request.kind)
	{
	case ORDER_KIND::BUY:
		return network.Send(Shared::C2S_BUY{request.requestId, request.item});
	case ORDER_KIND::ENHANCE:
		return network.Send(Shared::C2S_ENHANCE{request.requestId, request.item});
	case ORDER_KIND::GIFT:
		return network.Send(Shared::C2S_GIFT{request.requestId, request.target, request.item});
	case ORDER_KIND::REGISTER:
		auction.action = Shared::AUCTION_ACTION::REGISTER;
		auction.item = request.item;
		auction.price = request.price;
		break;
	case ORDER_KIND::BUY_LISTING:
		auction.action = Shared::AUCTION_ACTION::BUY;
		break;
	case ORDER_KIND::CANCEL_LISTING:
		auction.action = Shared::AUCTION_ACTION::CANCEL;
		break;
	}

	return network.Send(auction);
}

NS_END
