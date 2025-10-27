# 프로젝트 업데이트 요약

**날짜**: 2025-10-26
**프로젝트**: Audio Mux v1.00 - Multi-Channel Audio Streaming System

---

## 📋 업데이트 개요

### 기존 시스템
- STM32H723 (Master) → SPI DMA → STM32H523 x3 (Slave)
- SD 카드 WAV 파일 재생
- 6채널 독립 오디오 출력

### 추가된 기능
1. **PC ↔ Main Board UART 통신**
   - 텍스트 기반 명령 프로토콜
   - 시스템 제어 및 상태 조회

2. **Y-MODEM 파일 전송**
   - PC에서 WAV 파일 업로드
   - SD 카드에 채널별 저장

3. **Python GUI 프로그램**
   - Windows용 제어 패널
   - 시리얼 통신 인터페이스
   - 오디오 파일 변환
   - Y-MODEM 전송

---

## 📁 프로젝트 구조

```
audio_mux_v100/
├── Core/
│   ├── Inc/
│   │   ├── uart_command.h          # NEW: UART 명령 파서
│   │   ├── ymodem.h                # NEW: Y-MODEM 프로토콜
│   │   ├── command_handler.h       # NEW: 명령 핸들러
│   │   ├── audio_stream.h          # 오디오 스트리밍
│   │   ├── spi_protocol.h          # SPI 프로토콜
│   │   ├── wav_parser.h            # WAV 파서
│   │   └── user_def.h              # 사용자 정의
│   └── Src/
│       ├── uart_command.c          # NEW: UART 명령 파서 구현
│       ├── ymodem.c                # NEW: Y-MODEM 구현
│       ├── command_handler.c       # NEW: 명령 핸들러 구현
│       ├── audio_stream.c          # 오디오 스트리밍 구현
│       ├── spi_protocol.c          # SPI 프로토콜 구현
│       ├── wav_parser.c            # WAV 파서 구현
│       └── user_def.c              # MODIFIED: UART 초기화 추가
│
├── audio_win_app/                  # NEW: PC GUI 프로그램
│   ├── main.py                     # 메인 애플리케이션
│   ├── mainwindow.ui               # Qt Designer UI
│   ├── serial_comm.py              # 시리얼 통신 모듈
│   ├── ymodem.py                   # Y-MODEM 프로토콜
│   ├── audio_converter.py          # 오디오 변환
│   ├── requirements.txt            # Python 패키지
│   └── README.md                   # 사용 설명서
│
├── CLAUDE.md                       # 프로젝트 전체 문서
├── AUDIO_STREAMING_IMPLEMENTATION.md  # 오디오 시스템 구현 요약
├── SLAVE_IMPLEMENTATION_SPEC.md    # 슬레이브 구현 명세
├── PC_UART_PROTOCOL.md             # NEW: UART 프로토콜 명세
├── FIRMWARE_UART_YMODEM_GUIDE.md   # NEW: 펌웨어 구현 가이드
└── PROJECT_UPDATE_SUMMARY.md       # NEW: 이 파일
```

---

## 🔧 펌웨어 변경사항

### 1. 새로 추가된 파일

#### uart_command.c/h
**목적**: UART2를 통한 PC 명령 파싱
**주요 기능**:
- 텍스트 명령 수신 및 파싱
- 명령-응답 인터페이스
- 인터럽트 기반 비동기 수신

**핵심 함수**:
```c
void uart_command_init(UART_HandleTypeDef *huart);
void parse_and_execute_command(char *cmd_line);
void uart_send_response(const char *format, ...);
void uart_send_error(int code, const char *message);
```

#### ymodem.c/h
**목적**: Y-MODEM 프로토콜 파일 수신
**주요 기능**:
- 1024바이트 블록 수신
- CRC-16 체크섬 검증
- 파일 정보 파싱
- 재전송 메커니즘

**핵심 함수**:
```c
YmodemResult_t ymodem_receive(UART_HandleTypeDef *huart, const char *file_path);
```

#### command_handler.c/h
**목적**: 명령별 처리 로직
**주요 기능**:
- HELLO, STATUS, PLAY, STOP, VOLUME 등 명령 처리
- LS, DELETE 파일 관리
- UPLOAD Y-MODEM 시작

**핵심 함수**:
```c
void execute_command(UartCommand_t *cmd);
```

### 2. 수정된 파일

