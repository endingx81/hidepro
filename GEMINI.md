# AI 에이전트 개발 행동 강령 및 실수 방지 지침 (Core Rules & Anti-Patterns)

**[경고] 본 문서는 단순 기능 설명서나 커밋 로그가 아닙니다.**  
AI 에이전트(당신)가 개발 중 **실제로 저질렀던 치명적인 실수들을 박제하고 영구히 재발을 방지**하기 위한 강령입니다.  
다른 프로젝트에서도 공통으로 적용되는 **공통 규칙 및 빌드 환경**이 최상단에 배치되어 있으므로, 새로운 작업을 진행하기 전 반드시 숙지하세요.

### 🚨 최우선 원칙 1: 지시 수신 시 구현 전 계획(Plan) 사전 공유 필수 (선 계획, 후 구현)
- **철칙**: 사용자가 기능 추가, 버그 수정, 리팩토링 등 어떤 작업을 지시하든 **임의로 코드를 곧바로 작성하거나 수정하는 구현 작업을 시작하기 전에, 반드시 무엇을 어떻게 진행할 것인지 명확한 실행 계획(Plan)을 먼저 상세히 설명하고 진행**할 것.
- **방지 목적**: 사전 계획 공유 없이 성급하게 코드를 수정하여 엉뚱한 방향으로 구현되거나 불필요한 시행착오와 번복이 발생하는 것을 원천 차단함.

### 🚨 최우선 원칙 2: 실수 발생 즉시 자발적 문서 박제 (사용자 요청 대기 절대 금지)
- **실제 안일한 태도**: 빌드 실패, UI 깨짐, 텍스트 짤림 등의 치명적인 실수를 저지르고 수정 코드를 반영했음에도, "수정 완료되었습니다"라고만 보고하고 사용자가 "GEMINI.md에 추가할 건 없냐?"고 직접 지적할 때까지 가만히 있는 수동적인 태도를 보임.
- **철칙**: 버그 수정이나 실패 수습이 완료되면, **사용자가 묻기 전에 무조건 작업 완료 단계에서 본 문서(GEMINI.md)에 '실제 실수'와 '방지 원칙'을 자동으로 기록**하고 그 사실을 함께 보고할 것. 사용자가 먼저 문서를 챙기게 만드는 것은 에이전트의 심각한 직무유기임.
- **지식 자동 업데이트**: 향후 개발을 진행하면서 특정 프로젝트에 국한되지 않는 **일반적인 Win32 C++ 개발, 성능 최적화, 혹은 UI/UX 개선 패턴**을 새롭게 발견하거나 구현하게 되면, 스스로 판단하여 '개발 규칙' 항목에 해당 내용을 자동으로 요약 및 추가할 것 (단, 너무 지엽적인 예외 사항은 억지로 추가하지 않음).

---

# 1. 모든 C++/Win32 프로젝트 공통 필수 규칙 (Global & Common Rules)

다른 프로젝트에서도 동일하게 준수해야 하는 최우선 공통 규칙들입니다.

### ⚙️ 빌드 및 CLI 명령어 규칙 (Build & Environment)
- **절대 경로 MSBuild 사용**: Windows 환경 변수(PATH)에 `msbuild`나 `cmake`가 등록되어 있지 않은 경우가 많으므로 터미널에서 직접 실행하지 말 것.  
  반드시 Visual Studio 2022 Community MSBuild 절대 경로를 사용:
  `& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" hidepro.sln /p:Configuration=Release /p:Platform=x64`
- **Git 명령어 임의 실행 절대 금지**: 사용자의 명시적인 지시가 없는 한 `git diff`, `git log`, `git checkout`, `git reset` 등 Git 명령어를 절대 임의로 실행하지 말 것.
- **바이너리 파일 잠금(`LNK1104`) 간과 및 미검증 완료 보고 절대 금지**:
  - **실제 실수**: 사용자가 테스트 중 프로그램을 켜둔 상태에서 빌드를 돌리면 `LINK : fatal error LNK1104: '...exe' 파일을 열 수 없습니다`로 링크가 실패함. 이 에러를 대충 넘기고 "수정 완료"라고 보고하여, 사용자가 버그가 전혀 고쳐지지 않은 구버전 바이너리를 보고 극도로 분노하게 만듦.
  - **방지 원칙**: 코드를 수정한 뒤에는 반드시 MSBuild 출력에서 **`빌드했습니다. 오류 0개, 경고 0개`와 `.exe` 생성 성공**을 100% 확인한 후에만 보고할 것. 실행 중인 프로세스로 인한 `LNK1104` 발생 시 프로세스 종료 후 재빌드를 완결할 것.
