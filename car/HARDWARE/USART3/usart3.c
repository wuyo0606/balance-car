#include "usart3.h"
#include <string.h>

/* ============================================================
 * Bluetooth layer only.
 * UART3: 9600 8N1, JDY-31.
 * Protocol follows the Day31 tuning console:
 *   P<kp> D<kd> I<ki> T<target> W<speed> U<turn>
 *   S1/S0  Z  X  R  E1/E0  ?
 * Telemetry:
 *   A=<angle>,G=<gyro>,P=<pwm>,R=<run>,V=<speed>
 * Parameter report:
 *   KP=.. KD=.. I=.. T=..
 * The original single-byte remote codes 00/01/03/05/07 are kept.
 * ============================================================ */

#define BT_RX_SIZE 64
#define BT_TX_SIZE 512

extern float Vertical_Kp, Vertical_Kd, Med_Angle;
extern float Velocity_Kp, Velocity_Ki;
extern float Turn_Kd, Turn_Kp;
extern float Target_Speed, Turn_Speed;
extern int Vertical_out, Velocity_out, Turn_out;
extern int MOTO1, MOTO2;
extern int Encoder_Left, Encoder_Right;
extern float Pitch;
extern short gyroy;
extern short gyroz;
extern char stop;

u8 Fore, Back, Left, Right;

static volatile u8 tx_buf[BT_TX_SIZE];
static volatile u16 tx_head, tx_tail;
static char rx_line[BT_RX_SIZE];
static u8 rx_len;
static u8 bt_run = 1;
static u8 bt_tele = 0;
static u16 bt_link_ticks = 0;   /* 主机每 2 s 发 E1，5 s 没心跳就停遥测 */
static volatile int32_t odom_left = 0;
static volatile int32_t odom_right = 0;
static volatile int32_t move_target = 0;  /* G<counts>: 0=不启用 */
static volatile u8 move_active = 0;
static volatile u16 move_ticks = 0;
static volatile u8  turn_active = 0;
static volatile u16 turn_ticks = 0;
static int32_t turn_start_left = 0, turn_start_right = 0;
static int32_t turn_target = 0;

/* 60cm 停车后的位置保持：记录停点，用很小的 P 修正拉回。 */
volatile u8 hold_active = 0;
volatile float hold_speed = 0.0f;
static int32_t hold_left = 0, hold_right = 0;

/* 连贯 1 状态机：0x13 一次启动整段动作。 */
static volatile u8  seq_active = 0;
static volatile u8  seq_kind = 1;   /* 1=连贯1, 2=原路返回 */
static volatile u8  seq_step = 0;
static volatile u16 seq_wait = 0;

/* 用户实测后指定转向停车计数：1850。 */
#define TURN_TARGET_80DEG 1830
#define TURN_TARGET_110DEG 2237   /* 1830 × 110/90 */

/* ---------- stall protection ---------- */
#define STALL_PWM     2500   /* PWM 超过约 35% 才认为在用力 */
#define STALL_SPEED      2   /* 左右编码器速度绝对值之和低于此值 */
#define STALL_TICKS    100   /* 约 1 s（控制中断约 100 Hz） */
#define STALL_CUT_TICKS 50   /* 约 0.5 s 断电冷却 */
#define STALL_RETRY      3   /* 连续 3 次后锁死 */

static u16 stallMs = 0;
static u16 stallCut = 0;
static u8  stallCnt = 0;
static u8  stallLock = 0;

static float saved_kp, saved_kd, saved_ki, saved_t;
static float saved_turn_kp, saved_turn_kd;
static float saved_speed, saved_turn;

static void apply_saved(void)
{
    if (bt_run)
    {
        Vertical_Kp = saved_kp;
        Vertical_Kd = saved_kd;
        Velocity_Ki = saved_ki;
        Med_Angle = saved_t;
        Turn_Kp = saved_turn_kp;
        Turn_Kd = saved_turn_kd;
        Target_Speed = saved_speed;
        Turn_Speed = saved_turn;
    }
    else
    {
        Vertical_Kp = 0.0f;
        Vertical_Kd = 0.0f;
        Velocity_Ki = 0.0f;
        Turn_Kp = 0.0f;
        Turn_Kd = 0.0f;
        Target_Speed = 0.0f;
        Turn_Speed = 0.0f;
    }
}

