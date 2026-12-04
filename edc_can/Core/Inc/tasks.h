#ifndef __TASKS_H
#define __TASKS_H

#include "main.h"
#include "tcs34725.h"   /* ColorID */

/* ============================================================
 * 题目调度骨架（选模式 + 任务分发）
 *
 * ── 选模式：双色序列，不用单色 ──
 * 罐里没有卡片时，传感器会乱读到 黑 / 白 / 红 / UNKNOWN，单色判断必然误切。
 * 所以改成「先认第一段 A，紧接着认第二段 B」的双色序列，A 只能是绿或蓝。
 *
 *   绿 → 红   陀螺仪标定
 *   绿 → 白   第 1 项  倒置启动与稳定保持
 *   绿 → 黑   第 2 项  过车计数
 *   绿 → 蓝   终止（发 S0，回落无任务）
 *   蓝 → 红   第 3 项  靠近即停
 *   蓝 → 白   第 4 项  自主避障
 *   蓝 → 黑   第 5 项  放手滚测距
 *
 * 为什么这样排（改表前务必读）：
 *   1. A 只用绿/蓝 —— 无卡时的四种噪声色一个都当不了 A，所以乱跳永远不会触发。
 *   2. 反着读不成立 —— 拔卡时传感器反向经过，读到 蓝→绿 / 红→绿 / 黑→蓝 …，
 *      第一段全不是合法 A，序列作废。唯一例外是终止卡（绿→蓝）的反向 蓝→绿，
 *      它靠 "蓝行的 B 只认红/白/黑" 加锁存态一起挡住，见 app.c 的 card_feed()。
 *   3. 黑不再单独表示"停止" —— TASK_STOP 只作为终止卡命中后的瞬时动作，
 *      发完 S0 立刻回落 TASK_NONE，不会停在 TASK_STOP。
 *
 * ── 模式锁存 ──
 * 命中一次就锁存，拔卡/掉卡都不改变模式。原因很实在：第 1 项要把罐倒过来，
 * 卡片插在罐里倒置时会自己滑出来；若"拔卡即停"，程序会死在最关键的那一秒。
 * ============================================================ */

typedef enum {
  TASK_STOP = 0,   /* 终止。不是常驻模式：命中后发 S0 并回落 TASK_NONE。
                      数值留 0 是为了不改 TASK_1..TASK_5 的编号。 */
  TASK_1,          /* 倒置启动与稳定保持 */
  TASK_2,          /* 过车计数 */
  TASK_3,          /* 靠近即停 */
  TASK_4,          /* 自主避障 */
  TASK_5,          /* 放手滚测距 */
  TASK_CAL,        /* 陀螺仪标定 */
  TASK_NONE        /* 无任务（上电初始 / 终止后） */
} TaskID;

void   Tasks_Init(void);
void   Tasks_SetMode(TaskID id);   /* 切模式；内含离开第 1 项时的停车清理 */
TaskID Tasks_GetMode(void);
void   Tasks_Loop(void);           /* 按当前模式调用对应的 TaskN_Loop() */

/* 双色序列 → 模式。
 * 返回 TASK_NONE = 不是有效组合；返回 TASK_STOP = 终止卡。 */
TaskID Task_FromCard(ColorID a, ColorID b);

/* 该颜色能不能当第一段（只有绿、蓝可以）。 */
uint8_t Card_IsFirst(ColorID c);

/* ---------------- 陀螺仪标定（独立模式） ----------------
 * 标定的产物是一根"正立方向"参考向量，存在 RAM 里（掉电丢失）。
 * 标定时罐必须是本题的初始姿态（第 1 项 = 竖直拿着、罐底朝地），
 * 之后 Task1 用它算投影：正立 ≈ +1，倒置 ≈ −1。 */
void    TaskCal_Loop(void);                            /* 标定模式主循环 */
uint8_t TaskCal_Ready(void);                           /* 1 = 已有有效参考方向 */
uint8_t TaskCal_Project(float ax, float ay, float *p); /* 1 = 成功，*p 为投影 */
void    TaskCal_Reset(void);                           /* 清空（重进标定模式时调用） */

/* 5 个任务入口 —— 队友在这里填实现（详见 tasks.c 里的 TODO） */
void Task1_Loop(void);   /* 倒置启动与稳定保持 */
void Task2_Loop(void);   /* 过车计数 */
void Task3_Loop(void);   /* 靠近即停 */
void Task4_Loop(void);   /* 自主避障 */
void Task5_Loop(void);   /* 放手滚测距 */

#endif /* __TASKS_H */
