#pragma once
#include "Effect_Venus.h"

// Assets/Bosses의 관문별 연출 원고에서 생성한다. 갱신 명령은 Bin/Cook.exe venus --write
namespace Client::VenusPatterns
{
using Cue = CEffect_Venus::CUE;
using Kind = CEffect_Venus::KIND;
using Anchor = CEffect_Venus::ANCHOR;
struct PATTERN final
{
	const wchar_t* pName;
	float fWindup;
	std::span<const Cue> Cues;
};

inline constexpr Cue SereinaTideLayers[] = {
	{Kind::MIRROR, "장미 거울", Anchor::TARGET, -161.f, -166.f, 0.f, 41.f, 1.f, true},
	{Kind::RIBBON, "분홍빛 금사", Anchor::TARGET, 0.f, -14.f, 6.f, 35.f, 1.f, true},
	{Kind::SPARKS, "금빛 잔광", Anchor::TARGET, 0.f, -66.f, 12.f, 34.f, 1.f, true},
	{Kind::BURST, "거울 파편", Anchor::TARGET, 0.f, -14.f, 38.f, 8.f, 1.f, false},
};
inline constexpr PATTERN SereinaTide{L"장미 거울", 38.f, SereinaTideLayers};

inline constexpr Cue SereinaSinkLayers[] = {
	{Kind::JEWEL, "공중 자수정", Anchor::TARGET, 0.f, -158.f, 0.f, 30.f, 1.f, false},
	{Kind::SPARKS, "수정 가루", Anchor::TARGET, 0.f, -102.f, 3.f, 33.f, 0.76f, false},
	{Kind::BURST, "수정 파열", Anchor::TARGET, 0.f, -12.f, 30.f, 8.f, 1.1f, false},
};
inline constexpr PATTERN SereinaSink{L"자수정 파열", 30.f, SereinaSinkLayers};

inline constexpr Cue LudisTideLayers[] = {
	{Kind::MIRROR, "태양의 거울", Anchor::TARGET, -155.f, -174.f, 0.f, 40.f, 0.92f, true},
	{Kind::RIBBON, "황금 광선", Anchor::TARGET, 0.f, -14.f, 4.f, 36.f, 1.f, true},
	{Kind::SPARKS, "광채", Anchor::BOSS, 0.f, -100.f, 10.f, 34.f, 1.f, true},
	{Kind::WAVE, "황금 횡파", Anchor::TARGET, 0.f, -48.f, 38.f, 8.f, 0.9f, true},
	{Kind::BURST, "섬광", Anchor::TARGET, 0.f, -8.f, 38.f, 8.f, 1.f, false},
};
inline constexpr PATTERN LudisTide{L"태양의 거울", 38.f, LudisTideLayers};

inline constexpr Cue LudisSinkLayers[] = {
	{Kind::JEWEL, "공중 자수정", Anchor::TARGET, 0.f, -158.f, 0.f, 30.f, 1.f, false},
	{Kind::SPARKS, "수정 가루", Anchor::TARGET, 0.f, -102.f, 3.f, 33.f, 0.76f, false},
	{Kind::BURST, "수정 파열", Anchor::TARGET, 0.f, -12.f, 30.f, 8.f, 1.1f, false},
};
inline constexpr PATTERN LudisSink{L"자수정 파열", 30.f, LudisSinkLayers};

inline constexpr Cue VenusTideLayers[] = {
	{Kind::VENUS_GEM, "찬사의 보석", Anchor::TARGET, 0.f, -111.f, 0.f, 38.f, 0.92f, false},
	{Kind::SPARKS, "별의 잔상", Anchor::TARGET, 0.f, -105.f, 12.f, 34.f, 1.f, true},
	{Kind::WAVE, "청금 횡파", Anchor::TARGET, 0.f, -53.f, 38.f, 8.f, 1.f, true},
	{Kind::BURST, "보석 파열", Anchor::TARGET, 0.f, -16.f, 38.f, 8.f, 1.f, false},
};
inline constexpr PATTERN VenusTide{L"찬사의 보석", 38.f, VenusTideLayers};

inline constexpr Cue VenusSinkLayers[] = {
	{Kind::DOME, "별자리 반구", Anchor::TARGET, 0.f, 0.f, 0.f, 38.f, 1.f, false},
	{Kind::SPARKS, "별빛", Anchor::TARGET, 0.f, -86.f, 3.f, 35.f, 0.9f, true},
	{Kind::RIFT, "사선 균열", Anchor::TARGET, 0.f, -12.f, 17.f, 21.f, 1.f, false},
	{Kind::BURST, "균열 파편", Anchor::TARGET, 0.f, -18.f, 30.f, 8.f, 1.35f, false},
};
inline constexpr PATTERN VenusSink{L"별자리 균열", 30.f, VenusSinkLayers};
}
