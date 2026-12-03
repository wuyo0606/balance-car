/* ============================================================================
 *  Arduino.h  ——  Arduino 兼容垫片（只为编译 Pololu 的 VL53L1X 库）
 *
 *  为什么需要它：
 *  Pololu 的 VL53L1X 库原本是 Arduino 库，头文件里有 #include <Arduino.h>，
 *  代码里用到 millis() / delay() / delayMicroseconds()。
 *  这里把这四个符号补上，就能让那份库源码**一行不改**地编进 STM32 工程。
 *
 *  注意：这不是完整的 Arduino 核心，只有 VL53L1X 实际用到的那几个函数。
 *        不要把 Arduino 的其他代码往这个工程里搬。
 * ==========================================================================*/

#ifndef ARDUINO_H_SHIM
#define ARDUINO_H_SHIM

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 系统毫秒计数，来自 HAL_GetTick() */
uint32_t millis(void);

/* 毫秒延时，来自 HAL_Delay() */
void delay(uint32_t ms);

/* 微秒级忙等延时，用 DWT 周期计数器实现（首次调用时自动使能） */
void delayMicroseconds(uint32_t us);

#ifdef __cplusplus
}
#endif

#endif /* ARDUINO_H_SHIM */
