#include "CharacterSelection.h"
#include "SpriteAsset.h"

NS_BEGIN(Client)

CCharacterSelection& CCharacterSelection::Get()
{
	static CCharacterSelection selection;

	return selection;
}

// 로비의 행 순서가 달라져도 마을의 채팅 제목과 같은 서버 이름을 표시한다.
wstring CCharacterSelection::Get_ServerName(const string& strServer)
{
	static const map<string, wstring> Names{
		{"cain", L"카인"}, {"diregie", L"디레지에"}, {"siroco", L"시로코"}, {"prey", L"프레이"},
		{"casillas", L"카시야스"}, {"hilder", L"힐더"}, {"anton", L"안톤"}, {"bakal", L"바칼"}};
	const auto Found = Names.find(strServer);

	return Found != Names.end() ? Found->second : CSpriteAsset::To_Wide(strServer);
}

NS_END
