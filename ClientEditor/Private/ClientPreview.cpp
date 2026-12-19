#include "ClientPreview.h"
#include "GameInstance.h"
#include "FieldPreview.h"
#include "Resources.h"
#include "EffectShowcase.h"
#include "../../Shared/Public/Shared_Defines.h"
#include "Sequence.h"
#include "imgui_impl_dx11.h"

NS_BEGIN(DnfStudio)

ID3D11Texture2D* CClientPreview::Texture() const
{
	return m_Texture.Get();
}

CProfiler& CClientPreview::Profiler()
{
	return m_Profiler;
}

bool CClientPreview::Can_Preview(const Studio& s, bool offline)
{
	if (!s.windows.clientPreview || s.page != s.windows.page)
	{
		return false;
	}
	const bool effect = s.page == TOOL_PAGE::EFFECT;
	const bool sequence = (s.page == TOOL_PAGE::ACTION || s.page == TOOL_PAGE::BOSS) && !s.selectedAction.empty();
	if (!effect && !sequence)
	{
		return false;
	}
	if (offline)
	{
		return true;
	}
	// 로비와 레벨 교체 중에는 게임 백 버퍼를 건드리지 않는다. 독립 패널은 별도로 그린다.
	if (!s.windows.clientConnected || !Read_FieldView())
	{
		return false;
	}
	if (effect)
	{
		return s.windows.bNearPlayer;
	}
	if (s.page == TOOL_PAGE::BOSS)
	{
		// 실습 서버가 보스의 피해를 판정할 때는 같은 동작을 이중 제출하지 않는다.
		return s.commands.mode != RAID_PLAY::PATTERN && s.commands.mode != RAID_PLAY::COMPLETE;
	}
	return s.windows.bActionNearPlayer || !s.windows.strPreviewMotion.empty();
}

void CClientPreview::Prepare(Studio& s, ID3D11DeviceContext* context, bool offline, unsigned copies)
{
	m_Prepared = false;
	m_bOffline = offline;

	if (!Can_Preview(s, offline))
	{
		if (exchange(s.windows.profileRequest, false))
		{
			s.status = "미리보기를 열거나 F7에서 Game을 선택하세요.";
		}

		Close(context);
		return;
	}

	if (!m_Draw)
	{
		m_Draw = make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
	}

	if (offline && !m_Target && !CreateTarget(s.device))
	{
		throw runtime_error("검사용 렌더 타깃 생성 실패");
	}

	if (s.windows.profileRequest)
	{
		s.windows.profileRequest = false;

		if (!m_Profiler.Active())
		{
			m_Profiler.Start(s.device, "out/Profiler/live.csv", 300);
			s.status = "미리보기 300프레임 계측 중";
		}
	}

	if (m_Profiler.Active() && !m_Profiler.Game())
	{
		m_Profiler.BeginFrame(context);
	}

	BuildDrawList(s, offline ? copies : 1);

	if (m_Profiler.Active() && !m_Profiler.Game())
	{
		m_Profiler.EndPlayback();
	}

	m_Prepared = true;
}

static PROFILE_MARKER Read_PreviewMarker(const Studio& s, unsigned vertices)
{
	PROFILE_MARKER marker;

	if (s.page != TOOL_PAGE::EFFECT)
	{
		marker.scene = s.page == TOOL_PAGE::BOSS ? "Boss" : "Sequencer";
		int tick = -1;

		Describe_Sequence(s, marker.action, tick, marker.layers, marker.texture);
		marker.tick = tick;
	}
	else if (Describe_Showcase(s, marker.action, marker.frame, marker.layers, marker.texture, &marker.sheet, &marker.source))
	{
		marker.scene = "All Effects";
	}
	else if (s.resourceIndex)
	{
		marker.scene = "Effect Detail";

		const auto& preview = s.resourceIndex->EffectPreview;
		marker.action = preview.bActionTime ? preview.strAction : preview.strAsset;
		marker.texture = preview.strSolo.empty() ? preview.strAsset : preview.strSolo;

		if (preview.bActionTime)
		{
			marker.tick = int64_t(floor(preview.iStartTick + preview.dSeconds * Dnf::TicksPerSecond + 1e-7));
		}

		marker.layers = 0;

		const auto found = s.resourceIndex->clips.find(marker.texture);

		if (vertices && found != s.resourceIndex->clips.end() && size_t(preview.iFrame) < found->second.frames.size())
		{
			marker.sheet = preview.iFrame;
			marker.source = found->second.frames[marker.sheet].source;
			marker.layers = 1;
		}
	}

	return marker;
}

