#pragma once

#include "Shared_Defines.h"

NS_BEGIN(Shared)

// Write_Packet에서 visit으로 선택한 메시지를 한 번 기록한다. 전송 버퍼는 호출자가 소유한다.
class CPacketEncoder final
{
public:
	// 값 하나를 받아 완성된 패킷의 소유권을 반환한다. 인코더에 다음 호출까지 남기는 데이터는 없다.
	template<class T>
	vector<uint8_t> operator()(const T& Message) const;
};

NS_END
