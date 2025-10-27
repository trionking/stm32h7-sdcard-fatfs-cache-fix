/*
 * ymodem.c
 *
 *  Y-MODEM 프로토콜 구현 (UART 및 USB CDC 지원)
 */

#include "ymodem.h"
#include "uart_command.h"
#include "ansi_colors.h"
#include "usbd_cdc_if.h"  // USB CDC 지원
#include <string.h>

// 내부 함수
static uint16_t crc16(const uint8_t *data, uint16_t length);
static HAL_StatusTypeDef receive_packet(UART_HandleTypeDef *huart, uint8_t *buffer,
                                        uint16_t *length, uint32_t timeout);
static HAL_StatusTypeDef transmit_byte(UART_HandleTypeDef *huart, uint8_t data);

// Y-MODEM 수신 (파일 저장)
// huart가 NULL이면 USB CDC 사용
YmodemResult_t ymodem_receive(UART_HandleTypeDef *huart, const char *file_path)
{
    FIL file;
    FRESULT fres;
    uint8_t packet_buffer[YMODEM_PACKET_SIZE + 5];  // STX + BLK + ~BLK + DATA + CRC
    uint16_t packet_length;
    uint8_t packet_number = 0;
    uint32_t total_bytes = 0;
    YmodemResult_t result = YMODEM_OK;
    bool using_cdc = (huart == NULL);

    // USB CDC 모드 활성화
    if (using_cdc) {
        CDC_Set_YModem_Mode(true);
    }

    // 파일 열기
    fres = f_open(&file, file_path, FA_CREATE_ALWAYS | FA_WRITE);
    if (fres != FR_OK) {
        uart_send_error(405, "Failed to create file");
        if (using_cdc) CDC_Set_YModem_Mode(false);
        return YMODEM_ERROR;
    }

    // 첫 번째 패킷 (파일 정보) 요청
    // uart_send_response() 호출하면 전송 완료 대기로 블록되어 'C' 문자 전송이 지연됨
    // uart_send_response(ANSI_CYAN "INFO:" ANSI_RESET " Starting Y-MODEM receive...\r\n");
    uint8_t start_char = YMODEM_CRC16;
    transmit_byte(huart, start_char);

    // 패킷 수신 루프
    while (1) {
        // 패킷 수신
        HAL_StatusTypeDef status = receive_packet(huart, packet_buffer,
                                                  &packet_length, YMODEM_TIMEOUT_MS);

        if (status != HAL_OK) {
            // 타임아웃 또는 에러
            transmit_byte(huart, YMODEM_CAN);
            uart_send_error(501, "Y-MODEM timeout or receive error");
            result = YMODEM_TIMEOUT;
            break;
        }

        uint8_t header = packet_buffer[0];

        if (header == YMODEM_EOT) {
            // 전송 완료
            transmit_byte(huart, YMODEM_ACK);
            uart_send_response(ANSI_GREEN "INFO:" ANSI_RESET " Transfer complete (%lu bytes)\r\n", total_bytes);
            result = YMODEM_OK;
            break;
        }
        else if (header == YMODEM_CAN) {
            // 전송 취소
            uart_send_response(ANSI_YELLOW "INFO:" ANSI_RESET " Transfer cancelled by sender\r\n");
            result = YMODEM_CANCELLED;
            break;
        }
        else if (header == YMODEM_SOH || header == YMODEM_STX) {
            // 데이터 패킷
            uint16_t data_size = (header == YMODEM_SOH) ? 128 : 1024;
            uint8_t blk_num = packet_buffer[1];
            uint8_t blk_num_inv = packet_buffer[2];

            // 블록 번호 확인
            if (blk_num != (uint8_t)(~blk_num_inv)) {
                // 블록 번호 오류
                transmit_byte(huart, YMODEM_NAK);
                continue;
            }

            // CRC 확인
            uint16_t crc_received = (packet_buffer[3 + data_size] << 8) |
                                     packet_buffer[4 + data_size];
            uint16_t crc_calculated = crc16(&packet_buffer[3], data_size);

            if (crc_received != crc_calculated) {
                // CRC 오류
                transmit_byte(huart, YMODEM_NAK);
                uart_send_response(ANSI_YELLOW "INFO:" ANSI_RESET " CRC error, retrying...\r\n");
                continue;
            }

            // 첫 번째 패킷 (파일 정보)?
            if (packet_number == 0) {
                // 파일 정보 패킷 (무시하고 ACK)
                packet_number = 1;
                transmit_byte(huart, YMODEM_ACK);

                // 다음 패킷 요청
                transmit_byte(huart, YMODEM_CRC16);
                continue;
            }

            // 데이터 파일에 쓰기
            UINT bytes_written;
            fres = f_write(&file, &packet_buffer[3], data_size, &bytes_written);
            if (fres != FR_OK || bytes_written != data_size) {
                // 쓰기 에러
                transmit_byte(huart, YMODEM_CAN);
                uart_send_error(405, "SD write error");
                result = YMODEM_ERROR;
                break;
            }

            total_bytes += bytes_written;
            packet_number++;

            // ACK 전송
            transmit_byte(huart, YMODEM_ACK);

            // 진행률 출력 (매 100 패킷마다)
            if (packet_number % 100 == 0) {
                uart_send_response(ANSI_CYAN "INFO:" ANSI_RESET " Receiving... %lu bytes\r\n", total_bytes);
            }
        }
    }

    // 파일 닫기
    f_close(&file);

    // USB CDC 모드 해제
    if (using_cdc) {
        CDC_Set_YModem_Mode(false);
    }

    return result;
}

