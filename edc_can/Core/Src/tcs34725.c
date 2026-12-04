/**
  ******************************************************************************
  * @file    tcs34725.c
  * @brief   TCS34725 颜色识别驱动 + 判色
  * @note    底层库：HAL（CubeMX）。若工程用的是标准库 SPL，
  *          只需替换 tcs_write / tcs_read / tcs_read_rgbc 三处底层调用，
  *          上层 tcs_init / color_classify 完全不用改。
  ******************************************************************************
  */

#include "tcs34725.h"
#include <math.h>

/* ============================ 寄存器 ============================ */

#define TCS_CMD             0x80    /* 命令位：每字节寄存器地址都要或上 */
#define TCS_CMD_BURST       0xA0    /* 命令位 + 地址自增，用于连续读 8 字节 */

#define TCS_REG_ENABLE      0x00
#define TCS_REG_ATIME       0x01
#define TCS_REG_CONTROL     0x0F
#define TCS_REG_ID          0x12
#define TCS_REG_STATUS      0x13
#define TCS_REG_CDATAL      0x14
#define TCS_REG_GDATAL      0x18

/* ENABLE 寄存器位 */
#define TCS_EN_PON          0x01    /* 上电 */
#define TCS_EN_AEN          0x02    /* ADC 使能 */

/* CONTROL 寄存器：增益 */
#define TCS_GAIN_1X         0x00
#define TCS_GAIN_4X         0x01
#define TCS_GAIN_16X        0x02
#define TCS_GAIN_60X        0x03

/* 积分时间：(256 - ATIME) * 2.4ms
 * 0xD6 -> 42 * 2.4 ≈ 100.8ms，约 10Hz。
 * 实测 4x/50ms 时白纸 5cm 只有几百、黑纸几十，光严重不足，所以：
 *   增益 4x -> 16x（4 倍）  ×  积分 50ms -> 101ms（2 倍）  = 约 8 倍
 * 如果近距离（1~2cm）出现 C 顶到 65535，说明饱和了，把增益退回 4x 或
 * 积分时间改回 0xEB。反过来还嫌暗就上 60x 或 ATIME=0xC0(154ms)。 */
#define TCS_ATIME_VAL       0xD6
#define TCS_ATIME_WAIT_MS   110
#define TCS_AGAIN_VAL       TCS_GAIN_16X

/* 芯片 ID：TCS34725 = 0x44，TCS34727 = 0x4D */
#define TCS_ID_34725        0x44
#define TCS_ID_34727        0x4D

/* ============================ 软件 I2C ============================
 * 为什么需要它：STM32F1 的复用功能脚（AF 模式）**没有内部上拉**，
 * 一旦模块没焊 I2C 上拉电阻，硬件 I2C 就永远把线拉不高，通信必然失败。
 * 这里把 PB6/PB7 当普通 IO 用：
 *   输出低 → 开漏输出（0x6）
 *   释放   → 输入 + 内部上拉（0x8，且 ODR=1），靠 40k 把线拉高
 * 速度只有几十 kHz，对 TCS34725 完全够用。
 * ================================================================ */

#define SI2C_CLK        GPIO_PIN_6
#define SI2C_DAT        GPIO_PIN_7

static uint8_t tcs_is_soft = 0;

void tcs_set_soft(uint8_t on)
{
    tcs_is_soft = on;
}

uint8_t tcs_soft_active(void)
{
    return tcs_is_soft;
}

/* 半位延时：72MHz 下约 4~6us，对应 ~50kHz，给 40k 上拉留足上升时间 */
static void si2c_delay(void)
{
    volatile uint32_t i;
    for (i = 0; i < 60; i++) {
    }
}

/* PB6 用 CRL 的 bit24~27，PB7 用 bit28~31
 * 0x6 = 开漏输出 2MHz；0x8 = 输入（配合 ODR=1 即上拉） */
static void line_low(uint16_t pin)
{
    if (pin == SI2C_CLK) {
        GPIOB->CRL = (GPIOB->CRL & ~(0xFu << 24)) | (0x6u << 24);
    } else {
        GPIOB->CRL = (GPIOB->CRL & ~(0xFu << 28)) | (0x6u << 28);
    }
    GPIOB->BRR = pin;
}

static void line_release(uint16_t pin)
{
    GPIOB->BSRR = pin;                  /* ODR=1：开漏松手，同时选中"上拉" */
    if (pin == SI2C_CLK) {
        GPIOB->CRL = (GPIOB->CRL & ~(0xFu << 24)) | (0x8u << 24);
    } else {
        GPIOB->CRL = (GPIOB->CRL & ~(0xFu << 28)) | (0x8u << 28);
    }
}

