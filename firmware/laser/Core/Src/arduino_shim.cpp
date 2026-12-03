/* ============================================================================
 *  arduino_shim.cpp  ——  Arduino 时间函数的实现
 * ==========================================================================*/

#include "Arduino.h"
#include "main.h"

extern "C" uint32_t millis(void)
{
  return HAL_GetTick();
}

extern "C" void delay(uint32_t ms)
{
  HAL_Delay(ms);
}

/* 微秒级忙等：用 Cortex-M3 的 DWT 周期计数器，精度约 1 个 CPU 周期。
 *
 * 为什么不用简单的空循环：
 *   空循环的次数与编译器优化等级强相关（-Os 下可能被优化成一两条指令），
 *   换个优化等级延时就偏了。DWT 是硬件计数，编译优化影响不到它。
 *
 * VL53L1X 只在软件复位时用 100us，对精度要求不高，但用 DWT 更省心。
 */
extern "C" void delayMicroseconds(uint32_t us)
{
  static uint8_t dwt_ready = 0;
  uint32_t start, ticks;

  if (!dwt_ready) {
    /* 使能 DWT 周期计数器（只需一次） */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    dwt_ready = 1;
  }

  start = DWT->CYCCNT;
  ticks = us * (SystemCoreClock / 1000000U);
  while ((DWT->CYCCNT - start) < ticks) {
    /* 忙等 */
  }
}
