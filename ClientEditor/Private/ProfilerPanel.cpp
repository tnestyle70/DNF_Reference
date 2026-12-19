#include "Profiler.h"
#include "Studio.h"
#include "ToolWindows.h"
#include "imgui.h"

NS_BEGIN(DnfStudio)

static const fs::path CaptureFolder = "out/Profiler/Captures";

double CProfiler::Milliseconds(int64_t counts) const
{
	return 1000. * double(counts) / double(m_Frequency.QuadPart);
}

double CProfiler::Interval(unsigned index) const
{
	return index ? Milliseconds(m_Samples[index].Playback.Start.QuadPart -
		m_Samples[index - 1].Playback.Start.QuadPart) : 0.;
}

double CProfiler::Gpu(const SAMPLE& sample)
{
	return sample.iGpuFrequency ? 1000. * double(sample.iGpuTicks) / double(sample.iGpuFrequency) : -1.;
}

static double Mean(const vector<double>& values)
{
	return accumulate(values.begin(), values.end(), 0.) / double(values.size());
}

static double P95(vector<double>& values)
{
	const auto at = values.begin() + ((values.size() * 95 + 99) / 100 - 1);

	nth_element(values.begin(), at, values.end());

	return *at;
}

// 간격의 첫 행은 이전 프레임이 없어 null이다. GPU 지연은 결과를 회수한 시점과 원본 행의 거리다.
Json CProfiler::Capture(unsigned recent) const
{
	if (!m_iCompleted)
	{
		throw runtime_error("완료된 프레임이 없습니다.");
	}

	Json frames = Json::array();
	const unsigned first = recent && recent < m_iCompleted ? m_iCompleted - recent : 0;

	for (unsigned i = first; i < m_iCompleted; ++i)
	{
		const auto& row = m_Samples[i];
		const auto& tag = row.Marker;
		const auto scope = [&](const char* name, const CPU_SPAN& span)
		{
			return Json{{"name", name}, {"beginTick", span.Start.QuadPart},
				{"endTick", span.Start.QuadPart + span.iCounts}, {"durationMs", Milliseconds(span.iCounts)}};
		};

		frames.push_back({
			{"sample", i}, {"frameIntervalMs", i ? Json(Interval(i)) : Json(nullptr)},
			{"cpuMs", Milliseconds(row.Playback.iCounts + row.Draw.iCounts)},
			{"cpuScopes", Json::array({scope(m_bGame ? "Update" : "Playback", row.Playback), scope("Draw", row.Draw)})},
			{"gpuStatus", row.pStatus}, {"gpuMs", row.iGpuFrequency ? Json(Gpu(row)) : Json(nullptr)},
			{"gpuLatencyFrames", row.iLatency ? Json(row.iLatency) : Json(nullptr)},
			{"drawCalls", row.iDrawCalls}, {"vertices", row.iVertices},
			{"scene", tag.scene}, {"action", tag.action}, {"pattern", tag.pattern}, {"texture", tag.texture},
			{"tick", tag.tick}, {"frame60", tag.frame}, {"sheet", tag.sheet}, {"source", tag.source}, {"layers", tag.layers}
		});
	}

	return Json{{"version", 1}, {"adapter", m_strAdapter}, {"ticksPerSecond", m_Frequency.QuadPart},
		{"scope", m_bGame ? "Game" : "Preview"}, {"frames", move(frames)}};
}

void CProfiler::Save_Capture(const fs::path& path, unsigned recent) const
{
	const auto data = Capture(recent);
	fs::create_directories(path.parent_path());
	ofstream file;
	file.exceptions(ios::failbit | ios::badbit);
	file.open(path, ios::binary);
	file << data.dump(1) << '\n';
	file.close();
}

