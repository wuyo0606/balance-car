#include "tasks.h"
#include "app.h"   /* g_ax/g_ay/g_mpu_ok、BT_SendLine、Buzzer_Beep */

/* ============================================================
 * 车端主控命令（单字节，见 car/HARDWARE/USART3/usart3.c 的 handle_byte）：
 *   0x16 = 启动 / 恢复动力（解除急停锁存）
 *   0x15 = 急停 / 断动力（锁存急停，方向/距离/转向全部忽略）
 *   0x17 = 往返循环（第 2 项：车在 A/B 两点间自动往返）
 *   0x18 = 计数 PASS（第 2 项：车端计数 +1）
 * 文本 S1/S0 是车端「调试台」用的文本命令，依赖 \r\n 凑行；蓝牙链路一丢字节
 * 就凑不齐行、命令丢失。罐端作为主控方必须发裸单字节，用 BT_SendByte()。
 * ============================================================ */
#define CMD_START  0x16u
#define CMD_STOP   0x15u
#define CMD_LOOP   0x17u   /* 往返循环 */
#define CMD_PASS   0x18u   /* 计数 PASS（车端 +1） */

static TaskID s_mode = TASK_NONE;

/* 第 1、2 项的私有函数，提前声明：Tasks_SetMode 里要用 */
static uint8_t Task1_Leave(void);
static void    Task1_Reset(void);
static void    Task2_Reset(void);

/* n 短声，声间留 70 ms 空隙，否则连成一片听不出是几声。 */
static void BeepN(uint8_t n, uint16_t ms)
{
  uint8_t i;
  for (i = 0; i < n; i++)
  {
    Buzzer_Beep(ms);
    if ((uint8_t)(i + 1u) < n) HAL_Delay(70);
  }
}

void Tasks_Init(void)
{
  s_mode = TASK_NONE;
}

/* 切模式。这里集中做三件最容易漏的事：
 *
 *   1. 离开第 1 项时补一条急停(0x15)。终止卡之外没有别的"退出"入口，如果从第 1 项
 *      直接换卡进第 2 项而不发急停，车会一直平衡下去，没人能停。
 *   2. 命中终止卡时无论前面是什么模式都发一次急停(0x15，幂等，重发无害)。
 *   3. 重进第 1 项 / 标定模式时清内部状态 —— 重插同一张卡就等于"重来一遍"。
 *
 * 急停只发一次：两条来源（离开第 1 项、终止卡）合并成一个 stop_car 标志，
 * 避免一次切模式给车发两遍停止。 */
void Tasks_SetMode(TaskID id)
{
  uint8_t stop_car  = 0;
  uint8_t start_car = 0;

  if (id == TASK_STOP)          /* 终止卡：发完 S0 立刻回落无任务 */
  {
    stop_car = 1;
    id = TASK_NONE;
  }

  /* 离开第 1 项：清第 1 项内部状态。若车还在跑，且新目标不是"选中即启控"
   * 的第 2~5 项，补一条 S0；是第 2~5 项就不用补——下面会直接发 S1。 */
  if (s_mode == TASK_1)
  {
    if (Task1_Leave() && !(id >= TASK_2 && id <= TASK_5))
      stop_car = 1;
  }

  /* 选题即设定车端初始状态（2026-12-05 确定）：
   *   第 1 项  → 急停 0x15：车静止待命，之后靠"倒置"再发 0x16 启动；
   *   第 2~5 项 → 启控 0x16：这些题都要车先跑起来，选中即起控；
   *   标定     → 不涉及车，不发命令。 */
  if (id == TASK_1)
  {
    stop_car = 1;
  }
  else if (id >= TASK_2 && id <= TASK_5)
  {
    start_car = 1;
  }

  if (start_car)     BT_SendByte(CMD_START);
  else if (stop_car) BT_SendByte(CMD_STOP);

  s_mode = id;

  if (id == TASK_1)   Task1_Reset();
  if (id == TASK_2)   Task2_Reset();
  if (id == TASK_CAL) TaskCal_Reset();
}

TaskID Tasks_GetMode(void)
{
  return s_mode;
}

