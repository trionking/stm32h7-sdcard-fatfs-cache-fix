# UART 인터럽트 수신 문제 해결 가이드

## 문제 상황

Y-MODEM 파일 업로드 테스트 시 다음과 같은 현상 발생:

```
[19:31:53] >> UPLOAD 0 Unavailable_32k16m.wav
[19:31:54] Y-MODEM: Waiting for receiver...
[19:32:04] Y-MODEM Error: Timeout waiting for receiver
```

**예상 응답**이 없음:
```
<< OK Ready for Y-MODEM   ← 이 응답이 전송되지 않음
```

## 근본 원인

STM32H723 보드가 **UART 명령을 전혀 수신하지 못함**

### 원인 분석

1. ✅ `uart_command.c`에 인터럽트 수신 코드 존재
2. ✅ `uart_command_init(&huart2)` 호출됨
3. ✅ `HAL_UART_RxCpltCallback()` 콜백 함수 구현됨
4. ❌ **`USART2_IRQHandler()` 인터럽트 핸들러 없음**
5. ❌ **NVIC에서 USART2 인터럽트 비활성화 상태**

## 해결 방법

### 1. USART2 인터럽트 핸들러 추가

**파일**: `Core/Src/stm32h7xx_it.c`

#### 1-1. UART 핸들 extern 선언 추가

**위치**: Line 60 (External variables 섹션)

```c
/* External variables --------------------------------------------------------*/
extern PCD_HandleTypeDef hpcd_USB_OTG_HS;
extern SD_HandleTypeDef hsd1;
extern UART_HandleTypeDef huart2;  // ← 추가
/* USER CODE BEGIN EV */
```

#### 1-2. 인터럽트 핸들러 추가

**위치**: Line 232-244 (OTG_HS_IRQHandler 뒤)

```c
/**
  * @brief This function handles USART2 global interrupt.
  */
void USART2_IRQHandler(void)
{
  /* USER CODE BEGIN USART2_IRQn 0 */

  /* USER CODE END USART2_IRQn 0 */
  HAL_UART_IRQHandler(&huart2);
  /* USER CODE BEGIN USART2_IRQn 1 */

  /* USER CODE END USART2_IRQn 1 */
}
```

---

### 2. NVIC 인터럽트 활성화

**파일**: `Core/Src/stm32h7xx_hal_msp.c`

#### 2-1. MspInit에 NVIC 설정 추가

**위치**: `HAL_UART_MspInit()` 함수 내, Line 508-510

**기존 코드**:
```c
    GPIO_InitStruct.Pin = GPIO_PIN_5|GPIO_PIN_6;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    GPIO_InitStruct.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

    /* USER CODE BEGIN USART2_MspInit 1 */

    /* USER CODE END USART2_MspInit 1 */
```

**수정 후**:
```c
    GPIO_InitStruct.Pin = GPIO_PIN_5|GPIO_PIN_6;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    GPIO_InitStruct.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

    /* USART2 interrupt Init */
    HAL_NVIC_SetPriority(USART2_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);

    /* USER CODE BEGIN USART2_MspInit 1 */

    /* USER CODE END USART2_MspInit 1 */
```

#### 2-2. MspDeInit에 NVIC 비활성화 추가

**위치**: `HAL_UART_MspDeInit()` 함수 내, Line 542-544

**기존 코드**:
```c
    __HAL_RCC_USART2_CLK_DISABLE();

    /**USART2 GPIO Configuration
    PD5     ------> USART2_TX
    PD6     ------> USART2_RX
    */
    HAL_GPIO_DeInit(GPIOD, GPIO_PIN_5|GPIO_PIN_6);

    /* USER CODE BEGIN USART2_MspDeInit 1 */

    /* USER CODE END USART2_MspDeInit 1 */
```

**수정 후**:
```c
    __HAL_RCC_USART2_CLK_DISABLE();

    /**USART2 GPIO Configuration
    PD5     ------> USART2_TX
    PD6     ------> USART2_RX
    */
    HAL_GPIO_DeInit(GPIOD, GPIO_PIN_5|GPIO_PIN_6);

    /* USART2 interrupt DeInit */
    HAL_NVIC_DisableIRQ(USART2_IRQn);

    /* USER CODE BEGIN USART2_MspDeInit 1 */

    /* USER CODE END USART2_MspDeInit 1 */
```

---

## 동작 원리

### 수정 전 (동작 안 함)

```
PC → UART2 RX 핀 → STM32 USART2 → [인터럽트 발생]
                                       ↓
                                  (핸들러 없음)
                                       ↓
                                  [처리 안 됨] ✗
```

### 수정 후 (정상 동작)

```
PC → UART2 RX 핀 → STM32 USART2 → [인터럽트 발생]
                                       ↓
                              USART2_IRQHandler()
                                       ↓
                             HAL_UART_IRQHandler(&huart2)
                                       ↓
                           HAL_UART_RxCpltCallback(huart)
                                       ↓
                           uart_command_rx_callback()
                                       ↓
                           parse_and_execute_command()
                                       ↓
                              execute_command()  ✓
```

