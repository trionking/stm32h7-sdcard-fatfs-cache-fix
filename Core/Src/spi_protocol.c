/*
 * spi_protocol.c
 *
 *  Created on: Oct 26, 2025
 *      Author: Audio Mux Project
 *
 *  SPI 통신 프로토콜 구현
 */

#include "spi_protocol.h"
#include <string.h>
#include <stdio.h>

/* SPI 전송 버퍼 (DTCMRAM - zero wait state, DMA용) */
uint8_t spi_tx_buffer[SPI_SLAVE_COUNT][SPI_BUFFER_SIZE]
    __attribute__((section(".spi_tx_buffer")))
    __attribute__((aligned(32)));

/* Slave 설정 (CS 및 RDY 핀 매핑) */
static const SPI_SlaveConfig_t slave_config[SPI_SLAVE_COUNT] = {
    {OT_SPI1_NSS1_GPIO_Port, OT_SPI1_NSS1_Pin, IN_SPI1_RDY1_GPIO_Port, IN_SPI1_RDY1_Pin},  // Slave 0
    {OT_SPI1_NSS2_GPIO_Port, OT_SPI1_NSS2_Pin, IN_SPI1_RDY2_GPIO_Port, IN_SPI1_RDY2_Pin},  // Slave 1
    {OT_SPI1_NSS3_GPIO_Port, OT_SPI1_NSS3_Pin, IN_SPI1_RDY3_GPIO_Port, IN_SPI1_RDY3_Pin}   // Slave 2
};

/* SPI 핸들 (전역 변수, main.c에서 extern 선언됨) */
static SPI_HandleTypeDef *hspi_protocol = NULL;

/* DMA 전송 완료 플래그 */
static volatile uint8_t spi_dma_busy = 0;

/**
 * @brief  SPI 프로토콜 초기화
 */
void spi_protocol_init(SPI_HandleTypeDef *hspi)
{
    hspi_protocol = hspi;

    /* 모든 CS 핀을 HIGH로 설정 (비선택 상태) */
    for (uint8_t i = 0; i < SPI_SLAVE_COUNT; i++) {
        HAL_GPIO_WritePin(slave_config[i].cs_port, slave_config[i].cs_pin, GPIO_PIN_SET);
    }

    printf("SPI Protocol: Initialized\r\n");
}

/**
 * @brief  Slave 선택 (CS 핀 LOW)
 */
void spi_select_slave(uint8_t slave_id)
{
    if (slave_id >= SPI_SLAVE_COUNT) {
        return;
    }

    HAL_GPIO_WritePin(slave_config[slave_id].cs_port, slave_config[slave_id].cs_pin, GPIO_PIN_RESET);

    /* CS falling edge 후 짧은 지연 (Slave 준비 시간) */
    for (volatile int i = 0; i < 100; i++);
}

/**
 * @brief  Slave 선택 해제 (CS 핀 HIGH)
 */
void spi_deselect_slave(uint8_t slave_id)
{
    if (slave_id >= SPI_SLAVE_COUNT) {
        return;
    }

    /* 전송 완료 후 짧은 지연 */
    for (volatile int i = 0; i < 100; i++);

    HAL_GPIO_WritePin(slave_config[slave_id].cs_port, slave_config[slave_id].cs_pin, GPIO_PIN_SET);
}

/**
 * @brief  RDY 핀 상태 확인
 */
uint8_t spi_check_ready(uint8_t slave_id)
{
    if (slave_id >= SPI_SLAVE_COUNT) {
        return 0;
    }

    GPIO_PinState state = HAL_GPIO_ReadPin(slave_config[slave_id].rdy_port, slave_config[slave_id].rdy_pin);
    return (state == GPIO_PIN_SET) ? 1 : 0;
}

/**
 * @brief  명령 패킷 전송
 */
