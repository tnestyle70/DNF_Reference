#pragma once

#include "ClientTool.h"
#include "Studio_Defines.h"

NS_BEGIN(DnfStudio)

struct View;
struct Studio;
class CEditorSession;

// WinMain에서 한 번 등록한다. 게임이 빌려 준 장치는 View가 닫힐 때까지만 사용한다.
class CClientEditor final : public Client::IClientTool
{
private:
	CClientEditor() = default;
	~CClientEditor() override;
	CClientEditor(const CClientEditor&) = delete;
	CClientEditor& operator=(const CClientEditor&) = delete;

public:
	static CClientEditor& Get();

	// 게임의 레벨 교체 전후에 후보를 준비·확정하고 HUD 위에 도구를 그린다.
	void Update_ChangeLevel(float fTimeDelta) override;
	void Finish_ChangeLevel() override;
	void Begin_Render() override;
	void Render() override;
	HRESULT Present_Windows() override;
	bool Handle_Message(HWND hWnd, UINT iMessage, WPARAM wParam, LPARAM lParam) override;

	// 저작 중인 문서와 이미 입장한 방은 다를 수 있다. 현재 표시할 자료만 빌려 준다.
	Studio* Get_Studio();
	CEditorSession* Get_Session();
	void Report_Error(const string& strError) override;
	void Shutdown() override;

private:
	// F1은 보이기만 전환한다. 창을 숨겨도 문서와 연습 월드의 수명은 유지한다.
	unique_ptr<View> m_View;

public:
	HRESULT Initialize(HWND hWnd, ID3D11Device* pDevice, ID3D11DeviceContext* pContext) override;
	int Run_Check() override;
};

int RunEditorCheck();

NS_END
