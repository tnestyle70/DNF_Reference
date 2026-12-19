#pragma once

#include "Shared_Defines.h"

NS_BEGIN(Shared)

// v3의 본문에 명시한 명령만 방 밖으로 보낸다. 서버와 채널 번호는 로그인 세션이 결정한다.
enum class CHAT_SCOPE : unsigned
{
	ROOM,
	CHANNEL,
	RECRUIT,
	MEGAPHONE
};

constexpr string_view Chat_Prefix(CHAT_SCOPE eScope)
{
	switch (eScope)
	{
	case CHAT_SCOPE::CHANNEL:
		return "/채널 ";
	case CHAT_SCOPE::RECRUIT:
		return "/모집 ";
	case CHAT_SCOPE::MEGAPHONE:
		return "/메가폰 ";
	default:
		return {};
	}
}

struct CHAT_COMMAND final
{
	CHAT_SCOPE eScope{};
	string_view strBody;
};

// 반환된 본문은 전달받은 문자열의 일부다. 송신 큐에는 원문을 복사하고 이 뷰를 보관하지 않는다.
constexpr CHAT_COMMAND Read_ChatCommand(string_view strText)
{
	for (const auto eScope : {CHAT_SCOPE::CHANNEL, CHAT_SCOPE::RECRUIT, CHAT_SCOPE::MEGAPHONE})
	{
		const auto strPrefix = Chat_Prefix(eScope);

		if (strText.starts_with(strPrefix))
		{
			return {eScope, strText.substr(strPrefix.size())};
		}

		if (strText == strPrefix.substr(0, strPrefix.size() - 1))
		{
			return {eScope, {}};
		}
	}

	return {CHAT_SCOPE::ROOM, strText};
}

NS_END
