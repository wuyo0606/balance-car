#ifndef __VL53_WRAP_H
#define __VL53_WRAP_H

#include <stdint.h>

/* ★ 必须加 extern "C"：
   main.c 是 C 文件，它引用的符号名是不带修饰的 "VL53_Init"。
   而本头文件会被 vl53_wrap.cpp（C++）包含，如果不声明成 C 链接，
   编译器会把它修饰成 _Z9VL53_Initv，链接时就找不到。
   第一版忘了加，报的就是 L6218E: Undefined symbol VL53_Init。 */
#ifdef __cplusplus
extern "C" {
#endif

/* 返回码 */
#define VL53_OK           0
#define VL53_ERR_INIT   (-1)   /* 初始化失败：芯片不应答 / 型号 ID 不对 / 启动超时 */
#define VL53_ERR_NO_DATA (-2)  /* 当前还没有新数据（非阻塞读时） */
#define VL53_ERR_RANGE  (-3)   /* 读到了，但这帧被内部算法判为无效 */

/* 上电初始化。内部会先做一次硬件复位（XSHUT 拉低再放开），
   再配置成短距模式、33ms 测量预算、连续测距。
   返回 VL53_OK 表示芯片已就绪。 */
int VL53_Init(void);

/* 阻塞读一帧距离（毫秒）。*dist_mm 返回毫米值。
   注意：即使返回 VL53_ERR_RANGE，*dist_mm 里也有数值，但不可信。 */
int VL53_ReadOnce(uint16_t *dist_mm);

/* 非阻塞读：没有新数据立刻返回 VL53_ERR_NO_DATA，不等待。 */
int VL53_ReadNow(uint16_t *dist_mm);

/* 最近一帧的距离状态码（VL53L1X 内部算法给出）：
   0 = 有效；1 = 信噪比不足；2 = 信号太弱；4 = 超出量程；
   其余见 ST API 手册。调试时用来判断"这个读数能不能信"。 */
int VL53_LastStatus(void);

/* 2026-12-03 诊断用：最近一帧的信号强度与环境光。
   signal 单位 MCPS（兆计数每秒），白靶近距离通常 0.5~3.0；
   低于 0.25 会触发 SignalFail(2)。ambient 是被测到的环境红外强度，
   阳光/白炽灯下会明显升高。 */
float   VL53_LastSignalRate(void);
float   VL53_LastAmbientRate(void);

/* 流计数。若它恒为 0，则所有有效帧都会被库标成 status=6
   （RangeValidNoWrapCheckFail），此时数据其实是可用的。 */
uint8_t VL53_LastStreamCount(void);

/* 设置 crosstalk 补偿值（单位 MCPS）。0 表示不补偿（出厂默认）。
   盖片/透明窗口造成的串扰会把远距离读数拉低并让近距离线性度变差，
   需要实测标定后填入。返回 VL53_OK 表示写入成功。 */
int VL53_SetXTalk(float xtalk_mcps);

/* 直接控制 XSHUT（PB12）。正常用不到，调 init 即可；
   留出来是为了万一要手动硬复位时用。 */
void VL53_SetXShut(uint8_t high);

#ifdef __cplusplus
}
#endif

#endif /* __VL53_WRAP_H */
