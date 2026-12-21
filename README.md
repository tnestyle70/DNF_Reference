# DNF

C++20과 DirectX 11로 던전앤파이터의 2D 액션 전투와 멀티플레이를 구현한 개인 프로젝트입니다.

여러 플레이어가 함께 전투할 때 화면마다 보이는 위치가 조금씩 달라도 공격 결과는 같아야 합니다. 클라이언트는 캐릭터의 동작과 이펙트를 재생하고, 서버는 전투 방에 있는 플레이어의 위치와 상태를 기준으로 피해를 판정합니다.

[프로젝트 영상](https://geonbo-game-client.kind-bead-3249.chatgpt.site/#dnf) · [노션 포트폴리오](https://shy-scorpio-3d0.notion.site/43bb8c3c75e281b8b791cdfcb9bf6da3) · [기술소개서 PDF](https://geonbo-game-client.kind-bead-3249.chatgpt.site/media/presentation.pdf) · [코드리뷰서 PDF](https://geonbo-game-client.kind-bead-3249.chatgpt.site/media/code-review.pdf)

| README 목차 | 노션 코드 리뷰 |
| --- | --- |
| [제작 도구](#제작-도구) | [통합 리소스 · 시퀀서 · 이펙트 툴 · 저장과 게시](https://shy-scorpio-3d0.notion.site/43cb8c3c75e281229c60fc6cb189b82c) |
| [렌더링](#렌더링) | [포인트 샘플링 · 이펙트 합성 · 화면 후처리](https://shy-scorpio-3d0.notion.site/43cb8c3c75e28152816bc1c5e9a91fb3) |
| [리소스 관리](#리소스-관리) | [텍스처 등록 · 원본 공유 · 캐릭터별 재생 상태](https://shy-scorpio-3d0.notion.site/43cb8c3c75e281eba3f7d537de074fb7) |
| [네트워크와 서버 판정](#네트워크와-서버-판정) | [패킷 작성과 수신 · 메시지 해석 · 채팅 · 아이템 교환](https://shy-scorpio-3d0.notion.site/43cb8c3c75e281da8a70deebfe556f6f) |
| [멀티스레드](#멀티스레드) | [접속 종료 처리 · 수신 큐 교환 · 월드 스레드](https://shy-scorpio-3d0.notion.site/43cb8c3c75e2810993abed1a4fbe5d9c) |
| [레이드](#레이드) | [패턴 데이터 · 판정 구간 · 대상 관리](https://shy-scorpio-3d0.notion.site/43cb8c3c75e2816c940cc2900ec0bcad) |
| [최적화와 프로파일링](#최적화와-프로파일링) | [CPU와 GPU 작업 구분 · 텍스처 압축 · 가시성 검사](https://shy-scorpio-3d0.notion.site/43cb8c3c75e2810fb6d1ff27c6b757e8) |
| [계정과 구매 데이터](#계정과-구매-데이터) | [회원과 지갑 · SQLite 주문 기록 · 관문 진행 상태](https://shy-scorpio-3d0.notion.site/43cb8c3c75e2812ab95ddc21ba733097) |

[프로젝트 구성](#프로젝트-구성) · [검증](#검증) · [개발 환경과 공개 범위](#개발-환경과-공개-범위)

## 제작 도구

공격 동작을 수정할 때는 이펙트와 소리가 재생되는 시점, 피해를 줄 수 있는 구간을 함께 조정해야 합니다. 각 요소를 따로 편집하면 동작이 바뀔 때마다 연출과 판정이 맞는지 일일이 확인해야 했습니다.

통합 리소스 툴에서 그림과 소리를 고르고, 시퀀서의 시간축에 동작과 판정 구간을 배치했습니다. 게임 화면에서 반복 재생하며 시점을 조정하고, 여러 그림이 겹치는 효과는 이펙트 툴에서 한 장씩 확인할 수 있습니다.

[전체 자막 영상](https://www.youtube.com/watch?v=H-Op4RAnr48) · [11:59 통합 리소스 툴](https://www.youtube.com/watch?v=H-Op4RAnr48&t=719s) · [12:52 시퀀서](https://www.youtube.com/watch?v=H-Op4RAnr48&t=772s) · [15:31 이펙트 툴](https://www.youtube.com/watch?v=H-Op4RAnr48&t=931s) · [16:17 저장과 게시](https://www.youtube.com/watch?v=H-Op4RAnr48&t=977s)

### 원본과 배치

같은 음원을 여러 번 사용해도 한 구간의 재생 시점만 바꿀 수 있어야 합니다. 시퀀서에서 [구간을 추가할 때](ClientEditor/Private/Sequence.cpp#L2414-L2440) 원본을 가리키는 `asset`과 별도로 배치마다 `id`를 발급했습니다.

~~~cpp
const string id = New_CueID(tracks, kind);
const int tick = clamp(cursor.tick, 0, Value(take, "duration") - 1);
~~~

원본을 바꿀 때는 `asset`을, 시간축에서 옮길 구간을 찾을 때는 `id`를 사용합니다.

### 저장과 게시

편집할 때는 공격 판정과 충돌 영역의 시작과 끝을 따로 조정합니다. 서버에서 실제로 피해를 줄 수 있는 시간은 두 구간이 겹치는 동안입니다. [게시 단계](Tool/Private/ActionSequences.cpp#L516-L520)에서 두 시작 시각 중 늦은 값과 두 종료 시각 중 이른 값을 선택했습니다.

~~~cpp
const Json& Collider = *area->second;
const int iStart = max(Cue.at("start").get<int>(), Collider.at("start").get<int>());
const int iEnd = min(Cue.at("end").get<int>(), Collider.at("end").get<int>());
Check_Action(iStart < iEnd, strAt + " Logic과 Collider 판정 구간이 겹치지 않습니다.");
~~~

두 구간이 맞닿기만 하면 판정할 시간이 없으므로 게시를 중단합니다. [편집기](ClientEditor/Private/Studio.cpp#L335-L343)는 변환 전에 편집본부터 저장하므로 검사에 실패해도 작업한 내용을 다시 열어 수정할 수 있습니다.

## 렌더링

도트 이미지를 확대할 때 이웃 픽셀의 색을 섞으면 가는 윤곽선이 흐려집니다. [스프라이트 레이어](Engine/Public/Sprite.h#L26-L39)의 기본 패스를 `POINT_SPRITE`로 두고, [픽셀 셰이더](Engine/Bin/ShaderFiles/Shader_VtxTex.hlsl#L70-L75)에서 가장 가까운 원본 픽셀의 색을 읽었습니다.

~~~hlsl
output.vColor = g_Texture.Sample(PointSampler, input.vTexcoord) * g_vColor;
~~~

캐릭터의 몸과 장비는 여러 장의 그림으로 나뉩니다. 부위마다 위치를 반올림하면 서로 다른 방향으로 밀릴 수 있습니다. [발의 화면 좌표](Engine/Private/Sprite.cpp#L289-L315)를 한 번만 반올림하고 그 차이를 [모든 부위가 함께 쓰는 뷰 행렬 사본](Engine/Private/Sprite.cpp#L145-L161)에 반영해 부위 사이의 간격을 유지했습니다.

## 리소스 관리

같은 외형의 캐릭터마다 텍스처를 만들면 동일한 그림이 메모리에 여러 번 올라갑니다. 재생 위치까지 공유하면 한 캐릭터가 동작을 바꿀 때 다른 캐릭터의 자세도 바뀝니다.

[레벨의 텍스처 목록](Client/Private/SpriteAsset.cpp#L449-L469)에서 같은 키를 찾으면 텍스처를 다시 만들지 않습니다.

~~~cpp
if (m_pTextures->contains(key))
{
    return S_OK;
}

auto tex = CTexture::Create(m_Device, m_Context, (filesystem::path(L"Resource") / relative).wstring(), 1);
~~~

[캐릭터를 초기화할 때](Client/Private/Character.cpp#L283) 이미 준비된 그림을 전달하고, 현재 동작과 재생 위치는 캐릭터별로 관리했습니다.

## 네트워크와 서버 판정

플레이어가 스킬을 선택해도 현재 상태에 따라 사용할 수 없거나 공격 범위 안에 대상이 없을 수 있습니다. 서버는 스킬을 사용할 수 있는지 먼저 확인하고, 공격이 유효한 구간에 들어서면 대상을 판정합니다.

1. [클라이언트](Client/Private/PlayerController.cpp#L33)가 선택한 스킬 슬롯을 [공통 인코더](Shared/Private/PacketMessages.cpp#L166)가 패킷에 기록합니다.
2. [서버 세션](Server/Private/NetworkClientSession.cpp#L127)은 완성된 메시지와 접속 번호를 수신 큐에 넣습니다. [월드 스레드](Server/Private/ServerApp.cpp#L209)는 [대기 중인 요청](Server/Private/InboundQueue.cpp#L57)을 가져옵니다.
3. [전투 방](Server/Private/GameRoom_Combat.cpp#L266)은 스킬 사용 조건을 확인한 뒤 [타격 구간과 충돌 영역](Server/Private/GameRoom_Combat.cpp#L416)을 검사해 피해를 적용합니다.
4. [캐릭터](Client/Private/Character.cpp#L63)는 서버에서 받은 상태로 자세를 정합니다. [플레이어 객체](Client/Private/Player.cpp#L28)가 직업별로 그릴 부위를 고르면 [엔진](Engine/Private/SpriteObject.cpp#L19)이 화면에 그립니다.

[09:40 아이템 교환 영상](https://www.youtube.com/watch?v=H-Op4RAnr48&t=580s)

## 멀티스레드

서버가 전투나 거래를 처리하는 동안에도 다른 플레이어의 입력은 계속 도착합니다. 요청을 처리하는 내내 수신 큐를 잠그면 [수신 스레드](Server/Private/InboundQueue.cpp#L5-L54)도 다음 입력을 넣을 수 없습니다.

월드 스레드는 [CInboundQueue::Wait_Swap](Server/Private/InboundQueue.cpp#L57-L71)에서 대기 중인 요청과 비어 있는 목록을 교환합니다.

~~~cpp
void CInboundQueue::Wait_Swap(vector<INBOUND_MESSAGE>& messages)
{
    messages.clear();

    unique_lock lock(m_Lock);

    if (m_Pending.empty())
    {
        m_Ready.wait_for(lock, chrono::milliseconds(5));
    }

    messages.swap(m_Pending);
}
~~~

이전 요청은 잠금을 얻기 전에 정리합니다. 두 벡터를 교환한 뒤 함수가 끝나면 잠금이 풀립니다. 월드 스레드가 가져온 요청을 처리하는 동안 수신 스레드는 다음 요청을 빈 목록에 추가할 수 있습니다.

## 레이드

같은 패턴을 여러 전투 방에서 실행해도 시작 시각과 대상은 방마다 다릅니다. [서버 카탈로그](Server/Private/Catalog.cpp#L91)에는 공통으로 사용하는 [패턴 정의](Server/Public/Catalog.h#L19)를 두고, 전투 방은 패턴을 실행할 때마다 [공격 기록](Server/Public/MichaelaBrain.h#L33)을 만듭니다.

구속과 피해 적용 사이에 플레이어가 이동하면 현재 위치만으로 처음 구속된 대상을 알 수 없습니다. [구속 시점](Server/Private/MichaelaBrain.cpp#L446)에 대상의 ID를 기록해 두고 피해를 적용할 때 그 명단을 사용했습니다. 서버가 [진행 시각을 전송](Server/Private/MichaelaBrain.cpp#L211)하면 클라이언트는 [구속부터 착지까지의 높이](Client/Private/Effect_Venus.cpp#L605)를 계산합니다.

[05:25 레이드 영상](https://www.youtube.com/watch?v=H-Op4RAnr48&t=325s)

## 최적화와 프로파일링

화면을 그리는 데 시간이 오래 걸릴 때는 CPU가 명령을 준비한 시간과 GPU가 실행한 시간을 구분해야 합니다. GPU 결과가 도착할 때 CPU는 이미 다음 프레임을 준비하고 있을 수 있습니다.

[프로파일러](ClientEditor/Private/Profiler.cpp#L296-L304)는 GPU에 작업을 제출할 때 프레임 기록의 인덱스를 보관합니다. GPU가 작업을 마치지 않았으면 기다리지 않고 다음 항목을 확인합니다.

~~~cpp
if (Result == S_FALSE)
{
    bWaiting = true;
    continue;
}

Slot.bPending = false;
auto& Sample = m_Samples[Slot.iSample];
~~~

결과를 받으면 `Slot.iSample`로 같은 프레임의 기록을 찾아 채웁니다. [GPU 통계](ClientEditor/Private/ProfilerPanel.cpp#L101-L109)에는 결과를 정상적으로 읽은 항목만 포함합니다.

## 계정과 구매 데이터

구매가 끝난 뒤 응답이 끊기면 플레이어는 결제에 성공했는지 알 수 없습니다. 같은 주문을 다시 보내도 재화가 두 번 차감되지 않도록 [서버](Server/Private/PlayerStore.cpp#L485-L495)는 계정과 주문 번호로 SQLite에 저장한 영수증을 먼저 조회합니다.

~~~cpp
if (const auto Prior = Find_Receipt(player, id, item, "buy"))
{
    return *Prior;
}
~~~

[영수증의 캐릭터와 상품, 작업](Server/Private/PlayerStore.cpp#L716-L735)이 일치하면 이전 결과를 반환하고, 같은 번호를 다른 주문에 사용하면 거절합니다. 새 주문은 [구매 결과와 영수증을 한 트랜잭션으로 저장](Server/Private/PlayerStore.cpp#L550-L553)합니다.

## 프로젝트 구성

| 모듈 | 역할 | 관련 코드 |
| --- | --- | --- |
| Engine · Client | 레벨의 텍스처와 동작표를 공유하고 캐릭터마다 현재 자세를 관리합니다. | [동일 키 검사](Client/Private/SpriteAsset.cpp#L449) · [자원 전달](Client/Private/Character.cpp#L283) · [스프라이트 상속](Client/Public/Character.h#L12) |
| Shared | 클라이언트와 서버가 함께 쓰는 패킷의 자료형과 필드 순서를 정의합니다. | [패킷 헤더](Shared/Public/PacketHeader.h#L9) · [송수신 규약](Shared/Public/PacketMessages.h#L59) |
| Chat · Client | 별도 프로세스로 실행한 채팅창에서 입력을 받고 서버가 확인한 문장만 대화 목록에 추가합니다. | [채팅창 실행](Client/Private/ChatProcess.cpp#L15) · [대화 기록](Client/Private/Replication.cpp#L53) |
| Server | 전투와 거래를 판정하고 캐릭터별 진행 상태를 저장합니다. | [관문 완료 기록](Server/Private/PlayerStore.cpp#L382) · [아이템 교환](Server/Private/PlayerStore_Exchange.cpp#L66) |
| ClientEditor · Tool | 게임 화면에서 편집한 내용을 실행용 데이터로 변환합니다. | [저장과 게시](ClientEditor/Private/Studio.cpp#L305) · [타격 구간 계산](Tool/Private/ActionSequences.cpp#L511) · [서버 파싱](Server/Private/Catalog_Skills.cpp#L149) |

## 검증

AI를 활용해 구현 방안을 비교하고 검증 코드를 작성했습니다. [패킷 검사](Tests/Harness/Private/Protocol.cpp)와 [전투 판정 검사](Tests/Harness/Private/Venus.cpp)로 요청에 따른 결과를 확인하고, [로컬 MCP 도구](Tools/ProjectMcp/server.py#L51)로 셰이더 소스와 컴파일 결과를 조회합니다. [픽셀 검사](Tools/ProjectMcp/ShaderProbe/TexturePixel.cpp#L110)에서는 화면에 그린 색과 예상한 색을 비교합니다.

## 개발 환경과 공개 범위

이 저장소는 구현을 검토할 수 있도록 자체 작성한 소스와 프로젝트 설정을 모은 공개본입니다. 게임 이미지·영상·음원, 편집 원본과 실행 데이터, 외부 라이브러리, 빌드 결과와 계정 저장 파일은 제외했습니다. 전체 게임 빌드와 실행, 데이터가 필요한 테스트에는 별도 리소스가 필요합니다.

- Windows x64, Visual Studio MSVC v145, Windows SDK, DirectX 11, Windows SQLite
- [솔루션](DNF_Reference.slnx)의 외부 의존성은 Effects 11, nlohmann/json, Dear ImGui입니다. 런처는 .NET Framework와 Windows Forms를 사용합니다.
- 편집 및 검증 도구는 C++과 Python으로 작성했습니다. [빌드 스크립트](Build.cmd)는 전체 개발 환경의 게시 및 패키징 순서를 보여 줍니다.

원작의 명칭과 콘텐츠에 관한 권리는 각 권리자에게 있습니다.
