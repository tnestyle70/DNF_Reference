#pragma once

#include "UIWidgetBuilder.h"
#include "LoginSettings.h"
#include "Replication.h"

NS_BEGIN(Client)

class CLobbyScreen final
{
public:
	void Update(f32_t elapsed);
	const string& Get_SelectedServer() const;
	int Get_Profile() const;

private:
	// lobby.json의 servers 한 행이다. id는 서버 목록과 대조하고 nameImage는 해당 서버의 이름 그림을 찾는다.
	struct SERVER_DESC
	{
		string strId{};
		string strNameImage{};
	};

	// 초기화할 때만 존재한다. 이미지는 Resource 상대 경로, 사각형은 캔버스 픽셀, 시간은 초로 통일한다.
	// TypeCell, NameCell, CountCell만 행의 왼쪽 위를 기준으로 하는 상대 좌표다.
	struct LOBBY_DESC
	{
		map<string, filesystem::path> Images{};
		UI_RECT Panel{};
		UI_RECT Title{};
		UI_RECT Columns{};
		UI_RECT Connect{};
		UI_RECT Footnote{};
		UI_RECT FirstRow{};
		f32_t fRowPitch{};
		UI_RECT TypeCell{};
		UI_RECT NameCell{};
		UI_RECT CountCell{};
		f32_t fFadeIn{};
		f32_t fFadeOut{};
		vector<SERVER_DESC> Servers{};
	};

	// 레벨에 남는 행이다. 갱신이 필요한 위젯 상태만 보관하고, 클릭과 선택 표시는 같은 rect를 사용한다.
	struct ROW
	{
		string id{};
		UI_RECT rect{};
		shared_ptr<UI_WIDGET_STATE> selected{};
		shared_ptr<UI_WIDGET_STATE> spark{};
		shared_ptr<UI_WIDGET_STATE> hover{};
		shared_ptr<UI_WIDGET_STATE> count{};
	};

private:
	CUIWidgetBuilder m_Builder;
	CLoginSettings m_Settings;
	// 매 프레임 행을 순회하며 같은 위치에서 마우스 판정과 강조 표시를 갱신한다.
	vector<ROW> m_Rows;
	shared_ptr<UI_WIDGET_STATE> m_Notice;
	UI_RECT m_Connect{};
	int m_Selected{}, m_Profile{1};
	f32_t m_FadeIn{}, m_FadeOut{};
	uint64_t m_ServerRevision{};
	bool_t m_Requested{}, m_OpenSlotsWhenOnline{};

public:
	HRESULT Initialize(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context, uint32_t level);

private:
	static HRESULT Load_Layout(LOBBY_DESC& pOutLayout);
	HRESULT Ready_Widgets(const LOBBY_DESC& Layout);
	HRESULT Ready_ServerRows(const LOBBY_DESC& Layout);
};

NS_END