#define SCL_LOW()       line_low(SI2C_CLK)
#define SCL_HIGH()      line_release(SI2C_CLK)
#define SDA_LOW()       line_low(SI2C_DAT)
#define SDA_HIGH()      line_release(SI2C_DAT)
#define SDA_READ()      ((GPIOB->IDR & SI2C_DAT) ? 1 : 0)

static void si2c_start(void)
{
    SDA_HIGH(); SCL_HIGH(); si2c_delay();
    SDA_LOW();  si2c_delay();
    SCL_LOW();  si2c_delay();
}

static void si2c_stop(void)
{
    SDA_LOW();  si2c_delay();
    SCL_HIGH(); si2c_delay();
    SDA_HIGH(); si2c_delay();
}

/* 返回 0 表示从机给了 ACK */
static uint8_t si2c_write_byte(uint8_t val)
{
    uint8_t i, nack;

    for (i = 0; i < 8; i++) {
        if (val & 0x80u) {
            SDA_HIGH();
        } else {
            SDA_LOW();
        }
        val <<= 1;
        si2c_delay();
        SCL_HIGH(); si2c_delay();
        SCL_LOW();  si2c_delay();
    }

    SDA_HIGH();                     /* 放开 SDA，等从机拉低给出 ACK */
    si2c_delay();
    SCL_HIGH(); si2c_delay();
    nack = SDA_READ();              /* 0 = ACK，1 = NACK */
    SCL_LOW();  si2c_delay();

    return nack;
}

static uint8_t si2c_read_byte(uint8_t send_ack)
{
    uint8_t i, val = 0;

    SDA_HIGH();
    for (i = 0; i < 8; i++) {
        si2c_delay();
        SCL_HIGH(); si2c_delay();
        val = (uint8_t)((val << 1) | SDA_READ());
        SCL_LOW();  si2c_delay();
    }

    if (send_ack) {
        SDA_LOW();                  /* ACK：把 SDA 拉低 */
    } else {
        SDA_HIGH();                 /* NACK */
    }
    si2c_delay();
    SCL_HIGH(); si2c_delay();
    SCL_LOW();  si2c_delay();
    SDA_HIGH();

    return val;
}

uint8_t tcs_soft_probe(uint8_t addr7)
{
    uint8_t nack;

    si2c_start();
    nack = si2c_write_byte((uint8_t)(addr7 << 1));
    si2c_stop();

    return (nack == 0) ? 1 : 0;
}

/* 写一个寄存器（cmd 已含命令位） */
static uint8_t si2c_write_cmd(uint8_t cmd, uint8_t val)
{
    uint8_t err;

    si2c_start();
    err  = si2c_write_byte(TCS_I2C_ADDR);
    err |= si2c_write_byte(cmd);
    err |= si2c_write_byte(val);
    si2c_stop();

    return err ? 1 : 0;
}

/* 从 cmd 开始连续读 n 字节（cmd 已含命令位 / 自增位） */
static uint8_t si2c_read_cmd(uint8_t cmd, uint8_t *buf, uint8_t n)
{
    uint8_t i, err;

    si2c_start();
    err = si2c_write_byte(TCS_I2C_ADDR);
    if (!err) {
        err = si2c_write_byte(cmd);
    }
    if (err) {
        si2c_stop();
        return 1;
    }

    si2c_start();                                   /* 重复起始 */
    err = si2c_write_byte((uint8_t)(TCS_I2C_ADDR | 1));
    if (err) {
        si2c_stop();
        return 1;
    }

    for (i = 0; i < n; i++) {
        buf[i] = si2c_read_byte((uint8_t)(i + 1 < n));
    }
    si2c_stop();

    return 0;
}

/* ============================ 总线选择 ============================ */
/* 默认 I2C1(PB6/PB7)。若扫描发现 0x29 实际挂在别的总线上（比如和 OLED
 * 共用 I2C2），由上层调用 tcs_set_bus() 切过去，判色逻辑完全不受影响。 */
static I2C_HandleTypeDef *tcs_bus = &TCS_I2C_HANDLE;

void tcs_set_bus(I2C_HandleTypeDef *hi2c)
{
    if (hi2c != 0) {
        tcs_bus = hi2c;
    }
}

I2C_HandleTypeDef *tcs_get_bus(void)
{
    return tcs_bus;
}

/* ============================ 底层读写 ============================ */

