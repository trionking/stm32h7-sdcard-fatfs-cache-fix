# STM32H723 Audio Multiplexer with SD Card FATFS

STM32H723ZGT6 기반 오디오 라우팅 제어 보드 펌웨어 - **SD 카드 FATFS D-Cache 일관성 문제 해결 포함**

## 프로젝트 개요

6채널 오디오 스트리밍 시스템으로, Main STM32H723에서 3개의 Slave STM32H523로 SPI DMA를 통해 오디오 데이터를 전송합니다. SD 카드에서 WAV 파일을 읽어 실시간 재생하며, USB CDC 및 UART를 통한 PC 제어 인터페이스를 제공합니다.

### 주요 기능

- **6채널 오디오 스트리밍**: Main → 3x Slave MCU (SPI DMA)
- **SD 카드 FATFS**: 32kHz 16-bit Mono WAV 파일 재생
- **SD 카드 캐시 일관성 해결**: STM32H7 D-Cache와 SDMMC IDMA 완벽 호환
- **PC 통신**: UART2 (115200 baud) 및 USB CDC
- **Y-MODEM 파일 전송**: PC에서 SD 카드로 WAV 파일 업로드
- **릴레이 제어**: 6개 릴레이를 통한 오디오 신호 라우팅
- **입력 모니터링**: 8x DIP 스위치, 6x 로터리 엔코더

## 하드웨어 구성

- **MCU**: STM32H723ZGT6 (Cortex-M7 @ 220MHz, 1MB Flash, 564KB RAM)
- **페리페럴**:
  - UART2: 디버그 시리얼 출력 (115200 baud)
  - SPI1: 3개 Slave MCU 통신
  - SDMMC1: 4-bit SD 카드 인터페이스 (IDMA)
  - USB OTG HS: CDC Virtual COM Port
  - Ethernet: RMII 모드 (구성되었지만 비활성)
  - TIM14/TIM16: PWM 및 범용 타이머
- **GPIO**:
  - 8x LED (GPIOF[0:7])
  - 6x 릴레이 (GPIOG[10:15])
  - 8x DIP 스위치 (GPIOG[0:7])
  - 6x 로터리 엔코더 (GPIOE[2:5], GPIOD[8:9])

## 빌드 환경

### 필수 도구

- **STM32CubeCLT 1.19.0** 이상 (`C:/ST/STM32CubeCLT_1.19.0/`)
- **STM32CubeIDE 1.19.0** (GUI용, 선택사항)
- **arm-none-eabi-gcc** 툴체인 (CubeCLT 포함)
- **GNU Make** (CubeIDE 포함)

### 빌드 방법

**VSCode:**
```
Ctrl+Shift+B → "Build (Debug)" 또는 "Build (Release)"
```

**명령줄 (Git Bash):**
```bash
cd Debug

PATH="/c/ST/STM32CubeCLT_1.19.0/GNU-tools-for-STM32/bin:$PATH" \
  "/c/ST/STM32CubeIDE_1.19.0/STM32CubeIDE/plugins/com.st.stm32cube.ide.mcu.externaltools.make.win32_2.2.0.202409170845/tools/bin/make.exe" \
  -j all
```

**클린:**
```bash
cd Debug
PATH="/c/ST/STM32CubeCLT_1.19.0/GNU-tools-for-STM32/bin:$PATH" \
  "/c/ST/STM32CubeIDE_1.19.0/STM32CubeIDE/plugins/com.st.stm32cube.ide.mcu.externaltools.make.win32_2.2.0.202409170845/tools/bin/make.exe" \
  clean
```

### 플래싱 (Flash)

**VSCode:**
```
명령 팔레트 → "Tasks: Run Task" → "Flash (ST-Link)"
```

**명령줄:**
```bash
"C:/ST/STM32CubeCLT_1.19.0/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe" \
  -c port=SWD -w Debug/audio_mux_v100.elf -v -rst
```

## 메모리 구성 (MPU)

STM32H7의 다양한 RAM 영역을 캐시 일관성과 DMA 성능을 고려하여 최적 배치:

```
0x08000000  FLASH (1024KB)           - 프로그램 코드

0x00000000  ITCMRAM (64KB)           - Stack (32KB) + Heap (32KB)
                                       가장 빠른 접근

0x20000000  DTCMRAM (128KB)          - 작은 DMA 버퍼 (SPI, I2S, UART)
                                       Zero wait state

0x24000000  RAM_D1_DMA (128KB)       - ✅ SDMMC IDMA 버퍼
                                       MPU Region 1: Non-cacheable, Bufferable
                                       sdmmc1_buffer[32KB]

0x24020000  RAM_D1_CACHE1 (64KB)     - ✅ FATFS/FIL 구조체
                                       MPU Region 2: Cacheable
                                       .data, .tdata

0x24030000  RAM_D1_CACHE2 (128KB)    - ✅ FATFS/FIL 구조체
                                       MPU Region 3: Cacheable
                                       .bss (SDFatFS, SDFile)

0x30000000  RAM_D2 (32KB)            - USB DMA 버퍼
                                       MPU Region 4: Non-cacheable, Bufferable

0x38000000  RAM_D3 (16KB)            - ADC3 BDMA 버퍼
                                       MPU Region 5: Non-cacheable
```

## SD 카드 FATFS 캐시 일관성 해결

STM32H7의 D-Cache와 SDMMC IDMA 간 캐시 일관성 문제를 완벽히 해결했습니다.

### 문제

- **증상**: f_mount() 성공, 디렉토리 읽기 성공, 하지만 f_write() 후 f_sync() 실패 (error 1)
- **원인**: D-Cache에만 업데이트되고 RAM에 반영 안 됨 → SDMMC IDMA가 오래된 데이터 읽음

### 해결 방법

**핵심 원칙: 올바른 메모리 배치**

| 데이터 유형 | 메모리 위치 | 캐시 설정 | 이유 |
|------------|------------|----------|------|
| FATFS/FIL 구조체 | Cacheable BSS | Cacheable | CPU 전용 데이터, 성능 향상 |
| DMA 버퍼 | RAM_D1_DMA | Non-cacheable, Bufferable | SDMMC IDMA 접근, 캐시 일관성 보장 |

**자동 처리:**
- ✅ Cache maintenance: `ENABLE_SD_DMA_CACHE_MAINTENANCE = 1`로 자동
- ✅ Sync: `f_close()`가 내부적으로 `f_sync()` 호출

**간소화된 코드 (애플리케이션 레벨):**
```c
// 쓰기 - 매우 간단!
f_open(&SDFile, "test.txt", FA_CREATE_ALWAYS | FA_WRITE);
f_write(&SDFile, buffer, size, &written);
f_close(&SDFile);  // ← 이것만으로 모든 것이 자동 처리!

// 읽기 - 매우 간단!
f_open(&SDFile, "test.txt", FA_READ);
f_read(&SDFile, buffer, size, &read);
f_close(&SDFile);  // ← 이것만!
```

**불필요한 코드 (모두 제거됨):**
```c
// ❌ 제거된 코드들
SCB_CleanDCache();      // sd_diskio.c에서 자동 처리
SCB_InvalidateDCache(); // sd_diskio.c에서 자동 처리
f_sync(&SDFile);        // f_close()가 자동 호출 (단, 로깅 등 파일을 열어둔 채 쓸 때는 필요)
```

**자세한 내용**: [SDCARD_CACHE_COHERENCY_FIX.md](SDCARD_CACHE_COHERENCY_FIX.md)

## 코드 구조

```
Core/
├── Inc/
│   ├── main.h              - GPIO 핀 정의, 페리페럴 핸들
│   ├── user_def.h          - 애플리케이션 함수 프로토타입
│   ├── audio_stream.h      - 6채널 오디오 스트리밍
│   ├── spi_protocol.h      - SPI 통신 프로토콜
│   ├── wav_parser.h        - WAV 파일 파서
│   ├── uart_command.h      - UART2 명령 파서
│   ├── ymodem.h            - Y-MODEM 파일 전송
│   └── command_handler.h   - UART 명령 핸들러
└── Src/
    ├── main.c              - 진입점, 클럭/페리페럴 초기화, MPU 설정
    ├── user_def.c          - I/O 제어, SD 초기화, 메인 루프
    ├── audio_stream.c      - 오디오 채널 관리, SPI DMA 전송
    ├── spi_protocol.c      - SPI 프로토콜 구현
    ├── wav_parser.c        - WAV 파일 읽기 및 파싱
    ├── uart_command.c      - UART 인터럽트 수신
    ├── ymodem.c            - Y-MODEM 수신 구현
    ├── command_handler.c   - 명령 처리
    ├── stm32h7xx_it.c      - 인터럽트 핸들러
    └── stm32h7xx_hal_msp.c - HAL MSP 초기화

FATFS/
├── App/
│   └── fatfs.c             - FatFs 구성 (SDFatFS, SDFile in cacheable BSS)
└── Target/
    └── sd_diskio.c         - FatFs 디스크 I/O (ENABLE_SD_DMA_CACHE_MAINTENANCE=1)

Drivers/                    - STM32 HAL 및 CMSIS
Middlewares/                - USB CDC, FatFs 라이브러리
USB_DEVICE/                 - USB CDC 장치 앱 레이어
```

