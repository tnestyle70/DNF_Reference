#pragma once

#include "EditorSession.h"
#include "CharacterSelection.h"

NS_BEGIN(Engine)
class CLevel;
NS_END

NS_BEGIN(DnfStudio)

struct Studio;

// F1이 명령을 기록한 다음 프레임에 한 번 전환한다. 실제 레벨과 그 레벨에서 읽을 세션이
// 함께 성공하거나 함께 되돌아가도록 Begin_Frame 앞뒤로 작업을 나눈다.
class CEditorLevels final
{
public:
	CEditorLevels() = default;
	~CEditorLevels();
	CEditorLevels(const CEditorLevels&) = delete;
	CEditorLevels& operator=(const CEditorLevels&) = delete;

public:
	void Update_ChangeLevel(Studio& Doc, ID3D11Device* pDevice, ID3D11DeviceContext* pContext, float fDeltaSeconds);
	void Finish_ChangeLevel(Studio& Doc);
	static void Check(const Studio& Doc);

	// 전환 중인 레벨만 후보를 읽는다. 실패하면 이전 월드와 캐릭터 선택이 함께 복구된다.
	CEditorSession* Get_Session() const;

private:
	void Update_Session(Studio& Doc, float fDeltaSeconds);
	static void Apply_TownAction(Studio& Doc, CEditorSession& Session, TOWN_ACTION eRequest);
	bool Change_Level(Studio& Doc, ID3D11Device* pDevice, ID3D11DeviceContext* pContext);
	void Stage_Session(unique_ptr<CEditorSession> pCandidate);
	void Finish_Session(bool bSuccess);
	static void Clear_Request(EDITOR_COMMANDS& Command);

	static void Check_Transitions(const Json& Game);
	static void Check_Pattern(const Json& Game);
	static void Check_ClearReward(const Json& Game, int iBossIndex);

	// 이전 방과 새 방은 Begin_Frame 한 번 동안만 공존한다. 로비를 요청하면 후보는 비어 있다.
private:
	unique_ptr<CEditorSession> m_pSession;
	unique_ptr<CEditorSession> m_pCandidate;
	Client::CCharacterSelection m_PreviousSelection;
	bool m_bChanging{};
	bool m_bDeferred{};

	// 레벨과 연습 월드를 모두 준비한 다음에만 현재 연결을 바꿀 수 있다.
private:
	static unique_ptr<Engine::CLevel> Create_Level(const EDITOR_COMMANDS& Command,
		ID3D11Device* pDevice, ID3D11DeviceContext* pContext);
	static unique_ptr<CEditorSession> Create_Session(const EDITOR_COMMANDS& Command, const Json& Game);
};

NS_END