static uint8_t tcs_write(uint8_t reg, uint8_t val)
{
    if (tcs_is_soft) {
        return si2c_write_cmd((uint8_t)(TCS_CMD | reg), val);
    }
    if (HAL_I2C_Mem_Write(tcs_bus, TCS_I2C_ADDR, (uint16_t)(TCS_CMD | reg),
                          I2C_MEMADD_SIZE_8BIT, &val, 1, TCS_I2C_TIMEOUT) != HAL_OK) {
        return 1;
    }
    return 0;
}

static uint8_t tcs_read(uint8_t reg, uint8_t *val)
{
    if (tcs_is_soft) {
        return si2c_read_cmd((uint8_t)(TCS_CMD | reg), val, 1);
    }
    if (HAL_I2C_Mem_Read(tcs_bus, TCS_I2C_ADDR, (uint16_t)(TCS_CMD | reg),
                         I2C_MEMADD_SIZE_8BIT, val, 1, TCS_I2C_TIMEOUT) != HAL_OK) {
        return 1;
    }
    return 0;
}

/* ============================ 初始化 ============================ */

uint8_t tcs_init(void)
{
    uint8_t id = 0;

    TCS_LED_ON();                       /* 上电即点亮补光（本板高电平点亮） */

    if (tcs_read(TCS_REG_ID, &id) != 0) {
        return 2;                       /* I2C 无响应：查 SCL/SDA、上拉、3V3 供电 */
    }
    if (id != TCS_ID_34725 && id != TCS_ID_34727) {
        return 3;                       /* 读到的不是这颗芯片 */
    }

    tcs_write(TCS_REG_ENABLE,  0x00);                    /* 先全部关掉 */
    tcs_write(TCS_REG_ATIME,   TCS_ATIME_VAL);           /* 积分时间 */
    tcs_write(TCS_REG_CONTROL, TCS_AGAIN_VAL);           /* 增益 */
    tcs_write(TCS_REG_ENABLE,  TCS_EN_PON);              /* 上电，等振荡器稳定 */
    HAL_Delay(3);
    tcs_write(TCS_REG_ENABLE,  TCS_EN_PON | TCS_EN_AEN); /* 开 ADC */

    HAL_Delay(TCS_ATIME_WAIT_MS);       /* 等第一次积分完成，否则首帧是 0 */
    return 0;
}

/* ============================ 读数据 ============================ */

/* 读 len 字节，但实际传 len+1 字节，把最后那个字节丢掉。
 *
 * 为什么：F1 的 I2C 主机接收在末字节上会重复前一个字节，实测表现是
 * R 变 0x7878、B 变 0x4040 这种高低字节相同的假数据，而且"坏掉的永远是
 * 本次传输的最后一字节"。多读一个字节让它去坏掉，前 len 个就是准的。 */
static uint8_t tcs_read_regs(uint8_t reg, uint8_t *buf, uint8_t len)
{
    uint8_t tmp[9];
    uint8_t i;

    if (len >= sizeof tmp) { return 1; }

    if (tcs_is_soft) {
        if (si2c_read_cmd((uint8_t)(TCS_CMD_BURST | reg), tmp, (uint8_t)(len + 1)) != 0) {
            return 1;
        }
    } else if (HAL_I2C_Mem_Read(tcs_bus, TCS_I2C_ADDR,
                         (uint16_t)(TCS_CMD_BURST | reg),
                         I2C_MEMADD_SIZE_8BIT, tmp, (uint16_t)(len + 1),
                         TCS_I2C_TIMEOUT) != HAL_OK) {
        return 1;
    }

    for (i = 0; i < len; i++) { buf[i] = tmp[i]; }
    return 0;
}

uint8_t tcs_read_rgbc(uint16_t *r, uint16_t *g, uint16_t *b, uint16_t *c)
{
    uint8_t buf[8];
    uint8_t try, try2;

    for (try = 0; try < 3; try++) {
        if (tcs_read_regs(TCS_REG_CDATAL, buf, 4) != 0) { g_tcs_err = 1; return 1; }
        if (tcs_read_regs(TCS_REG_GDATAL, buf + 4, 4) != 0) { g_tcs_err = 1; return 1; }

        for (try2 = 0; try2 < 8; try2++) { g_tcs_buf[try2] = buf[try2]; }

        *c = (uint16_t)(((uint16_t)buf[1] << 8) | buf[0]);
        *r = (uint16_t)(((uint16_t)buf[3] << 8) | buf[2]);
        *g = (uint16_t)(((uint16_t)buf[5] << 8) | buf[4]);
        *b = (uint16_t)(((uint16_t)buf[7] << 8) | buf[6]);

        /* 合理性检查：C 是 R+G+B 的综合，单通道不可能超过它 */
        if (*r <= *c && *g <= *c && *b <= *c) {
            g_tcs_err = 0;
            return 0;
        }
        g_tcs_err = 2;
    }
    return 1;                           /* 连读三次都不合理，交给上层报错 */
}

