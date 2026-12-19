#include "UIWindow.h"
#include "ImperialKnight.h"
#include "GameInstance.h"

NS_BEGIN(Client)

static Engine::float4_t Canvas_Color(uint32_t color, f32_t alpha)
{
	return {f32_t((color >> 16) & 255) / 255.f, f32_t((color >> 8) & 255) / 255.f, f32_t(color & 255) / 255.f, alpha};
}

// 장비 정의와 같은 순서로 패킹된 42×42 아이콘 11장만 사용한다.
void CUIWindow::Draw_EpicIcon(int index, WINDOW_RECT rect)
{
	if (index < 0 || static_cast<size_t>(index) >= Shared::EPIC_COUNT)
	{
		return;
	}

	constexpr f32_t width = 1.f / Shared::EPIC_COUNT;
	Engine::float4_t uv{0, 0, 1, 1};

	if (!Clip(rect, uv))
	{
		return;
	}

	// Clip은 한 그림 내부의 0~1 비율을 돌려준다. 잘린 비율을 먼저 얻고 해당 장비 칸으로 옮긴다.
	uv.x = (index + uv.x) * width;
	uv.z *= width;

	const string key = "window/dragon-equipment";

	if (FAILED(m_Field.m_Assets->Load_Texture(key, L"UI/Inventory/DragonEquipment.png")))
	{
		return;
	}

	// UI 좌표가 같아도 화면에 찍히는 픽셀 수는 다르다. DPI는 이미 뷰포트에 반영되어 있다.
	// 잘린 아이콘은 부분 UV의 끝이 텍셀 경계와 다를 수 있으므로 기존 점 샘플러를 유지한다.
	const auto ViewPort = Engine::CGameInstance::Get().Get_Viewport();

	const f32_t fPixelWidth = rect.w * ViewPort.Width / g_iCanvasSizeX;
	const f32_t fPixelHeight = rect.h * ViewPort.Height / g_iCanvasSizeY;
	constexpr f32_t fMinExtent = 42.f * 1.5f;
	const bool_t bEnlarged = fPixelWidth >= fMinExtent && fPixelHeight >= fMinExtent &&
							 abs(uv.z - width) < .000001f && abs(uv.w - 1.f) < .000001f;
	const auto ePass = bEnlarged ? Engine::VTXTEX_PASS::SPRITE_EDGE_SCALE : Engine::VTXTEX_PASS::POINT_SPRITE;

	m_Field.Queue_CanvasSprite(++m_Layer, {rect.x, rect.y, rect.w, rect.h}, key, uv, {1, 1, 1, 1}, ePass);
}

// 필드가 이미 읽은 동작 시트를 캔버스에서 재사용한다. 모든 부위가 같은 보행 프레임과 발 원점을 쓴다.
void CUIWindow::Draw_PlayerWalk(
	const string& strJob,
	float2_t vFeet,
	f32_t fScale,
	bool_t bLeft,
	uint64_t iElapsedMs)
{
	const auto& Profile = State().profile;
	const auto& Motion = m_Field.m_Assets->Motion(strJob);
	const auto& strClip = Motion.Clips.contains("townWalk") ? "townWalk" : "walk";
	const auto iFrame = Motion.Sample_Loop(strClip, iElapsedMs / 1000.);
	const auto DrawPart = [&](const string& strPart)
	{
		const auto& Part = Motion.Parts.at(strPart);
		const auto& Frame = Part.Frames.at(iFrame);
		const auto Rect = CSprite::Frame_Rect(Frame, vFeet, fScale, bLeft);
		const auto vUV = CSprite::Atlas_UV(Frame.Source, Part.vSheetSize, bLeft);
		m_Field.Queue_CanvasSprite(++m_Layer, Rect, Part.strTexture, vUV, {1, 1, 1, 1}, VTXTEX_PASS::POINT_SPRITE);
	};

	if (strJob == "pilot")
	{
		const auto& strHair = Profile.hair;
		const bool_t bHair = strHair.starts_with("pony_") || strHair.starts_with("layer_");
		DrawPart("base");
		DrawPart(bHair && Motion.Parts.contains(strHair) ? strHair : "default");
		if (!Profile.weapon.empty())
		{
			DrawPart(CImperialKnight::Get_AnchorPart(Profile.weapon));
		}
		return;
	}

	const auto* pLook = m_Field.m_Assets->Find_WeaponLook(strJob, Profile.weapon);
	DrawPart(pLook ? pLook->strPart : Profile.weapon.empty() ? "body_unarmed" : "body");
}