static Json Summarize(const Json& data, const string& label)
{
	const auto& frames = data.at("frames");
	const auto& scope = data.at("scope").get_ref<const string&>();

	if (data.at("version") != 1 || !frames.is_array() || frames.empty() || frames.size() > 3600 ||
		(scope != "Game" && scope != "Preview"))
	{
		throw runtime_error("지원하지 않는 캡처 형식입니다.");
	}

	vector<double> cpu, gpu;

	for (const auto& frame : frames)
	{
		cpu.push_back(frame.at("cpuMs").get<double>());

		if (frame.at("gpuStatus") == "ok")
		{
			gpu.push_back(frame.at("gpuMs").get<double>());
		}
	}

	return Json{{"name", label}, {"scope", scope}, {"count", cpu.size()}, {"gpuCount", gpu.size()},
		{"adapter", data.at("adapter").get<string>()}, {"mean", Mean(cpu)}, {"p95", P95(cpu)},
		{"gpuMean", gpu.empty() ? -1. : Mean(gpu)}, {"gpuP95", gpu.empty() ? -1. : P95(gpu)}};
}

void CProfiler::Load_Comparison(const fs::path& path, size_t slot)
{
	if (fs::file_size(path) > 32 * 1024 * 1024)
	{
		throw runtime_error("캡처 파일 크기가 32MB를 넘습니다.");
	}

	ifstream file(path, ios::binary);
	auto summary = Summarize(Json::parse(file), path.filename().string());

	m_Comparison.at(slot) = move(summary);
}

static string Ms(double value)
{
	return value < 0 ? "-" : format("{:.4f}", value);
}

