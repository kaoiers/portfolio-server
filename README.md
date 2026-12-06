# C++20 IOCP TCP 서버

Windows Winsock의 Overlapped I/O와 I/O Completion Port(IOCP)를 사용해 여러 TCP 연결의 패킷을 처리하는 포트폴리오입니다. 콘솔 클라이언트로 PING/PONG과 바이너리 Echo의 요청·응답을 확인할 수 있습니다.

## 빌드와 실행

Windows에서 Visual Studio 2022 이상과 **C++를 사용한 데스크톱 개발** 워크로드를 설치합니다. CMake 3.21 이상이 필요합니다. Python 3가 있으면 TCP 통합 테스트도 등록됩니다.

PowerShell에서 저장소 루트를 열고 빌드합니다.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

첫 번째 터미널에서 서버를 실행합니다. 기본 주소는 `127.0.0.1:9000`이며, 서버 포트에 `0`을 전달하면 운영체제가 선택한 포트를 출력합니다.

```powershell
.\build\Release\iocp_server.exe 9000
```

두 번째 터미널에서 클라이언트를 실행합니다.

```powershell
.\build\Release\packet_client.exe 9000 "Hello IOCP"
```

```text
PING -> PONG
ECHO -> Hello IOCP
```

서버 터미널에서 **Ctrl+C**로 종료합니다.

## 패킷 형식

TCP 스트림에서 고정 길이 8바이트 헤더로 패킷 경계를 찾습니다. 다중 바이트 필드는 빅엔디언이며, 페이로드는 최대 60 KiB입니다.

| 오프셋 | 크기 | 필드 | 값 |
| --- | --- | --- | --- |
| 0 | 4바이트 | 전체 길이 | 헤더를 포함한 바이트 수 (8~61,448) |
| 4 | 1바이트 | 버전 | 1 |
| 5 | 1바이트 | 패킷 종류 | 아래 표 참조 |
| 6 | 2바이트 | 예약 필드 | 0 |
| 8 | 가변 | 페이로드 | 패킷 종류에 따라 처리 |

| ID | 이름 | 방향 | 페이로드 |
| --- | --- | --- | --- |
| 1 | PING | 클라이언트 → 서버 | 비어 있음 |
| 2 | PONG | 서버 → 클라이언트 | 비어 있음 |
| 3 | ECHO_REQUEST | 클라이언트 → 서버 | 임의 바이트 |
| 4 | ECHO_RESPONSE | 서버 → 클라이언트 | 요청과 동일한 바이트 |

길이, 버전, 예약 필드 또는 요청 종류가 잘못되면 해당 연결을 닫습니다.

### 요청 패킷 추가

1. `src/PacketTypes.inc`에 패킷 이름, 1바이트 ID, 방향(`request` 또는 `response`)을 추가합니다. 기존 ID는 유지합니다.
2. `src/PacketHandlers.hpp`에 요청 페이로드를 받아 인코딩된 응답을 반환하는 함수를 작성합니다. 길이 외에 필요한 필드 검증은 핸들러에서 수행합니다.
3. 같은 파일의 `requests`에 요청 타입, 최소·최대 페이로드 길이, 핸들러를 한 줄로 등록합니다. 전체 패킷의 중복 ID, 요청 핸들러 누락, 응답 타입 등록, 잘못된 길이 범위는 컴파일 시 검출합니다.

### Doxygen 문서

Doxygen이 설치된 환경에서 저장소 루트를 열고 아래 명령을 실행합니다.

```powershell
doxygen Doxyfile
```

생성된 `build/doxygen/html/index.html`을 열면 패킷 형식과 세션·IOCP의 API 설명 및 소스 위치를 확인할 수 있습니다.

## IOCP 처리

- `IocpServer`는 접속을 받아 소켓을 IOCP에 연결합니다. 워커 2~8개가 `GetQueuedCompletionStatus`에서 완료 통지를 꺼내 세션에 전달합니다. 동시 세션은 256개로 제한합니다.
- `Session`은 세션당 하나의 `WSARecv` 또는 `WSASend`를 등록합니다. 수신 청크에서 완성된 요청을 추출하고, 응답을 순서대로 묶어 전송합니다. 일부만 송신되면 남은 바이트를 다시 등록합니다. 응답을 모두 전송한 후 다음 수신을 등록하므로 느린 클라이언트의 응답이 계속 쌓이는 것을 막습니다.
- 서버가 종료되면 소켓을 닫아 대기 중인 I/O를 취소합니다. 워커가 완료 통지를 회수할 때까지 세션과 `OVERLAPPED` 버퍼를 유지한 뒤 워커를 종료합니다.

## 검증 범위

- `protocol` 테스트는 TCP 입력의 모든 분할 위치, 병합된 프레임, 잘못된 헤더, 최대 페이로드를 검사합니다. 프로토콜 테스트는 Linux에서도 빌드할 수 있습니다.
- `loopback` 테스트는 Windows에서 로컬 서버를 실행해 잘못된 프레임의 연결 종료, 16회 접속(동시에 최대 8개), 60 KiB 바이너리 Echo, 여러 응답의 순서 및 C++ 클라이언트 실행을 검사합니다.
