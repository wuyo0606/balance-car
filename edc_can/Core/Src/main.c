/* ============================================================================
 *  main.c  ——  电赛罐端统一框架入口
 *
 *  这是「罐车协同运动控制系统」的罐端（易拉罐内）主控程序。
 *  全部模块的初始化 + 主循环调度都在 app.c，这里只做硬件初始化和启动。
 *
 *  模块与引脚（详见 README.md）：
 *      蓝牙 HC-05      USART2 (PA2/PA3)，9600，EN=PA1
 *      颜色 TCS34725   I2C1 (PB6/PB7)，0x29，补光 LED=PB15，INT=PB14
 *      OLED 0.96       I2C2 (PB10/PB11)，0x3C
 *      激光 VL53L1X     I2C2 (PB10/PB11)，0x29，XSHUT=PB12，GPIO1=PB13
 *      陀螺仪 MPU6050  I2C2 (PB10/PB11)，0x68
 *      灯带 WS2812     PB9（单总线）
 *      蜂鸣器           PA8（有源，低电平响；见 buzzer.c 的 BUZ_ACTIVE_HIGH）
 * ==========================================================================*/

#include "main.h"
#include "app.h"

UART_HandleTypeDef huart2;
I2C_HandleTypeDef  hi2c1;   /* I2C1：TCS34725 颜色 */
I2C_HandleTypeDef  hi2c2;   /* I2C2：OLED + VL53L1X + MPU6050 */
IWDG_HandleTypeDef hiwdg;

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_I2C1_Init(void);
static void MX_I2C2_Init(void);
static void MX_IWDG_Init(void);

int main(void)
{
  HAL_Init();
  SystemClock_Config();

  MX_GPIO_Init();

  /* 蜂鸣器最先初始化：PA8 在复位后是浮空输入，廉价蜂鸣器模块的输入悬空
   * 就会响，所以尽早把它定到"灭"电平，别等 App_Init 跑到一半。
   * 上电自检（Buzzer_SelfTest）用于排查接线/极性，2026-12-05 已确认
   * 本车是低电平触发，自检用完即撤，正式固件不响。 */
  Buzzer_Init();

  MX_USART2_UART_Init();
  MX_I2C1_Init();
  MX_I2C2_Init();
  MX_IWDG_Init();

  App_Init();    /* 所有模块初始化 + 选题初始态（见 app.c） */

  while (1)
  {
    App_Loop();  /* 蓝牙 + 陀螺仪 + 选题(颜色) + 任务分发 + OLED（见 app.c） */
  }
}

/* ---------------------------------------------------------------- 时钟 */

static void SystemClock_Config(void)
{
  RCC_OscInitTypeDef osc = {0};
  RCC_ClkInitTypeDef clk = {0};

  osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  osc.HSEState = RCC_HSE_ON;
  osc.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  osc.HSIState = RCC_HSI_ON;
  osc.PLL.PLLState = RCC_PLL_ON;
  osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  osc.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&osc) != HAL_OK) Error_Handler();

  clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
  clk.APB1CLKDivider = RCC_HCLK_DIV2;
  clk.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) Error_Handler();
}

/* ---------------------------------------------------------------- GPIO */

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef g = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* PA1：蓝牙 EN（低 = 正常工作） */
  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_1, GPIO_PIN_RESET);
  g.Pin = GPIO_PIN_1;
  g.Mode = GPIO_MODE_OUTPUT_PP;
  g.Pull = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &g);

  /* PB12：VL53L1X 的 XSHUT（开漏输出，载板上拉 2.8V）
     先写 ODR=1 再配置成输出，避免配置瞬间的低电平把芯片复位掉 */
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);
  g.Pin   = GPIO_PIN_12;
  g.Mode  = GPIO_MODE_OUTPUT_OD;
  g.Pull  = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &g);

  /* PB13：VL53L1X 的 GPIO1（预留输入） */
  g.Pin  = GPIO_PIN_13;
  g.Mode = GPIO_MODE_INPUT;
  g.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &g);

  /* PB14：TCS34725 INT（本驱动用轮询，仅占位，未接也可正常工作） */
  g.Pin  = GPIO_PIN_14;
  g.Mode = GPIO_MODE_INPUT;
  g.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &g);

  /* PB15：TCS34725 补光 LED（高电平点亮，初始低 = 灭，tcs_init 里点亮） */
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_15, GPIO_PIN_RESET);
  g.Pin   = GPIO_PIN_15;
  g.Mode  = GPIO_MODE_OUTPUT_PP;
  g.Pull  = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &g);
}

/* ---------------------------------------------------------------- 串口 */

static void MX_USART2_UART_Init(void)
{
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 9600;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK) Error_Handler();

  HAL_NVIC_SetPriority(USART2_IRQn, 1, 0);
  HAL_NVIC_EnableIRQ(USART2_IRQn);
}

/* ---------------------------------------------------------------- I2C */

static void MX_I2C1_Init(void)
{
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK) Error_Handler();
}

static void MX_I2C2_Init(void)
{
  hi2c2.Instance = I2C2;
  /* 100kHz 标准模式：三颗设备上拉并联约 2.3kΩ + 洞洞板走线电容，400kHz 撑不住
     （实测 400kHz 掉到 0% 有效率，退回 100kHz）。 */
  hi2c2.Init.ClockSpeed = 100000;
  hi2c2.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c2.Init.OwnAddress1 = 0;
  hi2c2.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c2.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c2.Init.OwnAddress2 = 0;
  hi2c2.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c2.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c2) != HAL_OK) Error_Handler();
}

/* ---------------------------------------------------------------- 看门狗 */

static void MX_IWDG_Init(void)
{
  hiwdg.Instance = IWDG;
  hiwdg.Init.Prescaler = IWDG_PRESCALER_64;
  hiwdg.Init.Reload = 2500;          /* LSI 40k / 64 = 625Hz，2500 = 4 秒 */
  if (HAL_IWDG_Init(&hiwdg) != HAL_OK) Error_Handler();
}

void Error_Handler(void)
{
  __disable_irq();
  while (1) { }
}
