#pragma once

#include "Client_Defines.h"

NS_BEGIN(Client)

// 슬롯 화면과 체험 레벨이 공유하는 선택 값이다. 캐릭터 생성 여부·이름은 서버의 PLAYER_PROFILE이 소유한다.
struct CCharacterSelection final
{
	static CCharacterSelection& Get();
	static wstring Get_ServerName(const string& strServer);

	// 캐릭터 목록에서 고른 서버와 슬롯을 체험 종료 후 복원할 때도 쓴다.
	string account{"p1"}, server{"cain"};
	int slot{}, job{};
	bool_t returnToSlots{};
	wstring lobbyNotice;
	bool_t createAfterTrial{};
	bool_t bReselectJob{};
};

NS_END