static void save_active(void)
{
    saved_kp = Vertical_Kp;
    saved_kd = Vertical_Kd;
    saved_ki = Velocity_Ki;
    saved_t = Med_Angle;
    saved_turn_kp = Turn_Kp;
    saved_turn_kd = Turn_Kd;
    saved_speed = Target_Speed;
    saved_turn = Turn_Speed;
}

/* ---------- non-blocking TX ---------- */
void USART3_Send_Data(char data)
{
    u16 next = (u16)((tx_head + 1) % BT_TX_SIZE);
    if (next == tx_tail) return;              /* drop on full, never block control */
    tx_buf[tx_head] = (u8)data;
    tx_head = next;
    USART_ITConfig(USART3, USART_IT_TXE, ENABLE);
}

void USART3_Send_String(char *String)
{
    while (*String) USART3_Send_Data(*String++);
}

static void tx_str(const char *s)
{
    while (*s) USART3_Send_Data(*s++);
}

/* ---------- fixed-point formatting (no printf in ISR) ---------- */
static char *fmt_i(char *p, int v)
{
    char tmp[12];
    u8 n = 0;
    if (v < 0) { *p++ = '-'; v = -v; }
    do { tmp[n++] = (char)('0' + (v % 10)); v /= 10; } while (v);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}

static char *fmt_f1(char *p, float v)
{
    int scaled;
    if (v < 0) { *p++ = '-'; v = -v; }
    scaled = (int)(v * 10.0f + 0.5f);
    p = fmt_i(p, scaled / 10);
    *p++ = '.';
    *p++ = (char)('0' + (scaled % 10));
    *p = 0;
    return p;
}

static char *fmt_f2(char *p, float v)
{
    int scaled;
    if (v < 0) { *p++ = '-'; v = -v; }
    scaled = (int)(v * 100.0f + 0.5f);
    p = fmt_i(p, scaled / 100);
    *p++ = '.';
    *p++ = (char)('0' + ((scaled / 10) % 10));
    *p++ = (char)('0' + (scaled % 10));
    *p = 0;
    return p;
}

static char *fmt_f4(char *p, float v)
{
    int scaled;
    if (v < 0) { *p++ = '-'; v = -v; }
    scaled = (int)(v * 10000.0f + 0.5f);
    p = fmt_i(p, scaled / 10000);
    *p++ = '.';
    *p++ = (char)('0' + ((scaled / 1000) % 10));
    *p++ = (char)('0' + ((scaled / 100) % 10));
    *p++ = (char)('0' + ((scaled / 10) % 10));
    *p++ = (char)('0' + (scaled % 10));
    *p = 0;
    return p;
}

static void send_report(void)
{
    char b[96];
    char *p = b;
    *p++='K'; *p++='P'; *p++='=';
    p = fmt_f1(p, saved_kp);
    *p++=' '; *p++='K'; *p++='D'; *p++='=';
    p = fmt_f2(p, saved_kd);
    *p++=' '; *p++='I'; *p++='=';
    p = fmt_f4(p, saved_ki);
    *p++=' '; *p++='T'; *p++='=';
    p = fmt_f1(p, saved_t);
    *p++='\r'; *p++='\n'; *p=0;
    tx_str(b);
}

static void send_telemetry(void)
{
    char b[96];
    char *p = b;
    int speed = (Encoder_Left + Encoder_Right) / 2;

    *p++='A'; *p++='=';
    p = fmt_f1(p, Pitch);
    *p++=','; *p++='G'; *p++='=';
    p = fmt_f1(p, (float)gyroy);
    *p++=','; *p++='P'; *p++='=';
    p = fmt_i(p, MOTO1);
    *p++=','; *p++='R'; *p++='=';
    p = fmt_i(p, bt_run ? 1 : 0);
    *p++=','; *p++='V'; *p++='=';
    p = fmt_i(p, speed);
    *p++=','; *p++='S'; *p++='=';
    p = fmt_i(p, stallLock ? 2 : (stallCut ? 1 : 0));
    *p++=','; *p++='O'; *p++='=';
    p = fmt_i(p, (int)(odom_left + odom_right));
    *p++='\r'; *p++='\n'; *p=0;
    tx_str(b);
}