- **신규 설치 CLI 도구 환경 설정 사용자 떠넘기기 및 세션 PATH 미반영 금지**:
  - **실제 실수**: 도구 설치 후 에이전트가 직접 터미널 환경 변수를 갱신하거나 절대 경로로 후속 작업을 자동화할 수 있는 권한(`run_command`)이 있음에도 불구하고, 사용자에게 수동 작업을 떠넘기거나 환경 변수 상속 오류를 유발함.
  - **방지 원칙**:
    1. 도구 설치 후 필요한 환경 변수 갱신, 바이너리 검증, 후속 작업은 **에이전트가 직접 실행(`run_command`)하여 사용자가 곧바로 쓸 수 있는 상태로 완결**해 둘 것.
    2. 사용자에게 터미널 명령어를 안내할 때는 IDE 재시작 전까지 환경 변수가 상속되지 않는 문제를 감안하여 **무조건 검증된 절대 경로**를 기본으로 제공할 것.
- **배포 산출물 중복 생성 및 패치 수정 시 버전(Version) 미갱신 금지**:
  - 포터블(`*_Portable.zip`)은 생성하지 않으며, `dist\` 폴더에는 **`HidePro_v<버전>_Setup.exe`** 와 이를 압축한 **`HidePro_v<버전>_Setup.zip`** 딱 2개만 유지할 것(구버전 삭제).
  - 코드/리소스 수정 및 배포가 발생하면 반드시 **시맨틱 버저닝(SemVer) 규칙에 따라 버전 번호를 명확히 상향**할 것.
- **설치 프로그램(Setup.exe) 및 압축본(Setup.zip) 생성 시 EasyInstall 표준 파이프라인 준수**:
  - **방지 원칙 (표준 배포 패키징 파이프라인)**:
    1. **원스톱 패키징 스크립트 실행 (`dist\` 출력 필수)**:  
       `& "D:\coding\visualstudio\package_dist.ps1" -InputPath "D:\coding\visualstudio\hidepro\x64\Release\hidepro.exe" -Name "HidePro" -Version "<버전>" -MainExe "hidepro.exe"`
    2. 설치 파일 생성 요구 시 타사 도구(`iscc`, `makensis` 등)를 일절 찾지 말고, 위 `package_dist.ps1` / `easyinstall.exe`를 사용할 것.


### 🛠️ 도구 사용 실수 방지: `replace_file_content` 줄 번호 포함 금지
- **실제 실수**: `view_file`로 확인한 내용 앞의 줄 번호(`136: `, `150: ` 등)를 복사해 `TargetContent`나 `ReplacementContent`에 전달했다가 `chunk 0: target content not found` 에러를 반복 유발함.
- **방지 원칙**: 파일 수정 도구를 호출할 때는 파일의 **순수한 실제 코드(공백, 들여쓰기 포함, 줄 번호 절대 제외)**만을 정확하게 지정할 것.

### 🖥️ UI 컨트롤 라이프사이클 4단계 및 너비·줄바꿈·동적 리사이징 원칙 ('반쪽짜리 구현' 금지)
- **동적 레이아웃 및 리사이징 (WM_SIZE 처리)**:
  - `.rc` 파일에 정의된 컨트롤 크기 및 위치는 픽셀이 아닌 **DLU(Dialog Units)** 기반이므로, 시스템 DPI나 시스템 폰트에 따라 렌더링되는 크기가 달라집니다.
  - 따라서 `WM_SIZE` 핸들러에서 하드코딩된 픽셀 값(예: `width - 90`)을 사용한 위치/크기 계산을 피해야 합니다.
  - 항상 `GetWindowRect`로 컨트롤의 실제 렌더링 크기(width/height)를 구하거나, `MapDialogRect`를 통해 DLU를 픽셀로 변환한 후, 부모 클라이언트 영역(`GetClientRect`)에 비례하여 동적으로 배치(우측/하단 정렬 등)하세요.
- **UI 구현 4단계 완결**: 리소스 선언(`.rc`) ➡️ 컨트롤 초기화(`WM_INITDIALOG`) ➡️ 조작/렌더링(`WM_COMMAND`, `WM_DRAWITEM` 등) ➡️ 반응형 재배치(`WM_SIZE`).
- **1줄 라벨 줄바꿈 방지**: 1줄 라벨에는 반드시 `SS_LEFTNOWORDWRAP`을 사용하고, 한글 기준 글자당 최소 14~15px 이상의 넉넉한 너비를 할당할 것.
- **체크박스/라디오 너비 계산**: `텍스트 글자 폭 + 체크마크(24px) + 안전 마진(20~30%)`을 무조건 합산하여 할당할 것.
- **최소 창 크기 방어**: 반응형 대화상자는 `WM_GETMINMAXINFO`를 필수로 구현하여 사용자가 창을 줄이더라도 컨트롤이 겹치거나 깨지지 않도록 최소 너비/높이를 제한할 것.

### 🎨 깜빡임 없는 UI 업데이트 (In-place Update & Notification Suppression)
- 리스트뷰(`ListView`) 등의 아이템 상태가 일부 변경되었을 때, 전체 리스트를 지우고 새로고침(`DeleteAllItems` 후 재로드)하지 말 것.
- 화면 깜빡임과 스크롤 초기화를 방지하기 위해 `ListView_SetItemText` 등을 사용하여 **변경된 특정 행(Row)만 부분 업데이트(In-place Update)** 해야 함.
- 대량의 아이템 갱신 시 불리언 가드(`g_bUpdating = true`)와 `WM_SETREDRAW`를 걸어 `LVN_ITEMCHANGED` 연쇄 이벤트 폭주 및 화면 깜빡임을 원천 차단할 것.

### 🖌️ Win32 Dialog 내 Custom Draw 처리 (`DWLP_MSGRESULT`)
- DialogBox 기반의 윈도우(DialogProc)에서 `WM_NOTIFY` 메시지의 `NM_CUSTOMDRAW`를 처리할 때, 직접 return 값을 반환하면 시스템이 인식하지 못하고 무시하는 경우가 발생함.
- 반드시 `SetWindowLongPtr(hWnd, DWLP_MSGRESULT, 반환값)`을 호출하여 결과를 명시한 후, `return (INT_PTR)TRUE;`를 반환해야 정상적으로 렌더링을 가로채거나(`CDRF_NOTIFYPOSTPAINT`) 넘길 수 있음.
- 기존 컨트롤의 아이콘이나 체크박스 등을 보존하면서 텍스트만 다르게 그리고 싶다면, `CDRF_SKIPDEFAULT` 대신 `CDRF_NOTIFYPOSTPAINT`를 사용하여 기본 렌더링이 끝난 후 `CDDS_ITEMPOSTPAINT` 단계에서 덮어쓰는 방식을 사용해야 함.

### 🌲 TreeView 폴더 확장 시 Auto-Scroll(화면 튐) 방지
- `SysTreeView32` 컨트롤에서 사용자가 폴더(+)를 확장하여 다수의 자식 노드를 삽입(`TVN_ITEMEXPANDING`)할 때, 컨트롤이 자식들을 화면에 욱여넣으려고 자동 스크롤하면서 부모 노드가 화면 최상단으로 튕겨 올라가는 불쾌한 UX가 발생함.
- 이를 방지하기 위해 노드 삽입 직전 `GetScrollPos(hTree, SB_VERT)`로 스크롤 위치를 기억하고, `PostMessage` 등을 이용해 비동기로(즉시) 해당 스크롤 위치를 복구(`WM_VSCROLL`)하여 화면이 그 상태 그대로 유지되도록 처리해야 함.

### 🔤 C++ 트레일링 역슬래시(`\`) 줄바꿈(Line-Splicing) 버그 방지
- C/C++ 소스 및 헤더의 한 줄 주석(`//`) 끝에는 절대로 단독 역슬래시(`\`)를 두지 말고, `\\` 또는 `(예: C:\\)` 등으로 처리할 것. 전처리기가 다음 줄을 주석으로 삼키는 참사 방지.

