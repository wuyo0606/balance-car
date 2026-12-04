#include "buzzer.h"

#define BUZ_PORT  GPIOA
#define BUZ_PIN   GPIO_PIN_8

/* ============================================================
 * 触发极性 —— 这行是唯一开关，别在别处硬写电平
 *
 *   1 = 高电平响
 *   0 = 低电平响（本车实测就是这个）
 *
 * 实测过程（2026-12-05，第一次真正把本固件烧进芯片之后）：
 *   BUZ_ACTIVE_HIGH = 1 → 初始化把 PA8 写成低（以为"灭"），
 *                        结果上电就是一条长鸣，且自检的两声短响听不到
 *                        （因为"响"被当成了输出高）。→ PA8 低电平=响。
 *   所以本车这只蜂鸣器是【低电平触发】，1 是错的，0 才对。
 *
 * 注意：早先"改成高电平触发"的判断是无效的，那两次根本没能
 * 编译/烧录（本机 Keil 只有 C51），板上跑的是旧固件，现象不可信。
 *
 * 换模块 / 换车时如果又出现"一上电就长鸣"，先把这里翻一下，
 * 不用动其他代码。
 * ============================================================ */
#define BUZ_ACTIVE_HIGH   0

void Buzzer_Init(void)
{
  GPIO_InitTypeDef g = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* 先把引脚写成"不响"的电平，再切成输出，避免初始化瞬间"滴"一声。
   * 写 ODR 在输入模式下也有效，切换 MODER 时电平不会被复位。 */
#if BUZ_ACTIVE_HIGH
  HAL_GPIO_WritePin(BUZ_PORT, BUZ_PIN, GPIO_PIN_RESET);   /* 低 = 灭 */
#else
  HAL_GPIO_WritePin(BUZ_PORT, BUZ_PIN, GPIO_PIN_SET);     /* 高 = 灭 */
#endif

  g.Pin   = BUZ_PIN;
  g.Mode  = GPIO_MODE_OUTPUT_PP;
  g.Pull  = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(BUZ_PORT, &g);
}

void Buzzer_On(void)
{
#if BUZ_ACTIVE_HIGH
  HAL_GPIO_WritePin(BUZ_PORT, BUZ_PIN, GPIO_PIN_SET);     /* 高电平响 */
#else
  HAL_GPIO_WritePin(BUZ_PORT, BUZ_PIN, GPIO_PIN_RESET);   /* 低电平响 */
#endif
}

void Buzzer_Off(void)
{
#if BUZ_ACTIVE_HIGH
  HAL_GPIO_WritePin(BUZ_PORT, BUZ_PIN, GPIO_PIN_RESET);   /* 低电平灭 */
#else
  HAL_GPIO_WritePin(BUZ_PORT, BUZ_PIN, GPIO_PIN_SET);     /* 高电平灭 */
#endif
}

void Buzzer_Beep(uint16_t ms)
{
  Buzzer_On();
  HAL_Delay(ms);
  Buzzer_Off();
}

void Buzzer_SelfTest(void)
{
  Buzzer_Beep(80);
  HAL_Delay(150);
  Buzzer_Beep(80);
}