/* ---------- command parser ---------- */
static float parse_num(const char *s)
{
    float v = 0.0f, div = 1.0f;
    int neg = 0, frac = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10.0f + (float)(*s - '0'); s++; }
    if (*s == '.')
    {
        s++;
        while (*s >= '0' && *s <= '9') { div *= 10.0f; v += (float)(*s - '0') / div; s++; }
    }
    (void)frac;
    return neg ? -v : v;
}

static void handle_line(char *s)
{
    while (*s == ' ') s++;
    if (!*s) return;

    switch (*s)
    {
        case 'P': saved_kp = parse_num(s + 1); if (bt_run) Vertical_Kp = saved_kp; send_report(); break;
        case 'D': saved_kd = parse_num(s + 1); if (bt_run) Vertical_Kd = saved_kd; send_report(); break;
        case 'I': saved_ki = parse_num(s + 1); if (bt_run) Velocity_Ki = saved_ki; send_report(); break;
        case 'T': saved_t = parse_num(s + 1);  if (bt_run) Med_Angle = saved_t;   send_report(); break;
        case 'S':
            if (s[1] == '0')
            {
                if (bt_run) save_active();
                saved_speed = 0.0f;   /* 停止时不能把旧速度留到下一次 S1 */
                saved_turn = 0.0f;
                bt_run = 0;
                move_active = 0;
                turn_active = 0;
                hold_active = 0;
                seq_active = 0;
                stop = 1;
                stallMs = 0;
                stallCut = 0;
                stallCnt = 0;
                stallLock = 0;
                Fore = Back = Left = Right = 0;
                apply_saved();
                send_report();
            }
            else if (s[1] == '1')
            {
                bt_run = 1;
                stallMs = 0;
                stallCut = 0;
                stallCnt = 0;
                stallLock = 0;
                apply_saved();
                send_report();
            }
            break;
        case 'Z':
            saved_t = Pitch;
            if (bt_run) Med_Angle = Pitch;
            send_report();
            break;
        case 'R':
            stop = 0;
            stallMs = 0;
            stallCut = 0;
            stallCnt = 0;
            stallLock = 0;
            bt_run = 1;
            apply_saved();
            break;
        case 'C':
            odom_left = 0;
            odom_right = 0;
            break;
        case 'E':
            if (s[1] == '1')
            {
                bt_tele = 1;
                bt_link_ticks = 500;      /* 约 5 s 心跳窗口 */
                send_telemetry();         /* 主机发 E1 立即回一帧 */
            }
            else
            {
                bt_tele = 0;
                bt_link_ticks = 0;
            }
            break;
        case '?':
            send_report();
            break;
        default:
            tx_str("ERR\r\n");
            break;
    }
}

static void start_turn(u8 left)
{
    Fore = Back = 0;
    Left = left ? 1 : 0;
    Right = left ? 0 : 1;
    Target_Speed = 0.0f;
    Turn_Speed = 0.0f;
    saved_speed = 0.0f;
    saved_turn = 0.0f;
    move_active = 0;
    stallMs = 0;
    stallCut = 0;
    stallCnt = 0;
    stallLock = 0;
    bt_run = 1;
    hold_active = 0;
    apply_saved();

    turn_start_left = odom_left;
    turn_start_right = odom_right;
    turn_target = TURN_TARGET_80DEG;
    turn_ticks = 0;
    turn_active = 1;
}

static void start_distance_fore(int32_t counts)
{
    odom_left = 0;
    odom_right = 0;
    move_target = counts;
    Fore = 1;
    Back = 0;
    Left = Right = 0;
    move_active = 1;
    move_ticks = 0;
    turn_active = 0;
    hold_active = 0;
    stallMs = 0;
    stallCut = 0;
    stallCnt = 0;
    stallLock = 0;
    saved_speed = 0.0f;
    saved_turn = 0.0f;
    bt_run = 1;
    apply_saved();
    Target_Speed = 0.0f;
    Turn_Speed = 0.0f;
}

