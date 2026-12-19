#include "PacketMessages.h"
#include "PacketEncoder.h"
#include "PacketReader.h"
#include "PacketWriter.h"

NS_BEGIN(Shared)

// 송신과 수신은 같은 함수에서 Client가 보내는 요청을 구분한다. 미등록 번호는 Read_Packet이 거절한다.
// 번호의 크기나 홀짝으로 방향을 정할 수 없다. 로비 요청과 응답은 같은 번호 구간을 쓴다.
static bool Is_ClientPacket(PACKET_TYPE eType)
{
	switch (eType)
	{
	case C2S_HELLO::Type:
	case C2S_SERVER_LIST::Type:
	case C2S_SLOT_LIST::Type:
	case C2S_TRIAL::Type:
	case C2S_LOGIN::Type:
	case C2S_ENTER::Type:
	case C2S_RETURN_TOWN::Type:
	case C2S_NEXT_STAGE::Type:
	case C2S_CHANGE_CHANNEL::Type:
	case C2S_VENUS::Type:
	case C2S_WALK::Type:
	case C2S_ATTACK::Type:
	case C2S_PICKUP::Type:
	case C2S_PRACTICE_TARGETS::Type:
	case C2S_PRACTICE_RESET::Type:
	case C2S_REVIVE::Type:
	case C2S_CHAT::Type:
	case C2S_CREATE_CHARACTER::Type:
	case C2S_BUY::Type:
	case C2S_EQUIP::Type:
	case C2S_USE_POTION::Type:
	case C2S_SKILL_TREE::Type:
	case C2S_ENHANCE::Type:
	case C2S_AUCTION::Type:
	case C2S_TRADE::Type:
	case C2S_GIFT::Type:
		return true;
	default:
		return false;
	}
}

// Try_Pop이 넘긴 메모리는 다음 Append에서 바뀔 수 있다. Read_Message가 모든 필드와
// 본문 끝을 확인할 때까지 이전 출력을 보존하고 성공한 값만 큐나 화면 상태로 옮긴다.
template<class T>
static bool Read_Body(const PACKET_VIEW& View, TCP_MESSAGE& OutMessage)
{
	CPacketReader Reader(View.Body);
	T Message{};

	if (!Read_Message(Reader, Message))
	{
		return false;
	}

	OutMessage = move(Message);

	return true;
}