void CUIWindow::Draw_Appearance(const string& job, WINDOW_RECT rect, const string& weapon, const string& hair)
{
	if (job != "pilot")
	{
		Sprite(CSpriteAsset::Equipped_IdleID(job, weapon), rect);
		return;
	}

	static const array<string, 8> hairs{"pony_a",  "pony_b",  "pony_c",  "pony_d",
										"layer_a", "layer_b", "layer_c", "layer_d"};
	const bool_t known = find(hairs.begin(), hairs.end(), hair) != hairs.end();

	Sprite("appearance/base0", rect);
	Sprite("appearance/" + (known ? hair : "default") + "0", rect);

	const auto strAnchor = weapon.empty() && State().trial ? "winter" : CImperialKnight::Get_AnchorPart(weapon);

	if (!strAnchor.empty())
	{
		Sprite("appearance/" + strAnchor + "0", CImperialKnight::Get_AnchorRect(rect, strAnchor));
	}
}

void CUIWindow::Fill(WINDOW_RECT r, uint32_t color, f32_t alpha)
{
	Engine::float4_t uv{0, 0, 1, 1};

	if (Clip(r, uv))
	{
		m_Field.Queue_CanvasSprite(++m_Layer, {r.x, r.y, r.w, r.h}, {}, uv, Canvas_Color(color, alpha),
								   Engine::VTXTEX_PASS::COLOR);
	}
}

void CUIWindow::Frame(WINDOW_RECT r, uint32_t color, f32_t w)
{
	Fill({r.x, r.y, r.w, w}, color);
	Fill({r.x, r.y + r.h - w, r.w, w}, color);
	Fill({r.x, r.y + w, w, r.h - 2 * w}, color);
	Fill({r.x + r.w - w, r.y + w, w, r.h - 2 * w}, color);
}

void CUIWindow::Ellipse(WINDOW_RECT r, uint32_t color, f32_t alpha)
{
	Engine::float4_t uv{0, 0, 1, 1};

	if (Clip(r, uv))
	{
		m_Field.Queue_CanvasSprite(++m_Layer, {r.x, r.y, r.w, r.h}, {}, uv, Canvas_Color(color, alpha),
								   Engine::VTXTEX_PASS::ELLIPSE);
	}
}

void CUIWindow::Text(const wstring& value, WINDOW_RECT r, int size, uint32_t color, Engine::TEXT_ALIGN align,
					 f32_t alpha)
{
	const f32_t top = r.y + (r.h - f32_t(size) * 1.3f) * .5f;

	if (m_Clip && (top < m_Clip->y || top + size > m_Clip->y + m_Clip->h))
	{
		return;
	}

	const f32_t x = align == Engine::TEXT_ALIGN::CENTER  ? r.x + r.w * .5f
					: align == Engine::TEXT_ALIGN::RIGHT ? r.x + r.w
														 : r.x;

	m_Field.Queue_CanvasLabel(++m_Layer, {x, top}, value, size, Canvas_Color(color, alpha), align);
}

const PARADOX_LOOK& CUIWindow::Paradox_Look(uint8_t iGate) const
{
	return m_Field.m_Assets->Paradox_Look(iGate);
}

const PARADOX_BOARD& CUIWindow::Paradox_Board() const
{
	return m_Field.m_Assets->Paradox_Board();
}

