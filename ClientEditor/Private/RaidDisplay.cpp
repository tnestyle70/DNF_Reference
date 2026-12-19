#include "RaidResources.h"
#include "EffectShowcase.h"
#include "Sprite.h"
#include "ClientEditor.h"
#include "RaidDisplay.h"
#include "EditorSession.h"
#include "SceneAudio.h"
#include "Sequence.h"

NS_BEGIN(DnfStudio)

using Client::CSpriteAsset;

CPreviewRaid::CPreviewRaid(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CLevelRaid(pDevice, pContext)
{
}

Engine::bool_t CPreviewRaid::Shows_RaidEntrance() const
{
	return !CClientEditor::Get().Get_Session();
}

// 실습은 vault 판정을 공유한다. 선택 중인 탭과 별개로 입장이 확정된 관문의 배경과 음악을 쓴다.
string CPreviewRaid::World_Background(const Shared::S2C_STATE& State) const
{
	const auto* pSession = CClientEditor::Get().Get_Session();

	if (pSession && pSession->Get_BossIndex() > 0 && State.map == "vault" && !State.venus.gate)
	{
		const auto iGate = static_cast<uint8_t>(pSession->Get_BossIndex());
		Client::CSceneAudio::Get().On_VenusGate(iGate);
		return m_Assets->Venus_Background(iGate);
	}

	return CLevelRaid::World_Background(State);
}

void CPreviewRaid::On_ActorComposed(const Shared::STATE_ACTOR& Actor, const Client::CCharacter& Character)
{
	if (Actor.kind == "warden")
	{
		SetBossCanvasPosition(World_ToCanvas({Character.Label_Position().x, Character.Feet_Y()}));
	}
}

HRESULT CPreviewRaid::Ready_Boss(string& strPortrait, wstring& strName)
{
	if (const auto* session = CClientEditor::Get().Get_Session())
	{
		session->Apply_VenusPatterns(*m_Assets);
	}

	const auto* pLook = CurrentRaidLook();

	if (!pLook || FAILED(PrepareRaidTextures(*m_Assets, *pLook)))
	{
		return E_FAIL;
	}

	// 3관문에 이미 소환된 보스는 시간표에서 고른 페이즈의 공격 자세로 바꿔 그린다.
	if (pLook->folder == "Raid/venus/")
	{
		const auto& Studio = *CClientEditor::Get().Get_Studio();

		for (const auto& Phase : Studio.raids->phases)
		{
			if (FAILED(PrepareRaidTextures(*m_Assets, Phase)))
			{
				return E_FAIL;
			}
		}
	}

	strPortrait = pLook->folder + "portrait.png";
	strName = pLook->title;

	return S_OK;
}

unique_ptr<Client::CMonster> CPreviewRaid::Create_MonsterPrototype()
{
	return CPreviewMonster::Create(m_pDevice, m_pContext);
}

unique_ptr<CPreviewRaid> CPreviewRaid::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	return unique_ptr<CPreviewRaid>(new CPreviewRaid(pDevice, pContext));
}

