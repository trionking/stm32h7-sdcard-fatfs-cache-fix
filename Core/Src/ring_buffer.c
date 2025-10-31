/*
 * ring_buffer.c
 *
 *  USB CDC용 링 버퍼 구현
 */

#include "ring_buffer.h"

// 링 버퍼 초기화
void ring_buffer_init(RingBuffer_t *rb)
{
    rb->head = 0;
    rb->tail = 0;
    rb->count = 0;
}

// 단일 바이트 쓰기
bool ring_buffer_write(RingBuffer_t *rb, uint8_t data)
{
    if (rb->count >= RING_BUFFER_SIZE) {
        return false;  // 버퍼 가득 찼음
    }

    rb->buffer[rb->head] = data;
    rb->head = (rb->head + 1) % RING_BUFFER_SIZE;
    rb->count++;

    return true;
}

// 배열 쓰기
bool ring_buffer_write_array(RingBuffer_t *rb, const uint8_t *data, uint32_t length)
{
    if (rb->count + length > RING_BUFFER_SIZE) {
        return false;  // 공간 부족
    }

    for (uint32_t i = 0; i < length; i++) {
        rb->buffer[rb->head] = data[i];
        rb->head = (rb->head + 1) % RING_BUFFER_SIZE;
        rb->count++;
    }

    return true;
}

// 단일 바이트 읽기
bool ring_buffer_read(RingBuffer_t *rb, uint8_t *data)
{
    if (rb->count == 0) {
        return false;  // 버퍼 비어있음
    }

    *data = rb->buffer[rb->tail];
    rb->tail = (rb->tail + 1) % RING_BUFFER_SIZE;
    rb->count--;

    return true;
}

// 배열 읽기 (타임아웃 지원)
uint32_t ring_buffer_read_array(RingBuffer_t *rb, uint8_t *data, uint32_t length, uint32_t timeout_ms)
{
    uint32_t start_tick = HAL_GetTick();
    uint32_t read_count = 0;

    while (read_count < length) {
        // 타임아웃 체크
        if (HAL_GetTick() - start_tick > timeout_ms) {
            break;  // 타임아웃
        }

        // 데이터 읽기
        if (rb->count > 0) {
            data[read_count] = rb->buffer[rb->tail];
            rb->tail = (rb->tail + 1) % RING_BUFFER_SIZE;
            rb->count--;
            read_count++;
        } else {
            // 데이터가 없으면 대기 (USB 인터럽트 실행 시간 제공)
            // USB CDC는 1ms 폴링 주기이므로 1ms 대기
            HAL_Delay(1);
        }
    }

    return read_count;
}

// 사용 가능한 데이터 수
uint32_t ring_buffer_available(RingBuffer_t *rb)
{
    return rb->count;
}

// 버퍼 클리어
void ring_buffer_clear(RingBuffer_t *rb)
{
    rb->head = 0;
    rb->tail = 0;
    rb->count = 0;
}