/* ============================================================
 * 双色序列 → 模式
 *
 *   绿 → 红   标定          红 → 绿   第 1 项
 *   绿 → 黑   第 2 项        红 → 蓝   第 4 项
 *   绿 → 蓝   终止           蓝 → 红   第 3 项
 *                           蓝 → 黑   第 5 项
 *
 * ★ 2026-12-05 改动：第 1、4 项不再用"白"作第二段，改用"红"开头 ——
 *   红 → 绿 = 第 1 项、红 → 蓝 = 第 4 项，选题彻底摆脱对"白"的依赖。
 *   ⚠ 由此引入的「对称性风险」见 tasks.h 顶部完整说明（务必读）。
 * ============================================================ */
TaskID Task_FromCard(ColorID a, ColorID b)
{
  if (a == GREEN)
  {
    if (b == RED)   return TASK_CAL;    /* 绿 → 红：陀螺仪标定 */
    if (b == BLACK) return TASK_2;      /* 绿 → 黑：第 2 项 */
    if (b == BLUE)  return TASK_STOP;   /* 绿 → 蓝：终止 */
  }
  else if (a == BLUE)
  {
    if (b == RED)   return TASK_3;      /* 蓝 → 红：第 3 项 */
    if (b == BLACK) return TASK_5;      /* 蓝 → 黑：第 5 项 */
  }
  else if (a == RED)
  {
    if (b == GREEN) return TASK_1;      /* 红 → 绿：第 1 项 */
    if (b == BLUE)  return TASK_4;      /* 红 → 蓝：第 4 项 */
  }
  return TASK_NONE;
}

/* 第一段合法色：绿 / 蓝 / 红。
 * ⚠ 2026-12-05 起把"红"也纳入第一段（第 1、4 项用红开头）。
 * 代价：红原本是"无卡噪声色"之一，现在它能当 A，等于拆掉了一部分
 * "无卡乱跳永不触发"的地基，反向误触发 / 锁存解除风险见 tasks.h。 */
uint8_t Card_IsFirst(ColorID c)
{
  return (c == GREEN || c == BLUE || c == RED) ? 1u : 0u;
}

void Tasks_Loop(void)
{
  switch (s_mode)
  {
    case TASK_1: Task1_Loop(); break;
    case TASK_2: Task2_Loop(); break;
    case TASK_3: Task3_Loop(); break;
    case TASK_4: Task4_Loop(); break;
    case TASK_5: Task5_Loop(); break;
    case TASK_CAL: TaskCal_Loop(); break;   /* 陀螺仪标定 */
    case TASK_STOP:
    case TASK_NONE:
    default: break;
  }
}

/* ============================================================
 * 陀螺仪标定 + 5 个任务 —— 任务实现写在这里
 * 每项的技术要点写在 TODO 里，模块接口见 README.md / 各 .h。
 * ============================================================ */

/* ============================================================
 * 陀螺仪标定（独立模式，绿→红 卡进入）
 *
 * 为什么单独成模式，而不是像原来那样塞在 Task1_Loop 里：
 *   原做法要求"插第 1 项卡的那一瞬间罐已经拿稳"——人正在摆罐，手一动就重采，
 *   任务卡在标定里出不来。拆成独立模式后，标定在插标定卡时完成，进第 1 项
 *   只剩"读参考向量 + 判姿态"，插卡即可用。
 *
 * 产物：一根板面内的"正立方向"向量 (rx, ry)，只存在 RAM 里，掉电丢失，
 *   每次上电要重标一次（1 s）。
 *   TODO: 若要上电即用，可把 (rx, ry) 写进 Flash 跳过标定卡。
 *
 * 前提：标定那一刻罐必须是本题的初始姿态（第 1 项 = 竖直拿着、罐底朝地）。
 *   标定成功长响一声，听到再插第 1 项卡。
 * ============================================================ */

#define CAL_N          20      /* 20 Hz × 20 = 1 s 采样 */
#define CAL_SPREAD     0.40f   /* 期间单轴峰峰值 > 0.4 g = 手在动，重来 */
#define CAL_MIN_R2     0.25f   /* 板面内重力模长 < 0.5 g = 板子没竖直，重来 */
#define CAL_BEEP_MS    150     /* 成功：长响一声，和"切模式"的短声区分 */

static float    s_cal_sum_x, s_cal_sum_y;                          /* 采样累加 */
static float    s_cal_min_x, s_cal_max_x, s_cal_min_y, s_cal_max_y; /* 峰峰值 */
static uint8_t  s_cal_n;                                           /* 已采样点数 */
static uint32_t s_cal_tick;                                        /* 采样节拍 */
static float    s_cal_rx, s_cal_ry, s_cal_r2;                      /* 标定结果 */
static uint8_t  s_cal_ok;                                          /* 1 = 有效 */

