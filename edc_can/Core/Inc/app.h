#ifndef __APP_H
#define __APP_H

#include "main.h"
#include "oled.h"
#include "bt.h"
#include "mpu6050.h"
#include "vl53_wrap.h"
#include "tcs34725.h"
#include "ws2812.h"
#include "buzzer.h"
#include "tasks.h"

void App_Init(void);
void App_Loop(void);
void App_OnFrame(uint8_t cmd, const uint8_t *data, uint8_t len);

/* ---- 供任务（tasks.c）读取的全局状态 ---- */

/* 蓝牙遥测（来自平衡车，协议 A=..,P=..,R=..,V=..,S=..） */
extern float   g_bt_angle;
extern int32_t g_bt_pwm;
extern int32_t g_bt_run;
extern int32_t g_bt_speed;
extern int32_t g_bt_stall;

/* 罐自身加速度（单位 g，20Hz 刷新） */
extern float   g_ax, g_ay, g_az;
extern uint8_t g_mpu_ok;

#endif /* __APP_H */