HAL_StatusTypeDef spi_send_command(uint8_t slave_id, uint8_t channel, uint8_t cmd, uint16_t param)
{
    SPI_CommandPacket_t packet;
    HAL_StatusTypeDef status;

    if (slave_id >= SPI_SLAVE_COUNT || hspi_protocol == NULL) {
        return HAL_ERROR;
    }

    /* 명령 패킷 구성 */
    packet.header = SPI_CMD_HEADER;
    packet.slave_id = slave_id;
    packet.channel = channel;
    packet.cmd = cmd;
    packet.param_h = (param >> 8) & 0xFF;
    packet.param_l = param & 0xFF;

    /* CS 선택 */
    spi_select_slave(slave_id);

    /* 블로킹 모드로 전송 (명령은 6바이트로 작음) */
    status = HAL_SPI_Transmit(hspi_protocol, (uint8_t*)&packet, sizeof(SPI_CommandPacket_t), 100);

    /* CS 해제 */
    spi_deselect_slave(slave_id);

    if (status == HAL_OK) {
        printf("SPI: Sent cmd=0x%02X to Slave%d Ch%d param=%u\r\n", cmd, slave_id, channel, param);
    } else {
        printf("SPI: Failed to send command (error %d)\r\n", status);
    }

    return status;
}

/**
 * @brief  데이터 패킷 전송 (DMA 사용)
 */
HAL_StatusTypeDef spi_send_data_dma(uint8_t slave_id, uint8_t channel, uint16_t *samples, uint16_t num_samples)
{
    HAL_StatusTypeDef status;
    uint8_t *tx_buf;
    SPI_DataPacketHeader_t *header;

    if (slave_id >= SPI_SLAVE_COUNT || hspi_protocol == NULL || samples == NULL || num_samples == 0) {
        return HAL_ERROR;
    }

    /* DMA 사용 중이면 에러 */
    if (spi_dma_busy) {
        printf("SPI: DMA busy\r\n");
        return HAL_BUSY;
    }

    /* 전송 버퍼 가져오기 */
    tx_buf = spi_tx_buffer[slave_id];

    /* 데이터 패킷 헤더 구성 */
    header = (SPI_DataPacketHeader_t*)tx_buf;
    header->header = SPI_DATA_HEADER;
    header->slave_id = slave_id;
    header->channel = channel;
    header->length_h = (num_samples >> 8) & 0xFF;
    header->length_l = num_samples & 0xFF;

    /* 오디오 데이터 복사 (헤더 이후) */
    memcpy(tx_buf + sizeof(SPI_DataPacketHeader_t), samples, num_samples * 2);

    /* 전송 크기: 헤더(5) + 오디오 데이터(num_samples * 2) */
    uint32_t tx_size = sizeof(SPI_DataPacketHeader_t) + (num_samples * 2);

    /* CS 선택 */
    spi_select_slave(slave_id);

    /* DMA 전송 시작 */
    spi_dma_busy = 1;
    status = HAL_SPI_Transmit_DMA(hspi_protocol, tx_buf, tx_size);

    if (status != HAL_OK) {
        spi_dma_busy = 0;
        spi_deselect_slave(slave_id);
        printf("SPI: Failed to start DMA (error %d)\r\n", status);
        return status;
    }

    return HAL_OK;
}

/**
 * @brief  DMA 전송 완료 대기
 */
HAL_StatusTypeDef spi_wait_dma_complete(uint32_t timeout_ms)
{
    uint32_t start_tick = HAL_GetTick();

    while (spi_dma_busy) {
        if ((HAL_GetTick() - start_tick) > timeout_ms) {
            printf("SPI: DMA timeout\r\n");
            return HAL_TIMEOUT;
        }
    }

    return HAL_OK;
}

/**
 * @brief  SPI 전송 버퍼 가져오기
 */
uint8_t* spi_get_tx_buffer(uint8_t slave_id)
{
    if (slave_id >= SPI_SLAVE_COUNT) {
        return NULL;
    }
    return spi_tx_buffer[slave_id];
}

/**
 * @brief  SPI TX DMA 완료 콜백 (HAL에서 호출)
 */
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == hspi_protocol) {
        spi_dma_busy = 0;

        /* CS 해제 (DMA 완료 후) */
        /* 주의: 여기서는 어떤 Slave인지 알 수 없으므로 모든 CS를 HIGH로 설정 */
        for (uint8_t i = 0; i < SPI_SLAVE_COUNT; i++) {
            spi_deselect_slave(i);
        }
    }
}