void TaskCal_Reset(void)
{
  s_cal_n     = 0;
  s_cal_sum_x = 0.0f;
  s_cal_sum_y = 0.0f;
  s_cal_min_x = 0.0f;
  s_cal_max_x = 0.0f;
  s_cal_min_y = 0.0f;
  s_cal_max_y = 0.0f;
  s_cal_rx    = 0.0f;
  s_cal_ry    = 0.0f;
  s_cal_r2    = 0.0f;
  s_cal_ok    = 0;
  s_cal_tick  = HAL_GetTick();
}

uint8_t TaskCal_Ready(void)
{
  return s_cal_ok;
}

/* 板面内重力在"正立方向"上的投影：正立 ≈ +1，倒置 ≈ −1，侧躺 ≈ 0。
 * 不做开方：p 就是 cos(罐轴与正立方向的夹角)，阈值直接按角度定，见第 1 项注释。 */
uint8_t TaskCal_Project(float ax, float ay, float *p)
{
  if (!s_cal_ok || s_cal_r2 < CAL_MIN_R2) return 0;
  if (p) *p = (ax * s_cal_rx + ay * s_cal_ry) / s_cal_r2;
  return 1;
}

void TaskCal_Loop(void)
{
  uint32_t now;
  float rx, ry, r2;
  uint8_t still;

  if (s_cal_ok) return;                 /* 已标好：停手，等重进模式时再清 */

  if (!g_mpu_ok)                        /* 数据没来，从头开始 */
  {
    TaskCal_Reset();
    return;
  }

  now = HAL_GetTick();
  if (now - s_cal_tick < 50u) return;   /* 跟 20 Hz 的刷新对齐 */
  s_cal_tick = now;

  if (s_cal_n == 0)
  {
    s_cal_min_x = s_cal_max_x = g_ax;
    s_cal_min_y = s_cal_max_y = g_ay;
  }
  if (g_ax < s_cal_min_x) s_cal_min_x = g_ax;
  if (g_ax > s_cal_max_x) s_cal_max_x = g_ax;
  if (g_ay < s_cal_min_y) s_cal_min_y = g_ay;
  if (g_ay > s_cal_max_y) s_cal_max_y = g_ay;
  s_cal_sum_x += g_ax;
  s_cal_sum_y += g_ay;
  s_cal_n++;

  if (s_cal_n < CAL_N) return;

  rx = s_cal_sum_x / (float)CAL_N;
  ry = s_cal_sum_y / (float)CAL_N;
  r2 = rx * rx + ry * ry;
  still = ((s_cal_max_x - s_cal_min_x) < CAL_SPREAD) &&
          ((s_cal_max_y - s_cal_min_y) < CAL_SPREAD);

  if (r2 < CAL_MIN_R2 || !still)
  {
    /* 板子没竖直，或者手在动：这批点作废，悄悄重来。
     * 失败不响铃 —— 人刚开始摆罐时这是常态，响多了现场就没人当回事。 */
    s_cal_n     = 0;
    s_cal_sum_x = 0.0f;
    s_cal_sum_y = 0.0f;
    return;
  }

  s_cal_rx = rx;
  s_cal_ry = ry;
  s_cal_r2 = r2;
  s_cal_ok = 1;
  BeepN(1, CAL_BEEP_MS);   /* 长响一声 = 标定完成，可以插第 1 项卡了 */
}

