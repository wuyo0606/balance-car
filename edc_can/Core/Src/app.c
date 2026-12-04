/* ============================================================================
 *  app.c  ——  电赛罐端总调度
 *
 *  职责（按顺序，全部在单线程主循环里轮询）：
 *    1. 蓝牙收发 + 自愈 + 解析平衡车遥测
 *    2. 陀螺仪读加速度（20Hz）
 *    3. 选模式：颜色识别 → 双色卡序列判定 → 灯带显示 → 切任务
 *    4. 任务调度：调当前任务的 TaskN_Loop()
 *    5. 心跳 + 喂狗
 *
 *  任务实现只写在 tasks.c 的 Task1~5_Loop() 里，别改这里。
 * ==========================================================================*/

#include "app.h"
#include <string.h>

extern IWDG_HandleTypeDef hiwdg;

/* ---- 全局状态（见 app.h） ---- */
float   g_bt_angle = 0;
int32_t g_bt_pwm   = 0;
int32_t g_bt_run   = 0;
int32_t g_bt_speed = 0;
int32_t g_bt_stall = 0;
float   g_ax = 0, g_ay = 0, g_az = 0;
uint8_t g_mpu_ok = 0;

static uint32_t s_beat        = 0;
static uint32_t s_mpu_tick    = 0;
static uint32_t s_color_tick  = 0;
static uint8_t  s_bt_link     = 0;   /* 1 = 蓝牙已连接（车端遥测 10Hz 喂数据中） */
static uint32_t s_bt_tick     = 0;   /* 蓝牙连接状态检测节拍 */

/* ---- 灯带：颜色 → RGB（映射见 ws2812 接入说明） ---- */
static void ws_show(ColorID c)
{
  switch (c)
  {
    case WHITE:   ws2812_fill(255, 255, 255); break;
    case RED:     ws2812_fill(255,   0,   0); break;
    case GREEN:   ws2812_fill(  0, 255,   0); break;
    case BLUE:    ws2812_fill(  0,   0, 255); break;
    case UNKNOWN: ws2812_fill( 18,  18,  18); break;  /* 极暗白：在工作但没结果 */
    case BLACK:
    default:      ws2812_off(); break;
  }
}

/* ---- OLED：显示当前任务号（只在切换时刷一次，避免和激光争 I2C2） ---- */
static void show_task(TaskID t)
{
  const char *names[] = { "STOP", "TASK1", "TASK2", "TASK3", "TASK4", "TASK5", "CAL", "NONE" };
  const char *n = (t <= TASK_NONE) ? names[t] : "?";
  OLED_Clear();
  OLED_DrawString(0, 0, "EDC-CAN");
  OLED_DrawString(0, 1, s_bt_link ? "LINK OK" : "LINK --");   /* 蓝牙连接状态 */
  OLED_DrawString(0, 2, n);
  OLED_Flush();
}

/* ============================================================
 * 双色卡序列判定
 *
 * 传感器每 200 ms 给一个候选色，这里把它拼成序列：
 *
 *   等 A ──绿/蓝/红连续 2 帧──> 等 B ──B 命中──> 锁定 ──离开绿蓝红 400ms──> 等 A
 *                              └─第一段离开太久 / 不是有效组合──> 等 A
 *
 * 四条规则，改之前务必读：
 *
 *  1. 用 color_filter_candidate()，不用 color_filter_update() 的返回值。
 *     candidate 在驱动里已经过了 5 点中值，单帧跳变改不了中值；update 的
 *     稳定值还多压 1 帧确认，对"一段颜色只能停几百毫秒"来说太慢。
 *
 *  2. 第一段必须是"从非绿蓝红进入的一段绿/蓝/红"，且连续 2 帧才认可。
 *     这一条是专门用来分开"插卡"和"拔卡"的：插卡时第一段会停在镜头前，
 *     拔卡时它只是从眼前扫过去，一般撑不满 2 帧。同时，第一段色之间直接
 *     切换（比如拔 绿→蓝 卡时读到 蓝→绿）不会重新武装。
 *
 *  3. 认了 A 之后，只要 A 还在就不断续期；A 离开超过 600 ms 就作废。
 *     这样"卡片停多久"都不影响配对，只要求 B 紧跟在 A 后面。
 *
 *  4. 锁定态（CARD_LOCK）防两件事：① 拔卡时反向读色被拼成新序列；
 *     ② 卡插着不拔时反复匹配、反复发 S0 / 响铃。
 *     解锁要"连续 400 ms 看不到绿/蓝/红"—— 也就是换卡必须留约
 *     0.4 s 空档，新卡插进冻结期会被忽略。
 *
 *  ★ 2026-12-05 改动：第一段从"只认绿/蓝"扩成"绿/蓝/红"，
 *    因为第 1、4 项改用红开头的卡（红→绿 / 红→蓝）。
 *  ⚠ 代价：红原本是无卡噪声色（黑/白/红/UNKNOWN）之一，现在它能当 A，
 *    拆掉一部分"无卡乱跳永不触发"的地基，并引入反向误触发的可能，
 *    详见 tasks.h 顶部「对称性风险」。若实测换卡失灵 / 拔卡误触发，
 *    优先回退"第一段只用绿蓝"。
 * ============================================================ */

