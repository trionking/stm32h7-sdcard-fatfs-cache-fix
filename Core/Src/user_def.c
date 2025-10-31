/*
 * user_def.c
 *
 *  Created on: Oct 1, 2025
 *      Author: SIDO
 */


#include "main.h"
#include "user_def.h"
#include "ff.h"
#include "fatfs.h"
#include "audio_stream.h"
#include "uart_command.h"
#include "command_handler.h"
#include "ansi_colors.h"

#include  <errno.h>
#include  <sys/unistd.h> // STDOUT_FILENO, STDERR_FILENO
#include "string.h"

#include "stdio.h"


extern UART_HandleTypeDef huart2;
extern SPI_HandleTypeDef hspi1;
extern SD_HandleTypeDef hsd1;

// in fatfs.c
extern uint8_t retSD;    /* Return value for SD */
extern char SDPath[4];   /* SD logical drive path */
extern FATFS SDFatFS;    /* File system object for SD logical drive */
extern FIL SDFile;       /* File object for SD */

// Debug counter for SD DMA read operations
int debug_read_count = 0;


// MDMA 버퍼: 32KB (512 Byte 단위로 정의)
__attribute__((section(".ram_d1_dma")))
__attribute__((aligned(4)))
uint8_t sdmmc1_buffer[32768]; // 32KB = 32 * 1024 = 32768




#ifdef __GNUC__
 #define PUTCHAR_PROTOTYPE int __io_putchar(int ch)
#else
 #define PUTCHAR_PROTOTYPE int fputc(int ch, FILE *f)
#endif

PUTCHAR_PROTOTYPE
{
	 //HAL_UART_Transmit(&huart1, (uint8_t *)&ch, 1, 1);
	 HAL_UART_Transmit(&huart2, (uint8_t *)&ch, 1, 1);
 return ch;
}

void led_out(uint8_t ld_val)
{
	uint32_t io_clr,io_set;

	io_set = (uint32_t)(ld_val^0xff) & 0x000000FF;
	io_clr = ((uint32_t)ld_val)<<16 & 0x00FF0000;

	GPIOF->BSRR = io_set + io_clr;
}

void rel_out(uint8_t rel_val)
{
	uint32_t io_clr,io_set;

	io_set = (((uint32_t)rel_val) << 10)&0x0000FC00;
	io_clr = ((((uint32_t)(rel_val^0xff))<<10) << 16)&0xFC000000;

	GPIOG->BSRR = io_set + io_clr;
}


uint8_t read_dip(void)
{
	uint8_t rtn_val = 0;

	rtn_val = (uint8_t)(GPIOG->IDR & 0x00FF);
	rtn_val ^= 0xFF;

	return rtn_val;
}

void test_gpio(void)
{
	uint32_t user_tick;
	uint8_t cnt_ld_out = 0;
	uint8_t cnt_rel_out = 0;

	user_tick = HAL_GetTick();
	HAL_GPIO_TogglePin(OT_SYS_GPIO_Port, OT_SYS_Pin);

	while(1)
	{
		if ((HAL_GetTick() - user_tick) > 500)
		{
			user_tick = HAL_GetTick();

			led_out(1<<cnt_ld_out);
			cnt_ld_out++;
			cnt_ld_out %= 8;

			rel_out(1<<cnt_rel_out);
			cnt_rel_out++;
			cnt_rel_out %= 6;

			printf("led out : %02X, rel_out : %02X, dip_stat : %02X\r\n",cnt_ld_out,cnt_rel_out,read_dip());

			HAL_GPIO_TogglePin(OT_REV_GPIO_Port, OT_REV_Pin);
			HAL_GPIO_TogglePin(OT_SYS_GPIO_Port, OT_SYS_Pin);
		}
	}
}