/* ============================================================
 * 第 1 项 · 倒置启动与急停（15 分）
 * 现场口径（2026-12-05 确定，以此为准）：
 *   1) 插卡选中本项：先发 0x15 **急停**（车静止待命）；罐**竖直**拿着；
 *   2) 把罐**倒过来** → 发「启动」0x16，车起控；只要保持倒置就**一直保持启控**，
 *      不要求"先保持满 1 s"，也不会因为倒得久就自动停；
 *   3) 把罐回正（过渡），**再倒一次** → 发「停止」0x15，车失去动力、倒地 = 急停。
 * 中间的"等回正"不是额外负担：不倒回去本来也没法"再倒一次"；它同时
 * 防住了"启动那一瞬间自己把自己急停掉"。
 * 用到的模块：MPU6050（读加速度判姿态）+ 蓝牙（发命令给车）。
 *
 * ── 一、判「正立/倒置」——用标定得到的参考方向，不写死轴 ──
 * mpu6050.c 是按「芯片平放」标定的：重力在 Z 轴（az≈±1）。罐里板子是竖直贴壁
 * 放的，板面与重力平行，重力落在 X-Y 平面内（az≈0）。但「落在 X 还是 Y、正负
 * 如何」只取决于装配角度，代码里看不出来，猜错就是"倒置永远判不出来"。
 * 所以参考方向交给 TaskCal 模式现场标定，这里只算投影 p。
 *
 * ── 二、阈值（p = cos(罐轴与正立方向的夹角)）──
 *    以标定得到的「正立方向」为 0°：
 *      |夹角| ≤ 20°   → 竖直（p ≥ +0.9397）
 *      |夹角| ≥ 160°  → 倒置（p ≤ −0.9397）
 *    20°~160° 是死区，什么都不做。手翻罐的那两三百毫秒正好落在死区里，
 *    所以不会误触发；反过来，歪 20° 以内都算数，手不用摆得特别正。
 *    （早先用的是 +0.35/−0.55，等于 70°/123°，两边太松又互相咬合，
 *      侧躺 90° 都会被判成一个方向，现场更容易出错。）
 *
 * ── 三、蓝牙命令：车端认单字节 0x16=启动 / 0x15=急停 ──
 *    依据车端固件 car/HARDWARE/USART3/usart3.c 的 handle_byte：
 *    0x16 恢复动力、0x15 断动力并锁存，两者都是立即执行的单字节命令。
 *    罐端用 BT_SendByte() 发裸字节、不补 \r\n（文本 S1/S0 是车端调试台用的）。
 * ============================================================ */

/* 判断窗口：以标定得到的正立方向为 0°，±20° 内算竖直、偏离 160° 以上算倒置。
 * p = cos(夹角)，cos20° = 0.9397。要改角度只改这一个数：
 *   15° → 0.9659   25° → 0.9063   30° → 0.8660
 * 现场如果"倒到底了还判不出来"，就往 30° 放；如果"没倒也算倒"，往 15° 收。 */
#define T1_SLACK_COS   0.9397f
#define T1_UP_P        ( T1_SLACK_COS)   /* p ≥ +0.9397 → 竖直（±20° 以内） */
#define T1_INV_P       (-T1_SLACK_COS)   /* p ≤ −0.9397 → 倒置（偏离 160° 以上） */

/* 下面三个时长只做"去抖"，不是题面门槛：
 *   T1_HOLD_MS  倒置持续多久发 S1——按现场口径已去掉"必须 1 s"，300 ms 仅滤手抖；
 *               想做"一倒就发"就改成 0
 *   T1_STOP_MS  再倒一次持续多久发 S0——急停要快，150 ms
 *   T1_UP_MS    回正确认多久——防手抖、也防启动瞬间自我急停 */
#define T1_HOLD_MS     300u
#define T1_STOP_MS     150u
#define T1_UP_MS       300u
#define T1_NOCAL_BEEP     3    /* 没标定过：三短声，车一动不动 */

/* 命令字节统一用文件顶部的 CMD_START(0x16)/CMD_STOP(0x15)，见顶部注释。 */

enum {
  T1_S_IDLE = 0,   /* 竖直待机、车未受控：等罐倒置 → 发 S1 */
  T1_S_RUN,        /* 已发 S1、车在跑：罐一直倒着也没关系，只管等它回正 */
  T1_S_ARMED,      /* 已回正、待命：再倒一次 → 发 S0 急停 */
  T1_S_WAIT_UP     /* 已发 S0：等回正才回待机，防「还倒着又被判一次启动」 */
};

static uint8_t  s_t1_state = T1_S_IDLE;
static uint32_t s_t1_tick;
static uint8_t  s_t1_hold_on;
static uint8_t  s_t1_nocal_beeped;   /* 三短声只响一次，别每拍都响 */
static uint8_t  s_t1_cmd_on;         /* 1 = 已发 S1 且还没发 S0 */

/* 条件已持续多少毫秒：连续为真才累加，断一次立刻归零重来。
 * 用时间而不是拍数 —— 主循环远比 20 Hz 的加速度刷新快，数拍子会把 300 ms
 * 算成几十毫秒。 */
static uint32_t T1_Hold(uint8_t cond)
{
  uint32_t now = HAL_GetTick();
  if (!cond)                    { s_t1_hold_on = 0; s_t1_tick = now; return 0; }
  if (!s_t1_hold_on)            { s_t1_hold_on = 1; s_t1_tick = now; return 0; }
  return now - s_t1_tick;
}

