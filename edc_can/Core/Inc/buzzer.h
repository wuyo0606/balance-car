#ifndef __BUZZER_H
#define __BUZZER_H

#include "main.h"

/* 有源蜂鸣器：PA8（STM32 第 5 脚），低电平触发（拉低响）。
 * 上电先输出高电平，避免误响。 */
void Buzzer_Init(void);        /* 初始化 PA8，先输出高电平（灭） */
void Buzzer_On(void);          /* 拉低 = 响 */
void Buzzer_Off(void);         /* 拉高 = 灭 */
void Buzzer_Beep(uint16_t ms); /* 响 ms 毫秒（阻塞，调试/提示用） */

#endif /* __BUZZER_H */
