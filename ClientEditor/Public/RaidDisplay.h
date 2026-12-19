#pragma once

#include "Studio_Defines.h"
#include "LevelRaid.h"
#include "Monster.h"

NS_BEGIN(DnfStudio)

// F1에서 선택한 관문만 별도 원형을 쓴다. 이동, 충돌, 입력, 나머지 HUD는 게임 레이드가 담당한다.
class CPreviewRaid final : public Client::CLevelRaid
{
private:
	CPreviewRaid(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);

public:
	~CPreviewRaid() override = default;

	// 현재 프레임에 보스의 발이 화면 어디에 보이는지 시퀀서에 알려 준다.
private:
	Engine::bool_t Shows_RaidEntrance() const override;
	string World_Background(const Shared::S2C_STATE& State) const override;
	void On_ActorComposed(const Shared::STATE_ACTOR& Actor, const Client::CCharacter& Character) override;

	// 시트와 초상화는 레벨의 CSpriteAsset가 소유하며 레벨 전환 시 함께 해제된다.
private:
	HRESULT Ready_Boss(string& strPortrait, wstring& strName) override;
	unique_ptr<Client::CMonster> Create_MonsterPrototype() override;

public:
	static unique_ptr<CPreviewRaid> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
};

// 한 레벨의 몬스터 중 관문 보스만 저작 중인 시트와 재생 커서를 읽는다.
class CPreviewMonster final : public Client::CMonster
{
private:
	CPreviewMonster(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	CPreviewMonster(const CPreviewMonster& Prototype);

public:
	~CPreviewMonster() override = default;

private:
	void Compose_Body(const Shared::S2C_STATE& State, const SPRITE_PROFILE& Profile,
					  const Client::SPRITE_MOTION& Motion, float fExtraTicks, DRAW_POSE& Pose) override;

public:
	static unique_ptr<CPreviewMonster> Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext);
	shared_ptr<Engine::CPrototype> Clone(void* pArg) override;
};

NS_END