void CProfiler::Draw_History()
{
	ImGui::SeparatorText("Timeline    /    ms");
	ImGui::Checkbox("자동 추적", &m_bFollow);
	ImGui::SameLine();
	ImGui::Checkbox("GPU 완료 우선", &m_bGpuFirst);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(116);
	ImGui::DragInt("분석 프레임", &m_iHistory, 1.f, 1, 3600, "%d", ImGuiSliderFlags_AlwaysClamp);

	const int last = int(m_iCompleted) - 1;

	if (m_bFollow)
	{
		m_iCursor = last;

		if (m_bGpuFirst)
		{
			while (m_iCursor && !m_Samples[m_iCursor].iGpuFrequency)
			{
				--m_iCursor;
			}

			if (!m_Samples[m_iCursor].iGpuFrequency)
			{
				m_iCursor = last;
			}
		}
	}

	m_iCursor = clamp(m_iCursor, 0, last);

	// 멈춘 뒤에도 선택한 행이 계속 보이도록 분석 구간을 커서 근처에 둔다.
	const int end = min(last, max(m_iHistory - 1, m_iCursor + (m_bFollow ? m_iHistory - 1 : m_iHistory / 2)));
	const int first = max(0, end + 1 - m_iHistory);
	vector<double> cpu, gpu;
	double peak = .00001;
	int slow = first;

	for (int i = first; i <= end; ++i)
	{
		const auto& row = m_Samples[i];
		const double cost = Milliseconds(row.Playback.iCounts + row.Draw.iCounts);

		if (cpu.empty() || cost > cpu[slow - first])
		{
			slow = i;
		}

		cpu.push_back(cost);

		if (row.iGpuFrequency)
		{
			gpu.push_back(Gpu(row));
		}

		peak = max({peak, cost, Gpu(row)});
	}

	const auto width = max(50.f, ImGui::GetContentRegionAvail().x);
	const ImVec2 area(width, 92.f);
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton("##samplePlot", area);

	const auto pick = [&]()
	{
		return clamp(int(round((ImGui::GetIO().MousePos.x - pos.x) / width * (end - first))) + first, first, end);
	};

	if (ImGui::IsItemActive())
	{
		m_bFollow = false;
		m_iCursor = pick();
	}

	auto* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(pos, {pos.x + width, pos.y + area.y}, IM_COL32(14, 21, 34, 255), 4.f);

	const auto point = [&](int i, double value)
	{
		return ImVec2(pos.x + (width - 1) * (i - first) / max(1, end - first),
			pos.y + area.y - 3.f - float(value / peak) * (area.y - 8.f));
	};
	constexpr ImU32 cpuColor = IM_COL32(71, 210, 255, 255), gpuColor = IM_COL32(255, 184, 79, 255);

	for (int i = first; i <= end; ++i)
	{
		const int prev = max(i - 1, first);
		list->AddLine(point(prev, cpu[prev - first]), point(i, cpu[i - first]), cpuColor, 1.6f);

		const double current = Gpu(m_Samples[i]), prior = Gpu(m_Samples[prev]);

		if (current >= 0.)
		{
			if (prior >= 0. && prev != i)
			{
				list->AddLine(point(prev, prior), point(i, current), gpuColor, 1.6f);
			}
			else
			{
				list->AddCircleFilled(point(i, current), 2.f, gpuColor);
			}
		}
	}

	list->AddLine(point(m_iCursor, 0.), point(m_iCursor, peak), IM_COL32_WHITE, 1.5f);

	if (ImGui::IsItemHovered())
	{
		const auto i = pick();
		ImGui::SetTooltip("#%d   CPU %.4f    GPU %s", i, cpu[i - first], Ms(Gpu(m_Samples[i])).c_str());
	}

	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(cpuColor), "CPU  평균 %.4f   P95 %.4f", Mean(cpu), P95(cpu));
	ImGui::SameLine();
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(gpuColor), "GPU  평균 %s   P95 %s   (%d/%d)",
		Ms(gpu.empty() ? -1. : Mean(gpu)).c_str(), Ms(gpu.empty() ? -1. : P95(gpu)).c_str(), int(gpu.size()), int(cpu.size()));
	ImGui::SetNextItemWidth(max(80.f, width - 178.f));

	if (ImGui::SliderInt("##cursor", &m_iCursor, 0, last, "Frame  #%d", ImGuiSliderFlags_AlwaysClamp))
	{
		m_bFollow = false;
	}

	ImGui::SameLine();

	if (ImGui::Button("CPU 최대 프레임"))
	{
		m_iCursor = slow;
		m_bFollow = false;
	}

	const auto& row = m_Samples[m_iCursor];
	const auto& tag = row.Marker;
	ImGui::TextWrapped("%s %.4f    Draw %.4f    시작 간격 %s    GPU %s  %s   %s",
		m_bGame ? "Update" : "Playback", Milliseconds(row.Playback.iCounts), Milliseconds(row.Draw.iCounts),
		Ms(m_iCursor ? Interval(m_iCursor) : -1.).c_str(), Ms(Gpu(row)).c_str(), row.pStatus,
		row.iLatency ? format("+{}F", row.iLatency).c_str() : "");
	ImGui::Text("%sDraw %u    정점 %u", m_bGame ? "VI Buffer " : "", row.iDrawCalls, row.iVertices);
	ImGui::SameLine();
	ImGui::TextWrapped("%s    %s", tag.scene.c_str(), tag.action.c_str());

	const auto number = [](int64_t v) { return v < 0 ? string("-") : to_string(v); };
	ImGui::TextWrapped("틱 %s    60Hz %s    시트 %s    원본 %s    레이어/박스 %s    %s",
		number(tag.tick).c_str(), number(tag.frame).c_str(), number(tag.sheet).c_str(),
		number(tag.source).c_str(), number(tag.layers).c_str(), tag.texture.c_str());

	if (!tag.pattern.empty())
	{
		ImGui::TextWrapped("패턴 · %s", tag.pattern.c_str());
	}
}