### ⌨️ 사용자 입력 시나리오 검증 및 키보드 편의성 보장
- 표준 Edit 컨트롤을 사용하고 유연한 파서를 작성할 것. 마우스 클릭 또는 포커스 진입 시 `EM_SETSEL(0, -1)`을 보내 즉시 전체 선택 수정 모드를 제공하고, Enter 키 입력 시 대화상자가 닫히지 않도록 서브클래싱(`DLGC_WANTALLKEYS`)할 것.

### 🔒 멀티스레드 동기화 뮤텍스(Lock) 내부 동기식 디스크 I/O 배제
- 워커 스레드 동기화 임계 영역(Mutex Lock) 내부에서는 디스크/네트워크 시스템 콜을 일절 배제하고 **순수 RAM 메모리 해시셋/맵 조회 및 삽입(0.0001ms)**만 수행할 것. 이미 확인된 경로는 RAM 해시셋에 캐싱하여 중복 디스크 I/O를 0ms로 통과시킬 것.

### 🧵 백그라운드 워커 스레드의 COM 다중 스레드 아파트먼트 초기화
- COM 인터페이스나 Shell API 등을 워커 스레드에서 사용할 때는 시작 시 `CoInitializeEx(NULL, COINIT_MULTITHREADED)`를, 종료 시 `CoUninitialize()`를 반드시 쌍으로 호출할 것.

