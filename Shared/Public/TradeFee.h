#pragma once

#include "Shared_Defines.h"

NS_BEGIN(Shared)

// 개인 교환의 수령액 미리보기와 서버 정산이 같은 경계를 사용한다.
// 여기서 골드는 한쪽이 받는 총액이고, 종류는 그 대가로 자신이 넘기는 품목이다.
// 경매장 판매 수수료는 별도의 market.feePercent 설정을 따른다.
constexpr uint32_t Trade_GoldFee(uint32_t iGold, string_view strGivenKind, string_view strGivenKind2 = {})
{
	// 판단 1. 실습에서는 100만 골드 이하를 면제한다. 계정별 일일 거래 횟수는 수집하지 않는다.
	if (iGold <= 1'000'000)
	{
		return 0;
	}

	// 판단 2. 두 칸 중 한 칸이라도 무기나 장신구면 5%, 그 외는 3%다.
	// 곱셈 전에 폭을 넓혀 최대 거래 금액에서도 넘치지 않게 하고 1골드 미만을 버린다.
	const bool bEquipment = strGivenKind == "weapon" || strGivenKind == "accessory" ||
		strGivenKind2 == "weapon" || strGivenKind2 == "accessory";
	const uint32_t iPercent = bEquipment ? 5 : 3;

	return static_cast<uint32_t>(uint64_t(iGold) * iPercent / 100);
}

NS_END