void CProfiler::Draw_Comparison()
{
	ImGui::SeparatorText("Capture    /    JSON · A/B 비교");
	ImGui::SetNextItemWidth(138.f);
	ImGui::InputTextWithHint("##name", "idle / play", m_Label.data(), m_Label.size());
	ImGui::SetItemTooltip("캡처 이름에는 영문, 숫자, - 또는 _ 를 사용합니다.");
	ImGui::SameLine();
	ImGui::Checkbox("최근만", &m_bRecent);
	ImGui::SameLine();
	ImGui::BeginDisabled(!m_bRecent);
	ImGui::SetNextItemWidth(92.f);
	ImGui::DragInt("저장 수", &m_iSave, 1.f, 1, 3600, "%d", ImGuiSliderFlags_AlwaysClamp);
	ImGui::EndDisabled();

	const unsigned recent = m_bRecent ? unsigned(m_iSave) : 0;
	ImGui::SameLine();
	ImGui::BeginDisabled(Active() || !m_iCompleted);

	if (ImGui::Button("JSON 저장"))
	{
		SYSTEMTIME time{};

		GetLocalTime(&time);

		const string label = m_Label.data();

		if (label.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != string::npos)
		{
			m_strNotice = "캡처 이름에는 영문, 숫자, - 또는 _ 를 사용하세요.";
		}
		else
		{
			const auto file = CaptureFolder / format("{}{}_{:04}{:02}{:02}_{:02}{:02}{:02}_{:03}.json",
				label.empty() ? "" : label + "_", m_bGame ? "Game" : "Preview", time.wYear, time.wMonth,
				time.wDay, time.wHour, time.wMinute, time.wSecond, time.wMilliseconds);

			try
			{
				Save_Capture(file, recent);
				m_File = file;
				m_strNotice = file.generic_string();
			}
			catch (const exception& err)
			{
				m_strNotice = string("캡처 저장 실패 · ") + err.what();
			}
		}
	}

	for (int i = 0; i < 2; ++i)
	{
		ImGui::SameLine();

		if (ImGui::Button(i ? "현재 → B" : "현재 → A"))
		{
			m_Comparison[i] = Summarize(Capture(recent), "현재 이력");
		}
	}

	ImGui::EndDisabled();
	ImGui::SetNextItemWidth(max(120.f, ImGui::GetContentRegionAvail().x - 210.f));

	if (ImGui::BeginCombo("##captures", m_File.empty() ? "저장된 캡처 선택" : m_File.filename().string().c_str()))
	{
		try
		{
			if (ImGui::IsWindowAppearing())
			{
				m_Files.clear();

				if (fs::exists(CaptureFolder))
				{
					for (const auto& entry : fs::directory_iterator(CaptureFolder))
					{
						if (entry.is_regular_file() && entry.path().extension() == ".json")
						{
							m_Files.push_back(entry.path());
						}
					}

					sort(m_Files.rbegin(), m_Files.rend());
				}
			}

			if (m_Files.empty())
			{
				ImGui::TextDisabled("out/Profiler/Captures · 저장된 파일 없음");
			}

			for (const auto& path : m_Files)
			{
				if (ImGui::Selectable(path.filename().string().c_str(), path == m_File))
				{
					m_File = path;
				}
			}
		}
		catch (const exception& err)
		{
			m_strNotice = err.what();
		}

		ImGui::EndCombo();
	}

	for (int i = 0; i < 2; ++i)
	{
		ImGui::SameLine();

		const bool load = ImGui::Button(i ? "파일 → B" : "파일 → A");

		if (load && !m_File.empty())
		{
			Load_Comparison(m_File, i);
		}
	}

	for (int i = 0; i < 2; ++i)
	{
		const auto& stats = m_Comparison[i];

		if (!stats.empty())
		{
			ImGui::TextWrapped("%c   %s    CPU 평균 %.4f  P95 %.4f    GPU %s  P95 %s   (%d/%d)", 'A' + i,
				stats.at("scope").get_ref<const string&>().c_str(), stats.at("mean").get<double>(),
				stats.at("p95").get<double>(), Ms(stats.at("gpuMean").get<double>()).c_str(),
				Ms(stats.at("gpuP95").get<double>()).c_str(), stats.at("gpuCount").get<int>(), stats.at("count").get<int>());

			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s · %s", stats.at("name").get_ref<const string&>().c_str(),
					stats.at("adapter").get_ref<const string&>().c_str());
			}
		}
	}

	const auto& a = m_Comparison[0];
	const auto& b = m_Comparison[1];

	if (!a.empty() && !b.empty())
	{
		if (a.at("scope") != b.at("scope") || a.at("adapter") != b.at("adapter"))
		{
			ImGui::TextDisabled("측정 범위 또는 어댑터가 달라 차이 계산을 생략했습니다.");
		}
		else
		{
			ImGui::Text("B - A    CPU 평균 %+.4f    P95 %+.4f ms", b.at("mean").get<double>() - a.at("mean").get<double>(),
				b.at("p95").get<double>() - a.at("p95").get<double>());

			if (a.at("gpuCount") != 0 && b.at("gpuCount") != 0)
			{
				ImGui::SameLine();
				ImGui::Text("GPU 평균 %+.4f", b.at("gpuMean").get<double>() - a.at("gpuMean").get<double>());
			}
		}
	}
}