void CClientPreview::Render(Studio& s, ID3D11DeviceContext* context)
{
	if (!m_Prepared)
	{
		return;
	}

	m_Prepared = false;

	if (m_Target)
	{
		context->OMSetRenderTargets(1, m_Target.GetAddressOf(), nullptr);

		const float clear[4] = {};
		context->ClearRenderTargetView(m_Target.Get(), clear);
	}
	else
	{
		// 판단 1. 시퀀서는 1280×720 좌표를 사용한다. 뷰포트가 줄어도 레터박스 원점까지 포함해
		// DX11 백엔드가 만드는 투영 행렬과 가위 사각형이 같은 위치를 가리키게 한다.
		const auto area = Engine::CGameInstance::Get().Get_Viewport();

		const float x = area.Width / 1280.f;
		const float y = area.Height / 720.f;

		if (x > 0 && y > 0)
		{
			const ImVec2 size = ImGui::GetIO().DisplaySize;

			m_Frame.DisplayPos = {-area.TopLeftX / x, -area.TopLeftY / y};
			m_Frame.DisplaySize = {size.x / x, size.y / y};
			m_Frame.FramebufferScale = {x, y};
		}
	}

	// 판단 2. 효과 한 장의 샘플링과 DX11 명령 제출을 구별한다. 상태 변경용 콜백은 DrawIndexed를 호출하지 않는다.
	unsigned draws = 0;
	const bool recording = m_Profiler.Active() && !m_Profiler.Game();

	if (recording)
	{
		for (const auto& command : m_Draw->CmdBuffer)
		{
			if (!command.UserCallback && command.ElemCount)
			{
				++draws;
			}
		}

		m_Profiler.BeginDraw(context);
	}

	// ImGui 1.92는 새 글자와 크기별 글꼴을 요청한 프레임에 업로드한다. 게임 합성이 첫 제출이므로
	// 같은 프레임의 텍스처 변경 목록을 전달해야 한글과 새 글꼴 크기의 TexID가 유효하다.
	m_Frame.Textures = ImGui::GetDrawData()->Textures;
	ImGui_ImplDX11_RenderDrawData(&m_Frame);
	m_Frame.Textures = nullptr;

	if (recording)
	{
		m_Profiler.EndDraw(context, draws, m_Draw->VtxBuffer.Size);
		m_Profiler.Mark_Last(Read_PreviewMarker(s, m_Draw->VtxBuffer.Size));

		if (!m_Profiler.Active())
		{
			if (m_bOffline)
			{
				m_Profiler.Finish(context);
			}
			else
			{
				m_Profiler.Finish_Live(context);
			}
		}
	}
}

void CClientPreview::Close(ID3D11DeviceContext* context)
{
	m_Prepared = false;
	m_Frame.Clear();
	m_Draw.reset();
	m_Target.Reset();
	m_Texture.Reset();

	if (!m_Profiler.Game())
	{
		m_Profiler.Finish_Live(context);
	}
}

void CClientPreview::BuildDrawList(Studio& s, unsigned copies)
{
	// 게임에 보내는 명령에는 도구 메뉴·창 테두리가 없다. 원본 클립과 박스 평가 함수만 재사용한다.
	m_Draw->_ResetForNewFrame();
	m_Draw->PushTexture(ImGui::GetIO().Fonts->TexRef);
	m_Draw->PushClipRect({0, 0}, {1280, 720});

	if (s.page == TOOL_PAGE::EFFECT)
	{
		// 실시간 출력은 한 번이다. 독립 부하 검사만 같은 프레임을 여러 번 겹쳐 그린다.
		for (unsigned i = 0; i < copies; ++i)
		{
			DrawClientEffect(s, *m_Draw);
		}
	}
	else
	{
		DrawClientSequence(s, *m_Draw);
	}

	m_Draw->PopClipRect();
	m_Draw->PopTexture();
	m_Frame.Clear();
	m_Frame.DisplaySize = {1280, 720};
	m_Frame.FramebufferScale = {1, 1};
	m_Frame.Valid = true;
	m_Frame.AddDrawList(m_Draw.get());
}

// 검사만 별도 표면이 필요하다. 실행 중인 게임에서는 HUD가 그려진 현재 백 버퍼에 바로 제출한다.
bool CClientPreview::CreateTarget(ID3D11Device* device)
{
	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = 1280;
	desc.Height = 720;
	desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

	if (FAILED(device->CreateTexture2D(&desc, nullptr, &m_Texture)) ||
		FAILED(device->CreateRenderTargetView(m_Texture.Get(), nullptr, &m_Target)))
	{
		return false;
	}

	return true;
}

NS_END
