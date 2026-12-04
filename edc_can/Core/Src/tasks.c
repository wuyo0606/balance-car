#include "tasks.h"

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

/* 第 1 项 · 倒置启动与稳定保持（15 分）
 * 考「姿态翻转识别」：罐倒置 ≥1s 启动，6s 内松手，车稳定 10s 不出 63cm 圆；再次倒置 ≤1s 退出。
 * 用到的模块：MPU6050（读加速度判「倒置」）+ 蓝牙（发启动/停止命令给车）。
 * ★ 姿态注意：MPU6050 驱动是按「平放」写的，实际罐里是「竖直放」，
 *   判倒置用的轴和阈值必须按竖直姿态重新标定（见 README「陀螺仪姿态」一节）。
 * TODO: 用 MPU 加速度判断罐是否倒置并保持 ≥1s → 蓝牙发「启动」；再次倒置 → 发「停止」。 */
void Task1_Loop(void)
{
  /* TODO */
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
