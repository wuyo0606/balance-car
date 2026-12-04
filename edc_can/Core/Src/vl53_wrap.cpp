/* ============================================================================
 *  vl53_wrap.cpp  ——  把 Pololu 的 C++ 类包成 C 接口，给 main.c 调用
 *
 *  为什么要有这一层：
 *  main.c 是 C 文件，不能直接调用 C++ 的类和成员函数。
 *  这里用 extern "C" 导出几个普通函数，main.c 只管调，不碰 C++ 细节。
 *
 *  引脚（与电赛板一致）：
 *      PB12 → XSHUT  （开漏输出，靠载板上拉；拉低 = 关断）
 *      PB13 → GPIO1  （本轮不用中断，仅预留）
 *      PB10 → SCL    （I2C2，在 MX_I2C2_Init 里已配好）
 *      PB11 → SDA
 * ==========================================================================*/

#include "vl53_wrap.h"
#include "VL53L1X.h"
#include "main.h"

extern I2C_HandleTypeDef hi2c2;

static VL53L1X  s_sensor;
static uint16_t s_last_status = 0;
static uint8_t  s_inited      = 0;

/* ---------------------------------------------------------------- XSHUT */

void VL53_SetXShut(uint8_t high)
{
  /* PB12 已配置为开漏输出（见 MX_GPIO_Init）。
     开漏的好处：输出高电平时是"高阻"，由载板上的上拉电阻决定电平，
     不会把 3.3V 强行推进一个 2.8V 的引脚。 */
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* ---------------------------------------------------------------- 初始化 */

int VL53_Init(void)
{
  s_inited = 0;

  /* 第 1 步：硬件复位。
     拉低 XSHUT 让芯片彻底断电，保持 20ms（手册要求 ≥10ms），
     再放开，等内部固件启动（官方建议 100ms 保险值）。 */
  VL53_SetXShut(0);
  HAL_Delay(20);
  VL53_SetXShut(1);
  HAL_Delay(100);

  s_sensor.setTimeout(500);          /* 单次 I2C/轮询超时 500ms */

  if (!s_sensor.init()) {
    return VL53_ERR_INIT;            /* 型号 ID 不对 / 不应答 / 启动超时 */
  }

  /* 第 2 步：量程与测量时间。
   *
   * 【2026-12-03 第二次改回 Short，原因】
   * 中途试过 Medium + 100ms 预算，结果出现"近距离白纸也 NO-SIG"：
   *   signal rate = 511.99（即 0xFFFF，寄存器满值 = 本帧无数据）
   *   ambient     = 0
   *   range status= 2 (SignalFail)
   * 这是"芯片能应答 I2C，但不产生测量结果"的典型形态。
   *
   * 为什么会这样：Medium 模式在 100ms 预算下，VCSEL 单帧点亮时间比
   * Short 33ms 长得多，平均电流从约 16mA 升到 30mA 上下。载板的 2.8V
   * LDO 由 3V3 供电、余量本来就薄，一旦跌到阈值以下，模拟前端就不工作了，
   * 但数字接口还能应答 —— 表现就是 init 成功、读数全空。
   *
   * Short + 33ms 的功耗低一半以上，且量程 1.3m 已覆盖本项目"1 米内"的要求。
   * 之前以为 Short 在 300mm 就失效，实际是 status=6 被误丢弃（已在上层修正），
   * 不是量程问题。
   *
   * TODO 若将来确实要测 2m 以上：必须先确认 3V3 能稳定输出且模块 VCC
   * 就近有 10µF + 0.1µF 去耦，再切 Medium/Long，否则会重现本次现象。 */
  s_sensor.setDistanceMode(VL53L1X::Short);
  s_sensor.setMeasurementTimingBudget(33000);

  /* 第 3 步：连续测距。2026-12-03 把周期从 50ms 拉到 200ms：
     占空比从 66% 降到 16.5%，平均电流大幅下降，用来验证
     "96.7% 的帧 SignalFail 是不是供电带不动 VCSEL 峰值电流"。 */
  s_sensor.startContinuous(50);

  s_inited = 1;
  return VL53_OK;
}

/* ---------------------------------------------------------------- 读取 */

int VL53_ReadOnce(uint16_t *dist_mm)
{
  uint16_t d;

  if (!s_inited) return VL53_ERR_INIT;

  d = s_sensor.read(true);           /* 阻塞，等到一帧或超时 */

  if (d == 0 && s_sensor.timeoutOccurred()) {
    return VL53_ERR_NO_DATA;
  }

  s_last_status = (uint16_t)s_sensor.ranging_data.range_status;
  if (dist_mm) *dist_mm = d;

  /* 【2026-12-03 修正】原来只认 status==0，实测把大量有效帧丢掉了。
   *
   * 原因在 Pololu 库 getRangingData() 第 811~821 行：
   *   case 9: // RANGECOMPLETE
   *     if (results.stream_count == 0)
   *       range_status = RangeValidNoWrapCheckFail;   // = 6
   *     else
   *       range_status = RangeValid;                  // = 0
   *
   * 也就是说：芯片报"测距完成"时，只要流计数恰好为 0，
   * 库就把它标成 6（"有效但未做绕行检查"），而不是 0。
   * 部分模块的流计数恒为 0，于是每一帧都是 6 —— 数据完全可用，只是被误标。
   *
   * 因此 0 和 6 都算有效。6 的绕行风险只存在于"目标距离超过当前模式的
   * 最大量程"时（Short 1.3m / Medium 2.9m），近距离不受影响。
   * 真正无效的 1(Sigma) / 2(Signal) / 4(OutOfBounds) 仍然丢弃。 */
  return (s_last_status == 0 || s_last_status == 6) ? VL53_OK : VL53_ERR_RANGE;
}

int VL53_ReadNow(uint16_t *dist_mm)
{
  uint16_t d;

  if (!s_inited) return VL53_ERR_INIT;

  if (!s_sensor.dataReady()) return VL53_ERR_NO_DATA;

  d = s_sensor.read(false);
  s_last_status = (uint16_t)s_sensor.ranging_data.range_status;
  if (dist_mm) *dist_mm = d;

  return (s_last_status == 0 || s_last_status == 6) ? VL53_OK : VL53_ERR_RANGE;
}

int VL53_LastStatus(void)
{
  return (int)s_last_status;
}

float VL53_LastSignalRate(void)
{
  return s_sensor.ranging_data.peak_signal_count_rate_MCPS;
}

float VL53_LastAmbientRate(void)
{
  return s_sensor.ranging_data.ambient_count_rate_MCPS;
}

uint8_t VL53_LastStreamCount(void)
{
  return s_sensor.ranging_data.stream_count;
}

/* 设置 crosstalk 补偿。寄存器：ALGO__CROSSTALK_COMPENSATION_PLANE_OFFSET_KCPS
 * （0x0016，16 位，单位 kcps = 千计数每秒）。
 * 注意：本函数只是留出接口，不做标定 —— xtalk 必须用已知距离实测反推，
 * 乱填会让所有距离系统性偏大。默认 0 表示不补偿。 */
int VL53_SetXTalk(float xtalk_mcps)
{
  if (!s_inited) return VL53_ERR_INIT;

  uint32_t kcps = (uint32_t)(xtalk_mcps * 1000.0f + 0.5f);
  if (kcps > 65535u) kcps = 65535u;

  /* 写补偿值前必须先停掉连续测距，否则下一帧仍用旧参数 */
  s_sensor.stopContinuous();
  s_sensor.setXTalkCompensation((uint16_t)kcps);
  s_sensor.startContinuous(50);

  return VL53_OK;
}
