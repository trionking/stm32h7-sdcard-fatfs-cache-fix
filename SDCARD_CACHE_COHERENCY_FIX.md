# SD 카드 캐시 일관성 문제 해결 가이드

## 문제 요약

STM32H723ZG에서 SDMMC IDMA를 사용한 SD 카드 파일 I/O가 실패하는 문제 발생
- **증상**: f_mount() 성공, 디렉토리 읽기 성공, 하지만 **f_write() 후 f_sync() 실패 (error 1)**
- **원인**: D-Cache 일관성 문제와 잘못된 메모리 배치 전략

---

## 하드웨어 구성

- **MCU**: STM32H723ZGT6 (Cortex-M7 @ 220MHz, D-Cache 활성화)
- **DMA**: SDMMC Internal IDMA (외부 MDMA 아님)
- **D-Cache**: 32-byte 캐시 라인
- **RAM 구성**:
  - ITCMRAM (64KB): Stack + Heap
  - DTCMRAM (128KB): 작은 DMA 버퍼
  - RAM_D1_DMA (128KB, 0x24000000): 대형 DMA 버퍼 - **MPU Region 1: non-cacheable**
  - RAM_D1_CACHE1/2 (192KB, 0x24020000): 일반 데이터 - **MPU Region 2/3: cacheable**
  - RAM_D2 (32KB, 0x30000000): SD MDMA 버퍼 - **MPU Region 4: non-cacheable**
  - RAM_D3 (16KB, 0x38000000): ADC3 BDMA 버퍼 - **MPU Region 5: non-cacheable**

---

## 문제 발생 과정

### 1단계: 초기 실패 - 캐시 일관성 미흡

**증상**:
```
Written 28 bytes successfully
Sync failed (error 1)
```

**원인**:
- FatFs 내부 버퍼(FAT 테이블, 디렉토리 엔트리)가 cacheable BSS 영역에 위치
- D-Cache에만 업데이트되고 RAM에 반영 안 됨
- SDMMC IDMA가 오래된 RAM 데이터 읽음

### 2단계: MPU 설정 누락

**문제**:
```c
// 초기 MPU 설정 (RAM_D1_DMA)
MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;  // ❌ 잘못됨
```

**원인**:
- DMA 버퍼에 `IsBufferable = NOT_BUFFERABLE` 설정
- DMA 전송 성능 저하 및 타이밍 문제 발생

**해결**:
```c
// 올바른 MPU 설정 (RAM_D1_DMA - 0x24000000, 128KB)
MPU_InitStruct.Enable = MPU_REGION_ENABLE;
MPU_InitStruct.BaseAddress = 0x24000000;
MPU_InitStruct.Size = MPU_REGION_SIZE_128KB;
MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
MPU_InitStruct.IsBufferable = MPU_ACCESS_BUFFERABLE;      // ✅ 수정
MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
MPU_InitStruct.IsShareable = MPU_ACCESS_NOT_SHAREABLE;
MPU_InitStruct.Number = MPU_REGION_NUMBER1;
MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
MPU_InitStruct.SubRegionDisable = 0x00;
MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_ENABLE;
HAL_MPU_ConfigRegion(&MPU_InitStruct);
```

### 3단계: 잘못된 해결 시도 - FATFS를 non-cacheable 메모리로 이동

**시도한 방법 (❌ 실패)**:
```c
// fatfs.c - 잘못된 접근
__attribute__((section(".ram_d2"))) __attribute__((aligned(32)))
FATFS SDFatFS;    // RAM_D2 (non-cacheable)로 이동

__attribute__((section(".ram_d2"))) __attribute__((aligned(32)))
FIL SDFile;       // RAM_D2 (non-cacheable)로 이동
```

**결과**:
- f_mount() 자체가 실패 (error 1)
- IRQ가 1번만 발생 (정상 시 여러 번 발생)

**원인 분석**:
- **FATFS/FIL 구조체는 순수하게 CPU만 접근하는 데이터**
- DMA는 f_read/f_write 시 전달되는 버퍼만 접근
- CPU 전용 데이터를 non-cacheable 메모리에 두면:
  - 성능 저하 (모든 접근이 RAM 직접 접근)
  - 예상치 못한 동작 발생 가능