void CUIWindow::Sprite(const string& id, WINDOW_RECT r, f32_t alpha, Engine::VTXTEX_PASS ePass, Engine::float4_t vSource)
{
	Engine::float4_t uv{0, 0, 1, 1};

	if (!Clip(r, uv))
	{
		return;
	}

	const auto key = "window/" + id;

	if (FAILED(m_Field.m_Assets->Load_Texture(key, Asset_Path(id))))
	{
		Show_Notice(L"그림을 불러오지 못했습니다. " + To_Wide(id));
		return;
	}

	// Clip이 남긴 비율을 원본 그림에서 선택한 부분 안의 UV로 바꾼다.
	uv = {vSource.x + uv.x * vSource.z, vSource.y + uv.y * vSource.w, uv.z * vSource.z, uv.w * vSource.w};
	m_Field.Queue_CanvasSprite(++m_Layer, {r.x, r.y, r.w, r.h}, key, uv, {1, 1, 1, alpha}, ePass);
}

bool_t CUIWindow::Clip(WINDOW_RECT& r, Engine::float4_t& uv) const
{
	if (r.w <= 0 || r.h <= 0)
	{
		return false;
	}

	if (!m_Clip)
	{
		return true;
	}

	const auto& c = *m_Clip;
	const f32_t x = max(r.x, c.x), y = max(r.y, c.y);
	const f32_t w = min(r.x + r.w, c.x + c.w) - x, h = min(r.y + r.h, c.y + c.h) - y;

	if (w <= 0 || h <= 0)
	{
		return false;
	}

	uv = {(x - r.x) / r.w, (y - r.y) / r.h, w / r.w, h / r.h};
	r = {x, y, w, h};

	return true;
}

filesystem::path CUIWindow::Asset_Path(const string& id) const
{
	static const IMAGE_PATHS Paths = Load_ImagePaths();

	// 판단 1. 명시된 ID가 우선이다. UI/name.png로 온 경우에도 UI 바로 아래의 파일명만 별칭으로 해석한다.
	const auto iter = Paths.find(id);

	if (iter != Paths.end())
	{
		return iter->second;
	}

	if (id.starts_with("UI/") || id.starts_with("Paradox/") || id.starts_with("Map/paradox-") || id.starts_with("Harbor/"))
	{
		const filesystem::path Path(id);

		if (Path.parent_path() == "UI")
		{
			const auto Alias = Paths.find(Path.stem().string());

			if (Alias != Paths.end())
			{
				return Alias->second;
			}
		}

		return Path;
	}

	// 판단 2. 목록에 없는 조합형 키는 기존 도메인별 파일명 규칙을 따른다.
	if (id.starts_with("shop/"))
	{
		return "UI/Shop/" + id.substr(5) + ".png";
	}

	if (id.starts_with("menu."))
	{
		return "UI/Menu/" + id.substr(5) + ".png";
	}

	if (id.starts_with("appearance/"))
	{
		return "Appearance/" + id.substr(11) + ".png";
	}

	if (id.starts_with("skill/"))
	{
		return "Skill/" + id.substr(6) + ".png";
	}

	if (id.starts_with("avatar-"))
	{
		return "UI/Inventory/" + id + ".png";
	}

	// 클리어 보상 재료는 판매 목록에 없지만 가방과 결과창에서 같은 그림을 쓴다.
	if (id == Shared::PARADOX_BOX || id == Shared::VENUS_BOX || id == "venus_silk")
	{
		return "Item/" + id + ".png";
	}

	for (const auto& item : m_Field.m_Assets->Items())
	{
		if (id == item.id)
		{
			return "Item/" + id + ".png";
		}
	}

	return CSpriteAsset::Idle_Path(id);
}

// 같은 UI 그림을 여러 창이 사용한다. 최초 조회에서만 파일을 읽고 이후에는 경로 표만 공유한다.
CUIWindow::IMAGE_PATHS CUIWindow::Load_ImagePaths()
{
	IMAGE_PATHS Paths;
	const auto Document = Read_Json("Data/uiImages.json");

	if (!Document.is_object())
	{
		return Paths;
	}

	for (const auto& [strId, Value] : Document.items())
	{
		if (Value.is_string())
		{
			Paths.emplace(strId, To_Wide(Value.get_ref<const string&>()));
		}
	}

	return Paths;
}

NS_END