static void start_distance_back(int32_t counts)
{
    odom_left = 0;
    odom_right = 0;
    move_target = counts;
    Fore = 0;
    Back = 1;
    Left = Right = 0;
    move_active = 1;
    move_ticks = 0;
    turn_active = 0;
    hold_active = 0;
    stallMs = 0;
    stallCut = 0;
    stallCnt = 0;
    stallLock = 0;
    saved_speed = 0.0f;
    saved_turn = 0.0f;
    bt_run = 1;
    apply_saved();
    Target_Speed = 0.0f;
    Turn_Speed = 0.0f;
}

static void start_sequence(u8 kind)
{
    seq_active = 1;
    seq_kind = kind;
    seq_step = 0;
    seq_wait = 0;
    Fore = Back = Left = Right = 0;
    move_active = 0;
    turn_active = 0;
    hold_active = 0;
    bt_run = 1;
    stallMs = 0;
    stallCut = 0;
    stallCnt = 0;
    stallLock = 0;
    saved_speed = 0.0f;
    saved_turn = 0.0f;
    apply_saved();
    Target_Speed = 0.0f;
    Turn_Speed = 0.0f;
}

static void seq_tick(void)
{
    if (!seq_active) return;

    if (seq_kind == 2)
    {
        /* 连贯 2：原路返回。倒序、后退、转向取反，间隔 0.2s。 */
        switch (seq_step)
        {
            case 0:  start_distance_fore(7000); seq_step = 1;  seq_wait = 0; break;
            case 1:  if (!move_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 2;  } } break;
            case 2:  start_turn(0);              seq_step = 3;  seq_wait = 0; break;
            case 3:  if (!turn_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 4;  } } break;
            case 4:  start_distance_fore(3500); seq_step = 5;  seq_wait = 0; break;
            case 5:  if (!move_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 6;  } } break;
            case 6:  start_turn(1);              seq_step = 7;  seq_wait = 0; break;
            case 7:  if (!turn_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 8;  } } break;
            case 8:  start_distance_fore(7000); seq_step = 9;  seq_wait = 0; break;
            case 9:  if (!move_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 10; } } break;
            case 10: start_turn(1);              seq_step = 11; seq_wait = 0; break;
            case 11: if (!turn_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 12; } } break;
            case 12: start_distance_fore(5833); seq_step = 13; seq_wait = 0; break;
            case 13: if (!move_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 14; } } break;
            case 14: start_turn(0);              seq_step = 15; seq_wait = 0; break;
            case 15: if (!turn_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 16; } } break;
            case 16: start_distance_fore(7000); seq_step = 17; seq_wait = 0; break;
            case 17: if (!move_active) seq_active = 0; break;
            default: seq_active = 0; break;
        }
        return;
    }

    /* 连贯 1：前进 60/30/60/30/60，间隔 0.2s。 */
    switch (seq_step)
    {
        case 0:  start_distance_back(7000); seq_step = 1;  seq_wait = 0; break;
        case 1:  if (!move_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 2;  } } break;
        case 2:  start_turn(1);              seq_step = 3;  seq_wait = 0; break;
        case 3:  if (!turn_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 4;  } } break;
        case 4:  start_distance_back(3500); seq_step = 5;  seq_wait = 0; break;
        case 5:  if (!move_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 6;  } } break;
        case 6:  start_turn(0);              seq_step = 7;  seq_wait = 0; break;
        case 7:  if (!turn_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 8;  } } break;
        case 8:  start_distance_back(7000); seq_step = 9;  seq_wait = 0; break;
        case 9:  if (!move_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 10; } } break;
        case 10: start_turn(0);              seq_step = 11; seq_wait = 0; break;
        case 11: if (!turn_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 12; } } break;
        case 12: start_distance_back(4083); seq_step = 13; seq_wait = 0; break;
        case 13: if (!move_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 14; } } break;
        case 14: start_turn(1); turn_target = TURN_TARGET_110DEG; seq_step = 15; seq_wait = 0; break;   /* 连贯1最后一次转 110° */
        case 15: if (!turn_active) { if (++seq_wait >= 20) { seq_wait = 0; seq_step = 16; } } break;
        case 16: start_distance_back(7000); seq_step = 17; seq_wait = 0; break;
        case 17: if (!move_active) seq_active = 0; break;
        default: seq_active = 0; break;
    }
}

