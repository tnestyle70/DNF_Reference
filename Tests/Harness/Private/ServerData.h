#pragma once
#include "ServerFixture.h"
#include "../../../External/nlohmann/json.hpp"
#include "../../Test_Defines.h"

NS_BEGIN(Harness)

using namespace nlohmann;

// 예상 기술·보상 값은 서버에 전달한 동일한 게시본에서 읽는다.
inline json Catalog(const fs::path& path)
{
	std::ifstream input(path);
	CHECK(input.good());

	return json::parse(input);
}

// 시전 첫 틱의 경과 시간은 0이고, 서버가 2틱마다 표본을 보낸다.
// 배치 순서를 바꾸어 저장해도 최초 적중 바로 전 표본까지 진행한다.
inline unsigned Before_BreakerQ(const json& Data)
{
	const auto* Skill = Shared::Find_BreakerPractice(0, 1, "q");
	CHECK(Skill);
	int iFirst = Skill->iHitDelay;
	bool bFound = false;
	if (Data.contains("playerHits"))
	{
		for (const auto& Box : Data.at("playerHits"))
		{
			if (Box.at("job") == 0 && Box.at("effectId") == "q")
			{
				const int tick = Box.at("start").get<int>();
				iFirst = bFound ? std::min(iFirst, tick) : tick;
				bFound = true;
			}
		}
	}
	CHECK(iFirst >= 0 && iFirst < Skill->iDuration);
	return static_cast<unsigned>(iFirst / 2 * 2);
}

inline fs::path WriteCatalog(const CTempDirectory& directory, const json& catalog)
{
	const auto file = directory.path / "runtime.json";
	std::ofstream stream(file, std::ios::binary);
	stream << catalog.dump();
	stream.close();
	CHECK(stream.good());

	return file;
}

NS_END
