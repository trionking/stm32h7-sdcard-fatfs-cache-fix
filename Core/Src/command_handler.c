/*
 * command_handler.c
 *
 *  명령 핸들러 구현
 */

#include "command_handler.h"
#include "uart_command.h"
#include "ymodem.h"
#include "audio_stream.h"
#include "ansi_colors.h"
#include "ff.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

extern UART_HandleTypeDef huart2;

// Helper function to convert audio state to string
static const char* get_state_string(AudioChannelState_t state)
{
    switch (state) {
        case CHANNEL_IDLE:    return "IDLE";
        case CHANNEL_LOADING: return "LOADING";
        case CHANNEL_PLAYING: return "PLAYING";
        case CHANNEL_PAUSED:  return "PAUSED";
        case CHANNEL_STOPPED: return "STOPPED";
        case CHANNEL_ERROR:   return "ERROR";
        default:              return "UNKNOWN";
    }
}

// 명령 실행
void execute_command(UartCommand_t *cmd)
{
    // HELLO 명령
    if (strcmp(cmd->command, "HELLO") == 0) {
        uart_send_response(ANSI_OK " AUDIO_MUX v1.00 STM32H723\r\n");
    }

    // STATUS 명령
    else if (strcmp(cmd->command, "STATUS") == 0) {
        // 모든 응답을 하나의 버퍼에 모아서 한 번에 전송
        char response[512];
        int offset = 0;

        offset += snprintf(response + offset, sizeof(response) - offset,
                          ANSI_OK " STATUS\r\n");

        // 각 채널 상태 출력
        for (int ch = 0; ch < 6; ch++) {
            AudioChannelState_t state = audio_get_state(ch);
            const char *state_str = get_state_string(state);
            offset += snprintf(response + offset, sizeof(response) - offset,
                             "CH%d: %s\r\n", ch, state_str);
        }

        offset += snprintf(response + offset, sizeof(response) - offset, "END\r\n");

        // 한 번에 전송
        uart_send_response("%s", response);
    }

    // PLAY 명령
    else if (strcmp(cmd->command, "PLAY") == 0) {
        if (cmd->argc < 2) {
            uart_send_error(401, "Invalid arguments: PLAY requires 2 arguments");
            return;
        }

        int channel = atoi(cmd->argv[0]);
        char *filename = cmd->argv[1];

        if (channel < 0 || channel > 5) {
            uart_send_error(402, "Invalid channel (must be 0~5)");
            return;
        }

        // 파일 경로 생성: /audio/ch<N>/<FILENAME>
        char file_path[128];
        snprintf(file_path, sizeof(file_path), "/audio/ch%d/%s", channel, filename);

        // 파일 로드 및 재생
        if (audio_load_file(channel, file_path, 0) == 0) {
            audio_play(channel);
            uart_send_response(ANSI_OK " Playing ch%d: %s\r\n", channel, filename);
        } else {
            uart_send_error(404, "File not found or load failed");
        }
    }

    // STOP 명령
    else if (strcmp(cmd->command, "STOP") == 0) {
        if (cmd->argc < 1) {
            uart_send_error(401, "Invalid arguments: STOP requires 1 argument");
            return;
        }

        int channel = atoi(cmd->argv[0]);

        if (channel < 0 || channel > 5) {
            uart_send_error(402, "Invalid channel (must be 0~5)");
            return;
        }

        audio_stop(channel);
        uart_send_response(ANSI_OK " Stopped ch%d\r\n", channel);
    }

    // STOPALL 명령
    else if (strcmp(cmd->command, "STOPALL") == 0) {
        for (int i = 0; i < 6; i++) {
            audio_stop(i);
        }
        uart_send_response(ANSI_OK " All channels stopped\r\n");
    }

    // VOLUME 명령
    else if (strcmp(cmd->command, "VOLUME") == 0) {
        if (cmd->argc < 2) {
            uart_send_error(401, "Invalid arguments: VOLUME requires 2 arguments");
            return;
        }

        int channel = atoi(cmd->argv[0]);
        int volume = atoi(cmd->argv[1]);

        if (channel < 0 || channel > 5) {
            uart_send_error(402, "Invalid channel (must be 0~5)");
            return;
        }

        if (volume < 0 || volume > 100) {
            uart_send_error(401, "Invalid volume (must be 0~100)");
            return;
        }

        audio_set_volume(channel, volume);
        uart_send_response(ANSI_OK " Volume ch%d: %d\r\n", channel, volume);
    }

    // LS 명령
    else if (strcmp(cmd->command, "LS") == 0) {
        // argc가 0이면 /audio, 아니면 /audio/ch<N>
        char path[64];

        if (cmd->argc > 0) {
            int channel = atoi(cmd->argv[0]);
            if (channel < 0 || channel > 5) {
                uart_send_error(402, "Invalid channel (must be 0~5)");
                return;
            }
            snprintf(path, sizeof(path), "/audio/ch%d", channel);
        } else {
            snprintf(path, sizeof(path), "/audio");
        }

        DIR dir;
        FILINFO fno;
        FRESULT res;

        res = f_opendir(&dir, path);
        if (res != FR_OK) {
            uart_send_error(404, "Directory not found");
            return;
        }

        // 모든 응답을 하나의 버퍼에 모아서 한 번에 전송
        char response[1024];
        int offset = 0;

        offset += snprintf(response + offset, sizeof(response) - offset,
                          ANSI_OK " LS %s\r\n", path);

        while (1) {
            res = f_readdir(&dir, &fno);
            if (res != FR_OK || fno.fname[0] == 0) break;

            if (!(fno.fattrib & AM_DIR)) {
                offset += snprintf(response + offset, sizeof(response) - offset,
                                 "%s %luKB\r\n", fno.fname, fno.fsize / 1024);

                // 버퍼 오버플로우 방지
                if (offset >= sizeof(response) - 64) break;
            }
        }

        offset += snprintf(response + offset, sizeof(response) - offset, "END\r\n");

        f_closedir(&dir);

        // 한 번에 전송
        uart_send_response("%s", response);
    }

    // DELETE 명령
    else if (strcmp(cmd->command, "DELETE") == 0) {
        if (cmd->argc < 2) {
            uart_send_error(401, "Invalid arguments: DELETE requires 2 arguments");
            return;
        }

        int channel = atoi(cmd->argv[0]);
        char *filename = cmd->argv[1];

        if (channel < 0 || channel > 5) {
            uart_send_error(402, "Invalid channel (must be 0~5)");
            return;
        }

        // 파일 경로 생성
        char file_path[128];
        snprintf(file_path, sizeof(file_path), "/audio/ch%d/%s", channel, filename);

        FRESULT res = f_unlink(file_path);

        if (res == FR_OK) {
            uart_send_response(ANSI_OK " Deleted %s\r\n", file_path);
        } else {
            uart_send_error(404, "File not found or delete failed");
        }
    }

    // UPLOAD 명령
    else if (strcmp(cmd->command, "UPLOAD") == 0) {
        printf("[DEBUG] UPLOAD command received\r\n");

        if (cmd->argc < 2) {
            printf("[DEBUG] UPLOAD: insufficient arguments (argc=%d)\r\n", cmd->argc);
            uart_send_error(401, "Invalid arguments: UPLOAD requires 2 arguments");
            return;
        }

        int channel = atoi(cmd->argv[0]);
        char *filename = cmd->argv[1];

        printf("[DEBUG] UPLOAD: ch=%d, file=%s\r\n", channel, filename);

        if (channel < 0 || channel > 5) {
            printf("[DEBUG] UPLOAD: invalid channel %d\r\n", channel);
            uart_send_error(402, "Invalid channel (must be 0~5)");
            return;
        }

        // 파일 경로 생성: /audio/ch<N>/<FILENAME>
        char file_path[128];
        snprintf(file_path, sizeof(file_path), "/audio/ch%d/%s", channel, filename);

        // 디렉토리 생성 (없으면)
        char dir_path[64];
        snprintf(dir_path, sizeof(dir_path), "/audio");
        f_mkdir(dir_path);
        snprintf(dir_path, sizeof(dir_path), "/audio/ch%d", channel);
        f_mkdir(dir_path);

        printf("[DEBUG] UPLOAD: sending Ready response\r\n");

        // Y-MODEM 수신 시작
        uart_send_response(ANSI_OK " Ready for Y-MODEM\r\n");

        printf("[DEBUG] UPLOAD: starting Y-MODEM receive to %s\r\n", file_path);

        // 전송 방식에 따라 UART 또는 USB CDC 사용
        UART_HandleTypeDef *huart = (get_command_transport() == CMD_TRANSPORT_USB_CDC) ? NULL : &huart2;
        YmodemResult_t result = ymodem_receive(huart, file_path);

        if (result == YMODEM_OK) {
            printf("[DEBUG] UPLOAD: Y-MODEM OK\r\n");
            uart_send_response(ANSI_OK " Upload complete %s\r\n", file_path);
        } else {
            printf("[DEBUG] UPLOAD: Y-MODEM failed, result=%d\r\n", result);
            uart_send_error(501, "Y-MODEM transfer failed");
        }
    }

    // RESET 명령
    else if (strcmp(cmd->command, "RESET") == 0) {
        uart_send_response(ANSI_OK " Resetting...\r\n");
        HAL_Delay(100);
        NVIC_SystemReset();
    }

    // 알 수 없는 명령
    else {
        uart_send_error(400, "Invalid command");
    }
}
