#pragma once

// Resource/Paradox/stages.json에서 Cook.exe paradox --write로 생성한다.
// 첫 구역은 층별 기본값이다. 다음 구역부터 증가분을 원래 값에 더한다.
namespace Server
{
    inline constexpr int PARADOX_HP_PER_PAGE = 5;
    inline constexpr int PARADOX_DAMAGE_PER_PAGE = 2;
    inline constexpr int PARADOX_GOLD_PER_PAGE = 5;
    inline constexpr int PARADOX_FLOOR_HP[] = {125, 140, 110, 120, 100};
    inline constexpr const char* PARADOX_FLOOR_BOSS[] = {"정예 바니타스 대원", "스러지는 플로리안", "디소 & 난티아", "저주받은 피우", "확신의 바구스"};
}