void CProfiler::Draw_Panel(Studio& s, ID3D11DeviceContext* context, bool offline, bool canPreview)
{
	auto& windows = s.windows;
	const auto& work = windows.Work;
	const float width = float(work.right - work.left), height = float(work.bottom - work.top);
	const float w = min(814.f * windows.fontPixels / 20.f, width - 24.f);
	const float h = min(620.f * windows.fontPixels / 20.f, height - 42.f);
	ImGui::SetNextWindowPos({work.right - w - 12.f, work.top + 32.f}, ImGuiCond_Appearing);
	ImGui::SetNextWindowSize({w, h}, ImGuiCond_FirstUseEver);

	if (exchange(windows.focusProfiler, false))
	{
		ImGui::SetNextWindowFocus();

		if (!Active())
		{
			m_bCaptureGame = !offline && !canPreview;
		}
	}

	if (!ImGui::Begin("Composition Profiler    /    F7###DnfProfiler", &windows.profiler, ImGuiWindowFlags_NoDocking))
	{
		ImGui::End();
		return;
	}

	ImGui::BeginDisabled(Active());

	if (ImGui::RadioButton("Preview", !m_bCaptureGame))
	{
		m_bCaptureGame = false;
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(offline);

	if (ImGui::RadioButton("Game", m_bCaptureGame))
	{
		m_bCaptureGame = true;
	}

	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::SetNextItemWidth(100.f);
	ImGui::DragInt("프레임", &m_iCount, 1.f, 1, 3600, "%d", ImGuiSliderFlags_AlwaysClamp);
	ImGui::EndDisabled();
	ImGui::SameLine();

	if (Active())
	{
		if (ImGui::Button("Capture 중지"))
		{
			Finish_Live(context);
		}
	}
	else
	{
		ImGui::BeginDisabled(m_bCaptureGame ? offline : !canPreview);

		const bool start = ImGui::Button("Capture 시작");
		ImGui::EndDisabled();

		if (start)
		{
			Start(s.device, m_bCaptureGame ? "out/Profiler/game.csv" : "out/Profiler/live.csv",
				unsigned(clamp(m_iCount, 1, 3600)), m_bCaptureGame);
		}

		ImGui::SameLine();

		if (!start && ImGui::Button("이력 초기화"))
		{
			m_Samples.clear();
			m_iCompleted = 0;
			m_strNotice.clear();
		}
	}

	ImGui::SameLine();
	ImGui::Text("%u / %zu", m_iCompleted, m_Samples.size());

	if (!m_bCaptureGame && !canPreview)
	{
		ImGui::TextWrapped("All Effects 또는 시퀀서의 Client Preview를 켜세요. 서버 재생은 Game에서 측정합니다.");
	}

	if (m_iCompleted)
	{
		ImGui::TextDisabled("%s   /   %s   /   %s", m_bGame ? "Game" : "Preview", m_strAdapter.c_str(),
			m_bGame ? "Update + HUD까지 · Present 제외" : "목록 구성 + DX11 제출 · 패널 제외");
		Draw_History();
	}
	else
	{
		ImGui::TextWrapped("대기 장면을 수집한 뒤 현재 → A, 같은 카메라로 재생한 뒤 현재 → B를 선택하세요.");
	}

	try
	{
		Draw_Comparison();
	}
	catch (const exception& error)
	{
		m_strNotice = string("캡처 파일 오류 · ") + error.what();
	}

	ImGui::TextWrapped("%s", m_strNotice.c_str());
	ImGui::End();
}

NS_END
