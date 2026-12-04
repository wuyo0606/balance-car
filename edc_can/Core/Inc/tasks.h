#ifndef __TASKS_H
#define __TASKS_H

#include "main.h"
#include "tcs34725.h"   /* ColorID */

/* ============================================================
 * 题目空壳（选题 + 任务分发）
 *
 * 这是整个电赛程序的「总调度骨架」：
 *   - 选题靠颜色识别（彩色卡纸插卡）：读卡色 → 映射到题目 → 切任务
 *   - 每个题目一个入口函数（Task1~5_Loop），队友往里填实现即可
 *
 * 颜色 → 题目 映射（题目文档第 7 条 / 图 3）：
 *   红 = 第 1 项  倒置启动与稳定保持
 *   绿 = 第 2 项  过车计数
 *   蓝 = 第 3 项  靠近即停
 *   黄 = 第 4 项  自主避障
 *   白 = 第 5 项  放手滚测距
 *   黑 = 停止
 * ============================================================ */

typedef enum {
  TASK_STOP = 0,   /* 黑卡 = 停止 */
  TASK_1,          /* 红卡 = 倒置启动与稳定保持 */
  TASK_2,          /* 绿卡 = 过车计数 */
  TASK_3,          /* 蓝卡 = 靠近即停 */
  TASK_4,          /* 黄卡 = 自主避障 */
  TASK_5,          /* 白卡 = 放手滚测距 */
  TASK_NONE        /* 未识别 / 无卡（保持现状，不切换） */
} TaskID;

void   Tasks_Init(void);
void   Tasks_SetMode(TaskID id);
TaskID Tasks_GetMode(void);
void   Tasks_Loop(void);         /* 按当前模式调用对应的 TaskN_Loop() */

/* 颜色 → 题目 的映射（选题核心）。 */
TaskID Task_FromColor(ColorID c);

/* 5 个任务入口 —— 队友在这里填实现（详见 tasks.c 里的 TODO） */
void Task1_Loop(void);   /* 倒置启动与稳定保持 */
void Task2_Loop(void);   /* 过车计数 */
void Task3_Loop(void);   /* 靠近即停 */
void Task4_Loop(void);   /* 自主避障 */
void Task5_Loop(void);   /* 放手滚测距 */

#endif /* __TASKS_H */
