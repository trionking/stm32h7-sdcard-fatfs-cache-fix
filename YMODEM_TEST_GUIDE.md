# Y-MODEM 파일 업로드 테스트 가이드

STM32H723 Audio Mux 보드의 Y-MODEM 파일 업로드 기능 테스트 절차입니다.

## 테스트 환경

- **Main Board**: STM32H723ZGT6
- **UART**: UART2 (115200 baud, 8N1)
- **PC Program**: audio_win_app (Python GUI)

## 사전 준비

### 1. 하드웨어 연결
```
USB-UART 어댑터 ↔ Main Board UART2
  - RX ↔ TX (PD5)
  - TX ↔ RX (PD6)
  - GND ↔ GND
```

### 2. SD 카드 준비
- FAT32 포맷
- Main Board SD 슬롯에 삽입
- 전원 켜기 전 삽입 권장

### 3. Python GUI 프로그램 실행
```bash
cd audio_win_app
python main.py
```

## 테스트 시나리오

### 시나리오 1: 기본 파일 업로드

**목적**: WAV 파일을 채널 0에 업로드

**절차**:
1. GUI에서 **Connect** 버튼 클릭
2. 로그 확인:
   ```
   >> HELLO
   << OK AUDIO_MUX v1.00
   ```

3. File Upload 섹션:
   - **Browse** 버튼으로 `test.wav` 선택
   - Channel: `0`
   - **Upload (Y-MODEM)** 클릭

4. **예상 결과**:
   ```
   >> UPLOAD 0 test.wav
   << OK Ready for Y-MODEM
   Y-MODEM: Starting transfer...
   Y-MODEM: Sending block 1/50
   Y-MODEM: Sending block 2/50
   ...
   Y-MODEM: Sending block 50/50
   Y-MODEM: Transfer complete
   << OK Upload complete /audio/ch0/test.wav
   ```

5. **확인**:
   - 진행률 바가 100%까지 증가
   - "Upload complete" 메시지 출력
   - 에러 없음

**성공 기준**:
- ✅ "OK Ready for Y-MODEM" 응답
- ✅ 진행률 정상 표시
- ✅ "OK Upload complete" 응답
- ✅ 타임아웃 없음

---

### 시나리오 2: 자동 변환 + 업로드

**목적**: MP3 파일을 자동 변환하여 채널 1에 업로드

**절차**:
1. File Upload 섹션:
   - **Browse** 버튼으로 `music.mp3` 선택
   - **☑ Auto-convert to 32kHz 16-bit Mono** 체크
   - Channel: `1`
   - **Upload (Y-MODEM)** 클릭

2. **예상 결과**:
   ```
   Converting music.mp3 to WAV...
   Conversion successful
   >> UPLOAD 1 music.wav
   << OK Ready for Y-MODEM
   Y-MODEM: Starting transfer...
   ...
   << OK Upload complete /audio/ch1/music.wav
   ```

**성공 기준**:
- ✅ 자동 변환 성공
- ✅ Y-MODEM 전송 성공
- ✅ 32kHz 16-bit Mono WAV로 저장

---

### 시나리오 3: 큰 파일 업로드 (1MB 이상)

**목적**: 타임아웃 없이 큰 파일 전송 검증

**절차**:
1. 1MB 이상 WAV 파일 준비
2. 일반 업로드 절차 수행
3. 전송 시간 측정

**예상 소요 시간**:
- 115200 baud 기준: 약 **87KB/s**
- 1MB 파일: 약 **12초**
- 5MB 파일: 약 **60초**

**성공 기준**:
- ✅ 타임아웃 없이 완료
- ✅ 진행률 연속 증가
- ✅ CRC 에러 없음

---

### 시나리오 4: 다중 채널 업로드

**목적**: 각 채널에 서로 다른 파일 업로드

**절차**:
1. 채널 0: `bell.wav` 업로드
2. 채널 1: `alert.wav` 업로드
3. 채널 2: `voice.wav` 업로드

4. LS 명령으로 확인:
   ```
   >> LS /audio/ch0
   << bell.wav
   >> LS /audio/ch1
   << alert.wav
   >> LS /audio/ch2
   << voice.wav
   ```

**성공 기준**:
- ✅ 각 채널 디렉토리 생성
- ✅ 파일이 올바른 경로에 저장

---

### 시나리오 5: 에러 처리 테스트

#### 5-1. 잘못된 채널 번호

**절차**:
```
>> UPLOAD 10 test.wav
```

**예상 응답**:
```
<< ERROR 402 Invalid channel (must be 0~5)
```

#### 5-2. 인자 부족

**절차**:
```
>> UPLOAD 0
```

**예상 응답**:
```
<< ERROR 401 Invalid arguments: UPLOAD requires 2 arguments
```

#### 5-3. SD 카드 없음

**절차**:
1. SD 카드 제거
2. UPLOAD 시도

**예상 결과**:
- Y-MODEM 시작은 하지만 파일 쓰기 실패
- "ERROR 501 Y-MODEM transfer failed" 응답

---

## 디버그 로그 확인

### UART 출력 (펌웨어)

