/* ============================================================================
 *  main.c  ——  VL53L1X 激光测距验证程序
 *
 *  这块板（laser_test）是从主机板固件复制出来的，只保留了：
 *      I2C2（PB10/PB11）  —— OLED 和 VL53L1X 共用
 *      OLED 0.96（0x3C）  —— 显示距离
 *      VL53L1X（0x29）    —— PB12=XSHUT，PB13=GPIO1（预留）
 *
 *  蓝牙（USART2）的初始化保留着但不再使用，因为 stm32f1xx_it.c 里有
 *  USART2_IRQHandler 引用 huart2，删掉定义会链接失败。留着不调用即可。
 *
 *  接线（与电赛板一致）：
 *      VL53 VIN  → 3V3（左排第 3 个，脚号 23）   ← 不能接 5V
 *      VL53 GND  → GND（左排第 1 个，脚号 21）
 *      VL53 SDA  → PB11（左排第 5 个，脚号 25）
 *      VL53 SCL  → PB10（左排第 6 个，脚号 26）
 *      VL53 XSHUT→ PB12（右排第 20 个，脚号 1）
 *      VL53 GPIO1→ PB13（右排第 19 个，脚号 2）
 *      VL53 VDD  → 悬空（载板的 2.8V 输出，不要接到 3V3）
 * ==========================================================================*/

#include "main.h"
#include "oled.h"
#include "vl53_wrap.h"
#include <stdio.h>
#include <string.h>

UART_HandleTypeDef huart2;
I2C_HandleTypeDef  hi2c2;
IWDG_HandleTypeDef hiwdg;

/* ===== 2026-12-03 调试观测变量 =========================================
 * 用途：OLED 只有 6x8 点阵，实时的浮点和状态码在屏幕上看不清。
 * 这里把关键量放进固定的全局变量，ST-Link 连着的情况下可以直接
 * 从 RAM 读出运行现场，不需要串口、不需要拍照。
 *
 * 全部加 volatile：否则 -O 优化会把"只写不读"的变量整段删掉，
 * 地址在 .map 里就找不到了。
 *
 * 读取方法（ST-Link 连接状态下）：
 *   STM32_Programmer_CLI.exe -c port=SWD freq=1000 \
 *       -r32 <g_dbg_status 地址> 8
 * 地址从 Objects/MasterCar.map 里 grep 关键字得到。
 * ==================================================================== */
volatile uint32_t g_dbg_frames  = 0;  /* 累计帧数，不涨说明主循环卡住 */
volatile uint32_t g_dbg_okn     = 0;  /* 窗口内有效帧数 */
volatile uint16_t g_dbg_status  = 0;  /* 最近一帧 range status */
volatile uint16_t g_dbg_dist    = 0;  /* 最近一帧距离 mm */
volatile uint16_t g_dbg_sig100  = 0;  /* 信号率 ×100（51199 = 无信号） */
volatile uint16_t g_dbg_amb100  = 0;  /* 环境光 ×100 */
volatile uint16_t g_dbg_avg     = 0;  /* 窗口平均 */
volatile uint16_t g_dbg_pp      = 0;  /* 窗口峰峰值 */
volatile uint16_t g_dbg_ret     = 0;  /* 最近一帧返回码（0=OK -3=RANGE） */
volatile uint32_t g_dbg_reinit  = 0;  /* 自愈触发次数 */

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_I2C2_Init(void);
static void MX_IWDG_Init(void);

/* 滚动统计窗口长度：100 帧 × 50ms ≈ 5 秒 */
#define WIN 100

/* 把一行文字补齐到 21 字符再送 OLED（OLED 不会自动清尾部） */
static void ShowLine(uint8_t page, const char *s)
{
  char buf[22];
  uint8_t i = 0;
  while (*s && i < 21) buf[i++] = *s++;
  while (i < 21) buf[i++] = ' ';
  buf[i] = 0;
  OLED_DrawString(0, page, buf);
}

