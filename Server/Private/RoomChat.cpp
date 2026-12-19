#include "RoomChat.h"
#include "Catalog.h"
#include "ChatCommand.h"
#include "Lobby.h"
#include "GameRoom.h"
#include "RoomMessages.h"

#include <windows.h>

NS_BEGIN(Server)

CRoomChat::CRoomChat(const CHAT_RULES& Rules, const CLobby& Lobby)
	: m_Rules(Rules), m_Lobby(Lobby)
{
}

void CRoomChat::Send(Session& Player, const Shared::C2S_CHAT& Request, int64_t iTick) const
{
	// 판단 1. CWorld가 받은 요청에는 본문만 있다. 로그인과 방 입장이 끝난 캐릭터의 이름과 맵만 사용한다.
	if (!Is_Connected(Player) || !Player.room->Contains(Player))
	{
		return Player.Notice("캐릭터로 입장한 후 채팅할 수 있습니다.");
	}

	if (iTick < Player.iNextChatTick)
	{
		return Player.Notice("잠시 후 다시 채팅하세요.");
	}

	const auto Command = Shared::Read_ChatCommand(Request.text);

	if (Request.text.size() > Shared::MAX_CHAT_TEXT_BYTES || !Is_ValidText(Command.strBody))
	{
		return Player.Notice("채팅은 공백만 입력하거나 제어 문자를 사용할 수 없습니다. 최대 " +
			to_string(m_Rules.iMaxCharacters) + "자까지 입력하세요.");
	}

	// 판단 2. 잘못된 요청은 발신 시간을 소비하지 않는다. 한 줄을 승인한 시점부터 다음 발신을 제한한다.
	const auto& Room = *Player.room;
	Shared::S2C_CHAT Message;
	Message.sender = Player.profile.at("name").get<string>();
	Message.text = Request.text;
	Message.map = Room.map;
	Player.iNextChatTick = iTick + m_Rules.iCooldownTicks;

	// 명령은 수신자도 탭을 판별할 수 있도록 유지한다. 모집과 연습 메가폰도 선택한 서버를 넘지 않는다.
	if (Command.eScope != Shared::CHAT_SCOPE::ROOM)
	{
		m_Lobby.Visit_Server(Player.strServerID, [&](Session& Receiver)
		{
			if (!Is_Connected(Receiver) || !Receiver.room->Contains(Receiver))
			{
				return;
			}

			if (Command.eScope == Shared::CHAT_SCOPE::CHANNEL && Player.iChannel != Receiver.iChannel)
			{
				return;
			}

			Receiver.Send_Message(Message);
		});

		return;
	}

	// 같은 이름의 던전도 각자 입장했다면 다른 방이다. 일반 대화는 현재 방만 순회한다.
	for (Session* pReceiver : Room.clients)
	{
		if (pReceiver && Is_Connected(*pReceiver) && pReceiver->room == &Room &&
			pReceiver->strServerID == Player.strServerID)
		{
			pReceiver->Send_Message(Message);
		}
	}
}

bool CRoomChat::Is_Connected(const Session& Player)
{
	return Player.accepted && !Player.closing && !Player.trial && Player.room &&
		!Player.account.empty() && !Player.owner.empty() && !Player.strServerID.empty();
}

bool CRoomChat::Is_Control(wchar_t ch)
{
	// 줄바꿈과 방향 제어 문자는 한 건의 메시지가 다른 캐릭터의 발언처럼 보일 수 있어 허용하지 않는다.
	return ch < 0x20 || (0x7f <= ch && ch <= 0x9f) || ch == 0x2028 || ch == 0x2029 ||
		(0x202a <= ch && ch <= 0x202e) || (0x2066 <= ch && ch <= 0x2069);
}

bool CRoomChat::Is_Space(wchar_t ch)
{
	// 전각 공백이나 폭이 없는 공백만 붙여 보내도 빈 줄로 취급한다.
	return ch == L' ' || ch == 0x00a0 || ch == 0x1680 || (0x2000 <= ch && ch <= 0x200f) ||
		ch == 0x202f || ch == 0x205f || ch == 0x2060 || ch == 0x3000 || ch == 0xfeff;
}

bool CRoomChat::Is_ValidText(string_view strText) const
{
	if (strText.empty() || strText.size() > Shared::MAX_CHAT_TEXT_BYTES)
	{
		return false;
	}

	// 패킷은 바이트 수를, 채팅 정책은 문자 수를 제한한다. UTF-16 코드 단위 수는 UTF-8 바이트 수 이하이며
	// 엄격한 변환을 통과한 보조 평면 문자는 상위 서로게이트에서만 한 글자로 센다.
	array<wchar_t, Shared::MAX_CHAT_TEXT_BYTES> Text{};
	const int iLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, strText.data(),
		static_cast<int>(strText.size()), Text.data(), static_cast<int>(Text.size()));
	bool bHasContent = false;
	int32_t iCount{};

	for (int i = 0; i < iLength; ++i)
	{
		const wchar_t ch = Text[i];

		if (IS_LOW_SURROGATE(ch))
		{
			continue;
		}

		if (Is_Control(ch) || ++iCount > m_Rules.iMaxCharacters)
		{
			return false;
		}

		if (!Is_Space(ch))
		{
			bHasContent = true;
		}
	}

	return bHasContent;
}

NS_END