#### user_def.c
**변경사항**:
- `run_proc()`에 UART 초기화 추가
```c
// UART 명령 시스템 초기화
uart_command_init(&huart2);
```

#### stm32h7xx_it.c
**변경사항**:
- UART2 인터럽트 핸들러 추가
- RX 완료 콜백 추가

#### Makefile
**변경사항**:
- 새 소스 파일 추가:
  - uart_command.c
  - ymodem.c
  - command_handler.c

---

## 💻 PC 프로그램 (Python GUI)

### 개요
- **언어**: Python 3.8+
- **프레임워크**: PyQt5
- **UI**: Qt Designer (.ui 파일 분리)

### 주요 기능

#### 1. 시리얼 통신
- 포트 자동 검색
- 115200 baud 통신
- 실시간 로그 표시

#### 2. 파일 업로드
- Y-MODEM 프로토콜
- 진행률 표시
- 자동 변환 옵션

#### 3. 오디오 변환
- 입력: MP3, WAV, FLAC, OGG 등
- 출력: 32kHz 16-bit Mono WAV
- FFmpeg 기반

### 사용 방법

```bash
# 설치
cd audio_win_app
pip install -r requirements.txt

# FFmpeg 설치 (필수)
choco install ffmpeg

# 실행
python main.py
```

### UI 구성

```
┌─────────────────────────────────────┐
│ Serial Connection                   │
│ [Port] [Refresh] [Connect]          │
└─────────────────────────────────────┘

┌─────────────────────────────────────┐
│ File Upload                         │
│ File: [________] [Browse]           │
│ Channel: [0▼] [Upload (Y-MODEM)]    │
│ [Progress Bar]                      │
│ ☑ Auto-convert to 32kHz 16bit Mono  │
└─────────────────────────────────────┘

┌─────────────────────────────────────┐
│ Audio Converter                     │
│ Input:  [________] [Browse]         │
│ Output: [________] [Convert to WAV] │
└─────────────────────────────────────┘

┌─────────────────────────────────────┐
│ Communication Log                   │
│ [10:23:45] >> HELLO                 │
│ [10:23:45] << OK AUDIO_MUX v1.00    │
│ ...                                 │
│ [Clear Log]                         │
└─────────────────────────────────────┘
```

---

## 📡 UART 통신 프로토콜

### 설정
- **Port**: UART2
- **Baud**: 115200 bps
- **Format**: 8N1 (8-bit, No parity, 1 stop bit)
- **Encoding**: UTF-8

### 명령 포맷
```
<COMMAND> [ARG1] [ARG2] ...\r\n
```

### 주요 명령어

| 명령어 | 인수 | 기능 |
|--------|------|------|
| `HELLO` | - | 버전 확인 |
| `STATUS` | - | 시스템 상태 |
| `PLAY` | CH PATH | 파일 재생 |
| `STOP` | CH | 재생 정지 |
| `VOLUME` | CH LEVEL | 볼륨 설정 |
| `UPLOAD` | CH FILE | Y-MODEM 업로드 |
| `LS` | [PATH] | 파일 목록 |
| `DELETE` | PATH | 파일 삭제 |

### 응답 포맷
```
OK [DATA]\r\n              # 성공
ERR <CODE> <MESSAGE>\r\n   # 에러
```

자세한 내용: `PC_UART_PROTOCOL.md` 참조

---

## 📊 Y-MODEM 프로토콜

### 특징
- 1024바이트 블록 전송
- CRC-16 체크섬
- 파일명 및 크기 자동 전송
- 재전송 메커니즘

### 전송 시퀀스
```
PC → Board: UPLOAD 0 test.wav\r\n
PC ← Board: OK Ready for Y-MODEM\r\n

[Y-MODEM 전송 시작]
PC → Board: [파일 정보 패킷]
PC ← Board: [ACK]
PC → Board: [데이터 패킷 1]
PC ← Board: [ACK]
... (반복) ...
PC → Board: [EOT]
PC ← Board: [ACK]

PC ← Board: OK Upload complete /audio/ch0/test.wav\r\n
```

### 파일 저장 경로
```
/audio/ch<CHANNEL>/<FILENAME>
```

예: `/audio/ch0/test.wav`

---

## 🔨 빌드 및 테스트

### 펌웨어 빌드

1. 새 소스 파일 Makefile에 추가 확인
2. 빌드:
```bash
cd Debug
make clean
make -j8 all
```

