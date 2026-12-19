#include "RaidResources.h"
#include "Sprite.h"
#include "SpriteAnimation.h"
#include "RaidActions.h"
#include "ClientEditor.h"
#include "EditorSession.h"
#include "Studio.h"

NS_BEGIN(DnfStudio)

const Engine::SPRITE_FRAME& RAID_CLIP::Sample(double seconds) const
{
	// 커서를 과거로 돌려도 같은 표본이 나와야 한다. 프레임마다 정수 인덱스를 누적하지 않는다.
	const size_t iStep = Engine::CSpriteAnimation::Sample_Frame(seconds * fps, sheet.Frames.size(),
															   Engine::SPRITE_PLAYBACK::LOOP);

	return sheet.Frames.at(iStep);
}

RAID_CLIP ReadClip(const Json& source, const string& expected)
{
	RAID_CLIP clip;
	auto& part = clip.sheet;
	part.strTexture = source.at("sheet").get<string>();

	const auto size = source.at("size").get<array<int, 2>>();
	const auto& frames = source.at("frames");
	clip.fps = source.at("fps").get<float>();

	// 판단 1. 프레임의 기준은 해당 보스의 한 장이다. 다른 폴더나 0 크기를 허용하면 UV가 달라진다.
	if (part.strTexture != expected || size[0] <= 0 || size[1] <= 0 || size[0] > 16384 || size[1] > 16384 ||
		!(clip.fps > 0 && clip.fps <= 120) || !frames.is_array() || frames.empty() || frames.size() > 4096)
	{
		throw runtime_error("레이드 시트 경로·크기·재생 속도를 확인하세요. " + expected);
	}

	part.vSheetSize = {float(size[0]), float(size[1])};

	for (const auto& row : frames)
	{
		if (!row.is_array() || row.size() != 6)
		{
			throw runtime_error("레이드 프레임에는 x, y, w, h, dx, dy가 필요합니다. " + expected);
		}

		const auto [x, y, w, h, dx, dy] = row.get<array<float, 6>>();

		// 판단 2. 발을 기준으로 왼쪽과 위쪽은 음수가 가능하다. 시트 바깥으로 나가는 잘라내기만 거른다.
		if (!(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= size[0] && y + h <= size[1] &&
			  abs(dx) <= 16384 && abs(dy) <= 16384))
		{
			throw runtime_error("레이드 프레임 범위 오류 " + expected);
		}

		part.Frames.push_back({{x, y, w, h}, dx, dy});
	}

	return clip;
}

static RAID_LOOK ReadLook(const string& id, const char* name, float scale)
{
	RAID_LOOK result;
	result.folder = "Raid/" + id + "/";
	result.title = Client::CSpriteAsset::To_Wide(name);
	result.scale = scale;
	result.bFieldActor = id == "michaela";
	ifstream file("Resource/" + result.folder + "clips.json");

	if (!file)
	{
		throw runtime_error("레이드 클립을 열 수 없습니다. " + result.folder);
	}

	const auto doc = Json::parse(file);
	result.idle = ReadClip(doc.at("idle"), result.folder + "idle.png");
	result.attack = ReadClip(doc.at("attack"), result.folder + "attack.png");
	result.effect = ReadClip(doc.at("effect"), result.folder + "effect.png");
	if (!result.bFieldActor)
	{
		ifstream walk("Resource/" + result.folder + "walk.json");
		const auto movement = Json::parse(walk);
		result.walk = ReadClip(movement, result.folder + "walk.png");
		result.iAttackContactFrame = movement.at("attackContactFrame").get<size_t>();
		if (result.iAttackContactFrame >= result.attack.sheet.Frames.size())
		{
			throw runtime_error("공격 접촉 프레임 범위 오류 " + result.folder);
		}
	}

	return result;
}

shared_ptr<RAID_LIBRARY> LoadRaidResources()
{
	auto library = make_shared<RAID_LIBRARY>();
	constexpr array ids{"michaela", "sereina", "ludis", "venus"};

	for (size_t i = 0; i < ids.size(); ++i)
	{
		library->bosses[i] = ReadLook(ids[i], raidBosses[i].title, i == 3 ? 1.f : 1.25f);
	}

	for (int phase = 2; phase <= 4; ++phase)
	{
		const string id = "venus" + to_string(phase);

		if (fs::exists("Resource/Raid/" + id + "/clips.json"))
		{
			library->phases.push_back(ReadLook(id, raidBosses[3].title, 1.f));
		}
	}

	return library;
}

const RAID_LOOK* CurrentRaidLook()
{
	const auto* pSession = CClientEditor::Get().Get_Session();

	auto* studio = CClientEditor::Get().Get_Studio();

	// 일반 서버에 접속한 세션은 기존 제품 데이터를 사용한다. 편집 중인 선택과 로드 완료된 대상은 다를 수 있다.
	if (!studio || !pSession)
	{
		return nullptr;
	}

	return &studio->raids->bosses.at(pSession->Get_BossIndex());
}

static constexpr const char* hud[] = {"Raid/Hud/frame.png", "Raid/Hud/empty.png", "Raid/Hud/hp.png"};

