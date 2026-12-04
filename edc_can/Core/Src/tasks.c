#include "tasks.h"
#include "app.h"   /* g_ax/g_ay/g_mpu_ok、BT_SendLine、Buzzer_Beep（本文件唯一新增的头文件） */

static TaskID s_mode = TASK_NONE;

void Tasks_Init(void)
{
  s_mode = TASK_NONE;
}

void Tasks_SetMode(TaskID id)
{
  s_mode = id;
}

TaskID Tasks_GetMode(void)
{
  return s_mode;
}

/* 颜色 → 题目 映射。
 *
 * ★ 注意「黄色」：TCS34725 的判色枚举只有 黑/白/红/绿/蓝 + UNKNOWN，
 *   没有 YELLOW。黄色卡纸会被判成 UNKNOWN。
 *   本框架约定：UNKNOWN = 黄色 = 第 4 项（自主避障）。
 *   若实测发现「判色失败」也误判成 UNKNOWN 导致误切第 4 项，
 *   应在 tcs34725.c 的 color_classify() 里补一个 YELLOW 分支，
 *   再回到这里把 YELLOW 单独映射，别让 UNKNOWN 承担双重含义。 */
TaskID Task_FromColor(ColorID c)
{
  switch (c)
  {
    case RED:     return TASK_1;
    case GREEN:   return TASK_2;
    case BLUE:    return TASK_3;
    case UNKNOWN: return TASK_4;   /* 黄色卡 = UNKNOWN = 第 4 项 */
    case WHITE:   return TASK_5;
    case BLACK:   return TASK_STOP;
    default:      return TASK_NONE;
  }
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
    case TASK_STOP:
    case TASK_NONE:
    default: break;
  }
}

/* ============================================================
 * 5 个任务空壳 —— 队友填实现
 * 每项的技术要点写在 TODO 里，模块接口见 README.md / 各 .h。
 * ============================================================ */

/* ============================================================
 * 第 1 项 · 倒置启动与稳定保持（15 分）
 * 罐倒置 ≥1 s → 发「启动」；6 s 内松手，车自己稳 10 s；再次倒置 → ≤1 s 内发「停止」。
 * 用到的模块：MPU6050（读加速度判姿态）+ 蓝牙（发命令给车）。
 *
 * ── 一、判「正立/倒置」用哪个轴？—— 不写死，进任务时现场标定 ──
 * mpu6050.c 是按「芯片平放」标定的：重力在 Z 轴（az≈±1，ax≈ay≈0）。
 * 罐里板子是竖直放的，板面与重力平行：重力落在 X-Y 平面内，az≈0。
 * 但「落在 X 还是 Y、正还是负」只取决于板子在罐里的装配角度，代码里看不出来；
 * 猜错就是「倒置永远判不出来」或「正立也算倒置」，现场极难查。
 * 所以这里不写死轴：进任务先采样 1 s，把「正立时的重力方向」记成板面内参考
 * 向量 (s_rx, s_ry)，之后每拍算投影
 *
 *        p = (ax*rx + ay*ry) / (rx² + ry²)
 *
 * 正立 p≈+1，倒置 p≈−1，罐被碰倒/侧躺 p≈0。不写死轴，也不用开方。
 * ★ 前提：开始标定时罐是正立的（比赛流程就是上电→60 s 内连上→再动手倒置，成立）。
 *   标定完成会短响一声，听到响声再动手。
 *
 * ── 二、阈值（p 的物理含义 = cos(罐轴与正立方向的夹角)）──
 *    p > +0.35  ≈ 偏离正立 < 70°   → 判「正立」
 *    p < −0.55  ≈ 偏离正立 > 123°  → 判「倒置」
 *    中间是过渡带，两边都不判——手把罐子翻过去的那两三百毫秒正好落在带子里，
 *    不会在过渡姿态上误触发。
 *
 * ── 三、蓝牙命令：车端认 S1=启动 / S0=停止 ──
 *    依据《蓝牙联调与主机固件说明》(2026-12-02 实测)：命令行以 \n 结尾，或静默
 *    40 ms 自动执行；遥测开关是 E1/E0。BT_SendLine 自动补 \r\n。
 *    TODO: 车端固件换版本后先复验这两条命令（发 "?" 应能回参数表）。
 * ============================================================ */

