#include "ClientEditor.h"
#include "EditorSession.h"
#include "DuelFrames.h"
#include "ChatPanel.h"
#include "StudioMain.h"
#include "Sequence.h"
#include "RaidResources.h"
#include <shellapi.h>
#include <crtdbg.h>

NS_BEGIN(DnfStudio)

// F1 수련장도 같은 월드의 첫 틱부터 대각선으로 걸어야 한다. 로컬 세션은 UDP 없이 방향을 전달한다.
static void Check_TrainingMovement()
{
	EDITOR_COMMANDS Command;
	Command.destination = Client::LEVEL::TRAINING;
	CEditorSession Session(Command, Server::Load_Catalog("Data/runtime.json"));
	const auto Read = [&]()
	{
		const auto* pState = Session.Get_Replication().Get_State();

		if (!pState || !pState->practice || pState->phase != "battle" || pState->players.size() != 1)
		{
			throw runtime_error("F1 수련장 입장 실패");
		}

		return pState->players.front();
	};
	auto Before = Read();

	for (int i = 0; i < 8; ++i)
	{
		if (i % 2 == 0 && !Session.Send_Move(1, -1))
		{
			throw runtime_error("F1 수련장 이동 입력 실패");
		}

		constexpr double dStepSeconds = 1. / Shared::SERVER_TICKS_PER_SECOND;
		Session.Update(static_cast<float>(dStepSeconds));

		const auto After = Read();
		const double dx = After.World_X() - Before.World_X();
		const double dy = After.World_Y() - Before.World_Y();

		if (dx <= 0. || dy >= 0. || abs(dx + dy) > .0001 || abs(hypot(dx, dy) - 5. * dStepSeconds) > .0001)
		{
			throw runtime_error("F1 수련장 대각선 이동 속도 또는 방향 오류");
		}

		Before = After;
	}

	if (!Session.Send_Move(0, 0))
	{
		throw runtime_error("F1 수련장 정지 입력 실패");
	}

	Session.Update(.2f);

	const auto Stopped = Read();

	if (Stopped.World_X() != Before.World_X() || Stopped.World_Y() != Before.World_Y())
	{
		throw runtime_error("F1 수련장 정지 후 발 위치 변경");
	}
}

// F1 마을 이동과 동일한 로컬 월드를 만든다. 소켓 없이도 로그인과 방 소속을 서버가 확인해야 한다.
static void Check_EditorChat()
{
	EDITOR_COMMANDS Command;
	Command.destination = Client::LEVEL::VILLAGE;
	CEditorSession Session(Command, Server::Load_Catalog("Data/runtime.json"));
	const auto& Replication = Session.Get_Replication();
	const auto* pState = Replication.Get_State();

	if (!pState || pState->trial || !pState->profile.created || pState->profile.name.empty() || pState->map != "dock")
	{
		throw runtime_error("F1 채팅 검사에서 캐릭터의 마을 입장을 확인하지 못했습니다.");
	}

	// 판단 1. Send는 요청 처리만 끝낸다. 다음 프레임 이전에는 채팅창이 읽는 목록을 바꾸지 않는다.
	// 한글 한 글자를 사용하면 서버의 최대 글자 수를 1로 설정해도 같은 입력으로 검사할 수 있다.
	const Shared::C2S_CHAT Request{"봄"};
	const Shared::S2C_CHAT Expected{pState->profile.name, Request.text, pState->map};
	const auto iRevision = Replication.Get_ChatRevision();

	if (!Session.Send(Request) || !Replication.Get_ChatMessages().empty())
	{
		throw runtime_error("F1 채팅 발신 또는 응답 보류 검증 실패");
	}

	// 판단 2. 게임 시간을 진행하지 않아도 대기 중인 서버 응답이 한 번 반영되어야 한다.
	Session.Update(0.f);

	const auto& Messages = Replication.Get_ChatMessages();

	if (Messages.size() != 1 || Messages.front() != Expected || Replication.Get_ChatRevision() != iRevision + 1)
	{
		throw runtime_error("F1 채팅 수신 횟수·캐릭터명·본문·맵 검증 실패");
	}

	Client::CHAT_SETTINGS Settings;
	Client::CChatPanel Panel;

	if (!Settings.Load() || FAILED(Panel.Initialize(Settings)))
	{
		throw runtime_error("채팅 설정과 배경 이미지 확인 실패");
	}

	// 실제 채팅창이 쓰는 그림과 줄바꿈을 두 가지 크기로 그린다. 예시 문장은 서버에 저장하지 않는다.
	fs::create_directories("out/StudioValidation");
	Client::CHAT_VIEW Sample;
	Sample.Lines = {
		{L"[하늘]  회랑 입구에서 만나요.", false},
		{L"[봄]  준비됐어요! 마을에서 출발할게요.", true},
		{L"[하늘]  지도에서 이동할 곳을 선택하면 파티원과 같은 던전에 들어갈 수 있어요.", false}
	};
	Sample.strStatus = L"같은 방 · 휠로 이전 대화 보기";

	if (!Panel.Save_Preview(L"out/StudioValidation/chat.png", Settings.iWidth, 480, Sample) ||
		!Panel.Save_Preview(L"out/StudioValidation/chat-small.png", 280, 320, Sample))
	{
		throw runtime_error("채팅창 무창 렌더링 실패");
	}
}