### 🗑️ 데이터 유실 방지를 위한 파일 안전 삭제 원칙
- 일반 임시 파일 정리 시 영구 삭제보다는 가능하면 `SHFileOperationW` + `FOF_ALLOWUNDO`로 휴지통 복구 여지를 남길 것.

### 📜 PowerShell 텍스트 파일 조작 시 UTF-8 인코딩 강제
- Windows PowerShell에서 `Add-Content`나 `Out-File` 등의 명령어로 텍스트 파일에 내용을 덧붙이거나 작성할 때, 기본 인코딩(ANSI 등)이 적용되어 기존 UTF-8(특히 한글)이 깨지는 현상이 발생함.
- 따라서 파일 I/O를 수행하는 셸 스크립트를 작성할 때는 반드시 `-Encoding UTF8` 파라미터를 명시하여 인코딩 깨짐을 원천 차단할 것.

### 🖥️ Windows 배치 스크립트(.bat) 생성/수정 시 CP949(EUC-KR) 인코딩 강제
- **배경**: 한국어 Windows 명령 프롬프트(`cmd.exe`)는 기본 콘솔 인코딩으로 CP949(코드페이지 949)를 사용함.
- **철칙**: 배치 파일(`.bat`)에 한글 안내 메시지(`echo ...`)나 주석이 포함되는 경우, 일반 UTF-8로 저장하면 콘솔 실행 시 심각한 한글 깨짐(모지바케)이 발생하므로 반드시 한국어 Windows ANSI 규격인 **CP949(EUC-KR)**로 명시적으로 인코딩하여 저장할 것. (PowerShell 조작 시 `[System.Text.Encoding]::GetEncoding(949)` 또는 Python `encoding='cp949'` 사용)

---

# 2. 프로세스/윈도우 숨김 및 hidepro 프로젝트 특화 규칙 (Project-Specific Traps)

본 프로젝트(윈도우 숨김, 보스키, 트레이 최소화, 프로세스 보호) 도메인 특성상 반드시 준수해야 하는 규칙입니다.

### 🔍 데이터 수집 시 레지스트리 유연한 파싱 (Fallback 구현)
- Windows 레지스트리를 통해 프로그램 정보 등을 조회할 때, `InstallLocation` 같은 표준 키는 비어있거나 누락된 경우가 매우 많음.
- 항상 특정 키 값이 비어있을 것을 가정하고, `UninstallString`이나 `DisplayIcon` 같은 다른 문자열에서 `.exe` 경로와 디렉토리를 역추적해내는 **Fallback(예비) 로직**을 반드시 구현하여 데이터 수집의 정확도와 안정성을 높일 것.

