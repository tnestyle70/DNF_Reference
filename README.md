# DNF_Reference

C++20과 DirectX 11로 던전앤파이터의 캐릭터 전투와 멀티플레이를 구현한 개인 학습 프로젝트입니다. 클라이언트가 입력을 보내면 서버가 전투를 판정합니다. 캐릭터는 서버에서 받은 상태로 자세를 정하고, 편집기는 같은 게임 화면에서 공격의 판정 구간을 조정합니다.

[자막 영상](https://www.youtube.com/watch?v=H-Op4RAnr48) · [보스 레이드](https://www.youtube.com/watch?v=H-Op4RAnr48&t=319s) · [아이템 교환](https://www.youtube.com/watch?v=H-Op4RAnr48&t=574s) · [시퀀서](https://www.youtube.com/watch?v=H-Op4RAnr48&t=766s)

## 입력 한 건이 전투에 반영되는 과정

1. [클라이언트](Client/Private/PlayerController.cpp#L33)가 공격 슬롯을 선택합니다. [공통 인코더](Shared/Private/PacketMessages.cpp#L166)가 메시지 타입에서 패킷 번호를 구하고 본문을 바이트 배열에 기록합니다.
2. [서버 세션](Server/Private/NetworkClientSession.cpp#L127)은 패킷이 완성되면 메시지와 세션 번호를 큐에 넣습니다. [월드 스레드](Server/Private/ServerApp.cpp#L209)는 [대기 벡터를 교환](Server/Private/InboundQueue.cpp#L57)하고 잠금을 푼 뒤 각 요청을 처리합니다.
3. [전투 방](Server/Private/GameRoom_Combat.cpp#L266)이 스킬 사용 조건을 확인합니다. 이후 [타격 구간과 충돌 영역](Server/Private/GameRoom_Combat.cpp#L416)을 검사해 피해를 적용합니다.
4. [캐릭터](Client/Private/Character.cpp#L63)는 서버 상태로 자세를 구성합니다. [플레이어](Client/Private/Player.cpp#L28)는 직업별로 그릴 부위를 고른 뒤 공통 함수로 동작을 정하고, [엔진](Engine/Private/SpriteObject.cpp#L19)이 부위 목록을 그립니다.

## 프로젝트 구성

| 모듈 | 역할 | 관련 코드 |
| --- | --- | --- |
| Engine · Client | 레벨의 텍스처와 동작표를 공유하고 캐릭터마다 현재 자세를 관리합니다. | [동일 키 검사](Client/Private/SpriteAsset.cpp#L449) · [자원 전달](Client/Private/Character.cpp#L283) · [스프라이트 상속](Client/Public/Character.h#L12) |
| Shared | 패킷의 필드 순서와 클라이언트·서버가 같은 방식으로 읽을 타입을 정의합니다. | [패킷 헤더](Shared/Public/PacketHeader.h#L9) · [송수신 규약](Shared/Public/PacketMessages.h#L59) |
| Chat · Client | 별도 프로세스로 실행한 채팅창에서 입력을 받고 서버가 확인한 문장만 대화 목록에 추가합니다. | [채팅창 실행](Client/Private/ChatProcess.cpp#L15) · [대화 기록](Client/Private/Replication.cpp#L53) |
| Server | 관문별 전투, 캐릭터의 진행 상태와 두 플레이어 간 거래를 관리합니다. | [관문 완료 기록](Server/Private/PlayerStore.cpp#L382) · [아이템 교환](Server/Private/PlayerStore_Exchange.cpp#L66) |
| ClientEditor · Tool | 시퀀서에서 편집한 판정 시간과 충돌 영역의 교집합을 서버용 타격 데이터로 변환합니다. | [저장과 게시](ClientEditor/Private/Studio.cpp#L305) · [타격 구간 계산](Tool/Private/ActionSequences.cpp#L511) · [서버 파싱](Server/Private/Catalog_Skills.cpp#L149) |

### 베누스의 구속과 피해

[서버 카탈로그](Server/Private/Catalog.cpp#L91)는 관문과 외형 번호로 [패턴 정의](Server/Public/Catalog.h#L19)를 찾을 수 있게 저장합니다. 전투 방마다 별도로 관리하는 [공격 기록](Server/Public/MichaelaBrain.h#L33)에는 실제 시작 시각과 구속 대상을 남깁니다.

황금 스포트라이트는 [구속 시점](Server/Private/MichaelaBrain.cpp#L446)에 안전지대 밖에 있던 대상의 ID와 위치를 저장합니다. 피해 시점에는 그 명단을 조회합니다. 서버가 [세 시각을 스냅샷에 기록](Server/Private/MichaelaBrain.cpp#L211)하면 클라이언트가 [구속부터 착지까지의 높이](Client/Private/Effect_Venus.cpp#L605)를 계산합니다.

## AI 협업과 검증

AI와 함께 구현 후보와 검증 코드를 작성했습니다. [패킷 검사](Tests/Harness/Private/Protocol.cpp)와 [보스 판정 검사](Tests/Harness/Private/Venus.cpp)로 입력과 결과를 비교합니다. [로컬 MCP 도구](Tools/ProjectMcp/server.py#L51)는 셰이더 소스, 컴파일 결과와 실행 데이터를 조회합니다. [픽셀 검사](Tools/ProjectMcp/ShaderProbe/TexturePixel.cpp#L110)에서는 렌더링 결과를 읽어 예상값과 비교합니다.

## 공개 범위와 개발 환경

이 저장소는 구현을 검토할 수 있도록 자체 작성한 소스와 프로젝트 설정을 모은 공개본입니다. 게임 이미지·영상·음원, 편집 원본과 실행 데이터, 외부 라이브러리, 빌드 결과와 계정 저장 파일은 제외했습니다. 공개본만으로는 전체 게임 빌드와 실행, 데이터가 필요한 테스트를 완료할 수 없습니다.

- Windows x64, Visual Studio MSVC v145, Windows SDK, DirectX 11, Windows SQLite
- [솔루션](DNF_Reference.slnx)의 외부 의존성은 Effects 11, nlohmann/json, Dear ImGui입니다. 런처는 .NET Framework와 Windows Forms를 사용합니다.
- 편집 및 검증 도구는 C++과 Python으로 작성했습니다. [빌드 스크립트](Build.cmd)는 전체 개발 환경의 게시 및 패키징 순서를 보여 줍니다.

원작의 명칭과 콘텐츠에 관한 권리는 각 권리자에게 있습니다.