// 마을 연습의 재화 버튼과 같은 함수를 호출한다. 지급 전후의 표시 값과 실제 주문 결과를 함께 검사한다.
static void Check_EditorMarket()
{
	EDITOR_COMMANDS Command;
	Command.destination = Client::LEVEL::VILLAGE;
	CEditorSession Session(Command, Server::Load_Catalog("Data/runtime.json"));
	const auto& Replication = Session.Get_Replication();
	const auto Initial = Replication.Get_State()->profile;

	if (!Session.Can_PracticeTown() || Session.Has_Partner() ||
		!Session.Grant_Currency(PRACTICE_GOLD, 0) || !Session.Grant_Currency(0, PRACTICE_SERA))
	{
		throw runtime_error("F1 마을 연습 재화 지급 실패");
	}

	Session.Update(0.f);

	const auto Balance = Replication.Get_State()->profile;

	if (Balance.gold != Initial.gold + PRACTICE_GOLD || Balance.sera != Initial.sera + PRACTICE_SERA ||
		!Session.Join_Partner() || Session.Join_Partner())
	{
		throw runtime_error("F1 재화 잔액 또는 거래 상대 중복 입장 검사 실패");
	}

	Session.Send(Shared::C2S_AUCTION{});
	Session.Update(0.f);

	const auto& Auction = Replication.Get_Auction();

	if (!Auction || Auction->rows.size() != 1 || Auction->rows.front().seller != PRACTICE_PARTNER ||
		Auction->rows.front().item != "potion" || Auction->rows.front().mine)
	{
		throw runtime_error("F1 연습 상대의 포션 매물 등록 실패");
	}

	// 구매 응답에서 목록이 교체되므로 확인할 매물은 번호와 가격을 값으로 보관한다.
	const auto Row = Auction->rows.front();
	Shared::C2S_AUCTION Buy;
	Buy.action = Shared::AUCTION_ACTION::BUY;
	Buy.requestId.Bytes[0] = 1;
	Buy.listing = Row.listing;
	Session.Send(Buy);
	Session.Update(0.f);

	const auto& Receipt = Replication.Get_Receipt();
	const auto Paid = Replication.Get_State()->profile;
	// 새 연습 캐릭터의 기본 포션 묶음에 구매한 한 개만 합쳐져야 한다.
	auto Expected = Balance.items;
	const auto Potion = ranges::find(Expected, Shared::INVENTORY_ENTRY{Row.item, 10, 0});
	if (Potion == Expected.end())
	{
		throw runtime_error("F1 마을 기본 포션 10개 확인 실패");
	}
	++Potion->quantity;

	if (!Receipt || !Receipt->ok || Receipt->requestId != Buy.requestId || !Auction || Auction->total != 0 ||
		Paid.gold + Row.price != Balance.gold || Paid.weapon != Initial.weapon || Paid.items != Expected)
	{
		throw runtime_error("F1 경매 구매 후 잔액·영수증·가방 검사 실패");
	}

	// 상대의 수락과 제안은 각각 한 번의 갱신에서 처리한다. 거래 확정 직전까지 두 가방은 그대로다.
	Session.Send(Shared::C2S_TRADE{Shared::TRADE_ACTION::INVITE, 0, PRACTICE_PARTNER});
	Session.Update(0.f);
	Session.Update(0.f);

	const auto& Trade = Replication.Get_Trade();

	if (!Trade || Trade->state != Shared::TRADE_STATE::OPEN || !Trade->theirs.gold ||
		Replication.Get_State()->profile != Paid)
	{
		throw runtime_error("F1 연습 상대의 교환 제안 실패");
	}

	const auto iGold = Trade->theirs.gold;
	Session.Send(Shared::C2S_TRADE{Shared::TRADE_ACTION::CONFIRM, Trade->revision});
	Session.Update(0.f);

	if (!Trade || Trade->state != Shared::TRADE_STATE::CLOSED ||
		Replication.Get_State()->profile.gold != Paid.gold + iGold)
	{
		throw runtime_error("F1 연습 교환 확정 실패");
	}

	CEditorSession Next(Command, Server::Load_Catalog("Data/runtime.json"));

	if (Next.Has_Partner() || Next.Get_Replication().Get_State()->profile != Initial)
	{
		throw runtime_error("새 F1 마을로 이전 연습 가방이 넘어갔습니다.");
	}
}