// 체력 막대와 초상화는 CLevelCombat이 두 클라이언트에서 공통으로 준비한다.
// 이 함수는 해당 관문에서 추가로 재생할 편집기 전용 시트만 장치에 올린다.
HRESULT PrepareRaidTextures(Client::CSpriteAsset& assets, const RAID_LOOK& look)
{
	for (const auto* clip : {&look.idle, &look.walk, &look.attack, &look.effect})
	{
		if (look.bFieldActor && clip != &look.effect)
		{
			continue;
		}

		const auto& path = clip->sheet.strTexture;

		if (FAILED(assets.Load_Texture(path, path)))
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

void SetBossCanvasPosition(Engine::float2_t canvas)
{
	if (auto* s = CClientEditor::Get().Get_Studio())
	{
		s->commands.bossX = canvas.x;
		s->commands.bossY = canvas.y;
	}
}

static void CheckLook(Studio& s, const RAID_LOOK& look)
{
	for (const auto* clip : {&look.idle, &look.walk, &look.attack, &look.effect})
	{
		if (look.bFieldActor && clip == &look.walk)
		{
			continue;
		}

		const auto& part = clip->sheet;
		auto* texture = s.Texture(part.strTexture);

		if (!texture)
		{
			throw runtime_error(part.strTexture);
		}

		ComPtr<ID3D11Resource> resource;
		ComPtr<ID3D11Texture2D> sheet;
		texture->GetResource(&resource);

		if (FAILED(resource.As(&sheet)))
		{
			throw runtime_error("2D 시트가 아닙니다. " + part.strTexture);
		}

		D3D11_TEXTURE2D_DESC desc{};
		sheet->GetDesc(&desc);

		if (desc.Width != part.vSheetSize.x || desc.Height != part.vSheetSize.y ||
			&clip->Sample(0) != &clip->Sample(double(part.Frames.size()) / clip->fps))
		{
			throw runtime_error("시트 크기 또는 반복 경계 오류 " + part.strTexture);
		}
	}
}

void CheckRaidResources(Studio& s)
{
	for (const auto& look : s.raids->bosses)
	{
		CheckLook(s, look);

		if (!s.Texture(look.folder + "portrait.png"))
		{
			throw runtime_error(look.folder + "portrait.png");
		}
	}

	for (const auto& phase : s.raids->phases)
	{
		CheckLook(s, phase);
	}

	for (const auto* path : hud)
	{
		if (!s.Texture(path))
		{
			throw runtime_error(path);
		}
	}
}

// 목록과 실제 필드가 같은 Sample을 사용한다. 여기서 시간을 움직여도 서버와 시퀀서의 커서는 바뀌지 않는다.
void DrawRaidResources(Studio& s)
{
	auto& library = *s.raids;
	const int index = s.commands.bossIndex;
	const auto& boss = library.bosses.at(index);
	ImGui::TextUnformatted(raidBosses.at(index).title);

	if (auto* cutin = s.Texture(boss.folder + "cutin.png"))
	{
		constexpr float widths[] = {716, 274, 397, 279};
		const float width = (max)(1.f, (min)(ImGui::GetContentRegionAvail().x, widths[index]));
		ImGui::Image((ImTextureID)cutin, {width, width * (index == 0 ? 104.f : 91.f) / widths[index]});
	}

	if (index == 3 && !library.phases.empty())
	{
		int phase = library.phase + 1;

		if (ImGui::SliderInt("Phase Preview", &phase, 1, 1 + int(library.phases.size()), "%d", ImGuiSliderFlags_AlwaysClamp))
		{
			library.phase = phase - 1;
		}
	}

	const auto& look = index == 3 && library.phase > 0 ? library.phases.at(library.phase - 1) : boss;
	ImGui::TextDisabled("Resource/%sclips.json", look.folder.c_str());

	const char* titles[] = {"Idle", "Walk", "Attack", "Effect"};
	const RAID_CLIP* clips[] = {&look.idle, &look.walk, &look.attack, &look.effect};

	for (int i = 0; i < 4; ++i)
	{
		const auto& clip = *clips[i];
		if (clip.sheet.Frames.empty())
		{
			continue;
		}
		const auto& part = clip.sheet;
		const auto& r = clip.Sample(ImGui::GetTime()).Source;

		if (auto* texture = s.Texture(part.strTexture))
		{
			const float scale = (min)(112.f / r.w, 112.f / r.h);
			const auto uv = Engine::CSprite::Atlas_UV(r, part.vSheetSize, false);
			ImGui::Image((ImTextureID)texture, {r.w * scale, r.h * scale}, {uv.x, uv.y}, {uv.x + uv.z, uv.y + uv.w});
			ImGui::SameLine();
			ImGui::Text("%s\n%zu frames · %.0f fps", titles[i], part.Frames.size(), clip.fps);
		}
	}

	ImGui::SeparatorText("Clear Reward");

	if (index == 0 || index == 3)
	{
		const bool venus = index == 3;

		if (auto* icon = s.Texture(venus ? "Item/venus_silk.png" : "Item/prism.png"))
		{
			ImGui::Image((ImTextureID)icon, {36, 36});
			ImGui::SameLine();
		}

		ImGui::TextWrapped("%s", venus ? "조각난 찬사의 비단" : "고위 여우의 영혼 목걸이");
		ImGui::TextWrapped("Complete Play 승리 시 로컬 세션에 지급됩니다.");
	}
	else
	{
		ImGui::TextWrapped("베누스 보상은 마지막 보스의 Complete Play 승리 시 지급됩니다.");
	}

	const auto* pSession = CClientEditor::Get().Get_Session();

	if (pSession && pSession->Get_BossIndex() == index && !pSession->Get_Reward().empty())
	{
		ImGui::TextWrapped("획득 · %s", pSession->Get_Reward().c_str());
	}
}

NS_END
