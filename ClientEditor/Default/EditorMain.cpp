#include "ClientEditor.h"

// Client가 만든 창에 도구 객체 하나를 추가한다. 게임 진입과 프레임 루프는 Client와 공유한다.
int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR pCmdLine, int iCmdShow)
{
	const Client::CLIENT_START Start{L"DNFClientEditor", L"ClientEditor", &DnfStudio::CClientEditor::Get()};

	return Client::Run_Client(hInstance, iCmdShow, pCmdLine, Start);
}