// 제품 결투장과 같은 두 개의 입장 명령으로 시작한다. 클라이언트가 자체적으로 HP나 판정 시각을 바꾸지 않는다.
static void Check_PartnerRound(CEditorSession& Session)
{
	const auto& Replication = Session.Get_Replication();

	if (!Session.Start_Duel())
	{
		throw runtime_error("F1 연습 상대와 결투 매칭 실패");
	}

	Session.Update(0.f);

	const auto* pState = Replication.Get_State();

	if (!pState || pState->map != "arena" || pState->phase != "loading" || !pState->duel ||
		pState->duel->fighters.size() != 2 || pState->duel->remaining != 3 * Shared::DUEL_FPS)
	{
		throw runtime_error("F1 결투장 초기 배치와 준비 시간 확인 실패");
	}

	// 두 프레임마다 표본이 온다. 재대결은 월드 틱 중간에도 시작되므로 틱 수는 온전한 6프레임 뒤에 대조한다.
	const auto iStartTick = pState->tick;
	constexpr float fFrame = 1.f / Shared::DUEL_FPS;
	Session.Update(2 * fFrame);
	pState = Replication.Get_State();

	if (!pState || !pState->duel || pState->duel->frame != 2)
	{
		throw runtime_error("F1 결투장 60Hz 프레임 진행 실패");
	}

	Session.Update(4 * fFrame);
	pState = Replication.Get_State();

	if (!pState || !pState->duel || pState->duel->frame != 6 || pState->tick != iStartTick + 2)
	{
		throw runtime_error("F1 결투장 60Hz와 월드 20Hz 구분 실패");
	}

	for (uint32_t i = 6; i < 3 * Shared::DUEL_FPS; ++i)
	{
		Session.Update(fFrame);
	}

	pState = Replication.Get_State();

	if (!pState || pState->phase != "battle" || !pState->duel || pState->duel->remaining != 90 * Shared::DUEL_FPS ||
		pState->tick != iStartTick + 3 * Shared::TICKS_PER_SECOND)
	{
		throw runtime_error("F1 결투장 전투 진입 시각 확인 실패");
	}

	// 대전 시작 거리는 기본 공격 사거리보다 멀다. 상대가 다가와 띄우기에 성공해야 아래 조건을 통과한다.
	for (uint32_t i = 0; i < 5 * Shared::DUEL_FPS; ++i)
	{
		Session.Update(fFrame);
		pState = Replication.Get_State();

		if (!pState || !pState->duel)
		{
			break;
		}

		bool bAirborne = false;
		bool bHit = false;

		for (const auto& Fighter : pState->duel->fighters)
		{
			if (Fighter.id == pState->me)
			{
				bAirborne = Fighter.reaction == Shared::DUEL_REACTION::AIR && Fighter.height > 0;
			}
			else
			{
				bHit = Fighter.combo > 0 && Fighter.comboDamage > 0;
			}
		}

		if (bAirborne && bHit)
		{
			return;
		}
	}

	throw runtime_error("F1 연습 상대의 접근·띄우기·콤보 확인 실패");
}

