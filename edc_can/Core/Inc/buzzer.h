#ifndef __BUZZER_H
#define __BUZZER_H

#include "main.h"

/* 有源蜂鸣器：PA8（STM32 第 5 脚）。
 *
 * 触发极性以 buzzer.c 里的 BUZ_ACTIVE_HIGH 为唯一准绳，别按注释硬记：
 * 2026-12-05 真正烧进本固件后实测本车是「低电平响」（BUZ_ACTIVE_HIGH=0）。
 * 换模块只改那个宏，本头文件不用动。 */
void Buzzer_Init(void);        /* 初始化 PA8，先输出「灭」电平 */
void Buzzer_On(void);          /* 响（极性见 BUZ_ACTIVE_HIGH） */
void Buzzer_Off(void);         /* 灭（极性见 BUZ_ACTIVE_HIGH） */
void Buzzer_Beep(uint16_t ms); /* 响 ms 毫秒（阻塞，调试/提示用） */

/* 上电自检：短-短两声（约 80ms + 间隔 150ms + 80ms）。
 * 作用不是好听，是诊断：上电那一刻还没跑 I2C、没碰任何别的模块，
 * 所以这两声能单独证明"PA8 这条线到底有没有驱动到蜂鸣器"：
 *   听到两声短促的"滴"后安静  → 线是通的，极性也对
 *   一直长鸣、只是中间被打断两次 → 线是通的，但极性反（模块是低触发）
 *   一直长鸣、毫无节奏变化     → 这条线没接到蜂鸣器 / 模块悬空即响
 * 诊断完把 main.c 里那句调用删掉即可，函数留着不碍事。 */
void Buzzer_SelfTest(void);

#endif /* __BUZZER_H */
