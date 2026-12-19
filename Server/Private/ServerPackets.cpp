#include "ServerPackets.h"
#include "ServerTypes.h"

NS_BEGIN(Server)

// 같은 스레드의 연습 월드는 응답을 다음 프레임에 소비한다. 호출자가 벡터를 세션보다 오래 보관한다.
Session::Session(vector<Shared::TCP_MESSAGE>& replies)
{
	m_Send = [&replies](const Shared::TCP_MESSAGE& Message)
	{
		replies.push_back(Message);

		return true;
	};
}

// 로비와 상점의 내부 JSON을 전송 규약의 응답으로 한 번만 바꾼다.
void Session::Send(const Json& packet)
{
	if (!closing)
	{
		Send_Message(Make_Reply(packet));
	}
}

void Session::Send_Message(const Shared::TCP_MESSAGE& Message)
{
	if (!closing && !m_Send(Message))
	{
		// 이미 송신에 실패했다면 대기하지 않는다. CLOSED를 받을 때 월드가 세션을 정리한다.
		closing = true;

		if (m_RequestClose)
		{
			m_RequestClose(false);
		}
	}
}

void Session::Notice(const string& message)
{
	Send_Message(Shared::S2C_NOTICE{message});
}

void Session::Reject(const string& message)
{
	if (closing)
	{
		return;
	}

	Send_Message(Shared::S2C_REJECT{static_cast<uint16_t>(requestType), 1, message});

	if (!closing && m_RequestClose)
	{
		m_RequestClose(true);
	}

	closing = true;
}

string Encode_Id(const array<uint8_t, 16>& bytes)
{
	constexpr char digits[] = "0123456789abcdef";
	string text;
	text.reserve(32);

	for (auto byte : bytes)
	{
		text += digits[byte >> 4];
		text += digits[byte & 15];
	}

	return text;
}

static unsigned Hex_Digit(char c)
{
	if (c >= '0' && c <= '9')
	{
		return c - '0';
	}

	if (c >= 'a' && c <= 'f')
	{
		return c - 'a' + 10;
	}

	if (c >= 'A' && c <= 'F')
	{
		return c - 'A' + 10;
	}

	throw invalid_argument("16진수 ID 문자가 올바르지 않습니다.");
}

static array<uint8_t, 16> Decode_Id(const string& text)
{
	const bool guid = text.size() == 36;

	if (text.size() != 32 && !guid)
	{
		throw invalid_argument("전송 ID 길이가 올바르지 않습니다.");
	}

	array<uint8_t, 16> result{};
	size_t pos = 0;

	for (size_t i = 0; i < result.size(); ++i)
	{
		if (guid && (i == 4 || i == 6 || i == 8 || i == 10) && text[pos++] != '-')
		{
			throw invalid_argument("GUID 구분자가 올바르지 않습니다.");
		}

		result[i] = static_cast<uint8_t>((Hex_Digit(text[pos]) << 4) | Hex_Digit(text[pos + 1]));
		pos += 2;
	}

	return result;
}

template<class T>
static void Read_Optional(const Json& object, const char* key, optional<T>& out)
{
	const auto entry = object.find(key);

	if (entry != object.end() && !entry->is_null())
	{
		out = entry->get<T>();
	}
}

void Read_GameRecord(const Json& value, Shared::PLAYER_PROFILE& out)
{
	value.at("created").get_to(out.created);
	value.at("name").get_to(out.name);
	value.at("slotIndex").get_to(out.slotIndex);
	Read_Optional(value, "job", out.job);
	value.at("gold").get_to(out.gold);
	value.at("sera").get_to(out.sera);
	value.at("equipped").get_to(out.equipped);
	value.at("weapon").get_to(out.weapon);
	value.at("hair").get_to(out.hair);
	value.at("tree").get_to(out.tree);

	for (const auto& entry : value.at("items").items())
	{
		auto& Item = out.items.emplace_back();
		Item.item = entry.key();
		entry.value().at("quantity").get_to(Item.quantity);
		entry.value().at("enhancement").get_to(Item.enhancement);
	}
}

static void Read_GameRecord(const Json& value, Shared::SERVER_LIST_ENTRY& out)
{
	value.at("id").get_to(out.id);
	value.at("count").get_to(out.count);
}

template<class T>
static void Read_Records(const Json& array, vector<T>& out)
{
	out.reserve(array.size());

	for (const auto& item : array)
	{
		Read_GameRecord(item, out.emplace_back());
	}
}

Shared::TCP_MESSAGE Make_Reply(const Json& packet)
{
	const auto& op = packet.at("op").get_ref<const string&>();

	if (op == "welcome")
	{
		return Shared::S2C_WELCOME{Decode_Id(packet.at("token"))};
	}

	if (op == "receipt")
	{
		Shared::S2C_RECEIPT receipt;
		const auto& id = packet.at("id").get_ref<const string&>();

		if (!id.empty())
		{
			receipt.requestId = Shared::REQUEST_ID{Decode_Id(id)};
		}

		packet.at("ok").get_to(receipt.ok);
		packet.at("message").get_to(receipt.message);

		return receipt;
	}

	if (op == "slots")
	{
		Shared::S2C_SLOT_LIST result;

		packet.at("server").get_to(result.server);
		Read_Records(packet.at("slots"), result.slots);

		return result;
	}

	if (op == "servers")
	{
		Shared::S2C_SERVER_LIST result;

		Read_Records(packet.at("servers"), result.servers);

		return result;
	}

	throw invalid_argument("게임 응답 종류를 전송할 수 없습니다.");
}

NS_END
