#include "ImperialKnight.h"

NS_BEGIN(Client)

CImperialKnight::CImperialKnight(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CPlayer(pDevice, pContext)
{
}

CImperialKnight::CImperialKnight(const CImperialKnight& Prototype) : CPlayer(Prototype)
{
}

string CImperialKnight::Get_AnchorPart(string_view strWeapon)
{
	if (strWeapon.empty())
	{
		return {};
	}

	if (strWeapon == "tide_anchor")
	{
		return "winter";
	}

	return strWeapon == "odyssey" || strWeapon == "jade_anchor" ? "odyssey" : "anchor";
}

const CCharacter::SPRITE_PROFILE* CImperialKnight::Find_Profile() const
{
	static constexpr SPRITE_PROFILE Breaker{"pilot", 136, 165, 94, 136};

	return &Breaker;
}

void CImperialKnight::Add_Aura(const DRAW_POSE& Pose)
{
	CPlayer::Add_Aura(Pose);

	if (!Pose.pWeapon->bGlow)
	{
		return;
	}

	// 금테와 불씨의 기준점은 바닥에 둔다. 손에 든 앵커가 움직여도 이 원은 발을 따라간다.
	const f32_t fPulse = Pose.fAuraPulse;
	SPRITE_LAYER Ring{};
	Ring.ePass = VTXTEX_PASS::ELLIPSE;
	Ring.Rect = {m_vFeet.x - 41.f, m_vFeet.y - 10.f, 82.f, 20.f};
	Ring.fStroke = 1.4f;
	Ring.vColor = {1.f, .75f, .31f, .62f + .22f * fPulse};
	Add_Quad(move(Ring));

	for (int i = 0; i < 5; ++i)
	{
		const f32_t fProgress = static_cast<f32_t>((Pose.iTimeMs + i * 191) % 970) / 970.f;
		const f32_t fSide = i % 2 ? 1.f : -1.f;
		const f32_t fX = m_vFeet.x + fSide * (27.f + 9.f * sin(7.f * fProgress + i));
		SPRITE_LAYER Spark{};
		Spark.ePass = VTXTEX_PASS::ELLIPSE;
		Spark.Rect = {fX, m_vFeet.y - 123.f * fProgress, 2.5f, 3.f + 4.f * fProgress};
		Spark.vColor = {1.f, .45f + .36f * fProgress, .16f, .97f * sin(3.141593f * fProgress)};
		Add_Quad(move(Spark));
	}
}

void CImperialKnight::Select_Parts(const SPRITE_MOTION& Motion, DRAW_POSE& OutPose) const
{
	// 등록한 머리만 교체한다. 장착 정보가 아예 없는 표본과 서버가 보낸 빈 문자열을 구별한다.
	const auto strHair = m_Actor.hair.value_or("");
	const bool_t bHairType = strHair.starts_with("pony_") || strHair.starts_with("layer_");
	const bool_t bKnownHair = bHairType && Motion.Parts.contains(strHair);
	OutPose.Parts = {"base", bKnownHair ? strHair : "default"};

	if (!OutPose.bUnarmed)
	{
		// 브레이커 체험 슬롯은 장비를 소유하지 않아도 윈터 앵커를 표시한다.
		const auto strPart = Get_AnchorPart(m_Actor.weapon.value_or("anchor"));
		OutPose.Parts.push_back(OutPose.pWeapon ? OutPose.pWeapon->strPart : strPart.empty() ? "winter" : strPart);
	}
}

void CImperialKnight::Add_IdleParts(
	const SPRITE_PROFILE&,
	const DRAW_POSE& Pose,
	SPRITE_LAYER& Quad)
{
	// 대기 그림 세 장은 같은 원점에 맞춘 PNG다. 위치와 방향을 유지하고 부위별 키만 바꾼다.
	for (const auto& strPart : Pose.Parts)
	{
		auto Layer = Quad;
		Layer.Rect = Get_AnchorRect(Quad.Rect, strPart);
		Layer.strTexture = "Appearance/" + strPart + "0.png";
		Add_Part(strPart, Pose, move(Layer));
	}
}

unique_ptr<CImperialKnight> CImperialKnight::Create(
	ComPtr<ID3D11Device> pDevice,
	ComPtr<ID3D11DeviceContext> pContext)
{
	auto pInstance = unique_ptr<CImperialKnight>(new CImperialKnight(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<CPrototype> CImperialKnight::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CImperialKnight>(new CImperialKnight(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