3. 플래시:
```
Ctrl+Shift+B → Flash (Debug)
```

### PC 프로그램 테스트

1. 가상 환경 생성 (권장):
```bash
python -m venv venv
venv\Scripts\activate
```

2. 패키지 설치:
```bash
pip install -r requirements.txt
```

3. 실행:
```bash
python main.py
```

4. 테스트 시나리오:
   - ✅ 포트 연결
   - ✅ HELLO 명령
   - ✅ 파일 선택
   - ✅ 오디오 변환
   - ✅ Y-MODEM 업로드
   - ✅ 로그 확인

---

## 📚 문서

| 문서 | 내용 |
|------|------|
| `CLAUDE.md` | 전체 프로젝트 구조 및 빌드 방법 |
| `AUDIO_STREAMING_IMPLEMENTATION.md` | 오디오 시스템 구현 상세 |
| `SLAVE_IMPLEMENTATION_SPEC.md` | STM32H523 슬레이브 펌웨어 명세 |
| `PC_UART_PROTOCOL.md` | **NEW** UART 명령 프로토콜 완전 명세 |
| `FIRMWARE_UART_YMODEM_GUIDE.md` | **NEW** 펌웨어 UART/Y-MODEM 구현 가이드 |
| `audio_win_app/README.md` | **NEW** PC 프로그램 사용 설명서 |
| `PROJECT_UPDATE_SUMMARY.md` | **NEW** 이 문서 |

---

## ✅ 구현 체크리스트

### 펌웨어 (STM32H723)

- [x] UART2 초기화
- [x] 명령 파서 구현
- [x] 명령 핸들러 구현
- [ ] HELLO, STATUS 명령
- [ ] PLAY, STOP, VOLUME 명령
- [ ] LS, DELETE 명령
- [x] Y-MODEM 수신 구현
- [ ] UPLOAD 명령 및 통합
- [ ] SD 카드 디렉토리 관리
- [ ] 빌드 테스트
- [ ] 하드웨어 테스트

### PC 프로그램 (Python)

- [x] PyQt5 GUI 구현
- [x] UI 파일 (.ui) 분리
- [x] 시리얼 통신 모듈
- [x] 명령 송수신
- [x] Y-MODEM 전송 구현
- [x] 오디오 변환 모듈
- [x] 로그 출력
- [x] 진행률 표시
- [ ] FFmpeg 설치 가이드
- [ ] 사용자 매뉴얼
- [ ] 실제 하드웨어 테스트

---

## 🚀 다음 단계

### 단기 (1주)
1. 펌웨어 구현 완료
   - uart_command.c, ymodem.c, command_handler.c 추가
   - 빌드 및 기본 테스트
2. PC 프로그램 실행 확인
   - FFmpeg 설치
   - 시리얼 연결 테스트
3. 통합 테스트
   - UART 명령 테스트
   - 파일 업로드 테스트

### 중기 (1개월)
1. 슬레이브 펌웨어 구현
   - `SLAVE_IMPLEMENTATION_SPEC.md` 참조
2. 전체 시스템 통합
   - 6채널 동시 재생 테스트
3. 오디오 품질 검증

### 장기 (3개월)
1. 기능 확장
   - 믹싱 기능
   - 이퀄라이저
   - 실시간 모니터링
2. 성능 최적화
   - 메모리 사용량
   - CPU 부하
3. 안정화
   - 장시간 테스트
   - 에러 복구

---

## 🐛 알려진 이슈

1. **펌웨어**
   - [ ] Y-MODEM 수신 타임아웃 조정 필요
   - [ ] SD 카드 디렉토리 자동 생성 미구현
   - [ ] UART RX 버퍼 오버플로우 처리 개선 필요

2. **PC 프로그램**
   - [ ] FFmpeg 경로 자동 감지 개선
   - [ ] 대용량 파일 (>50MB) 전송 테스트 필요
   - [ ] UI 응답성 개선 (스레드 최적화)

3. **통합**
   - [ ] 명령 타임아웃 정책 수립
   - [ ] 에러 복구 시나리오 작성

---

## 📞 문의 및 지원

- **펌웨어**: 펌웨어 개발팀
- **PC 프로그램**: Python/PyQt 담당
- **프로토콜**: 시스템 아키텍트

---

**작성자**: System Integration Team
**최종 수정**: 2025-10-26
**버전**: 1.0
