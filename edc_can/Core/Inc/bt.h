#ifndef __BT_H
#define __BT_H

#include "main.h"

/* 蓝牙从机是车上的 HC-05，文本协议，每行以 \n 结尾
 * 遥测：A=<角度>,G=<角速度>,P=<PWM>,R=<运行>,V=<速度>,S=<堵转>\r\n
 * 参数：KP=.. KD=.. I=.. T=..
 * 注意：0x00/0x01/0x03/0x05/0x07 是单字节遥控，千万别当心跳发！
 *
 * 【2026-12-02 修复】接收被永久关闭的锁竞争问题见 bt.c 文件头注释。
 * 要点：
 *   - BT_SendLine 已改为直接写寄存器，不再经过 HAL，请勿再混用 HAL_UART_Transmit。
 *   - 主循环里必须周期性调用 BT_RxRecover()，用于接收自愈（3 秒无数据即重建）。 */

void    BT_Init(void);
void    BT_Task(void);
void    BT_SendLine(const char *s);          /* 自动补 \r\n */
void    BT_SendByte(uint8_t c);              /* 发单个裸字节，不补 \r\n。车端主控命令：0x15=急停 / 0x16=启动 */
void    BT_RxRecover(void);                  /* 接收自愈：内部判断超时，安全可反复调用 */

extern volatile uint32_t BT_RxLines;         /* 收到多少行 */
extern volatile uint32_t BT_LastRxTick;      /* 最后一行的时间 */
extern volatile uint8_t  BT_LineReady;       /* 有新行待解析 */
extern volatile uint32_t BT_RxRecoveries;    /* 自愈重建接收的次数，正常应长期为 0 */
extern char              BT_LastLine[64];    /* 最后一行原文 */

#endif