int main(void)
{
  int      ret;
  uint16_t dist = 0;
  char     line[36];

  HAL_Init();
  SystemClock_Config();

  MX_GPIO_Init();
  MX_USART2_UART_Init();
  MX_I2C2_Init();
  MX_IWDG_Init();

  OLED_Init();
  OLED_Clear();
  ShowLine(0, "VL53L1X  TEST");
  ShowLine(2, "init...");
  OLED_Flush();

  ret = VL53_Init();

  if (ret != VL53_OK) {
    ShowLine(2, "INIT FAILED");
    ShowLine(4, "check wiring");
    ShowLine(6, "VIN=3V3? SDA/SCL?");
    OLED_Flush();
    /* 停在错误页，同时继续喂狗，避免看门狗反复重启把错误页刷掉 */
    while (1) {
      HAL_IWDG_Refresh(&hiwdg);
      HAL_Delay(100);
    }
  }

  ShowLine(0, "VL53L1X  OK");
  ShowLine(2, "measuring...");
  OLED_Flush();
  HAL_Delay(300);

  /* ---- 滚动统计窗口 ----
     为什么要统计：单看瞬时值判断不出"效果好不好"。
     真正要看的三个指标是：
       平均值 —— 有没有系统性偏差
       峰峰值 —— 抖动大小（同一目标连续读数有多散）
       有效帧比例 —— 有多少帧被内部算法判为可信
     窗口取最近 100 帧，50ms 一帧，约 5 秒的数据。 */
  {
    static uint16_t s_dist[WIN];
    static uint8_t  s_ok[WIN];
    uint8_t  widx = 0, wcnt = 0;

    while (1)
    {
      uint32_t sum = 0;
      uint16_t mn = 0xFFFF, mx = 0, avg = 0, pp = 0;
      uint8_t  okn = 0, i;

      /* 阻塞读一帧。内部约 50ms 出一帧（连续测距周期）。 */
      ret = VL53_ReadOnce(&dist);

      /* 【2026-12-03 自愈】
         现象：init() 成功、I2C 能应答，但连续所有帧都是 SignalFail，
               信号率寄存器固定 0xFFFF（=511.99）、环境光固定 0。
         这是 VL53L1X 的一种已知卡死：芯片应答正常但不进入实际测量。
         只有把 XSHUT 拉低重新上电才能恢复，软件复位无效。
         处理：连续 40 帧（Short 200ms/帧 ≈ 3 秒）全失败就重新初始化一次。
         如果重初始化后仍然全失败，就不再反复重试（避免无限闪烁），
         留给上层的静态判断 —— 那种情况是光路或硬件，不是软件。 */
      {
        static uint16_t s_fail = 0;
        static uint8_t  s_retry = 0;

        if (ret != VL53_OK) s_fail++;
        else { s_fail = 0; s_retry = 0; }

        if (s_fail >= 8 && s_retry < 6)   /* 2026-12-03 实测：禁用自愈后有效率归零，说明芯片会周期性卡死，必须重启 */ {
          s_fail  = 0;
          s_retry++;
          g_dbg_reinit++;
          ShowLine(2, "re-init sensor");
          OLED_Flush();
          VL53_Init();
        }
      }

      /* 记入窗口 */
      s_dist[widx] = dist;
      s_ok[widx]   = (ret == VL53_OK) ? 1 : 0;
      widx = (uint8_t)((widx + 1) % WIN);
      if (wcnt < WIN) wcnt++;

      /* 只统计"有效帧"的距离：无效帧的数值本身不可信，混进平均会拉偏 */
      for (i = 0; i < wcnt; i++) {
        if (!s_ok[i]) continue;
        sum += s_dist[i];
        if (s_dist[i] < mn) mn = s_dist[i];
        if (s_dist[i] > mx) mx = s_dist[i];
        okn++;
      }
      if (okn) {
        avg = (uint16_t)(sum / okn);
        pp  = (uint16_t)(mx - mn);
      } else {
        mn = 0;
      }

      /* 把运行现场写进全局变量，供 ST-Link 从 RAM 直接读取 */
      {
        int s100 = (int)(VL53_LastSignalRate()  * 100.0f + 0.5f);
        int a100 = (int)(VL53_LastAmbientRate() * 100.0f + 0.5f);

        g_dbg_frames++;
        g_dbg_ret    = (uint16_t)(int16_t)ret;
        g_dbg_status = (uint16_t)VL53_LastStatus();
        g_dbg_dist   = dist;
        g_dbg_okn    = okn;
        g_dbg_avg    = avg;
        g_dbg_pp     = pp;
        g_dbg_sig100 = (uint16_t)(s100 < 0 ? 0 : (s100 > 65535 ? 65535 : s100));
        g_dbg_amb100 = (uint16_t)(a100 < 0 ? 0 : (a100 > 65535 ? 65535 : a100));
      }

      /* 2026-12-03 改为两页轮流显示（每 60 帧 ≈ 6 秒切一次）。
         第 1 页看精度，第 2 页看信号强度 —— 判断"状态非 0"到底是
         信号不够、环境光太强，还是库把有效帧误标成 6。
         不用 %f：Keil 的 snprintf 对浮点支持依赖库配置，转成整数更稳。 */
      {
        static uint32_t fcnt = 0;
        uint8_t  diag;
        int      sig100, amb100;

        fcnt++;
        diag = (uint8_t)((fcnt / 60u) & 1u);

        sig100 = (int)(VL53_LastSignalRate()  * 100.0f + 0.5f);
        amb100 = (int)(VL53_LastAmbientRate() * 100.0f + 0.5f);

        /* 2026-12-03 第二次调整：OLED 只有 6x8 点阵，一行塞两个浮点会糊成一片。
           改成一页 4 行、每行最多 12 个字符，标签在前、数值在后，
           行间留一整行空白（page 0/2/4/6），肉眼一眼能读。 */
        if (!diag)
        {
          /* 第 1 页：结果 */
          snprintf(line, sizeof(line), "D %u mm", (unsigned)dist);
          ShowLine(0, line);

          snprintf(line, sizeof(line), "st %d  %s",
                   VL53_LastStatus(), (ret == VL53_OK) ? "OK" : "BAD");
          ShowLine(2, line);

          snprintf(line, sizeof(line), "avg %u  pp %u", (unsigned)avg, (unsigned)pp);
          ShowLine(4, line);

          snprintf(line, sizeof(line), "ok %u / %u", (unsigned)okn, (unsigned)wcnt);
          ShowLine(6, line);
        }
        else
        {
          /* 第 2 页：诊断，一行一个量 */
          /* ★ 511.99 的陷阱：Pololu 的 countRateFixedToFloat 是 (原始值/128)。
             原始寄存器读满 0xFFFF 时正好是 65535/128 = 511.99。
             所以这个数不是"信号爆表"，而是"本帧根本没写入有效信号"。
             直接显示 NO-SIG，避免被数字误导。 */
          if (sig100 >= 51100)
          {
            ShowLine(0, "SIG  NO-SIG");
          }
          else
          {
            snprintf(line, sizeof(line), "SIG  %u.%02u",
                     (unsigned)(sig100 / 100), (unsigned)(sig100 % 100));
            ShowLine(0, line);
          }

          /* amb 同理：0 表示连环境光都没有，通常意味着镜头被完全遮住 */
          if (amb100 == 0)
          {
            ShowLine(2, "AMB  0  BLIND");
          }
          else
          {
            snprintf(line, sizeof(line), "AMB  %u.%02u",
                     (unsigned)(amb100 / 100), (unsigned)(amb100 % 100));
            ShowLine(2, line);
          }

          snprintf(line, sizeof(line), "SC %u  ST %d",
                   (unsigned)VL53_LastStreamCount(), VL53_LastStatus());
          ShowLine(4, line);

          /* D 必须一起看：
             65535 → 结果寄存器整块没被写入（读失败或根本没测）
             0     → 没有目标
             正常数 → 有回波但被判无效 */
          snprintf(line, sizeof(line), "D %u", (unsigned)dist);
          ShowLine(6, line);
        }
      }

      /* 【2026-12-03 关键改动】OLED 和 VL53L1X 共用 I2C2。
         刷一整屏 1024 字节 @100kHz 约需 90ms，比 VL53 的 50ms 测量周期
         还长。每帧都刷屏，会让 VL53 的寄存器访问长时间排队，
         造成"测量完成了但读不到有效结果"。
         改成每 6 帧刷一次（约 300ms），先把 I2C 总线让出来给传感器。
         如果这样成功率明显上升，就说明之前的低成功率是总线争用而非硬件。 */
      {
        static uint8_t s_flush_div = 0;
        if (++s_flush_div >= 6) {
          s_flush_div = 0;
          OLED_Flush();
        }
      }
      HAL_IWDG_Refresh(&hiwdg);
    }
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

  /* 主机板遗留：PA1 是蓝牙 EN，这里保留成低电平，不影响测距 */
  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_1, GPIO_PIN_RESET);
  g.Pin = GPIO_PIN_1;
  g.Mode = GPIO_MODE_OUTPUT_PP;
  g.Pull = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &g);

  /* ★ VL53L1X 的 XSHUT（PB12）
     必须用开漏输出：
       - 载板上这个脚已经上拉到 2.8V
       - 推挽输出高电平时会往 2.8V 网络里灌 3.3V
       - 开漏输出高电平 = 高阻，电平由载板上拉决定，正好是官方要求的用法
     先写 ODR=1 再配置成输出，避免配置瞬间出现一个低电平把芯片复位掉。 */
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);
  g.Pin   = GPIO_PIN_12;
  g.Mode  = GPIO_MODE_OUTPUT_OD;
  g.Pull  = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &g);

  /* VL53L1X 的 GPIO1（PB13）：开漏中断输出，本轮只预留成输入 */
  g.Pin  = GPIO_PIN_13;
  g.Mode = GPIO_MODE_INPUT;
  g.Pull = GPIO_PULLUP;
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

/* ---------------------------------------------------------------- I2C2 */

static void MX_I2C2_Init(void)
{
  hi2c2.Instance = I2C2;
  /* 100kHz 标准模式。理由：三颗设备的上拉并联后约 2.3kΩ，
     洞洞板走线的总线电容按 200pF 估算，400kHz 的上升时间会超过 300ns 门限。
     而一次读距离只有约 10 字节，100kHz 下耗时 1ms，相对 50ms 的测量周期可以忽略。 */
  /* 2026-12-03：从 100kHz 提到 400kHz。
     原因：OLED(1024 字节整屏) 和 VL53L1X 共用 I2C2，100kHz 下刷一屏要 90ms，
     把传感器的寄存器访问堵在后面，实测有效率只有 12%。
     提速后同样一屏只要 22ms，总线占用降到 1/4。
     风险：上拉并联约 2.3kΩ、叠加洞洞板电容后上升时间接近 400kHz 的 300ns 门限，
     若出现 NACK（g_i2c_rx_err 增长）就退回 100kHz。 */
  hi2c2.Init.ClockSpeed = 100000;   /* 400kHz 实测掉到 0% 有效率，上拉撑不住，退回 100kHz */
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