static void handle_byte(u8 c)
{
    /* 0x13 = 连贯 1，0x14 = 连贯 2（原路返回）。 */
    if (c == 0x13 || c == 0x14)
    {
        rx_len = 0;
        start_sequence(c == 0x13 ? 1 : 2);
        return;
    }

    /* 0x11 = 左转 90°，0x12 = 右转 90°。
       绝对不能用 0x0A：它就是 '\n'，会让每条文本命令都触发转向。 */
    if (c == 0x11 || c == 0x12)
    {
        rx_len = 0;
        seq_active = 0;
        start_turn(c == 0x11);
        return;
    }

    /* 0x09 = 后退 60cm 距离模式，单字节，和方向键同一条快速路径。 */
    if (c == 0x09)
    {
        rx_len = 0;
        seq_active = 0;
        turn_active = 0;
        odom_left = 0;
        odom_right = 0;
        move_target = 7000;
        Fore = 1;
        Back = 0;
        Left = Right = 0;
        stallMs = 0;
        stallCut = 0;
        stallCnt = 0;
        stallLock = 0;
        saved_speed = 0.0f;
        saved_turn = 0.0f;
        bt_run = 1;
        move_active = 1;
        move_ticks = 0;
        apply_saved();
        Target_Speed = 0.0f;
        Turn_Speed = 0.0f;
        return;
    }

    /* 单字节遥控永远优先：即使前面有半截文本，也不能吞掉方向/停止。 */
    if (c == 0x00 || c == 0x01 || c == 0x03 || c == 0x05 || c == 0x07)
    {
        rx_len = 0;                       /* 丢弃未完成的文本行 */
        move_active = 0;
        turn_active = 0;
        hold_active = 0;
        seq_active = 0;
        if (c == 0x00) stop = 1;   /* 停车时清积分 */
        Fore = (c == 0x01);
        Back = (c == 0x05);
        Left = (c == 0x03);
        Right = (c == 0x07);
        if (c != 0x00 && !bt_run)         /* 方向键自动恢复运行 */
        {
            bt_run = 1;
            stallLock = 0;
            stallCut = 0;
            stallMs = 0;
            stallCnt = 0;
            apply_saved();
        }
        return;
    }
    if (c == '\r') return;
    if (c == '\n')
    {
        rx_line[rx_len] = 0;
        if (rx_len) handle_line(rx_line);
        rx_len = 0;
        return;
    }
    if (c >= 0x20 && c <= 0x7e && rx_len < (BT_RX_SIZE - 1))
    {
        rx_line[rx_len++] = (char)c;
    }
}

void USART3_IRQHandler(void)
{
    if (USART_GetITStatus(USART3, USART_IT_RXNE) != RESET)
    {
        u8 c = (u8)USART_ReceiveData(USART3);
        handle_byte(c);
    }
    if (USART_GetITStatus(USART3, USART_IT_TXE) != RESET)
    {
        if (tx_tail != tx_head)
        {
            USART_SendData(USART3, tx_buf[tx_tail]);
            tx_tail = (u16)((tx_tail + 1) % BT_TX_SIZE);
        }
        else
        {
            USART_ITConfig(USART3, USART_IT_TXE, DISABLE);
        }
    }
}

void uart3_init(u32 bound)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    USART_InitTypeDef USART_InitStructure;
    NVIC_InitTypeDef NVIC_InitStructure;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB | RCC_APB2Periph_AFIO, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART3, ENABLE);

    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_10;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_11;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    USART_InitStructure.USART_BaudRate = bound;
    USART_InitStructure.USART_WordLength = USART_WordLength_8b;
    USART_InitStructure.USART_StopBits = USART_StopBits_1;
    USART_InitStructure.USART_Parity = USART_Parity_No;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(USART3, &USART_InitStructure);

    NVIC_InitStructure.NVIC_IRQChannel = USART3_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

    USART_ITConfig(USART3, USART_IT_RXNE, ENABLE);
    USART_ITConfig(USART3, USART_IT_TXE, DISABLE);
    USART_Cmd(USART3, ENABLE);

    tx_head = tx_tail = 0;
    rx_len = 0;
    bt_run = 1;
    bt_tele = 0;              /* 等主机/控制台的 E1 心跳 */
    bt_link_ticks = 0;
    odom_left = 0;
    odom_right = 0;
    move_active = 0;
    move_target = 0;
    save_active();
}