static void Check_EditorDuel()
{
	EDITOR_COMMANDS Command;
	Command.destination = Client::LEVEL::VILLAGE;
	CEditorSession Session(Command, Server::Load_Catalog("Data/runtime.json"));
	const auto& Replication = Session.Get_Replication();
	const auto Initial = Replication.Get_State()->profile;
	const Shared::C2S_ENTER Enter{Shared::ROOM_MODE::DUEL};

	// 판단 1. 다른 캐릭터가 오기 전에는 마을에 머무른다. 취소해도 연습 상대를 자동으로 만들지 않는다.
	Session.Send(Enter);
	Session.Update(0.f);

	const auto* pState = Replication.Get_State();

	if (!pState || pState->phase != "duel_queue" || pState->map != "dock" || !Session.Can_StartDuel() ||
		Session.Can_PracticeTown() || Session.Has_Partner())
	{
		throw runtime_error("F1 결투장 대기 상태 확인 실패");
	}

	Session.Send(Shared::C2S_RETURN_TOWN{});
	Session.Update(0.f);

	if (!Session.Can_PracticeTown() || Session.Has_Partner())
	{
		throw runtime_error("F1 결투장 매칭 취소 실패");
	}

	// 판단 2. P로 먼저 신청한 경우와 F1 버튼만 누른 경우를 같은 세션에서 차례로 검사한다.
	Session.Send(Enter);
	Session.Update(0.f);
	Check_PartnerRound(Session);
	Session.Send(Shared::C2S_RETURN_TOWN{});
	Session.Update(0.f);
	pState = Replication.Get_State();

	if (!pState || pState->map != "dock" || pState->duel || pState->players.size() != 2 ||
		pState->profile != Initial || !Session.Can_PracticeTown())
	{
		throw runtime_error("F1 결투장 기권 후 양쪽 마을 복귀 실패");
	}

	Check_PartnerRound(Session);

	// 상대가 정상적으로 공격하는 동안 사용자는 대기한다. 패배 결과를 읽은 뒤 두 캐릭터가 재대결 가능해야 한다.
	for (int i = 0; i < 360 && Replication.Get_State()->phase == "battle"; ++i)
	{
		Session.Update(.25f);
	}

	pState = Replication.Get_State();

	if (!pState || pState->phase != "lose" || !pState->duel || pState->duel->forfeit)
	{
		throw runtime_error("F1 재대결 승패 결과 확인 실패");
	}

	Session.Send(Shared::C2S_RETURN_TOWN{});
	Session.Update(0.f);
	pState = Replication.Get_State();

	if (!pState || pState->phase != "town" || pState->duel || pState->players.size() != 2 ||
		pState->profile != Initial || !Session.Can_StartDuel())
	{
		throw runtime_error("F1 결투 결과 후 마을 상태 복구 실패");
	}

	// 판단 3. 두 차례 결투만으로 경매장에 포션을 등록하면 안 된다. 거래 연습 버튼으로 같은 P2를 재사용한다.
	Session.Send(Shared::C2S_AUCTION{});
	Session.Update(0.f);

	const auto& Auction = Replication.Get_Auction();

	if (Session.Market_Prepared() || !Auction || Auction->total != 0 || !Auction->rows.empty())
	{
		throw runtime_error("F1 결투 입장 중 거래 연습 매물이 생성됐습니다.");
	}

	if (!Session.Join_Partner() || !Session.Market_Prepared() || Session.Join_Partner())
	{
		throw runtime_error("F1 결투 상대를 거래 연습에 재사용하지 못했습니다.");
	}

	Session.Send(Shared::C2S_AUCTION{});
	Session.Update(0.f);

	if (!Auction || Auction->total != 1 || Auction->rows.size() != 1 || Auction->rows.front().item != "potion" ||
		Auction->rows.front().seller != PRACTICE_PARTNER || Replication.Get_State()->players.size() != 2)
	{
		throw runtime_error("F1 결투 이후 포션 매물 1건과 마을 두 명 확인 실패");
	}
}