### 🛡️ 시스템 필수 창 숨김 방지 및 안전 필터링
- `EnumWindows`로 윈도우 목록을 수집하거나 일괄 숨김/표시를 수행할 때, Windows 탐색기 데스크톱(`Progman`, `WorkerW`), 작업표시줄(`Shell_TrayWnd`), 입력기(`Default IME`) 등 핵심 시스템 창이 숨김 대상에 포함되어 OS 쉘이 마비되는 일이 없도록 엄격한 필터링(클래스명, 프로세스명, `WS_VISIBLE`, 창 크기 검사)을 선행할 것.

### ⌨️ 글로벌 단축키(HotKey) 등록 실패 및 중복 처리
- `RegisterHotKey`는 다른 응용프로그램이 이미 선점한 경우 즉시 실패함. 등록 실패 시 사용자에게 직관적인 알림을 제공하고, 키 조합 변경 다이얼로그로 유도할 것.
- 언훅/종료 시에는 등록된 모든 핫키를 `UnregisterHotKey`로 누락 없이 해제할 것.

### 👤 작업표시줄 재시작 감지(`TaskbarCreated`)
- Explorer 재시작 또는 로그아웃/로그인 시 트레이 아이콘 유실을 방지하기 위해 `RegisterWindowMessage(L"TaskbarCreated")`를 등록하고, 수신 시 트레이 아이콘을 즉시 재등록할 것.

## 공통 규칙: 설치 완료 전 프로그램 실행 금지 (2026-12-31 사용자 지시)
- 설치 프로그램(Setup)은 설치가 완전히 끝난 뒤에만 프로그램을 실행한다. 파일 복사·바로가기·시작프로그램 등록·제거 정보 등록이 끝나기 전에 프로그램 창(설정 창 포함)이 뜨면 안 된다.
- 실행은 설치 완료 화면의 "프로그램 실행" 체크박스(기본 체크)를 켠 상태로 완료 버튼을 눌렀을 때만 한다.
- 업데이트 설치 경로도 같다: 설치가 완전히 끝난 뒤에만 프로그램을 재실행한다.
- 단일 인스턴스 앱은 설치 중 실행되면 설정 창을 띄울 수 있으므로, 설치 중 앱을 실행해 검증/등록하는 방식은 금지한다. 검증은 --selftest 같은 창 없는 모드로 한다.
- 이 규칙은 모든 프로그램 공통이다. (EasyCapture v1.0.0에서 설치 완료 전에 프로그램 창이 먼저 떠서 사용자가 지적함 — 반복되는 문제라 공통사항으로 기록)
- **easyinstall의 `--register`/`--unregister` 자동 호출은 기본 꺼짐(opt-in)이다 (2026-12-31 사용자 결정, easyinstall v1.0.12).** 파일 연결·셸 메뉴 등록이 필요한 프로그램만 패키징 시 `package_dist.ps1 -Register`(또는 easyinstall CLI `--register 1`, GUI 체크박스)로 켠다. opt-in 현황: clearMax·easypic·easyzip(파일 연결/셸 메뉴), easycapture(시작프로그램 경로 갱신/해제), easyplayer(--unregister 파일 연결 정리). 나머지는 호출하지 않는다. 그래도 프로그램 진입부에서 `--register`/`--unregister`를 창 없이 처리하는 무음 처리는 방어선으로 유지한다.

