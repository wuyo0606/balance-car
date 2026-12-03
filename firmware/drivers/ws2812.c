/**
  * @file    ws2812.c
  * @brief   WS2812B 灯带驱动，PB9 单总线 + DWT 周期计数器精确定时
  *
  * 为什么用 DWT 而不是 NOP 循环：
  * WS2812 的时序容差只有 ±150ns，72MHz 下约 ±10 个周期。
  * 编译器优化等级一变，NOP 循环的周期数就跟着变，很容易调好的时序
  * 换个优化等级就全乱。DWT->CYCCNT 是硬件周期计数器，跟优化无关。
  *
  * 每个 bit 的相位都以「本 bit 开始的时刻 t0」为基准计算高低电平的
  * 结束点，而不是"高电平一段时间、再低电平一段时间"。这样即使循环
  * 本身有几周期抖动，bit 周期也是恒定的，不会累积。
  */
#include "ws2812.h"
#include "main.h"

#define WS_PORT         GPIOB
#define WS_PIN          GPIO_PIN_9

/* ---- 时序常量（72MHz，1 周期 = 13.89ns）----
 * 目标：T0H 0.40us / T1H 0.80us / 周期 1.25us
 * 循环体和寄存器写入本身要吃掉几个周期，常量里已经扣掉，
 * 实测若出现"颜色错位/整体偏色"，把下面三个数一起 ±4 试试。
 */
#define WS_HI_0         25      /* 0.35us + 循环开销 */
#define WS_HI_1         53      /* 0.74us + 循环开销 */
#define WS_PERIOD       82      /* 1.14us + 循环开销 ≈ 1.25us */

static uint8_t  ws_ok = 0;
static uint8_t  last_r = 0, last_g = 0, last_b = 0;
static uint8_t  last_valid = 0;

static inline void ws_bit(uint8_t one)
{
    uint32_t t0 = DWT->CYCCNT;
    uint32_t hi = one ? WS_HI_1 : WS_HI_0;

    WS_PORT->BSRR = WS_PIN;                       /* 拉高 */
    while ((DWT->CYCCNT - t0) < hi) { }
    WS_PORT->BRR  = WS_PIN;                       /* 拉低 */
    while ((DWT->CYCCNT - t0) < WS_PERIOD) { }
}

static void ws_byte(uint8_t v)
{
    uint8_t i;
    for (i = 0; i < 8; i++) {
        ws_bit((uint8_t)((v & 0x80u) != 0));      /* 高位先发 */
        v <<= 1;
    }
}

/* 复位：低电平保持 >50us。WS2812B 新版要求 280us，这里给 300us。 */
static void ws_reset(void)
{
    uint32_t t0 = DWT->CYCCNT;
    WS_PORT->BRR = WS_PIN;
    while ((DWT->CYCCNT - t0) < (72u * 300u)) { }
}

void ws2812_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* 推挽输出，初始低电平。注意要覆盖掉 OLED sw_init_pins() 留下的开漏配置。 */
    HAL_GPIO_WritePin(WS_PORT, WS_PIN, GPIO_PIN_RESET);
    gpio.Pin   = WS_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(WS_PORT, &gpio);

    /* 使能 DWT 周期计数器 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;

    ws_ok = 1;
    last_valid = 0;

    ws2812_off();                                 /* 上电先灭，避免残留乱色 */
}

uint8_t ws2812_ready(void)
{
    return ws_ok;
}

void ws2812_fill(uint8_t r, uint8_t g, uint8_t b)
{
    uint32_t primask;
    uint16_t i;

    if (!ws_ok) { return; }

    /* 按全局亮度缩放（必须先缩放再比较，否则拿 255 和缩放后的 80 比，
     * 永远不相等 → 每帧都重发，白占 0.9ms 中断关闭时间） */
    r = (uint8_t)(((uint16_t)r * WS2812_BRIGHT + 127u) / 255u);
    g = (uint8_t)(((uint16_t)g * WS2812_BRIGHT + 127u) / 255u);
    b = (uint8_t)(((uint16_t)b * WS2812_BRIGHT + 127u) / 255u);

    /* 颜色没变就不重发：一次 30 颗要关中断约 0.9ms，没必要每帧都做 */
    if (last_valid && r == last_r && g == last_g && b == last_b) { return; }

    /* 时序期间必须关中断：SysTick 一插进来就会把某个 bit 拉长成复位信号，
     * 表现是灯带随机闪一下、或者从某颗开始整体错位。 */
    primask = __get_PRIMASK();
    __disable_irq();

    for (i = 0; i < WS2812_NUM; i++) {
        ws_byte(g);                               /* WS2812B 是 GRB 顺序 */
        ws_byte(r);
        ws_byte(b);
    }
    ws_reset();

    __set_PRIMASK(primask);

    last_r = r; last_g = g; last_b = b;
    last_valid = 1;
}

void ws2812_off(void)
{
    uint32_t primask;
    uint16_t i;

    if (!ws_ok) { return; }

    primask = __get_PRIMASK();
    __disable_irq();
    for (i = 0; i < WS2812_NUM; i++) {
        ws_byte(0); ws_byte(0); ws_byte(0);
    }
    ws_reset();
    __set_PRIMASK(primask);

    last_r = 0; last_g = 0; last_b = 0;
    last_valid = 1;
}

/* 把 PB9 从别人手里收回来（推挽输出）。
 *
 * 为什么需要这个：开机时的总线诊断会用 probe_pair(PB8, PB9) 把 PB9 改成
 * 普通输入来测上拉，I2C1 重映射还会把它变 AF。诊断完不收回的话，后面
 * ws2812_fill 虽然照样在写 BSRR，但引脚是输入态，灯带根本收不到波形，
 * 表现就是"卡在开机那一下的某个颜色上不动"。 */
void ws2812_reclaim(void)
{
    GPIO_InitTypeDef gpio = {0};

    if (!ws_ok) { return; }

    __HAL_RCC_GPIOB_CLK_ENABLE();

    HAL_GPIO_WritePin(WS_PORT, WS_PIN, GPIO_PIN_RESET);
    gpio.Pin   = WS_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(WS_PORT, &gpio);

    last_valid = 0;                       /* 强制下一帧重发 */
}

/* 开机自检：红 -> 绿 -> 蓝 -> 白，各亮 350ms，最后熄灭。
 *
 * 这一段的唯一作用是**分离故障点**，看现象就能判断：
 *   依次红绿蓝白正常          -> 驱动和接线都对，问题在传感器判色
 *   顺序变成绿蓝白红 / 整体偏色 -> 时序常数不对（改 WS_HI_0 WS_HI_1 WS_PERIOD）
 *   只有第一颗亮、后面的乱     -> 数据电平不够（5V 灯带上串 1N4148）
 *   全程不亮                  -> DIN 没接 PB9，或没共地
 *   全程卡在同一个颜色        -> DIN 接错脚 / 数据线断了
 *
 * 自检里用 HAL_Delay，此时中断是开着的，不会干扰时序。 */
void ws2812_self_test(void)
{
    if (!ws_ok) { return; }

    last_valid = 0;                       /* 清掉去重，保证每一段都真发出去 */

    ws2812_fill(255,   0,   0); HAL_Delay(350);
    ws2812_fill(  0, 255,   0); HAL_Delay(350);
    ws2812_fill(  0,   0, 255); HAL_Delay(350);
    ws2812_fill(255, 255, 255); HAL_Delay(350);
    ws2812_off();

    last_valid = 0;                       /* 主循环第一帧务必重发，别被去重吞掉 */
}
