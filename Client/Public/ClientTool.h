#pragma once

#include "Client_Defines.h"

NS_BEGIN(Client)

// 게임이 도구에 빌려 주는 것은 창, 장치와 프레임 경계뿐이다. 도구의 문서와 연습 월드는 구현 쪽이 소유한다.
class IClientTool
{
public:
	virtual ~IClientTool() = default;

	// Begin_Frame 직전 요청을 제출하고, 레벨 초기화 결과를 받은 직후에만 전환을 확정한다.
	virtual void Update_ChangeLevel(f32_t fTimeDelta) = 0;
	virtual void Finish_ChangeLevel() = 0;
	virtual void Begin_Render() = 0;
	virtual void Render() = 0;
	// 게임 창의 표시가 성공한 뒤에만 이번 프레임의 도구 창을 제출한다.
	virtual HRESULT Present_Windows() = 0;

	// 처리한 메시지만 게임 입력에서 제외한다. 일반 실행에서는 이 인터페이스를 등록하지 않는다.
	virtual bool_t Handle_Message(HWND hWnd, UINT iMessage, WPARAM wParam, LPARAM lParam) = 0;
	virtual void Report_Error(const string& strError) = 0;
	virtual void Shutdown() = 0;

	// 장치 생성 이후 한 번 초기화한다. 창이 필요 없는 검사도 같은 작업 폴더를 사용한다.
	virtual HRESULT Initialize(HWND hWnd, ID3D11Device* pDevice, ID3D11DeviceContext* pContext) = 0;
	virtual int Run_Check() = 0;
};

// 실행 파일별 차이는 시작 시 한 번 전달한다. 두 실행 파일은 같은 메시지 루프와 CMainApp을 사용한다.
struct CLIENT_START
{
	const wchar_t* pWindowClass = L"DNFClient";
	const wchar_t* pTitle = L"Client";
	IClientTool* pTool{};
};

int Run_Client(HINSTANCE hInstance, int iCmdShow, const wchar_t* pCmdLine, const CLIENT_START& Start);

NS_END