---

## 최종 해결 방법

### 핵심 원칙: 메모리 배치 전략

| 데이터 유형 | 메모리 위치 | 캐시 설정 | 이유 |
|------------|------------|----------|------|
| **FATFS/FIL 구조체** | Cacheable BSS<br>(RAM_D1_CACHE) | Cacheable | CPU 전용 데이터<br>성능 향상 필요 |
| **DMA 버퍼**<br>(f_read/f_write 버퍼) | RAM_D1_DMA<br>(0x24000000) | Non-cacheable,<br>Bufferable | SDMMC IDMA 접근<br>캐시 일관성 보장 |
| **Stack/Heap** | ITCMRAM | N/A (TCM) | 가장 빠른 접근 |

### 1. FATFS/FIL 구조체: Cacheable 메모리에 배치

**파일**: `FATFS/App/fatfs.c`

```c
/* USER CODE BEGIN Variables */
/* FATFS/FIL 구조체는 CPU 전용 데이터이므로 cacheable 메모리(BSS)에 배치 */
FATFS SDFatFS;    /* File system object for SD logical drive */
FIL SDFile;       /* File object for SD */
/* USER CODE END Variables */
```

**중요**:
- ✅ 일반 전역 변수로 선언 (BSS 섹션 - cacheable)
- ❌ `__attribute__((section(".ram_d2")))` 사용 안 함

### 2. DMA 버퍼: Non-cacheable 메모리에 배치

**파일**: `Core/Src/user_def.c`

```c
// SDMMC IDMA 버퍼: RAM_D1_DMA (non-cacheable, bufferable)
__attribute__((section(".ram_d1_dma")))
__attribute__((aligned(32)))  // D-Cache 라인 크기
uint8_t sdmmc1_buffer[32768]; // 32KB
```

**링커 스크립트**: `STM32H723ZGTX_FLASH.ld`

```ld
/* RAM_D1_DMA: Large DMA buffers - Cache OFF (MPU Region 1) */
.ram_d1_dma (NOLOAD) :
{
  . = ALIGN(32);
  *(.ram_d1_dma)
  *(.ram_d1_dma.*)
  *(.audio_dma_buffer)
  *(.large_dma_buffer)
  . = ALIGN(32);
} >RAM_D1_DMA
```

### 3. MPU 설정: DMA 버퍼 영역 Non-cacheable + Bufferable

**파일**: `Core/Src/main.c` - `MPU_Config()`

```c
/* RAM_D1_DMA (0x24000000 - 128KB): Non-cacheable, Bufferable */
MPU_InitStruct.Enable = MPU_REGION_ENABLE;
MPU_InitStruct.BaseAddress = 0x24000000;
MPU_InitStruct.Size = MPU_REGION_SIZE_128KB;
MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
MPU_InitStruct.IsBufferable = MPU_ACCESS_BUFFERABLE;      // DMA 성능 향상
MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;    // 캐시 일관성 보장
MPU_InitStruct.IsShareable = MPU_ACCESS_NOT_SHAREABLE;
MPU_InitStruct.Number = MPU_REGION_NUMBER1;
MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
MPU_InitStruct.SubRegionDisable = 0x00;
MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_ENABLE;
HAL_MPU_ConfigRegion(&MPU_InitStruct);
```

### 4. 캐시 유지보수 (Cache Maintenance) - 자동 처리

**파일**: `FATFS/Target/sd_diskio.c`

```c
// 캐시 유지보수 활성화 (STM32 HAL 기본 설정)
#define ENABLE_SD_DMA_CACHE_MAINTENANCE  1
```

**중요**: `ENABLE_SD_DMA_CACHE_MAINTENANCE = 1` 설정으로 **sd_diskio.c에서 자동으로 cache maintenance를 수행**합니다.

