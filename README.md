# DNF | 편집한 공격 시점을 화면 연출과 서버 판정에 반영했습니다

던전앤파이터의 전투와 멀티플레이를 C++20과 DirectX 11로 구현한 개인 학습 프로젝트입니다. 공격 동작을 조정할 때 이펙트가 터지는 순간과 실제 피해가 들어가는 순간을 함께 확인해야 했습니다. 두 시점을 서로 다른 파일에서 고치면 어긋난 원인을 찾기 어려웠습니다.

게임 화면에서 공격을 반복 재생하며 연출과 판정 구간을 같은 시간축에 배치할 수 있는 시퀀서를 구현했습니다. 편집한 원본을 저장한 뒤 서버가 사용할 타격 구간을 따로 계산해 게시했습니다.

[프로젝트 영상](https://geonbo-game-client.kind-bead-3249.chatgpt.site/#dnf) · [노션 포트폴리오](https://shy-scorpio-3d0.notion.site/43bb8c3c75e281b8b791cdfcb9bf6da3) · [기술소개서 PDF](https://geonbo-game-client.kind-bead-3249.chatgpt.site/media/presentation.pdf) · [코드리뷰서 PDF](https://geonbo-game-client.kind-bead-3249.chatgpt.site/media/code-review.pdf)

**목차**　[제작 도구](#제작-도구) · [자원 공유](#자원-공유) · [도트 렌더링](#도트의-윤곽과-부위-간격-유지) · [성능 분석](#cpu와-gpu의-그리기-비용-비교) · [전투 판정](#입력-한-건이-전투에-반영되는-과정) · [수신 큐](#잠금을-유지하는-시간을-줄였습니다) · [SQLite](#구매-결과를-저장해-중복-결제를-막았습니다) · [실행 환경](#공개-범위와-개발-환경)

**노션 코드 리뷰**　[01 제작 도구](https://shy-scorpio-3d0.notion.site/43cb8c3c75e281229c60fc6cb189b82c) · [02 렌더링](https://shy-scorpio-3d0.notion.site/43cb8c3c75e28152816bc1c5e9a91fb3) · [03 리소스 관리](https://shy-scorpio-3d0.notion.site/43cb8c3c75e281eba3f7d537de074fb7) · [04 네트워크](https://shy-scorpio-3d0.notion.site/43cb8c3c75e281da8a70deebfe556f6f) · [05 멀티스레드](https://shy-scorpio-3d0.notion.site/43cb8c3c75e2810993abed1a4fbe5d9c) · [06 레이드](https://shy-scorpio-3d0.notion.site/43cb8c3c75e2816c940cc2900ec0bcad) · [08 최적화와 프로파일링](https://shy-scorpio-3d0.notion.site/43cb8c3c75e2810fb6d1ff27c6b757e8) · [09 계정과 구매 데이터](https://shy-scorpio-3d0.notion.site/43cb8c3c75e2812ab95ddc21ba733097)

## 제작 도구

보스의 동작을 만들 때는 먼저 쓸 리소스를 고르고, 패턴 안에서 언제 재생할지 정합니다. 같은 이펙트를 여러 번 쓰더라도 한 번의 재생 시점만 바꿀 수 있어야 합니다.

**참고 영상**　[전체 자막 영상](https://www.youtube.com/watch?v=H-Op4RAnr48) · [05:25 보스 레이드](https://www.youtube.com/watch?v=H-Op4RAnr48&t=325s) · [09:40 아이템 교환](https://www.youtube.com/watch?v=H-Op4RAnr48&t=580s)

| 설명 자막 | 화면에서 확인할 작업 |
| --- | --- |
| [11:59 통합 리소스 툴](https://www.youtube.com/watch?v=H-Op4RAnr48&t=719s) | 동작과 이펙트 등 패턴에 사용할 원본을 찾습니다. |
| [12:52 시퀀서](https://www.youtube.com/watch?v=H-Op4RAnr48&t=772s) | 각 요소를 시간축에 놓고 시작 시각과 길이를 조정합니다. |
| [15:31 이펙트 툴](https://www.youtube.com/watch?v=H-Op4RAnr48&t=931s) | 공격에 사용할 시각 효과를 편집하고 재생합니다. |
| [16:17 저장과 게시](https://www.youtube.com/watch?v=H-Op4RAnr48&t=977s) | 편집 원본을 저장하고 게임에서 읽을 데이터로 변환합니다. |

~~~text
통합 리소스 툴에서 원본 선택 ─┐
이펙트 툴에서 효과 편집 ─────┴→ 시퀀서에서 배치와 시간 조정
                               ↓ 저장
                             편집 원본
                               ↓ 게시
                    클라이언트 연출 · 서버 판정
~~~

시간축에 놓인 한 구간을 박스라고 부릅니다. 시퀀서가 [박스를 추가할 때](ClientEditor/Private/Sequence.cpp#L2414-L2440) 원본을 가리키는 `asset`과 별개로 배치마다 `id`를 발급합니다. 같은 원본을 다시 놓아도 각 박스의 시작 시각을 구별할 수 있습니다.

~~~cpp
const string id = New_CueID(tracks, kind);
const int tick = clamp(cursor.tick, 0, Value(take, "duration") - 1);
~~~

공격 판정이 켜졌어도 충돌 영역이 사라졌다면 대상을 맞힐 수 없습니다. [게시 단계](Tool/Private/ActionSequences.cpp#L516-L520)에서 두 구간 중 늦게 시작하는 시각과 일찍 끝나는 시각을 골라 실제 타격 구간을 만듭니다.

~~~cpp
const Json& Collider = *area->second;
const int iStart = max(Cue.at("start").get<int>(), Collider.at("start").get<int>());
const int iEnd = min(Cue.at("end").get<int>(), Collider.at("end").get<int>());
Check_Action(iStart < iEnd, strAt + " Logic과 Collider 판정 구간이 겹치지 않습니다.");
~~~

끝점만 닿으면 구간의 길이가 0이므로 검사를 통과하지 못합니다. [편집기에서 게시를 요청하면](ClientEditor/Private/Studio.cpp#L335-L343) 바뀐 원본을 먼저 저장하고, 저장에 실패하면 변환을 시작하지 않습니다.

## 자원 공유

같은 외형의 캐릭터마다 도트 시트를 따로 읽으면 동일한 그림이 메모리에 여러 번 올라갑니다. 반대로 재생 위치까지 공유하면 한 캐릭터가 동작을 바꿀 때 다른 캐릭터의 자세도 바뀝니다. [레벨의 텍스처 목록](Client/Private/SpriteAsset.cpp#L449-L469)에서 이미 준비된 키를 먼저 확인해 같은 텍스처를 다시 만들지 않도록 했습니다.

~~~cpp
if (m_pTextures->contains(key))
{
    return S_OK;
}

auto tex = CTexture::Create(m_Device, m_Context, (filesystem::path(L"Resource") / relative).wstring(), 1);
~~~

[캐릭터를 초기화할 때](Client/Private/Character.cpp#L283) 시트를 공유하고 각 사본이 재생할 자세를 따로 계산합니다.

## 도트의 윤곽과 부위 간격 유지

작은 도트를 확대하면 옆 픽셀의 색이 섞여 가는 선이 흐려질 수 있습니다. [그림 한 장의 기본 패스](Engine/Public/Sprite.h#L26-L39)는 POINT_SPRITE입니다. [픽셀 셰이더](Engine/Bin/ShaderFiles/Shader_VtxTex.hlsl#L70-L75)는 점 샘플링으로 원본 색을 읽고 부위마다 지정한 색을 곱합니다.

~~~hlsl
output.vColor = g_Texture.Sample(PointSampler, input.vTexcoord) * g_vColor;
~~~

부위마다 좌표를 반올림하면 잘라낸 여백에 따라 한 픽셀씩 벌어질 수 있습니다. [발의 화면 좌표](Engine/Private/Sprite.cpp#L289-L315)를 실제 뷰포트에서 반올림하고, 그 차이만 [한 객체가 공유할 뷰 행렬 사본](Engine/Private/Sprite.cpp#L145-L161)에 반영합니다.

## CPU와 GPU의 그리기 비용 비교

그리기가 느려졌을 때 CPU가 명령을 준비하는 데 오래 걸렸는지, GPU가 그 명령을 실행하는 데 오래 걸렸는지 확인하려면 같은 프레임의 두 시간을 비교해야 합니다. GPU의 응답이 도착하면 CPU는 이미 다음 프레임을 처리하고 있을 수 있습니다. [질의 결과를 읽는 코드](ClientEditor/Private/Profiler.cpp#L296-L304)는 응답이 준비될 때까지 질의를 남겨 두고, 결과를 받으면 제출할 때 저장한 표본 번호로 돌아갑니다.

~~~cpp
if (Result == S_FALSE)
{
    bWaiting = true;
    continue;
}

Slot.bPending = false;
auto& Sample = m_Samples[Slot.iSample];
~~~

[GPU 통계](ClientEditor/Private/ProfilerPanel.cpp#L101-L109)는 gpuStatus가 ok인 표본만 집계합니다. Radeon 840M, 1280×720 미리보기에서 60프레임을 예열하고 조건별로 1,000개씩 측정했습니다. 같은 위치에 한 장을 그렸을 때 GPU 시간 중앙값은 16.56μs, 32장을 겹쳐 그렸을 때는 87.54μs였습니다. 호출 횟수와 픽셀을 겹쳐 그린 횟수가 함께 변해 두 비용을 각각 분리할 수는 없습니다.

## 입력 한 건이 전투에 반영되는 과정

여러 플레이어가 같은 적을 공격할 때 각 화면이 보여 주는 위치에는 통신 지연만큼 차이가 생길 수 있습니다. 각자 화면에서 타격을 판정하면 같은 공격의 결과가 달라집니다. 클라이언트는 사용한 스킬을 보내고, 서버는 전투 방의 시간과 충돌 영역을 기준으로 피해를 확정합니다.

1. [클라이언트](Client/Private/PlayerController.cpp#L33)가 공격 슬롯을 선택합니다. [공통 인코더](Shared/Private/PacketMessages.cpp#L166)가 메시지 타입에서 패킷 번호를 구하고 본문을 바이트 배열에 기록합니다.
2. [서버 세션](Server/Private/NetworkClientSession.cpp#L127)은 패킷이 완성되면 메시지와 세션 번호를 큐에 넣습니다. [월드 스레드](Server/Private/ServerApp.cpp#L209)는 [대기 벡터를 교환](Server/Private/InboundQueue.cpp#L57)하고 잠금을 푼 뒤 각 요청을 처리합니다. 전투 계산이 끝날 때까지 수신 스레드가 기다릴 필요가 없습니다.
3. [전투 방](Server/Private/GameRoom_Combat.cpp#L266)이 스킬 사용 조건을 확인합니다. 이후 [타격 구간과 충돌 영역](Server/Private/GameRoom_Combat.cpp#L416)을 검사해 피해를 적용합니다.
4. [캐릭터](Client/Private/Character.cpp#L63)는 서버 상태로 자세를 구성합니다. [플레이어](Client/Private/Player.cpp#L28)는 직업별로 그릴 부위를 고른 뒤 공통 함수로 동작을 정하고, [엔진](Engine/Private/SpriteObject.cpp#L19)이 부위 목록을 그립니다.

### 잠금을 유지하는 시간을 줄였습니다

[수신 스레드](Server/Private/InboundQueue.cpp#L5-L54)는 연결별 요청을 한 목록에 모으고, 월드 스레드는 그 요청으로 전투 상태를 갱신합니다. 요청을 하나씩 복사하며 잠금을 유지하면 대기 중인 요청이 많을수록 새 입력을 받는 일도 늦어집니다.

[Wait_Swap](Server/Private/InboundQueue.cpp#L57-L71)은 이전 요청을 먼저 비우고 두 벡터의 저장 공간을 맞바꿉니다. 아래는 함수 본문의 발췌입니다.

~~~cpp
messages.clear();

unique_lock lock(m_Lock);

if (m_Pending.empty())
{
    m_Ready.wait_for(lock, chrono::milliseconds(5));
}

messages.swap(m_Pending);
~~~

함수가 끝나면 잠금이 풀립니다. 월드 스레드가 가져간 요청을 처리하는 동안 수신 스레드는 빈 목록에 다음 요청을 추가할 수 있습니다. 교환이 끝난 뒤 들어온 입력은 다음 묶음에서 처리합니다.

## 프로젝트 구성

| 모듈 | 역할 | 관련 코드 |
| --- | --- | --- |
| Engine · Client | 레벨의 텍스처와 동작표를 공유하고 캐릭터마다 현재 자세를 관리합니다. | [동일 키 검사](Client/Private/SpriteAsset.cpp#L449) · [자원 전달](Client/Private/Character.cpp#L283) · [스프라이트 상속](Client/Public/Character.h#L12) |
| Shared | 패킷의 필드 순서와 클라이언트·서버가 같은 방식으로 읽을 타입을 정의합니다. | [패킷 헤더](Shared/Public/PacketHeader.h#L9) · [송수신 규약](Shared/Public/PacketMessages.h#L59) |
| Chat · Client | 별도 프로세스로 실행한 채팅창에서 입력을 받고 서버가 확인한 문장만 대화 목록에 추가합니다. | [채팅창 실행](Client/Private/ChatProcess.cpp#L15) · [대화 기록](Client/Private/Replication.cpp#L53) |
| Server | 관문별 전투, 캐릭터의 진행 상태와 두 플레이어 간 거래를 관리합니다. | [관문 완료 기록](Server/Private/PlayerStore.cpp#L382) · [아이템 교환](Server/Private/PlayerStore_Exchange.cpp#L66) |
| ClientEditor · Tool | 시퀀서에서 편집한 판정 시간과 충돌 영역의 교집합을 서버용 타격 데이터로 변환합니다. | [저장과 게시](ClientEditor/Private/Studio.cpp#L305) · [타격 구간 계산](Tool/Private/ActionSequences.cpp#L511) · [서버 파싱](Server/Private/Catalog_Skills.cpp#L149) |

## 구속 당시의 대상을 기록해 지연 피해를 적용했습니다

보스에게 붙잡힌 플레이어가 잠시 뒤 피해를 받는 패턴에서는 피해 순간의 위치만으로 누가 붙잡혔는지 알 수 없습니다. 구속 시점에 대상을 확정하고 전투 방에 기록했습니다.

[서버 카탈로그](Server/Private/Catalog.cpp#L91)는 관문과 외형 번호로 [패턴 정의](Server/Public/Catalog.h#L19)를 찾을 수 있게 저장합니다. 전투 방마다 별도로 관리하는 [공격 기록](Server/Public/MichaelaBrain.h#L33)에는 실제 시작 시각과 구속 대상을 남깁니다.

황금 스포트라이트는 [구속 시점](Server/Private/MichaelaBrain.cpp#L446)에 안전지대 밖에 있던 대상의 ID와 위치를 저장합니다. 피해 시점에는 그 명단을 조회합니다. 서버가 [세 시각을 스냅샷에 기록](Server/Private/MichaelaBrain.cpp#L211)하면 클라이언트가 [구속부터 착지까지의 높이](Client/Private/Effect_Venus.cpp#L605)를 계산합니다.

## 구매 결과를 저장해 중복 결제를 막았습니다

플레이어가 상품을 산 뒤 응답을 받지 못하면 구매 버튼을 다시 누를 수 있습니다. 같은 주문이 도착했을 때 재화를 다시 차감하지 않도록 서버가 계정과 주문 번호로 SQLite의 영수증을 먼저 조회합니다.

[구매 처리](Server/Private/PlayerStore.cpp#L485-L495) · [영수증 대조](Server/Private/PlayerStore.cpp#L716-L735) · [결과 저장과 커밋](Server/Private/PlayerStore.cpp#L550-L553)

~~~cpp
if (const auto Prior = Find_Receipt(player, id, item, "buy"))
{
    return *Prior;
}
~~~

주문 번호와 캐릭터, 상품, 작업이 같으면 처음 저장한 결과를 돌려줍니다. 같은 번호를 다른 상품에 사용한 경우에는 거절합니다. 새 주문은 구매 결과와 영수증을 같은 트랜잭션에서 확정합니다.

## AI 협업과 검증

AI와 함께 구현 후보와 검증 코드를 작성했습니다. [패킷 검사](Tests/Harness/Private/Protocol.cpp)와 [보스 판정 검사](Tests/Harness/Private/Venus.cpp)로 입력과 결과를 비교합니다. [로컬 MCP 도구](Tools/ProjectMcp/server.py#L51)는 셰이더 소스, 컴파일 결과와 실행 데이터를 조회합니다. [픽셀 검사](Tools/ProjectMcp/ShaderProbe/TexturePixel.cpp#L110)에서는 렌더링 결과를 읽어 예상값과 비교합니다.

## 공개 범위와 개발 환경

이 저장소는 구현을 검토할 수 있도록 자체 작성한 소스와 프로젝트 설정을 모은 공개본입니다. 게임 이미지·영상·음원, 편집 원본과 실행 데이터, 외부 라이브러리, 빌드 결과와 계정 저장 파일은 제외했습니다. 전체 게임 빌드와 실행, 데이터가 필요한 테스트에는 별도 리소스가 필요합니다.

- Windows x64, Visual Studio MSVC v145, Windows SDK, DirectX 11, Windows SQLite
- [솔루션](DNF_Reference.slnx)의 외부 의존성은 Effects 11, nlohmann/json, Dear ImGui입니다. 런처는 .NET Framework와 Windows Forms를 사용합니다.
- 편집 및 검증 도구는 C++과 Python으로 작성했습니다. [빌드 스크립트](Build.cmd)는 전체 개발 환경의 게시 및 패키징 순서를 보여 줍니다.

원작의 명칭과 콘텐츠에 관한 권리는 각 권리자에게 있습니다.