// 패킷 수신
static HAL_StatusTypeDef receive_packet(UART_HandleTypeDef *huart, uint8_t *buffer,
                                         uint16_t *length, uint32_t timeout)
{
    uint32_t start_tick = HAL_GetTick();

    if (huart == NULL) {
        // USB CDC 모드: 링 버퍼에서 읽기
        // 헤더 수신
        uint32_t read = CDC_Read_Data(buffer, 1, timeout);
        if (read == 0) {
            return HAL_TIMEOUT;
        }

        uint8_t header = buffer[0];

        if (header == YMODEM_EOT || header == YMODEM_CAN) {
            *length = 1;
            return HAL_OK;
        }

        // 데이터 크기 결정
        uint16_t data_size;
        if (header == YMODEM_SOH) {
            data_size = 128;
        } else if (header == YMODEM_STX) {
            data_size = 1024;
        } else {
            return HAL_ERROR;
        }

        // 나머지 수신: BLK(1) + ~BLK(1) + DATA(128/1024) + CRC(2)
        uint16_t remaining = 1 + 1 + data_size + 2;
        uint32_t elapsed = HAL_GetTick() - start_tick;
        uint32_t remaining_timeout = (timeout > elapsed) ? (timeout - elapsed) : 0;

        read = CDC_Read_Data(&buffer[1], remaining, remaining_timeout);
        if (read != remaining) {
            return HAL_TIMEOUT;
        }

        *length = 1 + remaining;
        return HAL_OK;
    } else {
        // UART 모드: 기존 코드
        // 헤더 수신
        if (HAL_UART_Receive(huart, buffer, 1, timeout) != HAL_OK) {
            return HAL_TIMEOUT;
        }

        uint8_t header = buffer[0];

        if (header == YMODEM_EOT || header == YMODEM_CAN) {
            *length = 1;
            return HAL_OK;
        }

        // 데이터 크기 결정
        uint16_t data_size;
        if (header == YMODEM_SOH) {
            data_size = 128;
        } else if (header == YMODEM_STX) {
            data_size = 1024;
        } else {
            return HAL_ERROR;
        }

        // 나머지 수신: BLK(1) + ~BLK(1) + DATA(128/1024) + CRC(2)
        uint16_t remaining = 1 + 1 + data_size + 2;
        uint32_t elapsed = HAL_GetTick() - start_tick;
        uint32_t remaining_timeout = (timeout > elapsed) ? (timeout - elapsed) : 0;

        if (HAL_UART_Receive(huart, &buffer[1], remaining, remaining_timeout) != HAL_OK) {
            return HAL_TIMEOUT;
        }

        *length = 1 + remaining;
        return HAL_OK;
    }
}

// CRC-16 계산
static uint16_t crc16(const uint8_t *data, uint16_t length)
{
    uint16_t crc = 0;

    for (uint16_t i = 0; i < length; i++) {
        crc ^= (uint16_t)data[i] << 8;

        for (uint8_t j = 0; j < 8; j++) {
            if (crc & 0x8000) {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc = crc << 1;
            }
        }
    }

    return crc;
}

// 단일 바이트 전송 (UART 또는 USB CDC)
static HAL_StatusTypeDef transmit_byte(UART_HandleTypeDef *huart, uint8_t data)
{
    if (huart == NULL) {
        // USB CDC 모드 - 이전 전송 완료 대기 후 전송
        extern USBD_HandleTypeDef hUsbDeviceHS;
        extern uint8_t UserTxBufferHS[APP_TX_DATA_SIZE];
        USBD_CDC_HandleTypeDef *hcdc = (USBD_CDC_HandleTypeDef*)hUsbDeviceHS.pClassData;

        // 이전 전송 완료 대기 (최대 100ms)
        uint32_t retry = 0;
        while (hcdc->TxState != 0 && retry < 100) {
            retry++;
            for (volatile int i = 0; i < 5000; i++);  // busy-wait
        }

        if (retry >= 100) {
            return HAL_ERROR;  // Timeout
        }

        // UserTxBufferHS에 복사 (버퍼 수명 문제 해결)
        UserTxBufferHS[0] = data;

        return (CDC_Transmit_HS(UserTxBufferHS, 1) == USBD_OK) ? HAL_OK : HAL_ERROR;
    } else {
        // UART 모드
        return HAL_UART_Transmit(huart, &data, 1, 100);
    }
}