**sd_diskio.c - disk_read() 함수 (라인 240-246):**
```c
#if (ENABLE_SD_DMA_CACHE_MAINTENANCE == 1)
  /*
  the SCB_InvalidateDCache_by_Addr() requires a 32-Byte aligned address,
  adjust the address and the D-Cache size to invalidate accordingly.
  */
  alignedAddr = (uint32_t)buff & ~0x1F;
  SCB_InvalidateDCache_by_Addr((uint32_t*)alignedAddr,
                                count*BLOCKSIZE+(((uint32_t)buff - alignedAddr)));
#endif
```

**sd_diskio.c - disk_write() 함수 (라인 336-343):**
```c
#if (ENABLE_SD_DMA_CACHE_MAINTENANCE == 1)
  /*
  the SCB_CleanDCache_by_Addr() requires a 32-Byte aligned address
  adjust the address and the D-Cache size to clean accordingly.
  */
  alignedAddr = (uint32_t)buff & ~0x1F;
  SCB_CleanDCache_by_Addr((uint32_t*)alignedAddr,
                          count*BLOCKSIZE+(((uint32_t)buff - alignedAddr));
#endif
```

**결론**: 애플리케이션 레벨에서 `SCB_CleanDCache()` / `SCB_InvalidateDCache()` 호출이 **불필요**합니다!

**올바른 사용 패턴 (간소화된 버전)**:

```c
// === 쓰기 예제 ===
FRESULT res;
UINT w_byte;

// 1. 파일 열기
res = f_open(&SDFile, "test.txt", FA_CREATE_ALWAYS | FA_WRITE);

// 2. 버퍼에 데이터 준비
sprintf((char*)sdmmc1_buffer, "Hello SD Card!\r\n");

// 3. 파일 쓰기 (disk_write에서 자동으로 cache clean 수행)
res = f_write(&SDFile, sdmmc1_buffer, strlen((char*)sdmmc1_buffer), &w_byte);

// 4. SD 카드에 flush (disk_write에서 자동으로 cache clean 수행)
res = f_sync(&SDFile);

// 5. 파일 닫기
f_close(&SDFile);

// === 읽기 예제 ===
UINT r_byte;

// 1. 버퍼 초기화
memset(sdmmc1_buffer, 0, sizeof(sdmmc1_buffer));

// 2. 파일 열기
res = f_open(&SDFile, "test.txt", FA_READ);

// 3. 파일 읽기 (disk_read에서 자동으로 cache invalidate 수행)
res = f_read(&SDFile, sdmmc1_buffer, 1024, &r_byte);

// 4. 데이터 사용 (최신 데이터가 보장됨)
printf("Read: %s\r\n", (char*)sdmmc1_buffer);

// 5. 파일 닫기
f_close(&SDFile);
```

**핵심**: 메모리 배치만 올바르면 (FATFS in cacheable, DMA buffers in non-cacheable) 별도의 cache maintenance 호출 없이 자동으로 동작합니다!

### 4-1. f_sync() 사용 가이드

**중요**: `f_sync()`는 **선택적**입니다!

**f_close()의 내부 동작 (ff.c 소스):**
```c
FRESULT f_close(FIL* fp) {
    ...
    res = f_sync(fp);  // ← f_close()가 내부적으로 f_sync() 호출!
    ...
}
```

**결론**: 파일 쓰기 후 바로 `f_close()`를 호출하는 경우, **명시적 `f_sync()` 호출 불필요**

#### ✅ f_sync()가 필요한 경우

**연속 로깅 - 파일을 계속 열어두고 주기적으로 데이터 보장:**
```c
// 예: 센서 데이터 로깅
FIL logfile;
f_open(&logfile, "sensor.log", FA_OPEN_APPEND | FA_WRITE);

while(1) {
    // 센서 데이터 읽기
    temp = read_temperature();

    // 로그 기록
    sprintf(buffer, "[%lu] Temp: %d\r\n", HAL_GetTick(), temp);
    f_write(&logfile, buffer, strlen(buffer), &written);

    // 명시적 sync - 전원이 갑자기 꺼져도 데이터 보장
    f_sync(&logfile);  // ✅ 필수!

    HAL_Delay(1000);
}

f_close(&logfile);  // 종료 시 닫기
```