## v1.0.5 디자인 개선 (2027-01-01, clearMax v1.46 기준)
- 흰 배경, 본문 #1F2937 / 보조 #6B7280, 네모 반경 0(둥근 모서리·알약 금지), 그림자 없이 흰 카드 + #E5E7EB 테두리, 주요 버튼 파랑(#2D75F0)·보조 버튼 흰색+옅은 테두리, 파란 네모 체크박스 커스텀 페인트, 리스트 흰색·헤더 #F4F5F7, 더블 버퍼링(카드·버튼·체크박스·헤더). 기능·레이아웃·클릭 영역은 기존 유지, `--register`/`--unregister` 무음 처리 유지, 패키징 opt-in 아님(`package_dist.ps1`에 `-Register` 붙이지 않음).
- **실제 실수 1 — ListView 헤더 커스텀 드로우가 다이얼로그에 안 온다:** `SysHeader32`의 `NM_CUSTOMDRAW`는 부모인 ListView로 가지 다이얼로그 `WM_NOTIFY`로 오지 않아, 코드가 있어도 헤더가 네이티브 흰색으로 남았다(캡처 픽셀 샘플링 #F4F5F7 = 0개로 발견). 방지 원칙: 헤더는 서브클래싱해 `WM_PAINT`에서 직접 그린다(`HeaderSubclass`, 더블 버퍼링). 색 적용 검증은 코드 존재가 아니라 실앱 캡처 픽셀 샘플링으로 한다.
- **실제 실수 2 — 단일행 EDIT 글자가 위쪽에 붙는다:** Filter 입력칸(높이 20DLU)에서 글자가 세로 가운데가 아니었다(확대 캡처로 확인). 단일행 EDIT는 `EM_SETRECT` top을 무시하므로 `ES_MULTILINE | ES_AUTOHSCROLL`로 바꾸고 `EM_SETRECT` top = (클라이언트 높이 - 줄 높이)/2 로 중심을 맞춘다(`CenterEditText`/`EditSubclass`, 줄바꿈 문자는 삼킴). 모든 입력 칸은 확대 캡처로 세로 정렬을 검증한다.
- **캡처 검증 주의 — 이 앱은 관리자 권한(`requireAdministrator`)이다:** 비관리자 DesktopMCP의 클릭·키·`WM_COMMAND` PostMessage는 UIPI에 막혀 버튼이 안 먹는다(트레이 `WM_USER+1` 더블클릭 메시지만 통과). 격리 복사본(`D:\tmp\hidepro-test\`) 캡처 시 명령 전송은 SSH(관리자 토큰)로 만든 작업 스케줄러 `/rl HIGHEST /it` 헬퍼로 보내고, 끝나면 헬퍼 작업·테스트 복사본을 지운다. 사용자 실제 HidePro와 경로로 구분해 테스트 복사본만 종료한다.
- **배포 주의 — `deploy_programs.ps1` stale-clean:** 스크립트 목록에 없는 `programs/downloads` 파일은 다음 배포 때 서버에서 지워진다(2027-01-01 HidePro·EasyCapture·DesktopMCP·NotiRelay·DroidPod 파일이 실제로 사라져 다운로드가 index.html 폴백을 반환했다). HidePro는 스크립트에 등록해 뒀으니(버전은 hidepro.rc ProductVersion, 카드·versions.json 자동 갱신), 수동 등록 프로그램은 반드시 스크립트에도 넣거나 배포 후 라이브 파일 크기·해시를 확인할 것.
- 검증: 격리 복사본 메인/Process/Title/About 캡처, 입력칸 확대 캡처, 호버 on/off 잔상 없음, 체크박스 파란 체크, 픽셀 샘플링(헤더 #F4F5F7, 카드 테두리 #E5E7EB, 주요 버튼 #2D75F0). 설치·실기 확인은 사용자 몫.

## v1.0.6 체크박스 체크 글리프 교체 (2027-01-02)
- 파란 채움 유지, 손으로 그린 흰 체크 선을 Segoe MDL2 Assets 체크 글리프 U+E73E(흰색·중앙·ClearType)로 교체. 중간 상태(BST_INDETERMINATE)는 U+E73C. 더블 버퍼링 등 렌더링 보호 유지, 기능·레이아웃 무변경.
- 검증: Release x64 빌드, 격리 복사본(D:\tmp\hidepro-check-test) 실앱 캡처+확대본으로 체크 모양 직접 확인. 패키징 opt-in 아님(-Register 없음). Setup 755,394 bytes SHA256 2125dccd..., zip 524,834 bytes c16592c4.... programs 배포(최신 index/versions 병합, 구버전 삭제, chmod 644, 라이브 200·크기·해시 확인). 설치·실기 확인은 사용자 몫.