---

## 코드 흐름 요약

### 1. 초기화 단계

```c
main.c: MX_USART2_UART_Init()
   ↓
main.c: HAL_UART_Init(&huart2)
   ↓
stm32h7xx_hal_msp.c: HAL_UART_MspInit()
   ↓
HAL_NVIC_EnableIRQ(USART2_IRQn);  // ← 인터럽트 활성화
   ↓
user_def.c: uart_command_init(&huart2)
   ↓
uart_command.c: HAL_UART_Receive_IT(&uart_rx_char, 1);  // ← 첫 수신 시작
```

### 2. 명령 수신 단계 (인터럽트 체인)

```c
[UART RX 인터럽트 발생]
   ↓
stm32h7xx_it.c: USART2_IRQHandler()
   ↓
HAL_UART_IRQHandler(&huart2)
   ↓
stm32h7xx_it.c: HAL_UART_RxCpltCallback(huart)
   ↓
uart_command.c: uart_command_rx_callback()
   ↓
버퍼에 문자 추가 (Enter까지 수신)
   ↓
parse_and_execute_command(uart_rx_buffer)
   ↓
command_handler.c: execute_command(&cmd)
   ↓
명령 처리 (HELLO, STATUS, UPLOAD 등)
```

---

## 테스트 방법

### 1. 펌웨어 빌드 및 플래시

```bash
# STM32CubeIDE에서 빌드
Project → Build All

# 플래시
Run → Debug (F11)
```

### 2. Python GUI 테스트

```bash
cd audio_win_app
python main.py
```

1. **Connect** 버튼 클릭
2. 로그 확인:
   ```
   >> HELLO
   << OK AUDIO_MUX v1.00 STM32H723
   ```

### 3. UPLOAD 명령 테스트

1. File Upload 섹션에서 WAV 파일 선택
2. Channel: `0`
3. **Upload (Y-MODEM)** 클릭
4. **예상 결과**:
   ```
   >> UPLOAD 0 test.wav
   << OK Ready for Y-MODEM        ← 이제 응답이 나와야 함!
   Y-MODEM: Starting transfer...
   Y-MODEM: Block 1/50 sent (2%)
   ...
   << OK Upload complete /audio/ch0/test.wav
   ```

---

## STM32CubeMX 재생성 시 주의사항

**중요**: STM32CubeMX에서 프로젝트를 재생성하면 다음 코드가 삭제됩니다:

### ❌ 삭제되는 코드

1. **stm32h7xx_it.c**:
   - `extern UART_HandleTypeDef huart2;`
   - `USART2_IRQHandler()` 함수 전체

2. **stm32h7xx_hal_msp.c**:
   - `HAL_NVIC_SetPriority()` / `HAL_NVIC_EnableIRQ()`
   - `HAL_NVIC_DisableIRQ()`

### ✅ 보존 방법

**STM32CubeMX 설정에서 인터럽트 활성화**:

1. CubeMX 열기
2. **Connectivity → USART2** 클릭
3. **Mode**: `Asynchronous`
4. **Configuration** 탭:
   - **NVIC Settings** → ✅ `USART2 global interrupt` **Enable**
   - Priority: `5` (기본값)

이렇게 설정하면 코드 재생성 시 자동으로 인터럽트 핸들러와 NVIC 설정이 추가됩니다.

---

## 트러블슈팅

### 문제 1: 여전히 응답 없음

**확인 사항**:
```c
// stm32h7xx_it.c에 USART2_IRQHandler 있는지 확인
void USART2_IRQHandler(void) { ... }

// stm32h7xx_hal_msp.c에 NVIC 설정 있는지 확인
HAL_NVIC_EnableIRQ(USART2_IRQn);
```

**디버깅**:
- Breakpoint를 `USART2_IRQHandler()` 시작 부분에 설정
- UART 명령 전송 시 브레이크 걸리는지 확인
- 안 걸리면: NVIC 설정 확인 / 보드레이트 확인

### 문제 2: 일부 문자만 수신됨

**원인**: 인터럽트 우선순위 충돌

**해결**:
```c
// stm32h7xx_hal_msp.c
HAL_NVIC_SetPriority(USART2_IRQn, 5, 0);  // 우선순위 낮춤 (5 → 6)
```

### 문제 3: 하드폴트 발생

**원인**: `huart2` 초기화 전 인터럽트 발생

**해결**:
```c
// main.c에서 초기화 순서 확인
MX_USART2_UART_Init();        // 먼저 UART 초기화
uart_command_init(&huart2);   // 그 다음 명령 수신 시작
```

---

## 참고 자료

- **UART 명령 프로토콜**: `PC_UART_PROTOCOL.md`
- **Y-MODEM 테스트**: `YMODEM_TEST_GUIDE.md`
- **Python GUI 사용법**: `audio_win_app/README.md`

---

**작성일**: 2025-01-26
**버전**: 1.0
**수정 파일**:
- `Core/Src/stm32h7xx_it.c` (Line 60, 232-244)
- `Core/Src/stm32h7xx_hal_msp.c` (Line 508-510, 542-543)