void init_sdmmc(void)
{
	extern SD_HandleTypeDef hsd1;

	// sdmmc power Off
	HAL_GPIO_WritePin(OT_SD_EN_GPIO_Port, OT_SD_EN_Pin, GPIO_PIN_RESET);
	HAL_Delay(100);
	// sdmmc power On
	HAL_GPIO_WritePin(OT_SD_EN_GPIO_Port, OT_SD_EN_Pin, GPIO_PIN_SET);
	HAL_Delay(100);

	/* Initialize SDMMC peripheral and SD card */
	MX_SDMMC1_SD_Init();

	/* Configure 4-bit bus mode */
	if (HAL_SD_ConfigWideBusOperation(&hsd1, SDMMC_BUS_WIDE_4B) != HAL_OK)
	{
		printf("Warning: Failed to configure 4-bit bus mode\r\n");
	}

	/* CRITICAL: Wait for HAL to be READY after initialization */
	/* SD init leaves HAL in BUSY state, must wait before USB MSC access */
	uint32_t wait_start = HAL_GetTick();
	while (HAL_SD_GetState(&hsd1) != HAL_SD_STATE_READY)
	{
		if ((HAL_GetTick() - wait_start) > 5000)  /* 5 second timeout */
		{
			break;  /* Timeout - continue anyway */
		}
		HAL_Delay(10);
	}

	/* Pre-cache SD card capacity */
	HAL_SD_CardInfoTypeDef card_info;
	if (HAL_SD_GetCardInfo(&hsd1, &card_info) == HAL_OK)
	{
		printf("SD Card: %lu blocks, %lu bytes/block\r\n",
		       card_info.LogBlockNbr, card_info.LogBlockSize);

		/* SD 카드 상태 확인 */
		HAL_SD_CardStateTypeDef card_state = HAL_SD_GetCardState(&hsd1);
		printf("SD Card State: %d (1=READY, 2=IDENT, 3=STDBY, 4=TRANSFER, 5=SEND, 6=RCV, 7=PRG, 8=DIS, 0xFF=ERR)\r\n", card_state);

		/* Cache values in usbd_storage_if.c (USB 사용 시 필요) */
		/* 현재 USB는 사용하지 않으므로 주석 처리 */
		/*
		extern uint32_t cached_block_num;
		extern uint16_t cached_block_size;
		extern uint8_t capacity_cached;

		cached_block_num = card_info.LogBlockNbr - 1;
		cached_block_size = card_info.LogBlockSize;
		capacity_cached = 1;
		*/
	}

	/* Wait again for HAL to be READY after GetCardInfo */
	wait_start = HAL_GetTick();
	while (HAL_SD_GetState(&hsd1) != HAL_SD_STATE_READY)
	{
		if ((HAL_GetTick() - wait_start) > 5000)  /* 5 second timeout */
		{
			break;  /* Timeout - continue anyway */
		}
		HAL_Delay(10);
	}
}

/**
 * @brief  FatFs 파일시스템 마운트
 * @retval  0: 성공, -1: 실패
 */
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

	/* 루트 디렉토리 확인 (옵션) */
	DIR dir;
	res = f_opendir(&dir, "/");
	if (res == FR_OK) {
		f_closedir(&dir);
		printf("FatFs: Root directory accessible\r\n");
	} else {
		printf("FatFs: Warning - cannot access root directory (error %d)\r\n", res);
	}

	/* SD 카드 파일 I/O 테스트 - sd_rd_wr_test2()와 동일한 방식 */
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


void sound_mon_test(void)
{
	uint8_t f_snd = 0;
	while(1)
	{
		f_snd ^= 1;
		HAL_GPIO_TogglePin(OT_SYS_GPIO_Port, OT_SYS_Pin);
		HAL_GPIO_WritePin(OT_MON_SEL0_GPIO_Port, OT_MON_SEL0_Pin, GPIO_PIN_RESET);
		HAL_GPIO_WritePin(OT_MON_SEL1_GPIO_Port, OT_MON_SEL1_Pin, GPIO_PIN_RESET);
		if (f_snd)
		{
		HAL_GPIO_WritePin(OT_MON_SEL2_GPIO_Port, OT_MON_SEL2_Pin, GPIO_PIN_SET);
		}
		else{
		HAL_GPIO_WritePin(OT_MON_SEL2_GPIO_Port, OT_MON_SEL2_Pin, GPIO_PIN_RESET);
		}
		HAL_Delay(100);  // Reduced from 500ms for faster response
	}

}

void sd_scan_dir(void)
{
	TCHAR path[200] = "0:/"; // 명시적으로 루트 디렉토리 설정
	DIR root_dir;
	FILINFO file_info;

	// SD 카드 마운트
	retSD = f_mount(&SDFatFS, (TCHAR const*)SDPath, 1);
	//printf("SD Mount : res f_mount : %02X\n\r", retSD);

	if (retSD == FR_OK)
	{
		// 디렉토리 열기
		retSD = f_opendir(&root_dir, path);
		//printf("res f_opendir : %02X\n\r", retSD);

		if (retSD == FR_OK)
		{
			while (1)
			{
				// 디렉토리 내 파일 읽기
				retSD = f_readdir(&root_dir, &file_info);
				if (retSD != FR_OK || file_info.fname[0] == 0)
						break;

				TCHAR *fn;
				fn = file_info.fname;


				printf("%c%c%c%c ",
										 ((file_info.fattrib & AM_DIR) ? 'D' : '-'),
										 ((file_info.fattrib & AM_RDO) ? 'R' : '-'),
										 ((file_info.fattrib & AM_SYS) ? 'S' : '-'),
										 ((file_info.fattrib & AM_HID) ? 'H' : '-'));

				printf("%10ld ", file_info.fsize);
				printf("%s\r\n", fn);
				HAL_Delay(2);

			}
		}
		else
		{
			printf("f_opendir 실패: res = %02X\n\r", retSD);
		}

		// SD 카드 언마운트
		retSD = f_mount(0, SDPath, 0);
		//printf("SD Unmount : res f_mount : %02X\n\r", retSD);
	}
	else
	{
		printf("SD Mount 실패: res f_mount : %02X\n\r", retSD);
	}
}