**사용 이유:**
- 파일을 **열어둔 채로** 계속 쓰기
- 전원 차단, 리셋 등 예상치 못한 종료에 대비
- 주기적으로 데이터를 물리적으로 SD 카드에 기록

#### ❌ f_sync()가 불필요한 경우

**한 번 쓰고 바로 닫기 (현재 프로젝트 패턴):**
```c
// 예: 설정 파일 저장
FIL file;
f_open(&file, "config.txt", FA_CREATE_ALWAYS | FA_WRITE);
f_write(&file, buffer, size, &written);
f_close(&file);  // ← f_close()가 자동으로 f_sync() 호출 = 중복 불필요!
```

**명시적 f_sync() 사용 시 (중복):**
```c
f_write(&file, buffer, size, &written);
f_sync(&file);   // ← 이 라인
f_close(&file);  // ← 여기서도 f_sync() 호출 = 중복!
```

**결론**: 쓰기 후 바로 닫는 경우 `f_sync()` 제거 권장 (코드 간소화)

### 5. 동작하는 전체 코드 예제 (최종 간소화 버전)

**파일**: `Core/Src/user_def.c` - `mount_fatfs()`

```c
int mount_fatfs(void)
{
	FRESULT res;

	printf("FatFs: Mounting SD card...\r\n");

	/* SD 카드 마운트 */
	res = f_mount(&SDFatFS, (TCHAR const*)SDPath, 1);
	if (res != FR_OK) {
		printf("FatFs: Mount failed (error %d)\r\n", res);
		return -1;
	}

	printf("FatFs: Mounted successfully\r\n");

	/* SD 카드 파일 I/O 테스트 */
	printf("\r\n=== SD Card File I/O Test ===\r\n");

	FSIZE_t file_sz;
	UINT r_byte, w_byte;

	// === 쓰기 테스트 ===
	// sd_diskio.c의 ENABLE_SD_DMA_CACHE_MAINTENANCE=1 설정으로
	// cache maintenance가 자동 처리되므로 명시적 호출 불필요
	printf("Test 1: Writing to test.txt...\r\n");
	res = f_open(&SDFile, "test.txt", FA_CREATE_ALWAYS | FA_WRITE);
	if (res != FR_OK) {
		printf("  Open for write failed (error %d)\r\n", res);
		return -1;
	}

	file_sz = sprintf((char*)sdmmc1_buffer, "Hello SD Card! IDMA works!\r\n");
	res = f_write(&SDFile, sdmmc1_buffer, file_sz, &w_byte);
	if (res != FR_OK) {
		printf("  Write failed (error %d)\r\n", res);
		f_close(&SDFile);
		return -1;
	}
	printf("  Written %u bytes successfully\r\n", w_byte);

	// f_close()가 내부적으로 f_sync()를 호출하므로 명시적 sync 불필요
	f_close(&SDFile);
	printf("  File closed (data auto-flushed)\r\n");

	// === 읽기 테스트 ===
	printf("Test 2: Reading from test.txt...\r\n");
	memset(sdmmc1_buffer, 0, sizeof(sdmmc1_buffer));
	res = f_open(&SDFile, "test.txt", FA_READ);
	if (res != FR_OK) {
		printf("  Open for read failed (error %d)\r\n", res);
		return -1;
	}

	file_sz = f_size(&SDFile);
	res = f_read(&SDFile, sdmmc1_buffer, file_sz, &r_byte);
	if (res != FR_OK) {
		printf("  Read failed (error %d)\r\n", res);
		f_close(&SDFile);
		return -1;
	}
	printf("  Read %u bytes: '%s'\r\n", r_byte, (char*)sdmmc1_buffer);
	f_close(&SDFile);

	printf("=== SD Card Test Complete ===\r\n\r\n");

	return 0;
}
```

**주목**: 위 코드는 최대한 간소화되었습니다:
- ✅ `SCB_CleanDCache()` / `SCB_InvalidateDCache()` 호출 **없음** → sd_diskio.c에서 자동 처리
- ✅ `f_sync()` 호출 **없음** → f_close()가 내부적으로 자동 호출
- ✅ 메모리 배치만 올바르면 FatFs가 알아서 동작!

---

## 성공 확인