/* 切状态：顺手清掉计时器，避免上一状态的时间漏到下一状态里 */
static void T1_Enter(uint8_t st)
{
  s_t1_state   = st;
  s_t1_hold_on = 0;
  s_t1_tick    = HAL_GetTick();
}

/* 离开第 1 项时调用：返回 1 = 车还在跑，需要补一条 S0。
 * 无论返回什么，内部状态都会复位。 */
static uint8_t Task1_Leave(void)
{
  uint8_t run = s_t1_cmd_on;
  s_t1_cmd_on  = 0;
  s_t1_state   = T1_S_IDLE;
  s_t1_hold_on = 0;
  return run;
}

/* 进入/重进第 1 项：状态复位。标定结果不动（那是标定模式的产物）。 */
static void Task1_Reset(void)
{
  s_t1_state        = T1_S_IDLE;
  s_t1_hold_on      = 0;
  s_t1_nocal_beeped = 0;
  s_t1_tick         = HAL_GetTick();
}

void Task1_Loop(void)
{
  float p;

  /* 没标定过：拒绝启动，三短声提示一次，车一动不动。
   * 宁可不动，也不能拿没标定的姿态去猜正反 —— 猜反了会一进待机就发 S1。 */
  if (!TaskCal_Ready())
  {
    if (!s_t1_nocal_beeped)
    {
      s_t1_nocal_beeped = 1;
      BeepN(T1_NOCAL_BEEP, 50);
    }
    return;
  }

  if (!g_mpu_ok) return;                        /* 这一拍没读到，先跳过 */
  if (!TaskCal_Project(g_ax, g_ay, &p)) return; /* 参考向量失效，等它恢复 */

  switch (s_t1_state)
  {
    /* ---------- 待机（罐竖直、车未受控）：罐一倒过来就发启动 ---------- */
    case T1_S_IDLE:
      if (T1_Hold(p < T1_INV_P) >= T1_HOLD_MS)
      {
        BT_SendByte(CMD_START);
        s_t1_cmd_on = 1;
        BeepN(1, 60);
        T1_Enter(T1_S_RUN);
      }
      return;

    /* ---------- 已发启动、车在跑：罐保持倒置就一直保持启控 ----------
     * 这一态**不发任何命令**，所以"一直保持倒置"天然就是"一直保持启控"。
     * 只等一件事：罐回正，回正后才把"再倒一次 = 急停"的判据装上。
     * 为什么要等回正：刚发完 S1 时罐还是倒的，此刻直接判倒置就会立刻
     * 再发一条 S0，启动完自己把自己停掉。 */
    case T1_S_RUN:
      if (T1_Hold(p > T1_UP_P) >= T1_UP_MS) T1_Enter(T1_S_ARMED);
      return;

    /* ---------- 已回正待命：再倒一次 → 急停（150 ms 去抖） ---------- */
    case T1_S_ARMED:
      if (T1_Hold(p < T1_INV_P) >= T1_STOP_MS)
      {
        BT_SendByte(CMD_STOP);
        s_t1_cmd_on = 0;
        BeepN(1, 60);
        T1_Enter(T1_S_WAIT_UP);
      }
      return;

    /* ---------- 已发停止（车已断电倒地）：等罐回正 ----------
     * 不等就会出事：罐还倒着，300 ms 后又被判成「倒置」，车自己再启动。 */
    case T1_S_WAIT_UP:
      if (T1_Hold(p > T1_UP_P) >= T1_UP_MS) T1_Enter(T1_S_IDLE);
      return;

    default:
      T1_Enter(T1_S_IDLE);
      return;
  }
}

