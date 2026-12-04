/* ============================================================================
 *  Wire.h  ——  极简 I2C 包装（Arduino TwoWire 的替身）
 *
 *  目的：让 Pololu 的 VL53L1X 库不用改一个字就能跑在 STM32 HAL 上。
 *  只实现那套库真正调用的五个方法：
 *      beginTransmission / write / endTransmission / requestFrom / read
 *
 *  与 Arduino Wire 的差异（都是有意为之）：
 *    1. 一次传输最多 8 字节（VL53L1X 最长写 5 字节，够用）。
 *       超了不报错，只是后面的字节被丢弃 —— 因为调用方从不发长包。
 *    2. 一次读取最多 16 字节（VL53L1X 单次最多读 4 字节）。
 *    3. 不做时钟拉伸（Clock Stretching）处理，传感器也不使用它。
 * ==========================================================================*/

#ifndef WIRE_H_SHIM
#define WIRE_H_SHIM

#include <stdint.h>
#include <stddef.h>

class TwoWire
{
public:
  /* Arduino 里 begin() 用来初始化总线；本工程 I2C2 已经在 MX_I2C2_Init()
     里初始化好了，所以这里是空的。保留是为了源码兼容。 */
  void begin(void) { }

  void    beginTransmission(uint8_t addr);
  size_t  write(uint8_t b);
  uint8_t endTransmission(void);
  uint8_t requestFrom(uint8_t addr, uint8_t qty);
  int     read(void);
  int     available(void);

private:
  uint8_t addr_  = 0;      /* 本次传输的目标地址（7 位） */
  uint8_t tx_[8];          /* 发送缓冲 */
  uint8_t txn_   = 0;      /* 已填入的发送字节数 */
  uint8_t rx_[16];         /* 接收缓冲 */
  uint8_t rxn_   = 0;      /* 实际收到的字节数 */
  uint8_t rxi_   = 0;      /* 下一个要读的位置 */
};

/* 全局总线对象，对应 Arduino 的 Wire */
extern TwoWire Wire;

#endif /* WIRE_H_SHIM */