/* ---- 第 1 项的私有参数 ---- */
#define T1_HOLD_MS    1000u   /* 倒置要保持多久才算「启动」（题面 ≥1 s） */
#define T1_STOP_MS     150u   /* 再次倒置确认多久就发停止（题面 ≤1 s，留足余量） */
#define T1_UP_MS       300u   /* 回到正立确认多久才允许下一动作（防手抖） */
#define T1_CAL_N        20    /* 标定采样点数：20 Hz × 20 = 1 s */
#define T1_CAL_SPREAD  0.40f  /* 标定期间单轴峰峰值 > 0.4 g = 手在动，重来 */
#define T1_INV_P      (-0.55f)/* 投影 < 此值 = 倒置 */
#define T1_UP_P        (0.35f)/* 投影 > 此值 = 正立 */
#define T1_BEEP          1    /* 标定完成 / 发命令时短响一声，方便现场判断 */

#define T1_CMD_START   "S1"   /* 车端固件：启动 */
#define T1_CMD_STOP    "S0"   /* 车端固件：停止 */

/* ---- 第 1 项的私有状态 ---- */
enum {
  T1_S_CAL = 0,   /* 标定：记录「正立」时的重力方向 */
  T1_S_IDLE,      /* 正立待机：等「倒置保持 ≥1 s」 */
  T1_S_RUN,       /* 已发 S1：等罐回到正立（这期间再倒置不算命令） */
  T1_S_ARMED,     /* 已启动且已回正：等下一次倒置 → 发 S0 */
  T1_S_WAIT_UP    /* 已发 S0：等回正后才允许重新计 1 s */
};

static uint8_t  s_t1_state = T1_S_CAL;
static uint8_t  s_t1_cal_n;                        /* 已采样点数 */
static float    s_t1_sum_x, s_t1_sum_y;            /* 采样累加 */
static float    s_t1_min_x, s_t1_max_x;            /* 标定期 X 的峰峰值 */
static float    s_t1_min_y, s_t1_max_y;            /* 标定期 Y 的峰峰值 */
static float    s_t1_rx, s_t1_ry, s_t1_r2;         /* 标定结果：正立方向 + 模长平方 */
static uint8_t  s_t1_cal_ok;                       /* 1 = 标定有效，可以判姿态 */
static uint32_t s_t1_tick;                         /* 当前条件的计时起点 */
static uint32_t s_t1_cal_tick;                     /* 标定采样节拍 */
static uint8_t  s_t1_hold_on;                      /* 上一拍条件是否成立（算持续时间用） */

/* 板面内重力在「正立参考方向」上的投影：正立≈+1，倒置≈−1 */
static float T1_Proj(void)
{
  if (!s_t1_cal_ok || s_t1_r2 < 0.25f) return 0.0f;  /* 没标定好 = 什么都不判 */
  return (g_ax * s_t1_rx + g_ay * s_t1_ry) / s_t1_r2;
}

/* 条件已持续多少毫秒：cond 连续为真就累加，中间断一次立刻归零重来。
 * 用时间而不是计数——app.c 是 20 Hz 刷新加速度，但主循环远比 20 Hz 快，
 * 数拍子会把「保持 1 s」算成几十毫秒。 */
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

/* 清空标定累加器（把 min/max 重置到当前值，避免用到上一轮的极值） */
static void T1_CalReset(void)
{
  s_t1_cal_n = 0;
  s_t1_sum_x = 0.0f;
  s_t1_sum_y = 0.0f;
  s_t1_min_x = s_t1_max_x = g_ax;
  s_t1_min_y = s_t1_max_y = g_ay;
  s_t1_cal_ok = 0;
}

/* 发一行命令给车。
 * TODO: 若现场发现命令偶发丢失（10 Hz 遥测把 9600 波特的带宽占满，见
 *       《蓝牙联调》踩坑表「E0 不生效、T1.3 变成 T1.0」那一条），
 *       两条路：① 发命令前先发 "E0" 关遥测，代价是 OLED 上遥测停更；
 *               ② 这里连发 2 遍（S1/S0 都是幂等的，重发没有副作用）。 */
static void T1_SendCmd(const char *cmd)
{
  BT_SendLine(cmd);
}