/* ============================================================
 * 第 2 项 · 过车计数（15 分）
 *
 * 现场口径（2026-12-05 确定）：
 *   - 布置：罐在 A/B 两点之间，激光测距**垂直**对着路线；车在 A/B 间往返，
 *     每次横穿激光光束就算「通过一次」（单程 1 次、一个来回 2 次）。
 *   - 计数：唯一检测源是罐。罐检测到「通过」→ 罐自己 +1，并发 0x18(PASS)
 *     给车 → 车 +1。车完全被动，所以「车上计数 == 罐计数」天然成立。
 *   - 启动/结束：插绿→黑卡进本项，罐发 0x17(往返循环) 让车开跑；
 *     结束靠终止卡（绿→蓝），由 Tasks_SetMode 统一发 0x15 急停。
 *
 * ── 过车检测：距离「下陷 → 恢复」一个尖峰 = 一次通过 ──
 *   激光平时测「路线另一侧」的背景距离 bg（墙/地面，或超出 1.3m 量程=无效）；
 *   车横穿挡住光束，距离突然掉到近处（车体），车过后又弹回背景。
 *   状态机只看两个沿：
 *     远→近（下陷）= 车进入光束；近→远（恢复）= 车离开 = 一次通过 → 计数+1、发 PASS。
 *
 * ── 抗裁判转罐（±60°）──
 *   转罐会改变背景（激光朝向变了）。靠两点兜住：
 *   1. 背景 bg 低通跟踪，只在「远」时更新，车经过不会污染它；
 *   2. 占用时长上下限：太短(<150ms)当噪声，太长(>3s)判「背景变了」，重新收敛 bg
 *      而不计数 —— 车横穿只需 0.5~2s，转罐的持续偏移会被 >3s 挡住。
 *   罐被转到漏检没关系（车被动、不会多计），要防的是「背景突变被误当通过」。
 *
 * ── 待实测标定的数（见 #define）──
 *   T2_DROP_MM  下陷阈值：必须小于「背景 − 车体距离」。建议罐离路线 30~50cm，
 *               车体约 30~50cm、下陷幅度大，200mm 阈值才稳。
 *   T2_MAX_MS   最长占用：要大于最慢车速通过车体(20cm)的时间、小于转罐稳定时间。
 * ============================================================ */

#define T2_READ_MS      50u    /* 读距离周期；VL53 连续测距 50ms 一帧 */
#define T2_DROP_MM      200u   /* 比背景近 200mm 以上 = 有车进入 */
#define T2_MIN_MS       150u   /* 最短占用：<150ms 的下陷当噪声 */
#define T2_MAX_MS       3000u  /* 最长占用：>3s 判为背景变了（转罐），不计 */
#define T2_MIN_INTERVAL_MS 500u /* 两次计数最小间隔：0.5s 内不重复计数（防一辆车被扫多次） */
#define T2_FAR_CONFIRM  2u     /* 连续 N 帧 far 才确认「车离开」，防单帧抖动误判离开 */

static uint16_t s_t2_count = 0;        /* 罐端累计计数（= 车上计数） */
static uint16_t s_t2_bg    = 0;        /* 背景距离(mm)，0 = 还没收敛 */
static uint8_t  s_t2_near  = 0;        /* 0=远(无车) 1=近(车在光束内) */
static uint32_t s_t2_near_since = 0;   /* 进入「近」的时刻 */
static uint32_t s_t2_last_count = 0;   /* 上次计数时刻（0.5s 防重复） */
static uint8_t  s_t2_far_cnt = 0;      /* 连续 far 帧数（离开去抖） */
static uint32_t s_t2_tick  = 0;        /* 读距离节拍 */

/* 进入/重进第 2 项：清计数与检测状态，并让车开始 A/B 往返。 */
static void Task2_Reset(void)
{
  s_t2_count      = 0;
  s_t2_bg         = 0;
  s_t2_near       = 0;
  s_t2_near_since = 0;
  s_t2_last_count = 0;
  s_t2_far_cnt    = 0;
  s_t2_tick       = HAL_GetTick();

  BT_SendByte(CMD_LOOP);   /* 0x17：车开始往返（在 0x16 启动之后发） */
}

