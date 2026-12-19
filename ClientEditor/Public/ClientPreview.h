#pragma once

#include "Studio.h"
#include "Profiler.h"

NS_BEGIN(DnfStudio)

// Editor의 렌더 스레드가 만들고 같은 스레드에서 해제한다. 화면과 시간은 저작 데이터에 포함하지 않는다.
class CClientPreview final
{
public:
	CClientPreview() = default;
	CClientPreview(const CClientPreview&) = delete;
	CClientPreview& operator=(const CClientPreview&) = delete;

	// 현재 커서의 그리기 명령을 준비한 뒤 게임과 같은 장치에서 한 번만 제출한다.
public:
	void Prepare(Studio& studio, ID3D11DeviceContext* context, bool offline, unsigned copies = 1);
	void Render(Studio& studio, ID3D11DeviceContext* context);
	void Close(ID3D11DeviceContext* context);
	ID3D11Texture2D* Texture() const;
	CProfiler& Profiler();
	static bool Can_Preview(const Studio& s, bool offline);

private:
	void BuildDrawList(Studio& studio, unsigned copies);

	// 렌더 타깃의 수명은 텍스처보다 짧다. 그리기 명령과 GPU 시간 표본은 프레임 간 재사용한다.
private:
	ComPtr<ID3D11Texture2D> m_Texture;
	ComPtr<ID3D11RenderTargetView> m_Target;
	unique_ptr<ImDrawList> m_Draw;
	ImDrawData m_Frame;
	bool m_Prepared = false;
	bool m_bOffline = false;
	CProfiler m_Profiler;

private:
	bool CreateTarget(ID3D11Device* device);
};

NS_END
