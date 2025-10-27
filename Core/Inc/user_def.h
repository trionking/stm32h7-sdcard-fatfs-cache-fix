/*
 * user_def.h
 *
 *  Created on: Oct 1, 2025
 *      Author: SIDO
 */

#ifndef INC_USER_DEF_H_
#define INC_USER_DEF_H_



#include "main.h"

void led_out(uint8_t ld_val);
void rel_out(uint8_t rel_val);
uint8_t read_dip(void);

void test_gpio(void);
void init_sdmmc(void);
int mount_fatfs(void);
void sound_mon_test(void);

void init_proc(void);
void run_proc(void);


#endif /* INC_USER_DEF_H_ */
