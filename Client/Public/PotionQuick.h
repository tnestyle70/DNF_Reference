#pragma once

#include "Client_Defines.h"
#include "StateMessages.h"

NS_BEGIN(Client)

// 가방 드래그와 단축바가 동일한 계정·서버·슬롯의 배치를 사용한다.
class CPotionQuick final
{
public:
	static CPotionQuick& Get();

	bool_t Assign(int slot);
	int Get_Slot() const;

private:
	filesystem::path m_Path;
	// 0~5는 배치된 칸, -1은 배치 해제다.
	int m_Slot{-1};
public:
	// 계정과 서버, 캐릭터 번호로 저장 경로를 바꾸고 이전에 지정한 칸을 복원한다.
	void Select(const Shared::S2C_STATE& state, string_view server);
};

NS_END