/* 补光 LED 的"点亮"电平。
 * 实测这颗模块是**高电平点亮**：PB15 拉高后 C 从 1423 升到 1582（约 +10%），
 * 而 PB15 两次变高正好对应肉眼看到的"闪两下"。默认按高有效。
 * 注意：不要用 C 值自动判极性——LED 的光只有一小部分散射回传感器视野，
 * 差异不到 1%，会被环境光波动淹没，必然判错。 */
uint8_t g_led_on_level = 1;

/* 最近一次读数据的失败原因：0=正常 1=I2C 传输失败 2=数据不合理(单通道>C) */
uint8_t g_tcs_err = 0;
/* 最近一次读到的原始 8 字节，便于排查是哪个通道错 */
uint8_t g_tcs_buf[8] = {0};

void tcs_led_level(uint8_t level)
{
    HAL_GPIO_WritePin(TCS_LED_PORT, TCS_LED_PIN, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void tcs_led(uint8_t on)
{
    tcs_led_level(on ? g_led_on_level : (uint8_t)(!g_led_on_level));
}

uint8_t tcs_is_saturated(uint16_t r, uint16_t g, uint16_t b, uint16_t c)
{
    return (r == 0xFFFF || g == 0xFFFF || b == 0xFFFF || c == 0xFFFF) ? 1 : 0;
}

/* ============================ 判色 ============================ */
/* 以下逻辑与原程序一致，仅最后一行的 return UNKNOWN 为新增（原代码落空）。 */

/* 把原始 RGBC 换算成白平衡后的归一化比例，保证 rn+gn+bn = 1。
 * 判色和屏幕显示共用这一个函数，避免两处算法不一致。 */
void color_ratio(uint16_t red, uint16_t green, uint16_t blue,
                 float *rn, float *gn, float *bn)
{
    float R = (float)red   * COLOR_WB_R;
    float G = (float)green * COLOR_WB_G;
    float B = (float)blue  * COLOR_WB_B;
    float s = R + G + B;

    if (s < 1e-6f) {
        *rn = 0.0f;
        *gn = 0.0f;
        *bn = 0.0f;
        return;
    }
    *rn = R / s;
    *gn = G / s;
    *bn = B / s;
}

ColorID color_classify(uint16_t red, uint16_t green, uint16_t blue, uint16_t clear)
{
    float r_n, g_n, b_n;

    if (clear == 0) {                   /* 防除零，结论与下面的黑色分支一致 */
        return BLACK;
    }

    /* 第一段黑：光强极低，无条件判黑 */
    if (clear < COLOR_BLACK_HARD) {
        return BLACK;
    }

    /* 白平衡 + 归一化：白纸落在 (1/3, 1/3, 1/3) */
    color_ratio(red, green, blue, &r_n, &g_n, &b_n);

    /* 第二段黑：暗区里只有"中性"的才算黑。
     * 深色卡纸（红/蓝）虽然 C 也低，但某个通道会明显压过其余两个。 */
    if (clear < COLOR_BLACK_SOFT) {
        float hi = r_n, lo = r_n;
        if (g_n > hi) { hi = g_n; }
        if (b_n > hi) { hi = b_n; }
        if (g_n < lo) { lo = g_n; }
        if (b_n < lo) { lo = b_n; }
        if ((hi - lo) < COLOR_DARK_SAT_MIN) {
            return BLACK;
        }
    }

    /* 白色：三者接近 */
    if (fabsf(r_n - g_n) < COLOR_WHITE_TOL && fabsf(g_n - b_n) < COLOR_WHITE_TOL) {
        return WHITE;
    }

    /* 红色：r_n 最大，并且明显大于 g、b
     * 前半句的比较已被后半句隐含，但保留原写法，便于对照你最初的代码 */
    if (r_n > g_n && r_n > b_n &&
        (r_n - g_n) > COLOR_DOMINANT_GAP && (r_n - b_n) > COLOR_DOMINANT_GAP) {
        return RED;
    }

    /* 绿色 */
    if (g_n > r_n && g_n > b_n &&
        (g_n - r_n) > COLOR_DOMINANT_GAP && (g_n - b_n) > COLOR_DOMINANT_GAP) {
        return GREEN;
    }

    /* 蓝色 */
    if (b_n > r_n && b_n > g_n &&
        (b_n - r_n) > COLOR_DOMINANT_GAP && (b_n - g_n) > COLOR_DOMINANT_GAP) {
        return BLUE;
    }

    /* 兜底：橙色 / 黄色 / 粉色 / 浅紫等落在这里。
     * 原代码此处直接落空，属未定义行为，必须返回一个确定值。 */
    return UNKNOWN;
}

/* ============================ 时间滤波 ============================
 * 两级：
 *   1) 5 帧滑动窗口中值 —— 滤掉单帧跳变（反光、手影、一次误读）
 *   2) 连续 3 帧判色结果相同 —— 滤掉边界上来回翻
 * 中值按通道分别取，再拿"中值帧"去判色，比"先判色再投票"更能抵御
 * 单通道噪声，因为中值是在物理量上做的。
 * ================================================================ */

static uint16_t cf_win[COLOR_FILTER_WIN][4];   /* [帧][R,G,B,C] */
static uint8_t  cf_fill;                        /* 已填入帧数，最多 WIN */
static uint8_t  cf_pos;                         /* 下一个写入位置 */
static ColorID  cf_cand   = UNKNOWN;            /* 瞬时判色结果 */
static ColorID  cf_stable = UNKNOWN;            /* 已确认、对外输出的结果 */
static uint8_t  cf_streak;                      /* cand 连续出现的次数 */

void color_filter_reset(void)
{
    cf_fill   = 0;
    cf_pos    = 0;
    cf_cand   = UNKNOWN;
    cf_stable = UNKNOWN;
    cf_streak = 0;
}

ColorID color_filter_candidate(void)
{
    return cf_cand;
}

/* 插入排序求中值。n 很小（≤5），开销可以忽略。 */
static uint16_t median_u16(uint16_t *v, uint8_t n)
{
    uint8_t  i, j;
    uint16_t t;

    for (i = 1; i < n; i++) {
        t = v[i];
        j = i;
        while (j > 0 && v[j - 1] > t) {
            v[j] = v[j - 1];
            j--;
        }
        v[j] = t;
    }
    return v[n / 2];
}

ColorID color_filter_update(uint16_t *r, uint16_t *g, uint16_t *b, uint16_t *c)
{
    uint16_t tmp[COLOR_FILTER_WIN];
    uint16_t mr, mg, mb, mc;
    uint8_t  i, n;
    ColorID  cand;

    cf_win[cf_pos][0] = *r;
    cf_win[cf_pos][1] = *g;
    cf_win[cf_pos][2] = *b;
    cf_win[cf_pos][3] = *c;

    cf_pos++;
    if (cf_pos >= COLOR_FILTER_WIN) { cf_pos = 0; }
    if (cf_fill < COLOR_FILTER_WIN) { cf_fill++; }
    n = cf_fill;

    /* 窗口没满时数据只占用 0..n-1（cf_pos 尚未绕过一圈） */
    for (i = 0; i < n; i++) { tmp[i] = cf_win[i][0]; }
    mr = median_u16(tmp, n);
    for (i = 0; i < n; i++) { tmp[i] = cf_win[i][1]; }
    mg = median_u16(tmp, n);
    for (i = 0; i < n; i++) { tmp[i] = cf_win[i][2]; }
    mb = median_u16(tmp, n);
    for (i = 0; i < n; i++) { tmp[i] = cf_win[i][3]; }
    mc = median_u16(tmp, n);

    cand = color_classify(mr, mg, mb, mc);

    if (cand == cf_cand) {
        if (cf_streak < 255) { cf_streak++; }
    } else {
        cf_cand   = cand;
        cf_streak = 1;
    }
    if (cf_streak >= COLOR_FILTER_HOLD) {
        cf_stable = cand;
    }

    /* 把中值回写给调用者：屏上显示的就是参与判定的那一帧，不会自相矛盾 */
    *r = mr;
    *g = mg;
    *b = mb;
    *c = mc;

    return cf_stable;
}

/* ============================ 组合调用 ============================ */

uint8_t tcs_classify(ColorID *out)
{
    uint16_t r, g, b, c;

    if (tcs_read_rgbc(&r, &g, &b, &c) != 0) {
        if (out) {
            *out = UNKNOWN;
        }
        return 1;
    }

    if (out) {
        *out = color_classify(r, g, b, c);
    }
    return 0;
}