CPreviewMonster::CPreviewMonster(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: CMonster(pDevice, pContext)
{
}

CPreviewMonster::CPreviewMonster(const CPreviewMonster& Prototype) : CMonster(Prototype)
{
}

// 판정용 원과 시각 효과는 서로 다른 좌표다. 이 함수는 발 또는 시각 효과의 중심을 기준으로 그림만 배치한다.
static Engine::SPRITE_LAYER RaidQuad(const DnfStudio::RAID_CLIP& clip, double seconds, Engine::float2_t anchor,
	float scale, bool flip)
{
	const auto& frame = clip.Sample(seconds);
	const auto& crop = frame.Source;
	Engine::SPRITE_LAYER quad{};
	quad.Rect = Engine::CSprite::Frame_Rect(frame, anchor, scale, flip);
	quad.strTexture = clip.sheet.strTexture;
	quad.vUV = Engine::CSprite::Atlas_UV(crop, clip.sheet.vSheetSize, flip);

	return quad;
}

void CPreviewMonster::Compose_Body(const Shared::S2C_STATE& State, const SPRITE_PROFILE& Profile,
								  const Client::SPRITE_MOTION& Motion, float fExtraTicks, DRAW_POSE& Pose)
{
	const auto* look = DnfStudio::CurrentRaidLook();

	if (!look || m_Actor.kind != "warden" || State.map != "vault" || State.venus.gate)
	{
		CMonster::Compose_Body(State, Profile, Motion, fExtraTicks, Pose);
		return;
	}

	Pose.Parts = {"body"};
	Select_MonsterAction(State, Motion, fExtraTicks, Pose);
	auto& studio = *DnfStudio::CClientEditor::Get().Get_Studio();

	m_strName = look->title;

	const float height = -look->idle.sheet.Frames.front().fTop * look->scale;

	m_vLabel = {m_vFeet.x, m_vFeet.y - height - 24.f};

	if (!Pose.bAlive)
	{
		return;
	}

	// 판단 1. 시간표 재생만 커서가 자세를 결정한다. 전투에서는 필드의 이동·타격 판정을 유지하고
	// 효과의 시작 시각만 별도로 읽는다. 전조 원이 깔린 동안에도 추적 중이면 계속 걸어야 한다.
	if (const auto Time = Field_BossTime(studio, &look))
	{
		if (look)
		{
			const double time = max(0.f, *Time);
			const auto& clip = look->attack.Sample_Once(time) ? look->attack : look->idle;
			Add_Quad(RaidQuad(clip, time, m_vFeet, look->scale, Pose.bFlip));
		}
		return;
	}

	const bool preview = studio.commands.mode == DnfStudio::RAID_PLAY::PREVIEW;
	float seconds = -1.f;

	if (preview)
	{
		const auto sample = DnfStudio::SampleRaidPreview(studio);
		if (sample.iPhase > 1 && look->folder == "Raid/venus/" && size_t(sample.iPhase - 1) <= studio.raids->phases.size())
		{
			look = &studio.raids->phases.at(sample.iPhase - 2);
		}

		Pose.strClip = sample.strClip;
		Pose.iTimeMs = static_cast<uint64_t>(sample.fSeconds * 1000.f);

		if (Pose.strClip == "attack")
		{
			seconds = sample.fSeconds;
		}
	}
	else
	{
		for (const auto& cue : State.bossCues)
		{
			if (State.tick >= cue.startTick && State.tick < cue.endTick)
			{
				seconds = (float(State.tick - cue.startTick) + fExtraTicks) / Shared::TICKS_PER_SECOND;
				break;
			}
		}
	}

	// 판단 2. 미카엘라의 보행은 일반 플레이와 같은 프레임 표와 발 기준점을 사용한다.
	if (look->bFieldActor)
	{
		const auto& motion = m_Assets->Motion("warden");

		if (preview)
		{
			Pose.iFrame = motion.Sample_Loop(Pose.strClip, Pose.iTimeMs / 1000.);
		}

		Add_MotionFrame(motion, Pose, look->scale);
	}
	else
	{
		const bool attack = Pose.strClip == "attack";
		const double time = attack && seconds >= 0.f ? seconds : Pose.iTimeMs / 1000.;
		const auto& clip = attack && look->attack.Sample_Once(time) ? look->attack :
			Pose.strClip == "walk" ? look->walk : look->idle;

		Add_Quad(RaidQuad(clip, time, m_vFeet, look->scale, Pose.bFlip));
	}

	if (seconds < 0.f)
	{
		return;
	}

	// 보스 고유 연출은 한 번만 재생한다. 실제 위험 영역과 피해량은 월드가 확정하고 CEffect가 따로 그린다.
	const auto& effect = look->effect;

	// 관문 초안의 미리보기는 편집자가 직접 배치한 Effect 박스가 고유 효과의 시각을 결정한다.
	const bool previewTrack = preview &&
		(studio.selectedAction.starts_with("raid.") || studio.selectedAction.starts_with("venus."));

	if (!previewTrack && seconds * effect.fps < effect.sheet.Frames.size())
	{
		const Engine::float2_t center{m_vFeet.x, m_vFeet.y - height * .45f};

		Add_Quad(RaidQuad(effect, seconds, center, look->scale, Pose.bFlip));
	}
}

unique_ptr<CPreviewMonster> CPreviewMonster::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
{
	auto pInstance = unique_ptr<CPreviewMonster>(new CPreviewMonster(pDevice, pContext));

	if (FAILED(pInstance->Initialize_Prototype()))
	{
		return nullptr;
	}

	return pInstance;
}

shared_ptr<Engine::CPrototype> CPreviewMonster::Clone(void* pArg)
{
	auto pInstance = shared_ptr<CPreviewMonster>(new CPreviewMonster(*this));

	if (FAILED(pInstance->Initialize(pArg)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
