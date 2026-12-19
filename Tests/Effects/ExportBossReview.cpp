// 저작 도구의 비공개 합성기를 검사 실행 파일에서만 한 번 컴파일한다.
// 같은 cpp의 obj는 링크 목록에서 제외하므로 게임이나 편집기에 내보내기 의존성이 없다.
#include "StudioMain.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "../../ClientEditor/Private/EffectShowcase.cpp"

using namespace DnfStudio;

static void Export_Clip(View& view, EffectShowcase& show, ID3D11Texture2D* pReadback, const string& path)
{
	const string command = "ffmpeg.exe -v error -f rawvideo -pix_fmt rgba -s 1280x720 -r " +
		to_string(int(Rate)) + " -i pipe:0 -an -c:v libx264 -threads 5 -preset veryfast -crf 16 "
		"-g 30 -pix_fmt yuv420p -movflags +faststart -y " + path;
	unique_ptr<FILE, decltype(&_pclose)> pipe(_popen(command.c_str(), "wb"), &_pclose);
	if (!pipe)
	{
		throw runtime_error("ffmpeg");
	}

	for (int n = show.First(); n < show.End(); ++n)
	{
		show.frame = n;
		// 자일 감금처럼 한 클립 중에도 전장이 바뀐다.
		auto* pTexture = view.doc.Texture(show.Background());
		if (!pTexture)
		{
			throw runtime_error(show.Background());
		}

		ImGui_ImplDX11_NewFrame();
		ImGui::NewFrame();
		auto& draw = *ImGui::GetBackgroundDrawList();
		draw.AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(pTexture)), {0, 0}, {1280, 720});
		show.Draw(view.doc, draw, {0, 0}, 1);
		ImGui::Render();
		view.context->OMSetRenderTargets(1, view.rtv.GetAddressOf(), nullptr);
		ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
		view.context->CopyResource(pReadback, view.target.Get());

		D3D11_MAPPED_SUBRESOURCE mapped{};
		if (FAILED(view.context->Map(pReadback, 0, D3D11_MAP_READ, 0, &mapped)))
		{
			throw runtime_error("WARP readback");
		}

		bool ok = true;
		for (int y = 0; y < 720 && ok; ++y)
		{
			const auto* src = static_cast<const char*>(mapped.pData) + y * mapped.RowPitch;
			ok = fwrite(src, 1, 5120, pipe.get()) == 5120;
		}
		view.context->Unmap(pReadback, 0);
		if (!ok)
		{
			throw runtime_error("ffmpeg write");
		}
	}

	if (_pclose(pipe.release()) != 0)
	{
		throw runtime_error(path);
	}
}

static void Export_Bosses(string_view clip)
{
	View view;
	const D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0};
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 1, D3D11_SDK_VERSION,
								  &view.device, nullptr, &view.context)))
	{
		throw runtime_error("WARP");
	}
	view.Target(1280, 720);
	view.InitializeImGui();
	view.Wait_OfflineDocuments();
	auto& studio = view.doc;
	studio.page = TOOL_PAGE::EFFECT;
	studio.windows.Work = {0, 0, 1280, 720};
	auto& io = ImGui::GetIO();
	io.DisplaySize = {1280, 720};
	io.DeltaTime = 1.f / Rate;

	D3D11_TEXTURE2D_DESC desc{};
	view.target->GetDesc(&desc);
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	desc.Usage = D3D11_USAGE_STAGING;
	ComPtr<ID3D11Texture2D> cpu;
	if (FAILED(view.device->CreateTexture2D(&desc, nullptr, &cpu)))
	{
		throw runtime_error("readback texture");
	}

	Json catalog = Json::array();
	bool found = false;
	for (const auto group : {EFFECT_GROUP::PARADOX, EFFECT_GROUP::VENUS, EFFECT_GROUP::HARBOR})
	{
		const bool maze = group == EFFECT_GROUP::PARADOX;
		const bool harbor = group == EFFECT_GROUP::HARBOR;
		Select_Showcase(studio, group);
		auto show = studio.resourceIndex->showcase;
		if (!show || show->group != group || show->entries.empty())
		{
			throw runtime_error("All Effects " + studio.status);
		}

		for (int i = 0; i < int(show->entries.size()); ++i)
		{
			show->Select(studio, i);
			const auto& entry = show->entries.at(i);
			const string id = (maze ? "paradox-" : harbor ? "harbor-" : "venus-") + to_string(i);
			const string path = "clips/" + id + ".mp4";
			Json item = {{"maze", maze}, {"harbor", harbor}, {"id", id}, {"index", i}, {"name", entry.name},
				{"action", entry.action}, {"actor", entry.actor}, {"gate", entry.gate}, {"phase", entry.phase},
				{"boss", entry.documentName}, {"windup", entry.windup}, {"formation", entry.formation},
				{"frames", show->End() - show->First()}, {"fps", int(Rate)}, {"path", path}};
			if (maze)
			{
				if (const auto* rule = Shared::Find_ParadoxPattern(entry.action))
				{
					item["windup"] = rule->windup;
					item["name"] = rule->name;
					item["gate"] = rule->floor;
					item["actor"] = rule->actor;
				}
			}
			else if (harbor)
			{
				const auto rule = Harbor_Rules(studio).at(i);
				item["name"] = rule.name;
				item["damage"] = rule.damage;
				item["radius"] = rule.radius;
				item["start"] = rule.start;
				item["areas"] = Json::array();
				for (const auto& cue : entry.cues)
				{
					item["areas"].push_back({{"hit", cue.hitTick}, {"end", cue.endTick}, {"x", cue.x}, {"y", cue.y}});
				}
			}
			else
			{
				const auto& row = studio.game.at("venusPatterns").at(i);
				item["boss"] = row.at("boss");
				item["name"] = row.at("name");
				item["action"] = format("venus.{}.{}.{}", entry.gate, entry.phase, entry.pattern);
				item["windup"] = row.at("windup");
				item["activeTicks"] = entry.activeTicks;
				item["logicDuration"] = row.at("logicDuration");
			}
			if (clip.empty() || clip == id || (clip == "harbor" && harbor) ||
				(clip == "venus" && group == EFFECT_GROUP::VENUS))
			{
				Export_Clip(view, *show, cpu.Get(), "out/BossReview/" + path);
				found = true;
				printf("%s %s %d frames\n", id.c_str(), entry.name.c_str(), show->End() - show->First());
				fflush(stdout);
			}
			catalog.push_back(item);
		}
	}
	if (!found)
	{
		throw runtime_error("Unknown clip " + string(clip));
	}
	ofstream("out/BossReview/catalog.json") << catalog.dump(2) << '\n';
}

int main(int argc, char** argv)
{
	try
	{
		if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
		{
			return 1;
		}
		Export_Bosses(argc > 1 ? argv[1] : "");
		CoUninitialize();
		return 0;
	}
	catch (const exception& e)
	{
		fprintf(stderr, "%s\n", e.what());
		return 1;
	}
}