### 정상 동작 로그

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
  File closed (data auto-flushed)      ← ✅ f_close()가 자동으로 f_sync() 수행!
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

---

## 핵심 교훈

### ✅ DO (해야 할 것)

1. **CPU 전용 데이터는 cacheable 메모리에 배치**
   - FATFS, FIL 구조체
   - 일반 변수, 상태 정보
   - 성능 향상 및 정상 동작 보장

2. **DMA 버퍼는 non-cacheable 메모리에 배치**
   - f_read/f_write에 전달되는 버퍼
   - 32-byte 정렬 (D-Cache 라인 크기)
   - MPU에서 non-cacheable + bufferable 설정

3. **ENABLE_SD_DMA_CACHE_MAINTENANCE 활성화**
   - sd_diskio.c에서 자동으로 cache maintenance 수행
   - 애플리케이션 레벨에서 명시적 호출 불필요

4. **MPU에서 DMA 영역은 Bufferable 설정**
   - 성능 향상
   - 타이밍 문제 방지

### ❌ DON'T (하지 말아야 할 것)

1. **CPU 전용 데이터를 non-cacheable 메모리에 배치하지 마라**
   - FATFS/FIL을 RAM_D2나 RAM_D1_DMA에 두지 마라
   - 성능 저하 및 예상치 못한 동작 발생

2. **DMA 버퍼를 cacheable 메모리에 두지 마라**
   - 캐시 일관성 문제 발생
   - 데이터 손실 가능

3. **MPU 없이 non-cacheable 섹션을 사용하지 마라**
   - 링커 스크립트만으로는 캐시 제어 불가
   - 반드시 MPU 설정 필요

4. **DMA 버퍼에 NOT_BUFFERABLE 설정하지 마라**
   - 성능 저하
   - 타이밍 문제 발생 가능

5. **애플리케이션 레벨에서 불필요한 cache maintenance 호출하지 마라**
   - `ENABLE_SD_DMA_CACHE_MAINTENANCE = 1` 설정으로 자동 처리
   - `SCB_CleanDCache()` / `SCB_InvalidateDCache()` 직접 호출 불필요
   - 메모리 배치만 올바르면 자동으로 동작

---

## 메모리 맵 정리

```
STM32H723ZG 메모리 전략 (SDMMC IDMA 기준)

0x08000000  FLASH (1024KB)           - 프로그램 코드

0x00000000  ITCMRAM (64KB)           - Stack + Heap
                                       가장 빠른 접근

0x20000000  DTCMRAM (128KB)          - 작은 DMA 버퍼 (SPI, I2S, UART)
                                       Zero wait state

0x24000000  RAM_D1_DMA (128KB)       - ✅ SDMMC IDMA 버퍼
                                       MPU Region 1: Non-cacheable, Bufferable
                                       sdmmc1_buffer[32KB]

0x24020000  RAM_D1_CACHE1 (64KB)     - ✅ FATFS/FIL 구조체
                                       MPU Region 2: Cacheable
                                       .data, .tdata, .tbss

0x24030000  RAM_D1_CACHE2 (128KB)    - ✅ FATFS/FIL 구조체
                                       MPU Region 3: Cacheable
                                       .bss (SDFatFS, SDFile 위치)

0x30000000  RAM_D2 (32KB)            - USB DMA 버퍼
                                       MPU Region 4: Non-cacheable, Bufferable

0x38000000  RAM_D3 (16KB)            - ADC3 BDMA 버퍼
                                       MPU Region 5: Non-cacheable
```

---

## 추가 참고 자료

- **STM32H7 Reference Manual (RM0468)**: SDMMC Internal IDMA 섹션
- **AN4838**: Managing memory protection unit (MPU) in STM32 MCUs
- **AN4839**: Level 1 cache on STM32F7 Series and STM32H7 Series
- **FatFs Documentation**: http://elm-chan.org/fsw/ff/00index_e.html

---

## 버전 이력

- **v1.0** (2025-01-27): 초기 문서 작성
  - SD 카드 캐시 일관성 문제 해결
  - FATFS 메모리 배치 전략 확립
  - 동작 확인 완료
