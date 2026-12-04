/**
  ******************************************************************************
  * @file    tcs34725.h
  * @brief   TCS34725 颜色识别（引脚映射 + 驱动 + 判色）
  * @note    依据 2026-12-01 引脚分配记录
  ******************************************************************************
  * 引脚分配
  * ---------------------------------------------------------------------------
  * 信号        STM32 引脚    配置方式                        说明
  * SCL         PB6           CubeMX: I2C1_SCL（复用开漏）     硬件 I2C1
  * SDA         PB7           CubeMX: I2C1_SDA（复用开漏）     硬件 I2C1
  * INT         PB14          CubeMX: GPIO_Input（上拉）       本驱动用轮询，仅占位
  * LED         PB15          CubeMX: GPIO_Output（推挽，初始低）高电平点亮补光
  * VCC         3V3           —                               不要接 5V
  * GND         GND           —                               所有模块共地
  *
  * 从机地址 0x29（7 位），HAL 使用 8 位地址，故为 0x29 << 1。
  * 注意：SCL/SDA 的引脚模式由 CubeMX（或 MX_I2C1_Init）配置，代码里不要手工
  *       改 GPIO 模式，否则会破坏 I2C1 的复用配置。
  ******************************************************************************
  */

#ifndef __TCS34725_H__
#define __TCS34725_H__

#include "main.h"
#include <stdint.h>

/* ============================ 引脚映射 ============================ */

/* I2C1 句柄定义在 main.c（CubeMX 生成），此处仅作跨文件引用 */
extern I2C_HandleTypeDef hi2c1;

#define TCS_I2C_HANDLE      hi2c1
#define TCS_I2C_ADDR        (0x29 << 1)     /* 7 位地址 0x29，左移成 8 位 */
#define TCS_I2C_TIMEOUT     10              /* ms */

/* 补光 LED：PB15，**高电平点亮**。
 * 依据：2026-12-02 实测，PB15 拉高后 C 从 1423 升到 1582。
 * 注意这两个宏是直接写电平的捷径，不跟随 g_led_on_level；
 * 换模块后若极性变了，这里和 tcs34725.c 里的 g_led_on_level 要一起改。 */
#define TCS_LED_PORT        GPIOB
#define TCS_LED_PIN         GPIO_PIN_15
#define TCS_LED_ON()        HAL_GPIO_WritePin(TCS_LED_PORT, TCS_LED_PIN, GPIO_PIN_SET)
#define TCS_LED_OFF()       HAL_GPIO_WritePin(TCS_LED_PORT, TCS_LED_PIN, GPIO_PIN_RESET)

/* 中断脚：PB14，本驱动用轮询，只做定义备用（未接也可正常工作） */
#define TCS_INT_PORT        GPIOB
#define TCS_INT_PIN         GPIO_PIN_14
#define TCS_INT_READ()      HAL_GPIO_ReadPin(TCS_INT_PORT, TCS_INT_PIN)

/* ============================ 判色参数 ============================ */

/* ---------- 白平衡系数（2026-12-02 实测标定） ----------
 * 标定条件：16x 增益 / ATIME=0xD6(101ms)，白纸距传感器 5cm，PB15 补光常亮。
 * 实测白纸 R=1020 G=1190 B=1005 C=3300  ->  原始归一化 (0.309, 0.361, 0.305)
 * 三通道响应天生不相等，G 高、B 低，必须先把它们拉平，否则白色判据永远过不了。
 * 乘以 1/该通道值后，白纸归一化变成精确的 (1/3, 1/3, 1/3)。
 * 换模块 / 换补光 / 换工作距离都要重新标定这三个数。 */
#define COLOR_WB_R              (1.0f / 1020.0f)
#define COLOR_WB_G              (1.0f / 1190.0f)
#define COLOR_WB_B              (1.0f / 1005.0f)

/* ---------- 黑色判定：分两段，光靠亮度不够 ----------
 * 实测（16x / 101ms / 5cm / PB15 补光）：
 *   白纸 C≈3300  最大单通道 1190
 *   红纸 C≈800   最大单通道  561   ← 深色卡纸本身就压得很低
 *   黑纸 C≈430   最大单通道  162
 * 红纸和黑纸的 C 只差 1.9 倍，光看亮度会互相踩。但两者饱和度完全不同：
 *   黑纸归一化 0.390/0.285/0.325 -> 最大差 0.105（中性）
 *   红纸归一化 0.626/0.181/0.194 -> 最大差 0.445（强饱和）
 * 所以：C 低于 HARD 一律是黑；C 在 HARD~SOFT 之间时看饱和度，
 * 中性才判黑，强饱和的按彩色继续往下走。 */
#define COLOR_BLACK_HARD        350     /* 低于此值无条件判黑 */
#define COLOR_BLACK_SOFT        900     /* 低于此值进入"暗区"，需再看饱和度 */
#define COLOR_DARK_SAT_MIN      0.25f   /* 暗区里最大通道差小于此值 => 黑 */

/* 白色判定：三通道归一化值两两之差上限 */
#define COLOR_WHITE_TOL         0.05f

