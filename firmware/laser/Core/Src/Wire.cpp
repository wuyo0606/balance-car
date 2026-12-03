/* ============================================================================
 *  Wire.cpp  ——  TwoWire 的 HAL 实现（挂在 I2C2，PB10=SCL / PB11=SDA）
 *
 *  关键设计：Pololu 库的寄存器读写是这样组合的：
 *
 *      写寄存器：beginTransmission(addr) → write(reg_hi) → write(reg_lo)
 *                → write(value) → endTransmission()
 *      读寄存器：beginTransmission(addr) → write(reg_hi) → write(reg_lo)
 *                → endTransmission() → requestFrom(addr, n) → read()
 *
 *  也就是说"寄存器地址"是当成普通字节写出去的，然后单独发起一次读。
 *  STM32 的 HAL_I2C_Master_Receive 在发起读之前会自动插入重复起始条件，
 *  所以这两次调用正好等价于一次标准的 I2C 复合传输。
 * ==========================================================================*/

#include "Wire.h"
#include "main.h"

extern I2C_HandleTypeDef hi2c2;

#define WIRE_TIMEOUT_MS   50

/* ===== 2026-12-03 诊断计数 =============================================
 * 关键疑点：结果寄存器读出 0xFFFF（显示成 511.99），到底是
 *   (a) 芯片真的没测到，还是
 *   (b) I2C 读失败，read() 返回 -1，被当成 uint8_t 的 0xFF。
 * 这两个情况在屏幕上长得一模一样，但原因和解法完全不同。
 * 这里把成功/失败次数分别计数，ST-Link 一读就能分开。
 * ==================================================================== */
volatile uint32_t g_i2c_tx_ok  = 0;
volatile uint32_t g_i2c_tx_err = 0;
volatile uint32_t g_i2c_rx_ok  = 0;
volatile uint32_t g_i2c_rx_err = 0;

TwoWire Wire;

void TwoWire::beginTransmission(uint8_t addr)
{
  addr_ = addr;
  txn_  = 0;
}

size_t TwoWire::write(uint8_t b)
{
  if (txn_ < sizeof(tx_)) {
    tx_[txn_++] = b;
    return 1;
  }
  return 0;            /* 缓冲满，丢弃（调用方不会发这么长的包） */
}

uint8_t TwoWire::endTransmission(void)
{
  HAL_StatusTypeDef st;

  if (txn_ == 0) return 4;          /* 没有数据可发 */

  st = HAL_I2C_Master_Transmit(&hi2c2, (uint16_t)(addr_ << 1),
                               tx_, txn_, WIRE_TIMEOUT_MS);
  txn_ = 0;

  if (st == HAL_OK) g_i2c_tx_ok++;
  else              g_i2c_tx_err++;

  /* Arduino 约定：0=成功，2=地址 NACK，3=数据 NACK，4=其他错误。
     VL53L1X 库只用 "是否为 0" 判断成败，所以这里不必细分。 */
  return (st == HAL_OK) ? 0 : 2;
}

uint8_t TwoWire::requestFrom(uint8_t addr, uint8_t qty)
{
  HAL_StatusTypeDef st;

  if (qty > sizeof(rx_)) qty = sizeof(rx_);

  st = HAL_I2C_Master_Receive(&hi2c2, (uint16_t)(addr << 1),
                              rx_, qty, WIRE_TIMEOUT_MS);
  if (st == HAL_OK) {
    g_i2c_rx_ok++;
    rxn_ = qty;
    rxi_ = 0;
    return qty;
  }

  g_i2c_rx_err++;

  /* ★ 关键修复：HAL 出错后 huart/hi2c 的 State 可能卡在 BUSY_RX，
     之后每次调用都直接返回 HAL_BUSY，形成"永久瘫痪"。
     这里在失败时把状态机强制拉回 READY，让下一次调用还有机会成功。
     不这么做的话，一次偶发 NACK 就会让后面全部失败。 */
  if (hi2c2.State != HAL_I2C_STATE_READY) {
    hi2c2.State = HAL_I2C_STATE_READY;
    hi2c2.ErrorCode = HAL_I2C_ERROR_NONE;
  }

  rxn_ = 0;
  rxi_ = 0;
  return 0;
}

int TwoWire::read(void)
{
  if (rxi_ < rxn_) return rx_[rxi_++];
  return -1;
}

int TwoWire::available(void)
{
  return (int)(rxn_ - rxi_);
}