**정상 흐름**:
```
[DEBUG] UPLOAD command received: ch=0, file=test.wav
[DEBUG] Creating directory: /audio/ch0
[DEBUG] Y-MODEM: Waiting for sender...
[DEBUG] Y-MODEM: Received header block
[DEBUG] Y-MODEM: File: test.wav, Size: 51200
[DEBUG] Y-MODEM: Receiving block 1
[DEBUG] Y-MODEM: CRC OK
[DEBUG] Y-MODEM: Receiving block 2
...
[DEBUG] Y-MODEM: EOT received
[DEBUG] Y-MODEM: Transfer complete
```

### GUI 로그 (PC)

**정상 흐름**:
```
[17:50:00] >> UPLOAD 0 test.wav
[17:50:00] << OK Ready for Y-MODEM
[17:50:00] Y-MODEM: Starting transfer...
[17:50:01] Y-MODEM: Header sent
[17:50:01] Y-MODEM: Block 1/50 sent (2%)
[17:50:02] Y-MODEM: Block 10/50 sent (20%)
[17:50:05] Y-MODEM: Block 50/50 sent (100%)
[17:50:06] Y-MODEM: EOT sent
[17:50:06] Y-MODEM: Transfer complete
[17:50:06] << OK Upload complete /audio/ch0/test.wav
```

---

## 트러블슈팅

### 문제 1: "Ready for Y-MODEM" 응답 없음

**증상**: UPLOAD 명령 후 응답 없음

**원인**:
- UART 명령 파서 문제
- 잘못된 명령 형식

**해결**:
1. 명령 형식 확인: `UPLOAD <CH> <FILE>`
2. 채널 범위 확인: 0~5
3. UART 연결 확인

---

### 문제 2: Y-MODEM 전송 중 타임아웃

**증상**: 전송 중 멈춤

**원인**:
- 보드레이트 불일치
- UART 버퍼 오버플로
- SD 카드 쓰기 지연

**해결**:
1. 보드레이트 확인 (115200)
2. 흐름 제어 확인
3. SD 카드 속도 확인 (Class 10 권장)
4. 타임아웃 값 증가 (ymodem.h)

---

### 문제 3: CRC 에러

**증상**: "Y-MODEM: CRC error" 반복

**원인**:
- 노이즈
- 케이블 불량
- UART 프레이밍 에러

**해결**:
1. 케이블 교체
2. 보드레이트 낮춤 (57600 시도)
3. GND 연결 확인

---

### 문제 4: 파일이 SD 카드에 없음

**증상**: 전송 성공했는데 파일 없음

**원인**:
- f_sync() 미호출
- SD 카드 마운트 해제됨
- 디렉토리 생성 실패

**해결**:
1. ymodem.c에서 `f_sync()` 호출 확인
2. LS 명령으로 디렉토리 확인
3. SD 카드 재마운트

---

## 성능 측정

### 전송 속도

**이론 최대 속도**:
```
115200 baud ÷ 10 (start + 8 data + stop) = 11520 bytes/sec
= 약 11.25 KB/s
```

**실제 속도** (Y-MODEM 오버헤드 포함):
```
약 8~10 KB/s
```

**파일 크기별 예상 시간**:
- 100KB: ~10초
- 500KB: ~50초
- 1MB: ~100초 (1분 40초)
- 5MB: ~500초 (8분 20초)

### 최적화 방법

1. **보드레이트 증가** (가능하면)
   - 230400 baud: 2배 빠름
   - 460800 baud: 4배 빠름

2. **1024-byte 블록 사용**
   - STX 패킷 (현재 구현)

3. **DMA 사용**
   - UART TX/RX DMA 활성화

---

## 체크리스트

### 테스트 전
- [ ] SD 카드 삽입 및 포맷 확인
- [ ] UART 연결 확인 (TX↔RX 교차)
- [ ] Python GUI 프로그램 설치
- [ ] FFmpeg 설치 (오디오 변환용)
- [ ] 테스트 파일 준비 (WAV, MP3 등)

### 기본 테스트
- [ ] HELLO 명령 응답 확인
- [ ] 작은 파일 (< 100KB) 업로드 성공
- [ ] 중간 파일 (~ 500KB) 업로드 성공
- [ ] 큰 파일 (> 1MB) 업로드 성공
- [ ] 자동 변환 + 업로드 성공

### 고급 테스트
- [ ] 모든 채널 (0~5) 업로드 테스트
- [ ] 에러 처리 확인 (잘못된 채널 등)
- [ ] 타임아웃 복구 테스트
- [ ] 연속 업로드 테스트 (5개 파일)

### 확인 사항
- [ ] SD 카드에 파일 저장 확인
- [ ] 파일 크기 일치 확인
- [ ] CRC 에러 없음
- [ ] 메모리 누수 없음 (연속 테스트)

---

## 참고 자료

- **Y-MODEM 프로토콜**: `FIRMWARE_UART_YMODEM_GUIDE.md`
- **UART 명령**: `PC_UART_PROTOCOL.md`
- **Python GUI 사용법**: `audio_win_app/README.md`

---

**작성일**: 2025-01-26
**버전**: 1.0