bool Read_Packet(const PACKET_VIEW& View, PACKET_DIRECTION eDirection, TCP_MESSAGE& OutMessage)
{
	// 판단 1. 연결이 받는 방향은 수신자가 지정한다. 보내는 쪽이 선택한 메시지의 방향과 대조한다.
	const bool bRequest = eDirection == PACKET_DIRECTION::CLIENT_TO_SERVER;

	if (bRequest != Is_ClientPacket(View.eType))
	{
		return false;
	}

	// 판단 2. PACKET_VIEW는 헤더를 제외한다. 헤더를 포함하는 전송 상한과 단위를 맞춘다.
	const uint32_t iLimit = bRequest ? MAX_C2S_PACKET_SIZE : MAX_S2C_PACKET_SIZE;

	if (View.Body.size() > iLimit - sizeof(PACKET_HEADER))
	{
		return false;
	}

	// 판단 3. 번호를 선언한 구조체와 같은 타입의 Read_Message로 필드 순서를 복원한다.
	switch (View.eType)
	{
	case C2S_HELLO::Type:
		return Read_Body<C2S_HELLO>(View, OutMessage);
	case S2C_HELLO::Type:
		return Read_Body<S2C_HELLO>(View, OutMessage);
	case C2S_SERVER_LIST::Type:
		return Read_Body<C2S_SERVER_LIST>(View, OutMessage);
	case S2C_SERVER_LIST::Type:
		return Read_Body<S2C_SERVER_LIST>(View, OutMessage);
	case C2S_SLOT_LIST::Type:
		return Read_Body<C2S_SLOT_LIST>(View, OutMessage);
	case S2C_SLOT_LIST::Type:
		return Read_Body<S2C_SLOT_LIST>(View, OutMessage);
	case C2S_TRIAL::Type:
		return Read_Body<C2S_TRIAL>(View, OutMessage);
	case C2S_LOGIN::Type:
		return Read_Body<C2S_LOGIN>(View, OutMessage);
	case S2C_WELCOME::Type:
		return Read_Body<S2C_WELCOME>(View, OutMessage);
	case C2S_ENTER::Type:
		return Read_Body<C2S_ENTER>(View, OutMessage);
	case C2S_RETURN_TOWN::Type:
		return Read_Body<C2S_RETURN_TOWN>(View, OutMessage);
	case C2S_NEXT_STAGE::Type:
		return Read_Body<C2S_NEXT_STAGE>(View, OutMessage);
	case C2S_CHANGE_CHANNEL::Type:
		return Read_Body<C2S_CHANGE_CHANNEL>(View, OutMessage);
	case C2S_VENUS::Type:
		return Read_Body<C2S_VENUS>(View, OutMessage);
	case C2S_WALK::Type:
		return Read_Body<C2S_WALK>(View, OutMessage);
	case C2S_ATTACK::Type:
		return Read_Body<C2S_ATTACK>(View, OutMessage);
	case C2S_PICKUP::Type:
		return Read_Body<C2S_PICKUP>(View, OutMessage);
	case C2S_PRACTICE_TARGETS::Type:
		return Read_Body<C2S_PRACTICE_TARGETS>(View, OutMessage);
	case C2S_PRACTICE_RESET::Type:
		return Read_Body<C2S_PRACTICE_RESET>(View, OutMessage);
	case C2S_REVIVE::Type:
		return Read_Body<C2S_REVIVE>(View, OutMessage);
	case C2S_CHAT::Type:
		return Read_Body<C2S_CHAT>(View, OutMessage);
	case C2S_CREATE_CHARACTER::Type:
		return Read_Body<C2S_CREATE_CHARACTER>(View, OutMessage);
	case C2S_BUY::Type:
		return Read_Body<C2S_BUY>(View, OutMessage);
	case C2S_EQUIP::Type:
		return Read_Body<C2S_EQUIP>(View, OutMessage);
	case C2S_USE_POTION::Type:
		return Read_Body<C2S_USE_POTION>(View, OutMessage);
	case C2S_SKILL_TREE::Type:
		return Read_Body<C2S_SKILL_TREE>(View, OutMessage);
	case C2S_ENHANCE::Type:
		return Read_Body<C2S_ENHANCE>(View, OutMessage);
	case C2S_AUCTION::Type:
		return Read_Body<C2S_AUCTION>(View, OutMessage);
	case C2S_TRADE::Type:
		return Read_Body<C2S_TRADE>(View, OutMessage);
	case C2S_GIFT::Type:
		return Read_Body<C2S_GIFT>(View, OutMessage);
	case S2C_RECEIPT::Type:
		return Read_Body<S2C_RECEIPT>(View, OutMessage);
	case S2C_NOTICE::Type:
		return Read_Body<S2C_NOTICE>(View, OutMessage);
	case S2C_REJECT::Type:
		return Read_Body<S2C_REJECT>(View, OutMessage);
	case S2C_STATE::Type:
		return Read_Body<S2C_STATE>(View, OutMessage);
	case S2C_CHAT::Type:
		return Read_Body<S2C_CHAT>(View, OutMessage);
	case S2C_AUCTION::Type:
		return Read_Body<S2C_AUCTION>(View, OutMessage);
	case S2C_TRADE::Type:
		return Read_Body<S2C_TRADE>(View, OutMessage);
	default:
		return false;
	}
}

// visit이 선택한 구조체에서 헤더 종류와 본문 기록 함수를 함께 결정한다.
// 필드 검증 실패나 크기 초과가 있으면 작성 중인 바이트를 송신 큐에 넘기지 않는다.
template<class T>
vector<uint8_t> CPacketEncoder::operator()(const T& Message) const
{
	CPacketWriter Writer(T::Type);

	Write_Message(Writer, Message);

	vector<uint8_t> Bytes;
	const uint32_t iLimit = Is_ClientPacket(T::Type) ? MAX_C2S_PACKET_SIZE : MAX_S2C_PACKET_SIZE;

	if (!Writer.Finish(iLimit, Bytes))
	{
		return {};
	}

	return Bytes;
}

bool Write_Packet(const TCP_MESSAGE& Message, vector<uint8_t>& OutBytes)
{
	// 본문이 없는 요청에도 8바이트 헤더가 있다. 빈 벡터는 작성 실패일 때만 돌아온다.
	auto Bytes = visit(CPacketEncoder{}, Message);

	if (Bytes.empty())
	{
		return false;
	}

	OutBytes = move(Bytes);

	return true;
}

NS_END
