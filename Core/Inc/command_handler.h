/*
 * command_handler.h
 *
 *  명령 핸들러 헤더
 */

#ifndef INC_COMMAND_HANDLER_H_
#define INC_COMMAND_HANDLER_H_

#include "uart_command.h"

// 함수 프로토타입
void execute_command(UartCommand_t *cmd);

#endif /* INC_COMMAND_HANDLER_H_ */