## UART 명령 프로토콜

### PC ↔ Main Board 통신 (UART2, 115200 8N1)

| 명령 | 설명 | 예시 |
|------|------|------|
| `HELLO` | 연결 테스트 | `HELLO` → `OK AUDIO_MUX v1.00 STM32H723` |
| `STATUS` | 모든 채널 상태 | `STATUS` → `OK STATUS\r\nCH0: IDLE\r\n...` |
| `PLAY <ch> <file>` | 채널에서 파일 재생 | `PLAY 0 test.wav` |
| `STOP <ch>` | 채널 정지 | `STOP 0` |
| `STOPALL` | 모든 채널 정지 | `STOPALL` |
| `VOLUME <ch> <vol>` | 볼륨 설정 (0-100) | `VOLUME 0 75` |
| `LS [ch]` | 파일 목록 | `LS 0` → `/audio/ch0/` 파일 리스트 |
| `DELETE <ch> <file>` | 파일 삭제 | `DELETE 0 old.wav` |
| `UPLOAD <ch> <file>` | Y-MODEM 업로드 | `UPLOAD 0 new.wav` |
| `RESET` | 시스템 리셋 | `RESET` |

자세한 내용: `PC_UART_PROTOCOL.md`, `FIRMWARE_UART_YMODEM_GUIDE.md`

## 성공 로그

```
========================================
  Audio Mux v1.00 - Multi-Channel Audio Streaming
========================================

Initializing SD card...
[INIT] SDMMC1 initialized with MDMA
SD Card: 61736960 blocks, 512 bytes/block
SD Card State: 4 (TRANSFER)

Linking FatFs driver...
FatFs: Mounting SD card...
[IRQ] SDMMC1_IRQHandler called! count=1
[IRQ] SDMMC1_IRQHandler called! count=2
FatFs: Mounted successfully
FatFs: Root directory accessible

=== SD Card File I/O Test ===
Test 1: Writing to test.txt...
[IRQ] SDMMC1_IRQHandler called! count=3
[IRQ] SDMMC1_IRQHandler called! count=4
[IRQ] SDMMC1_IRQHandler called! count=5
  Written 28 bytes successfully
  File closed (data auto-flushed)      ← ✅ 성공!
Test 2: Reading from test.txt...
  Read 28 bytes: 'Hello SD Card! IDMA works!
'
=== SD Card Test Complete ===

Audio Stream: Initializing...
SPI Protocol: Initialized
Audio Stream: Initialized successfully
USB CDC command interface ready

========================================
  System Ready
========================================
```

## 라이선스

Copyright (c) 2025 STMicroelectronics (HAL 라이브러리)
Copyright (c) 2025 trionking (애플리케이션 코드)

이 프로젝트는 STM32 HAL 라이브러리를 사용하며, HAL 라이브러리는 ST의 라이선스를 따릅니다.

## 참고 자료

- **STM32H7 Reference Manual (RM0468)**: SDMMC Internal IDMA
- **AN4838**: Managing memory protection unit (MPU) in STM32 MCUs
- **AN4839**: Level 1 cache on STM32F7/H7 Series
- **FatFs Documentation**: http://elm-chan.org/fsw/ff/00index_e.html

## 기여자

- **trionking** - 프로젝트 개발 및 SD 카드 캐시 일관성 문제 해결

## 문의

GitHub Issues를 통해 문의해주세요.
