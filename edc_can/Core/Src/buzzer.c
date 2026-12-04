#include "buzzer.h"

#define BUZ_PORT  GPIOA
#define BUZ_PIN   GPIO_PIN_8

void Buzzer_Init(void)
{
  GPIO_InitTypeDef g = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* 有源蜂鸣器低电平触发：先输出高电平，避免上电瞬间误响 */
  HAL_GPIO_WritePin(BUZ_PORT, BUZ_PIN, GPIO_PIN_SET);
  g.Pin   = BUZ_PIN;
  g.Mode  = GPIO_MODE_OUTPUT_PP;
  g.Pull  = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(BUZ_PORT, &g);
}

void Buzzer_On(void)
{
  HAL_GPIO_WritePin(BUZ_PORT, BUZ_PIN, GPIO_PIN_RESET);  /* 低电平响 */
}

void Buzzer_Off(void)
{
  HAL_GPIO_WritePin(BUZ_PORT, BUZ_PIN, GPIO_PIN_SET);    /* 高电平灭 */
}

void Buzzer_Beep(uint16_t ms)
{
  Buzzer_On();
  HAL_Delay(ms);
  Buzzer_Off();
}