#define CARD_A_FRAMES       2u     /* 第一段要连续几帧才认可（200ms/帧） */
#define CARD_A_GAP_MS     600u     /* 第一段离开多久之内必须等到 B */
#define CARD_CLEAR_MS     400u     /* 锁定后连续多久看不到绿/蓝/红才解锁 */

enum { CARD_WAIT_A = 0, CARD_WAIT_B, CARD_LOCK };

static uint8_t  s_card_state  = CARD_WAIT_A;
static ColorID  s_card_a      = UNKNOWN;   /* 第一段记下的颜色 */
static ColorID  s_card_prev   = UNKNOWN;   /* 上一拍的候选色，用来判断"从什么颜色进入" */
static ColorID  s_card_beeped = UNKNOWN;   /* 已经"滴"过的 A，避免插着不动反复响 */
static uint8_t  s_card_run    = 0;         /* 1 = 这一段绿/蓝/红是从非绿蓝红进来的 */
static uint8_t  s_card_a_cnt  = 0;         /* 这段绿/蓝/红已经连续出现几帧 */
static uint32_t s_card_tick   = 0;         /* 最后一次见到第一段的时刻 */

/* n 短声，声间留 70 ms 空隙，否则连成一片听不出是几声 */
static void app_beep(uint8_t n, uint16_t ms)
{
  uint8_t i;
  for (i = 0; i < n; i++)
  {
    Buzzer_Beep(ms);
    if ((uint8_t)(i + 1u) < n) HAL_Delay(70);
  }
}

static void card_reset(void)
{
  s_card_state = CARD_WAIT_A;
  s_card_a     = UNKNOWN;
  s_card_run   = 0;
  s_card_a_cnt = 0;
  s_card_tick  = HAL_GetTick();
}

/* 命中一条序列：切模式 + 提示音 + 刷屏。
 * 终止卡的 S0 由 Tasks_SetMode 统一发（那里才知道第 1 项的车是不是在跑），
 * 这里只负责界面与提示音。 */
static void card_apply(TaskID t)
{
  s_card_state = CARD_LOCK;
  s_card_tick  = HAL_GetTick();

  if (t == TASK_STOP)                  /* 终止：长响一声，屏回 NONE */
  {
    Tasks_SetMode(TASK_STOP);
    ws2812_off();
    show_task(Tasks_GetMode());
    app_beep(1, 200);
    return;
  }

  Tasks_SetMode(t);
  show_task(t);
  app_beep(2, 60);                     /* 两声 = 选上了某个模式 */
}

/* 喂一个候选色；UNKNOWN 表示这一拍没有可用结论 */
static void card_feed(ColorID st)
{
  uint32_t now = HAL_GetTick();
  TaskID   t;

  switch (s_card_state)
  {
    case CARD_WAIT_A:
      /* 只有"从非绿蓝进入的一段绿/蓝"才算第一段，且要连续 CARD_A_FRAMES 帧。
       * 拔卡时第一段只是从镜头前扫过去，一般撑不满这两帧 —— 靠这条把
       * "插卡"和"拔卡"分开。绿↔蓝 直接切换（拔 绿→蓝 卡时读到 蓝→绿）
       * 也不重新武装，避免反向读成一条新序列。 */
      if (!Card_IsFirst(st))
      {
        s_card_run   = 0;
        s_card_a_cnt = 0;
      }
      else if (!Card_IsFirst(s_card_prev))
      {
        s_card_run   = 1;
        s_card_a     = st;
        s_card_a_cnt = 1;
      }
      else if (!s_card_run)
      {
        s_card_a_cnt = 0;              /* 绿↔蓝 直接切换，当作同一次接触 */
      }
      else if (st != s_card_a)
      {
        s_card_run   = 0;              /* 这一段接触里换了颜色，作废 */
        s_card_a_cnt = 0;
      }
      else if (s_card_a_cnt < 250u)
      {
        s_card_a_cnt++;
      }

      if (s_card_run && s_card_a_cnt >= CARD_A_FRAMES)
      {
        s_card_state = CARD_WAIT_B;
        s_card_tick  = now;
        if (st != s_card_beeped)       /* 同一段插着不动只滴一声 */
        {
          s_card_beeped = st;
          app_beep(1, 40);             /* 滴一声 = 第一段认到了 */
        }
      }
      break;

    case CARD_WAIT_B:
      if (st == s_card_a)              /* 还停在第一段上：续期，卡片停多久都行 */
      {
        s_card_tick = now;
        break;
      }
      if (now - s_card_tick >= CARD_A_GAP_MS)   /* 第一段离开太久，这轮作废 */
      {
        card_reset();
        break;
      }
      if (st == UNKNOWN) break;        /* 两段交界的混色：再等一拍 */

      t = Task_FromCard(s_card_a, st);
      if (t != TASK_NONE)
      {
        card_apply(t);
        break;
      }
      card_reset();                    /* 不是有效组合，这轮作废 */
      break;

    case CARD_LOCK:
      if (Card_IsFirst(st)) s_card_tick = now;     /* 卡还在 / 正被拔出，续期 */
      else if (now - s_card_tick >= CARD_CLEAR_MS)
      {
        card_reset();
        s_card_beeped = UNKNOWN;                   /* 卡彻底离开，下次插入要重新滴 */
      }
      break;

    default:
      card_reset();
      break;
  }

  s_card_prev = st;
}

