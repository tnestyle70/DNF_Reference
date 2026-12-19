#pragma once

#include "Player.h"

NS_BEGIN(Client)

// 제국기사 브레이커는 서버에 저장된 외형을 보고 몸, 머리, 앵커 순으로 한 자세를 만든다.
class CImperialKnight final : public CPlayer
{
private:
	CImperialKnight(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CImperialKnight(const CImperialKnight& Prototype);

public:
	~CImperialKnight() override = default;

	// 빈 장착 칸이면 앵커 키도 비운다. 윈터 외형 대여는 전직 체험에서만 결정한다.
	static string Get_AnchorPart(string_view strWeapon);

	// 원본의 긴 양 끝과 외곽선까지 윈터 PNG만 사방 3픽셀씩 더 담았다.
	// 세 가지 사각형(UI, 창, 월드)의 중심과 픽셀 배율은 그대로 유지한다.
	template <typename TRect>
	static TRect Get_AnchorRect(TRect Rect, string_view strPart)
	{
		if (strPart == "winter")
		{
			const f32_t fPadX = Rect.w * (3.f / 165.f);
			const f32_t fPadY = Rect.h * (3.f / 165.f);
			Rect.x -= fPadX;
			Rect.y -= fPadY;
			Rect.w += 2.f * fPadX;
			Rect.h += 2.f * fPadY;
		}
		return Rect;
	}

	// CCharacter가 동작 표를 찾고 그림자 위에 무기 효과를 얹을 때 호출한다.
private:
	const SPRITE_PROFILE* Find_Profile() const override;
	void Add_Aura(const DRAW_POSE& Pose) override;

	// CPlayer가 부위 선택을 요청하면 착용한 머리와 앵커를 고른다. 대기 PNG도 같은 순서로 붙인다.
private:
	void Select_Parts(const SPRITE_MOTION& Motion, DRAW_POSE& OutPose) const override;
	void Add_IdleParts(
		const SPRITE_PROFILE& Profile,
		const DRAW_POSE& Pose,
		SPRITE_LAYER& Quad) override;

	// 브레이커 원형을 등록하고 필드의 배우마다 사본을 만든다.
public:
	static unique_ptr<CImperialKnight> Create(
		ComPtr<ID3D11Device> pDevice,
		ComPtr<ID3D11DeviceContext> pContext);
	shared_ptr<CPrototype> Clone(void* pArg) override;
};

NS_END
