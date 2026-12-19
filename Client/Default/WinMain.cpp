#include "ClientTool.h"

// 기본 실행은 창과 게임만 연다.
int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR pCmdLine, int iCmdShow)
{
	return Client::Run_Client(hInstance, iCmdShow, pCmdLine, {});
}