/* 彩色判定：某通道领先其余两通道的最小差值。
 * 实测最大通道差：白纸 ~0.00，黑纸 0.105，绿纸 0.120，红纸 0.35~0.44。
 * 原来按"理论"取 0.15，实际这张绿纸只有 0.120，直接被判 UNKNOWN。
 * 取 0.08：能容纳偏淡的颜色，同时白纸仍是 0.00、离得很远。
 * 如果你用的是饱和的标准色卡，可以调回 0.12~0.15 提高抗干扰。 */
#define COLOR_DOMINANT_GAP      0.08f

/* 把原始 RGBC 换算成白平衡后的归一化比例（判色和屏幕显示共用，保证一致） */
void color_ratio(uint16_t red, uint16_t green, uint16_t blue,
                 float *rn, float *gn, float *bn);

/* ---------------- 时间滤波 ----------------
 * 宽度 3 的中值 + 连续 2 帧结果一致才输出。
 * 中值先干掉偶发跳变（手抖、闪光、单帧误判），一致性再挡住"来回翻"。
 * 代价：换目标后要 2~3 帧才给出新结果，帧周期 200 ms 时约 0.4~0.6 秒。
 * 注意：早期参数是 5 帧 / 3 帧，换卡延迟太大（约 1 s），已改小。 */
#define COLOR_FILTER_WIN        3
#define COLOR_FILTER_HOLD       2

/* ============================ 颜色枚举 ============================ */

/* 若你的工程里已经定义过颜色枚举，删除本段，改为 include 你自己的头文件。
 * 注意 BLACK/WHITE/RED/GREEN/BLUE 是比较常见的宏名，可能与其他库冲突。 */
typedef enum {
    BLACK = 0,
    WHITE,
    RED,
    GREEN,
    BLUE,
    UNKNOWN         /* 落到判定树之外时的兜底值（橙/黄/粉/浅紫等） */
} ColorID;

/* ============================ 接口 ============================ */

/* 传入一帧原始值，函数内部会把它们**替换成 5 帧中值**，返回稳定后的颜色。
 * 想在屏上显示"当前帧"，就传局部变量进来，传完读回去即可。 */
ColorID color_filter_update(uint16_t *r, uint16_t *g, uint16_t *b, uint16_t *c);

/* 清空滤波状态（换场景 / 重新标定时用） */
void color_filter_reset(void);

/* 当前瞬时判色结果（未经一致性确认），调试观察用 */
ColorID color_filter_candidate(void);


/* 返回值：0 成功，非 0 失败（2 = I2C 无响应，3 = 芯片 ID 不符） */
uint8_t tcs_init(void);

/* 切换所在总线：默认 I2C1，若实测发现模块接在 I2C2 上就传 &hi2c2 */
void tcs_set_bus(I2C_HandleTypeDef *hi2c);

/* 查询当前总线句柄 */
I2C_HandleTypeDef *tcs_get_bus(void);

/* ---------------- 软件 I2C 模式（应急用） ----------------
 * 适用场景：模块上没有焊 I2C 上拉电阻。此时硬件 I2C 的复用开漏脚
 * 永远拉不高总线（F1 的 AF 模式没有内部上拉），但把 PB6/PB7 当普通
 * 输入开上拉、用位翻转模拟时序就能通信，代价是速度只有几十 kHz。
 * 打开前必须先 HAL_I2C_DeInit(&hi2c1)，把引脚从 I2C1 手里放出来。 */
void    tcs_set_soft(uint8_t on);
uint8_t tcs_soft_active(void);
uint8_t tcs_soft_probe(uint8_t addr7);      /* 发地址，1 = 收到 ACK */

/* 读取一次 RGBC 原始值，返回 0 成功 */
uint8_t tcs_read_rgbc(uint16_t *r, uint16_t *g, uint16_t *b, uint16_t *c);

/* 最近一次读的失败原因：0=正常 1=I2C 传输失败 2=数据不合理 */
extern uint8_t g_tcs_err;
/* 最近一次读到的原始 8 字节（C_L,C_H,R_L,R_H,G_L,G_H,B_L,B_H） */
extern uint8_t g_tcs_buf[8];

/* 补光 LED 开关：on 非 0 点亮 */
void tcs_led(uint8_t on);

/* 直接写电平：level=1 输出高，level=0 输出低。
 * 用于上电时自检模块的 LED 到底是高有效还是低有效。 */
void tcs_led_level(uint8_t level);

/* "点亮"对应的电平：0 = 低电平点亮，1 = 高电平点亮（本板实测为 1）。
 * tcs_led() 跟着它走；改极性时它和上面的 TCS_LED_ON/OFF 两个宏要一起改。 */
extern uint8_t g_led_on_level;

/* 判断是否饱和（任一通道到 0xFFFF，此时比例会失真，应减小增益或缩短积分时间） */
uint8_t tcs_is_saturated(uint16_t r, uint16_t g, uint16_t b, uint16_t c);

/* 判色主函数：输入 RGBC 原始值，输出颜色 */
ColorID color_classify(uint16_t red, uint16_t green, uint16_t blue, uint16_t clear);

/* 一步到位：读一次 + 判色，返回 0 表示 I2C 读取成功 */
uint8_t tcs_classify(ColorID *out);

#endif /* __TCS34725_H__ */
