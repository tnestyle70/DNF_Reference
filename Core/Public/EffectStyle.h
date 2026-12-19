#pragma once

#include "Core_Macro.h"
#include "../../External/nlohmann/json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>

NS_BEGIN(DnfTools)

using namespace nlohmann;

// Client와 ClientEditor가 같은 스프라이트 클립에 적용할 값이다. 천이 중인 시각과 서버 판정은 저장하지 않는다.
// 수평·수직은 1280×720 화면 단위, 각도는 오른쪽에서 시계 방향으로 증가하는 도 단위다.
struct EFFECT_STYLE
{
	float x = 0, y = 0, rotation = 0;
	float scaleX = 1, scaleY = 1;
	float velocityX = 0, velocityY = 0;
	float delay = 0, lifetime = 0, dissolve = 1;
	std::array<float, 4> color{1, 1, 1, 1};
	bool visible = true;
	std::string pass = "inherit";
};

// 한 번의 렌더링에 사용하는 값이다. 원본 클립은 수정하지 않으므로 커서를 역행해도 같은 결과가 나온다.
struct EFFECT_SAMPLE
{
	float x, y, scaleX, scaleY, rotation, opacity;
	bool visible;
};

// 로드 직후 완성본 표와 한 번 대조한다. 오타가 있는 키가 저장 과정에서 조용히 사라지는 것을 막는다.
// 두 프로그램의 Clip 타입은 서로 달라서 여기서는 공통으로 제공하는 ID 조회만 사용한다.
template <typename ClipTable> inline void CheckEffectStyleIds(const json& game, const ClipTable& clips)
{
	const auto entries = game.find("effectStyles");

	if (entries == game.end())
	{
		return;
	}

	if (!entries->is_object())
	{
		throw std::runtime_error("effectStyles 형식 오류");
	}

	for (const auto& [id, row] : entries->items())
	{
		if (!clips.contains(id) || !row.is_object())
		{
			throw std::runtime_error("카탈로그 ID 또는 설정 형식 오류 · " + id);
		}
	}
}

inline float ReadStyleNumber(const json& row, const char* key, float low, float high, float fallback)
{
	if (!row.contains(key))
	{
		return fallback;
	}

	if (!row.at(key).is_number())
	{
		throw std::runtime_error(std::string("effectStyles 숫자 필요 · ") + key);
	}

	const float value = row.at(key).get<float>();

	if (!std::isfinite(value) || value < low || value > high)
	{
		throw std::runtime_error(std::string("effectStyles 범위 오류 · ") + key);
	}

	return value;
}

inline EFFECT_STYLE ReadEffectStyle(const json& game, const std::string& id)
{
	EFFECT_STYLE style;
	const auto entries = game.find("effectStyles");

	if (entries == game.end())
	{
		return style;
	}

	if (!entries->is_object())
	{
		throw std::runtime_error("effectStyles 형식 오류");
	}

	const auto found = entries->find(id);

	if (found == entries->end())
	{
		return style;
	}

	const auto& row = *found;

	if (!row.is_object())
	{
		throw std::runtime_error("잘못된 이펙트 설정 · " + id);
	}

	constexpr std::string_view fields[] = {
		"x",
		"y",
		"rotation",
		"scaleX",
		"scaleY",
		"velocityX",
		"velocityY",
		"delay",
		"lifetime",
		"dissolve",
		"visible",
		"pass",
		"color"};

	for (auto it = row.begin(); it != row.end(); ++it)
	{
		if (std::find(std::begin(fields), std::end(fields), it.key()) == std::end(fields))
		{
			throw std::runtime_error("지원하지 않는 이펙트 설정 · " + id + "." + it.key());
		}
	}

	style.x = ReadStyleNumber(row, "x", -4096, 4096, 0);
	style.y = ReadStyleNumber(row, "y", -4096, 4096, 0);
	style.rotation = ReadStyleNumber(row, "rotation", -360, 360, 0);
	style.scaleX = ReadStyleNumber(row, "scaleX", .01f, 8, 1);
	style.scaleY = ReadStyleNumber(row, "scaleY", .01f, 8, 1);
	style.velocityX = ReadStyleNumber(row, "velocityX", -4096, 4096, 0);
	style.velocityY = ReadStyleNumber(row, "velocityY", -4096, 4096, 0);
	style.delay = ReadStyleNumber(row, "delay", 0, 60, 0);
	style.lifetime = ReadStyleNumber(row, "lifetime", 0, 60, 0);
	style.dissolve = ReadStyleNumber(row, "dissolve", 0, 1, 1);
	style.visible = row.value("visible", true);
	style.pass = row.value("pass", std::string("inherit"));

	if (style.pass != "inherit" && style.pass != "alpha" && style.pass != "additive")
	{
		throw std::runtime_error("잘못된 Shader Pass · " + id);
	}

	if (row.contains("color"))
	{
		const auto& rgba = row.at("color");

		if (!rgba.is_array() || rgba.size() != 4)
		{
			throw std::runtime_error("RGBA 성분 네 개가 필요합니다 · " + id);
		}

		for (size_t i = 0; i < style.color.size(); ++i)
		{
			const auto& channel = rgba.at(i);

			if (!channel.is_number() || channel < 0 || channel > 1)
			{
				throw std::runtime_error("색상 범위 오류 · " + id);
			}

			style.color[i] = channel.get<float>();
		}
	}

	return style;
}

inline EFFECT_SAMPLE SampleEffectStyle(const EFFECT_STYLE& style, float seconds, float duration)
{
	// delay는 표시 구간만 늦춘다. 공격 애니메이션과 판정, 사운드의 기준 시각은 계속 진행한다.
	const float age = (std::max)(0.f, seconds - style.delay);
	const bool active = style.visible && seconds >= style.delay && (style.lifetime == 0 || age < style.lifetime);
	const float length = style.lifetime > 0 ? style.lifetime : (std::max)(0.f, duration - style.delay);
	float opacity = style.color[3];

	// 1은 원래 알파 유지다. 지정한 비율을 지나면 남은 시간에 걸쳐 0으로 감소한다.
	if (length > 0 && style.dissolve < 1)
	{
		opacity *= std::clamp((1.f - age / length) / (1.f - style.dissolve), 0.f, 1.f);
	}

	return {
		style.x + style.velocityX * age,
		style.y + style.velocityY * age,
		style.scaleX,
		style.scaleY,
		style.rotation * .01745329252f,
		opacity,
		active};
}

NS_END