void sd_rd_wr_test2(void)
{
  FRESULT res;
  FSIZE_t file_sz;
  UINT r_byte,w_byte;

  printf("\r\n=== SD Card Write/Read Test ===\r\n");

  // SD 카드 마운트
  res = f_mount(&SDFatFS, (TCHAR const*)SDPath, 1);
  if (res != FR_OK) {
      printf("SD mount failed: %d\r\n", res);
      return;
  }

  // === 쓰기 테스트 ===
  // sd_diskio.c의 ENABLE_SD_DMA_CACHE_MAINTENANCE=1 설정으로
  // cache maintenance가 자동 처리되므로 명시적 호출 불필요
  printf("Test 1: Writing to test.txt...\r\n");

  res = f_open(&SDFile, "test.txt", FA_CREATE_ALWAYS | FA_WRITE);
  if (res != FR_OK) {
      printf("  f_open (write) failed: %d\r\n", res);
      return;
  }

  file_sz = sprintf((char*)sdmmc1_buffer,"test `12345\n");

  res = f_write(&SDFile, sdmmc1_buffer, file_sz, &w_byte);
  printf("  f_write: wrote %u bytes, res=%d\r\n", w_byte, res);

  // f_close()가 내부적으로 sync 수행
  f_close(&SDFile);
  printf("  f_close: file closed (auto-synced)\r\n");

  // === 읽기 테스트 ===
  printf("\r\nTest 2: Reading from test.txt...\r\n");

  // 버퍼 초기화
  memset(sdmmc1_buffer, 0, sizeof(sdmmc1_buffer));

  res = f_open(&SDFile, "test.txt", FA_READ);
  if (res != FR_OK) {
      printf("  f_open (read) failed: %d\r\n", res);
      return;
  }

  file_sz = f_size(&SDFile);
  printf("  File size: %lu bytes\r\n", file_sz);

  res = f_read(&SDFile, sdmmc1_buffer, file_sz, &r_byte);

  printf("  f_read: read %u bytes, res=%d\r\n", r_byte, res);

  if (res == FR_OK && r_byte > 0) {
      sdmmc1_buffer[r_byte] = '\0';  // null-terminate
      printf("  Content: '%s'\r\n", (char*)sdmmc1_buffer);
  }

  f_close(&SDFile);

  // SD 카드 언마운트
  f_mount(0, (TCHAR const*)SDPath, 0);

  printf("=== Test Complete ===\r\n\r\n");
}



void sdmmc1_test(void)
{
	init_sdmmc();
	//sd_scan_dir();
	sd_rd_wr_test2();
	while(1);
}

void init_proc(void)
{
}


void run_proc(void)
{
	init_proc();

	//sdmmc1_test();

	printf("\r\n========================================\r\n");
	printf("  Audio Mux v1.00 - Multi-Channel Audio Streaming\r\n");
	printf("========================================\r\n\r\n");

	/* SD 카드 초기화 */
	printf("Initializing SD card...\r\n");
	init_sdmmc();

	/* FatFs 드라이버 링크 (disk I/O 레이어 초기화) */
	printf("Linking FatFs driver...\r\n");
	//MX_FATFS_Init();

	/* FatFs 마운트 */
	if (mount_fatfs() != 0) {
		printf("ERROR: Failed to mount FatFs\r\n");
		printf("System halted.\r\n");
		while(1);
	}

	/* 오디오 스트리밍 시스템 초기화 */
	if (audio_stream_init(&hspi1) != 0) {
		printf("ERROR: Failed to initialize audio stream\r\n");
		printf("System halted.\r\n");
		while(1);
	}

	/* USB CDC 명령 시스템 초기화 */
	usb_cdc_command_init();
	printf(ANSI_GREEN "USB CDC command interface ready\r\n" ANSI_RESET);

	/* UART 명령 시스템 초기화 (UART RX 하드웨어 문제로 비활성화) */
	// uart_command_init(&huart2);
	// printf(ANSI_GREEN "UART command interface ready\r\n" ANSI_RESET);

	printf("\r\n========================================\r\n");
	printf("  System Ready\r\n");
	printf("========================================\r\n\r\n");

	/* 테스트: 채널 0에 WAV 파일 로드 및 재생 */
	/* 실제 사용 시 아래 코드를 수정하세요 */
	/*
	if (audio_load_file(0, "0:/audio/test.wav", 1) == 0) {
		audio_play(0);
		printf("Playing test.wav on channel 0\r\n");
	}
	*/

	/* 메인 루프 */
	uint32_t last_status_print = 0;
	while(1)
	{
		/* Y-MODEM 업로드 요청 처리 (인터럽트가 아닌 메인 컨텍스트) */
		process_upload_request();

		/* 오디오 스트리밍 태스크 실행 */
		audio_stream_task();

		/* 1초마다 상태 출력 (디버그용, 필요시 주석 처리) */
		if ((HAL_GetTick() - last_status_print) > 1000) {
			last_status_print = HAL_GetTick();
			// audio_print_status();  // 필요시 활성화
		}

		/* LED 토글 (동작 확인용) */
		static uint32_t last_led_toggle = 0;
		if ((HAL_GetTick() - last_led_toggle) > 500) {
			last_led_toggle = HAL_GetTick();
			HAL_GPIO_TogglePin(OT_SYS_GPIO_Port, OT_SYS_Pin);
		}
	}
}