static int abs_int(int v)
{
    return v < 0 ? -v : v;
}

static void stall_task(void)
{
    int pwm, speed;

    if (stallLock) return;

    /* 距离模式起步 1.5 s 内不判堵转：平衡车低速起步时编码器
     * 瞬时值可能很小，不能因此断电。 */
    if (move_active && move_ticks < 150)
    {
        stallMs = 0;
        return;
    }

    if (stallCut)
    {
        /* 冷却期间保持目标为 0，避免恢复瞬间速度目标已经爬满。 */
        Target_Speed = 0.0f;
        Turn_Speed = 0.0f;
        if (--stallCut == 0)
        {
            if (stallCnt >= STALL_RETRY)
            {
                stallLock = 1;
                bt_run = 0;
                Fore = Back = Left = Right = 0;
                stop = 1;
                apply_saved();
            }
            else
            {
                bt_run = 1;
                apply_saved();
            }
        }
        return;
    }

    if (!bt_run) return;

    if (!(Fore || Back || Left || Right))
    {
        stallMs = 0;
        return;
    }

    pwm = abs_int(MOTO1) > abs_int(MOTO2) ? abs_int(MOTO1) : abs_int(MOTO2);
    speed = abs_int(Encoder_Left) + abs_int(Encoder_Right);

    if (pwm >= STALL_PWM && speed <= STALL_SPEED)
    {
        if (++stallMs >= STALL_TICKS)
        {
            stallMs = 0;
            stallCnt++;
            bt_run = 0;
            stallCut = STALL_CUT_TICKS;   /* 先断电冷却，再自动重试 */
            apply_saved();
        }
    }
    else
    {
        stallMs = 0;
    }
}

/* Called from the existing control ISR; stall guard + telemetry only. */
void Bluetooth_Task(void)
{
    static u16 div = 0;

    odom_left += Encoder_Left;
    odom_right += Encoder_Right;

    if (move_active)
    {
        int32_t d = odom_left + odom_right;
        int32_t stop_at;
        if (d < 0) d = -d;

        /* 提前约 550 计数松油门，保留平衡环，让 Target_Speed 自己减速。
         * 不能 bt_run=0 / 增益清零，否则车会失去直立。 */
        stop_at = (move_target > 550) ? (move_target - 550) : move_target;
        move_ticks++;
        if (d >= stop_at || move_ticks > 1500)
        {
            move_active = 0;
            Fore = Back = Left = Right = 0;
            if (!seq_active)
            {
                hold_left = odom_left;
                hold_right = odom_right;
                hold_speed = 0.0f;
                hold_active = 1;
            }
            else
            {
                hold_active = 0;
            }
            stop = 1;   /* 下一周期清速度环积分，避免停车后被积分拖着走 */
            /* bt_run 保持 1，PID/平衡参数保持，Target_Speed 由控制环减速到 0。 */
        }
    }

    if (hold_active)
    {
        int32_t e = ((odom_left - hold_left) + (odom_right - hold_right)) / 2;
        if (e > -20 && e < 20)
        {
            hold_speed = 0.0f;      /* 20 计数死区，约 1.7 mm */
        }
        else
        {
            float s = 0.05f * (float)e;
            if (s > 3.0f) s = 3.0f;
            else if (s < -3.0f) s = -3.0f;
            hold_speed = s;
        }
    }

    if (turn_active)
    {
        int32_t dl = odom_left - turn_start_left;
        int32_t dr = odom_right - turn_start_right;
        if (dl < 0) dl = -dl;
        if (dr < 0) dr = -dr;
        turn_ticks++;
        if (dl + dr >= turn_target || turn_ticks > 500)
        {
            turn_active = 0;
            Left = Right = 0;
            stop = 1;   /* 清速度环积分，避免转完后继续滑 */
            /* 保留平衡环，Turn_Speed 由控制环回 0。 */
        }
    }

    seq_tick();

    stall_task();

    if (bt_link_ticks)
    {
        if (--bt_link_ticks == 0) bt_tele = 0;
    }

    if (++div >= 10)
    {
        div = 0;
        if (bt_tele && bt_link_ticks) send_telemetry();
    }
}