void Task2_Loop(void)
{
  uint16_t d;
  int      rc;
  uint8_t  far;
  uint32_t now = HAL_GetTick();

  if (now - s_t2_tick < T2_READ_MS) return;
  s_t2_tick = now;

  rc = VL53_ReadNow(&d);
  if (rc == VL53_ERR_NO_DATA) return;      /* 这拍没新帧，跳过 */

  /* 判「远 / 近」：
   *   有效 且  >= bg−DROP → 远；有效 且 < bg−DROP → 近（车进入）；
   *   无效（超量程/无信号）→ 远（没有近处物体）。
   *   bg==0 是首帧未收敛：直接把这一帧当背景。 */
  if (rc == VL53_OK)
  {
    if (s_t2_bg == 0) { s_t2_bg = d; far = 1; }
    else              { far = ((int32_t)d >= (int32_t)s_t2_bg - (int32_t)T2_DROP_MM) ? 1u : 0u; }
  }
  else
  {
    far = 1;
  }

  /* 背景低通跟踪（只在「远」时更新；车在时是「近」、不会污染背景）。
   * 明显变远直接跟上，明显变近折半收敛，8mm 死区滤抖动。 */
  if (far && rc == VL53_OK)
  {
    if      ((int32_t)d > (int32_t)s_t2_bg + 8)  s_t2_bg = d;
    else if ((int32_t)d < (int32_t)s_t2_bg - 8)  s_t2_bg = (uint16_t)(((uint32_t)s_t2_bg + (uint32_t)d) >> 1);
  }

  if (s_t2_near == 0)
  {
    /* 远 → 近：车进入光束 */
    if (!far)
    {
      s_t2_near       = 1;
      s_t2_near_since = now;
      s_t2_far_cnt    = 0;
    }
  }
  else
  {
    /* 近 → 远：车离开光束 = 一次通过。
     * 两重防抖：
     *   ① 连续 T2_FAR_CONFIRM 帧 far 才算「真离开」，防单帧测距抖动把
     *      「车还在」误判成「离开」；
     *   ② 距上次计数 < T2_MIN_INTERVAL_MS(0.5s) 不计，防一辆车
     *      （前轮-车身-后轮 多段遮挡）在 0.5s 内被扫成多次。 */
    if (far)
    {
      if (++s_t2_far_cnt >= T2_FAR_CONFIRM)
      {
        uint32_t dur = now - s_t2_near_since;
        if (dur >= T2_MIN_MS && dur <= T2_MAX_MS)
        {
          if (now - s_t2_last_count >= T2_MIN_INTERVAL_MS)
          {
            s_t2_count++;
            s_t2_last_count = now;
            BT_SendByte(CMD_PASS);                 /* 0x18：车端计数 +1 */
            BeepN(1, 30);                          /* 短响一声 = 计了一次 */
            OLED_DrawString(0, 3, "N:");
            OLED_DrawNum(24, 3, (int32_t)s_t2_count);
            OLED_Flush();
          }
        }
        s_t2_near    = 0;
        s_t2_far_cnt = 0;
      }
    }
    else
    {
      s_t2_far_cnt = 0;
      /* 持续「近」超时：不是车，是背景变了（转罐/目标移走），重新收敛 */
      if (now - s_t2_near_since > T2_MAX_MS)
      {
        s_t2_bg   = (rc == VL53_OK) ? d : 0;
        s_t2_near = 0;
        s_t2_far_cnt = 0;
      }
    }
  }
}

/* 第 3 项 · 靠近即停（20 分）
 * 考「距离闭环」：车从 1.2~1.8m 靠近罐，罐持续发距离，车在 30~60cm 停靠区停稳，≤45s。
 * 用到的模块：VL53L1X（持续测距）+ 蓝牙（持续发距离给车）。
 * TODO: 持续读激光距离 → 蓝牙周期发送距离值。 */
void Task3_Loop(void)
{
  /* TODO */
}

/* 第 4 项 · 自主避障（30 分）
 * 考「自主避障 + 直线保持」：车直行接近，约 40cm 处绕开（净距≥15cm，不碰罐），绕回连线上，到另一侧 30cm 停稳，继续到 1m 停稳；倒置触发倒车绕回。
 * 用到的模块：VL53L1X（测距）+ 蓝牙（发距离/命令）+ MPU6050（可选，姿态辅助）。
 * TODO: 持续发距离，配合车端完成绕行/倒车流程。 */
void Task4_Loop(void)
{
  /* TODO */
}

/* 第 5 项 · 放手滚测距（20 分）
 * 考「滚动距离积分」：轻推罐松手，罐自由滚到停，角速度积分 × 半径 33mm = 滚动距离，蓝牙发给车走同距。
 * 用到的模块：MPU6050（★角速度积分）+ 蓝牙（发滚动距离）。
 * ★ 关键缺口：现有 mpu6050.c 只实现了「读加速度」(MPU_ReadAccel)，没有「读角速度」。
 *   要完成本项，需先补一个读陀螺仪三轴角速度的函数，再对滚动轴角速度做积分。
 * ★ 姿态注意：竖直放置，滚动轴是哪个轴要先实测确定。
 * TODO: 补 MPU 读角速度 → 对滚动轴角速度积分 → ×33mm 得距离 → 蓝牙发送。 */
void Task5_Loop(void)
{
  /* TODO */
}