void Task1_Loop(void)
{
  float p;

  /* 陀螺仪这一拍没读到：姿态无从判断。标定作废，等数据恢复后重新标。 */
  if (!g_mpu_ok)
  {
    T1_CalReset();
    if (s_t1_state != T1_S_CAL) T1_Enter(T1_S_CAL);
    return;
  }

  p = T1_Proj();

  switch (s_t1_state)
  {
    /* ---------- 标定：攒 20 个点（1 s），要求期间板子基本不动 ---------- */
    case T1_S_CAL:
      if (HAL_GetTick() - s_t1_cal_tick < 50u) return;   /* 跟着 20 Hz 走 */
      s_t1_cal_tick = HAL_GetTick();

      if (s_t1_cal_n == 0) T1_CalReset();                /* 第一拍初始化 min/max */
      if (g_ax < s_t1_min_x) s_t1_min_x = g_ax;
      if (g_ax > s_t1_max_x) s_t1_max_x = g_ax;
      if (g_ay < s_t1_min_y) s_t1_min_y = g_ay;
      if (g_ay > s_t1_max_y) s_t1_max_y = g_ay;
      s_t1_sum_x += g_ax;
      s_t1_sum_y += g_ay;
      s_t1_cal_n++;

      if (s_t1_cal_n >= T1_CAL_N)
      {
        float rx = s_t1_sum_x / (float)T1_CAL_N;
        float ry = s_t1_sum_y / (float)T1_CAL_N;
        float r2 = rx * rx + ry * ry;
        uint8_t still = ((s_t1_max_x - s_t1_min_x) < T1_CAL_SPREAD) &&
                        ((s_t1_max_y - s_t1_min_y) < T1_CAL_SPREAD);

        if (r2 < 0.25f)
        {
          /* 板面内重力不到 0.5 g：板子没竖起来（平放/躺着），等它竖好再标 */
          T1_CalReset();
        }
        else if (!still)
        {
          /* 标定期间手在动，数据不可信，重来 */
          T1_CalReset();
        }
        else
        {
          s_t1_rx    = rx;
          s_t1_ry    = ry;
          s_t1_r2    = r2;
          s_t1_cal_ok = 1;
#if T1_BEEP
          Buzzer_Beep(60);        /* 响一声 = 标定完成，现在可以倒罐了 */
#endif
          T1_Enter(T1_S_IDLE);
        }
      }
      return;

    /* ---------- 待机：等「倒置」持续 ≥1 s ---------- */
    case T1_S_IDLE:
      if (T1_Hold(p < T1_INV_P) >= T1_HOLD_MS)
      {
        T1_SendCmd(T1_CMD_START);
#if T1_BEEP
        Buzzer_Beep(60);
#endif
        T1_Enter(T1_S_RUN);
      }
      return;

    /* ---------- 已发启动：等罐回正，再武装停止判据 ---------- *
     * 为什么必须等回正：队员可能还举着罐（题面允许 6 s 内松手），
     * 此时罐还是倒的；若一进 RUN 就判倒置，会立刻再发一次命令。 */
    case T1_S_RUN:
      if (T1_Hold(p > T1_UP_P) >= T1_UP_MS) T1_Enter(T1_S_ARMED);
      return;

    /* ---------- 已武装：再倒置 → 停止（题面要求 ≤1 s 退出，这里 150 ms） ---------- */
    case T1_S_ARMED:
      if (T1_Hold(p < T1_INV_P) >= T1_STOP_MS)
      {
        T1_SendCmd(T1_CMD_STOP);
#if T1_BEEP
        Buzzer_Beep(60);
#endif
        T1_Enter(T1_S_WAIT_UP);
      }
      return;

    /* ---------- 已发停止：等回正 ---------- *
     * 不等就会出事：罐还倒着，1 s 后又被判成「倒置保持 1 s」，车会自己再启动。 */
    case T1_S_WAIT_UP:
      if (T1_Hold(p > T1_UP_P) >= T1_UP_MS) T1_Enter(T1_S_IDLE);
      return;

    default:
      T1_Enter(T1_S_CAL);
      return;
  }
}

/* 第 2 项 · 过车计数（15 分）
 * 考「事件计数与对账」：车在 A/B 往返，激光检测到「通过」就发一个 PASS 事件，车累计显示；对账一致。
 * 用到的模块：VL53L1X（测距判「通过」）+ 蓝牙（发 PASS 计数）。
 * TODO: 用激光测距的变化沿判断「有车通过」→ PASS 计数 +1 → 蓝牙发计数。 */
void Task2_Loop(void)
{
  /* TODO */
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