/* ---- 蓝牙文本解析工具（沿用 host_bt_fix 的写法） ---- */
static int get_field(const char *line, const char *key, char *out, uint8_t max)
{
  const char *p = strstr(line, key);
  uint8_t n = 0;
  if (!p) return 0;
  p += strlen(key);
  while (*p && *p != ',' && n < (max - 1)) out[n++] = *p++;
  out[n] = 0;
  return 1;
}

static float atof_simple(const char *s)
{
  float v = 0.0f, div = 1.0f;
  int neg = 0;
  if (*s == '-') { neg = 1; s++; }
  while (*s >= '0' && *s <= '9') { v = v * 10.0f + (float)(*s - '0'); s++; }
  if (*s == '.')
  {
    s++;
    while (*s >= '0' && *s <= '9') { div *= 10.0f; v += (float)(*s - '0') / div; s++; }
  }
  return neg ? -v : v;
}

static int32_t atoi_simple(const char *s)
{
  int32_t v = 0;
  int neg = 0;
  if (*s == '-') { neg = 1; s++; }
  while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
  return neg ? -v : v;
}

void App_Init(void)
{
  OLED_Init();
  BT_Init();
  MPU_Init();
  VL53_Init();       /* 失败也继续，任务里可自行重试 */
  tcs_init();        /* 失败也继续：颜色读不到会停在 UNKNOWN/黑 */
  ws2812_init();     /* 必须在 OLED_Init 之后（见 ws2812.h） */
  Buzzer_Init();
  Tasks_Init();

  s_beat = 0;
  s_mpu_tick = 0;
  s_color_tick = 0;
  card_reset();

  show_task(Tasks_GetMode());
  BT_SendLine("E1");
}

void App_Loop(void)
{
  uint32_t now = HAL_GetTick();

  /* 1. 蓝牙收发 + 接收自愈 */
  BT_Task();
  BT_RxRecover();

  if (BT_LineReady)
  {
    char v[16];
    BT_LineReady = 0;
    if (BT_LastLine[0] == 'A' && get_field(BT_LastLine, "A=", v, sizeof(v)))
    {
      g_bt_angle = atof_simple(v);
      if (get_field(BT_LastLine, "P=", v, sizeof(v))) g_bt_pwm   = atoi_simple(v);
      if (get_field(BT_LastLine, "R=", v, sizeof(v))) g_bt_run   = atoi_simple(v);
      if (get_field(BT_LastLine, "V=", v, sizeof(v))) g_bt_speed = atoi_simple(v);
      if (get_field(BT_LastLine, "S=", v, sizeof(v))) g_bt_stall = atoi_simple(v);
    }
  }

  /* 2. 陀螺仪 20Hz 读加速度（单位 g） */
  if (now - s_mpu_tick >= 50)
  {
    int16_t ax, ay, az;
    s_mpu_tick = now;
    if (MPU_ReadAccel(&ax, &ay, &az) == 0)
    {
      g_ax = (float)ax / 16384.0f;
      g_ay = (float)ay / 16384.0f;
      g_az = (float)az / 16384.0f;
      g_mpu_ok = 1;
    }
    else
    {
      g_mpu_ok = 0;
    }
  }

  /* 3. 选模式：颜色识别（200ms 一拍）+ 双色序列判定
   *    灯带跟着"当前读到的颜色"走，方便现场看传感器状态；
   *    切模式由 card_feed() 里的序列状态机负责，不再看单色。 */
  if (now - s_color_tick >= 200)
  {
    uint16_t r, g, b, c;
    s_color_tick = now;
    if (tcs_read_rgbc(&r, &g, &b, &c) == 0)
    {
      ColorID col = color_filter_update(&r, &g, &b, &c);
      ws_show(col);
      card_feed(color_filter_candidate());
    }
  }

  /* 4. 任务调度 */
  Tasks_Loop();

  /* 5. 蓝牙连接状态（500ms 检测；变化才重刷 OLED，避免和激光争 I2C2）。
   *    判据：车端遥测 10Hz，3 秒没收到一行就算断开（与 BT_RxRecover 同阈值）。 */
  if (now - s_bt_tick >= 500)
  {
    uint8_t link;
    s_bt_tick = now;
    link = ((BT_LastRxTick != 0) && (now - BT_LastRxTick < 3000U)) ? 1u : 0u;
    if (link != s_bt_link)
    {
      s_bt_link = link;
      show_task(Tasks_GetMode());
    }
  }

  /* 6. 心跳 1s */
  if (now - s_beat >= 1000)
  {
    s_beat = now;
    BT_SendLine("E1");
  }

  HAL_IWDG_Refresh(&hiwdg);
}

void App_OnFrame(uint8_t cmd, const uint8_t *data, uint8_t len)
{
  (void)cmd; (void)data; (void)len;
}