// 편집기와 같은 실행 파일에서 검사한다. 문서와 로컬 세션만 검증할 때는 화면 장치를 생성하지 않는다.
static int Run(int argc, LPWSTR* argv)
{
	wchar_t exe[32768]{};

	GetModuleFileNameW(nullptr, exe, 32768);

	const wstring command = argc > 1 ? argv[1] : L"";

	if (command == L"--roundtrip" || command == L"--check-resources" || command == L"--check-workbench")
	{
		Studio verified;
		verified.Load();

		if (command == L"--roundtrip")
		{
			if (argc != 3)
			{
				return 2;
			}

			const auto strDocument = verified.game.dump(2);
			HANDLE file =
				CreateFileW(argv[2], GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);

			if (file == INVALID_HANDLE_VALUE)
			{
				return 1;
			}

			DWORD wrote = 0;
			bool ok = WriteFile(file, strDocument.data(), static_cast<DWORD>(strDocument.size()), &wrote, nullptr) &&
					  wrote == strDocument.size();

			CloseHandle(file);
			return ok ? 0 : 1;
		}

		if (command == L"--check-workbench")
		{
			Check_TrainingMovement();
			Check_EditorChat();
			Check_EditorMarket();
			Check_EditorDuel();
			string reason;

			if (!CheckSequenceEditing(verified, reason))
			{
				throw runtime_error(reason);
			}
		}

		return 0;
	}

	const bool profileOnly = argc == 2 && command == L"--profile";
	const bool offline = profileOnly || (argc == 2 && command == L"--check");

	if (!offline)
	{
		return 2;
	}

	View view;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
	HRESULT hr = E_FAIL;

	for (auto driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
	{
		if (!profileOnly && driver != D3D_DRIVER_TYPE_WARP)
		{
			continue;
		}

		hr = D3D11CreateDevice(nullptr, driver, nullptr, 0, levels, 1, D3D11_SDK_VERSION,
							   &view.device, nullptr, &view.context);

		if (SUCCEEDED(hr))
		{
			break;
		}
	}

	if (FAILED(hr))
	{
		throw runtime_error("DX11 장치 생성 실패");
	}

	view.Target(profileOnly ? 1 : 1800, profileOnly ? 1 : 1024);
	view.InitializeImGui();
	view.Wait_OfflineDocuments();

	if (profileOnly)
	{
		view.ProfileEffects();
	}
	else
	{
		Check_TrainingMovement();
		Check_EditorChat();
		Check_EditorMarket();
		Check_EditorDuel();
		CEditorLevels::Check(view.doc);
		CheckRaidResources(view.doc);
		view.CheckViews(exe);
	}

	return 0;
}

int RunEditorCheck()
{
	// 무창 검사는 오류 대화상자를 띄우면 CI가 멈춘다. CRT 진단도 호출자의 표준 오류에 남긴다.
	_set_error_mode(_OUT_TO_STDERR);
#if defined(_DEBUG)
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
	int argc = 0;
	auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);

	if (!argv)
	{
		return 1;
	}

	int code = 1;

	try
	{
		code = Run(argc, argv);
	}
	catch (const exception& e)
	{
		error_code error;
		fs::create_directories("out/StudioValidation", error);
		ofstream("out/StudioValidation/error.txt") << e.what();
	}

	LocalFree(argv);

	return code;
}

NS_END
