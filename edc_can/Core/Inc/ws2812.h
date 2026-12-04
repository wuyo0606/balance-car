/**
  * @file    ws2812.h
  * @brief   WS2812B 灯带驱动（PB9，单总线，DWT 精确定时）
  *
  * 接线（按引脚记录表）：
  *   灯带 5V   -> 5V      （不要接 3V3，亮度会明显不足且颜色偏）
  *   灯带 GND  -> GND     （必须与主板共地，否则数据全乱）
  *   灯带 DIN  -> PB9     （看灯带上箭头的方向：箭头指向远离 MCU 的一端）
  *
  * ⚠ PB9 与 OLED 的软件 I2C 备用通道（PB8/PB9）冲突。
  *   必须在本工程里 OLED_Init() 之后再调用 ws2812_init()，
  *   由后者把 PB9 重新配置成推挽输出。屏走硬件 I2C2 时没有任何影响。
  *
  * ⚠ 5V 灯带用 3.3V 数据电平属于"超规格但通常能用"：
  *   WS2812B 的 VIH 标称 0.7*VDD = 3.5V，3.3V 略低。
  *   如果出现闪烁、颜色错位、只有前几颗亮，在 5V 上串一只 1N4148
  *   （VDD 降到约 4.3V，VIH 降到 3.0V）即可，不必上电平转换芯片。
  */
#ifndef __WS2812_H
#define __WS2812_H

#include <stdint.h>

/* 发送的灯珠数。发多了没关系：多余的数据会从链尾移出，
 * 不会影响前面灯珠。所以按常见灯带的最大长度给一个够用的值即可。 */
#ifndef WS2812_NUM
#define WS2812_NUM      30
#endif

/* 全局亮度上限（0~255）。30 颗全白在这个值下约 0.5A，
 * 用 USB 供电时建议不超过 60；独立 5V 电源可以拉到 150 以上。 */
#ifndef WS2812_BRIGHT
#define WS2812_BRIGHT   80
#endif

/* 初始化 PB9 并关灯。若 PB9 被 OLED 软 I2C 占用，请在 main 里跳过本函数。 */
void ws2812_init(void);

/* 整条灯带显示同一颜色，自动按 WS2812_BRIGHT 缩放 */
void ws2812_fill(uint8_t r, uint8_t g, uint8_t b);

/* 全灭 */
void ws2812_off(void);

/* 开机自检：红->绿->蓝->白各 350ms 后熄灭，用于分离"驱动坏"还是"判色错" */
void ws2812_self_test(void);

/* 重新把 PB9 配置成推挽输出。总线诊断（probe_pair 测 PB8/PB9）会把它
 * 改成输入，必须在诊断结束后调一次，否则灯带收不到数据、卡住不动。 */
void ws2812_reclaim(void);

/* 1 = 已初始化可用，0 = 未初始化（调用 fill 会直接返回） */
uint8_t ws2812_ready(void);

#endif /* __WS2812_H */
