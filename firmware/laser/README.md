# VL53L1X 激光测距模块（固件验证工程）

电赛小车的激光测距。基于 STM32F103C8T6 + VL53L1X，Keil MDK 工程。

## 一、硬件接线

| VL53L1X 载板 | STM32 | 说明 |
|---|---|---|
| VIN | 3V3 | **不能接 5V**。载板的 I2C 上拉接在 VIN 上，接 5V 会打坏同总线的 OLED/MPU |
| GND | GND | |
| SDA | PB11 | I2C2 |
| SCL | PB10 | I2C2 |
| XSHUT | PB12 | **开漏输出**。载板已上拉到 2.8V，推挽会往里灌 3.3V |
| GPIO1 | PB13 | 输入，本轮只预留，用轮询不用中断 |
| VDD | 不接 | 这是载板 LDO 的 2.8V 输出脚，接了会把 2.8V 灌进 3.3V 网络 |

**I2C2 上同时挂着 OLED（0x3C）和 MPU6050（0x68），VL53L1X 是 0x29。**

## 二、关键修复：禁用 `updateDSS()`

Pololu 的 Arduino 库在 `read()` 里**每一帧**都会调 `updateDSS()`，它重写
`DSS_CONFIG__MANUAL_EFFECTIVE_SPADS_SELECT`（SPAD 数量）。

一旦某一帧算出的 `requiredSpads` 异常（信号率读到 0xFFFF 时会发生），
SPAD 数被永久写小，接收灵敏度骤降，**后续全部 SignalFail**，只有拉低 XSHUT
重新 `init()` 才能恢复。

实测数据对比：

| 配置 | 有效率（100 帧窗口内 ok 帧数） |
|---|---|
| 保留 `updateDSS()` | 12% ~ 18% |
| **注释 `updateDSS()`** | **80% ~ 98%** |

修复位置：`Core/Src/VL53L1X.cpp` 第 571 行附近，`// updateDSS();`

`init()` 里已经把 SPAD 固定为 `0x8000`（50%），固定距离场景不需要动态优化。

## 三、另外三处修复

**① `stream_count == 0` 导致有效帧被标为 status 6**

库的 `getRangingData()` 在 `stream_count == 0` 时把"测距完成"标成
`RangeValidNoWrapCheckFail(6)` 而不是 0。部分模块流计数恒为 0，所有帧都是 6。
`vl53_wrap.cpp` 里把 0 和 6 都当有效。

**② I2C 出错后 HAL 状态机卡死**

`Wire.cpp` 的 `requestFrom` 失败时把 `hi2c2.State` 强制拉回 READY，
否则一次偶发 NACK 会让后续全部返回 HAL_BUSY。

**③ OLED 刷屏占用 I2C 总线**

OLED 整屏 1024 字节 @100kHz 约 90ms，比 VL53 的 50ms 测量周期还长。
改成每 6 帧刷一次，有效率提升约 44%。

## 四、配置

```
Short 模式（量程 1.3m）
33ms 测量预算
50ms 连续测距周期
I2C 100kHz（400kHz 实测掉到 0%，上拉撑不住）
```

**不要改用 Medium/Long + 100ms 预算**：功耗翻倍后载板的 2.8V LDO 会跌落，
表现为"近距离白纸也 NO-SIG"。

## 五、编译

```
Keil MDK-ARM（Arm Compiler 6）
打开 MasterCar.uvprojx，F7 编译

注意：工程已关闭 MicroLIB（useUlib = 0），因为 MicroLIB 不支持 C++
```

实测体积：`Code 26228 / RO 1644 / RW 12 / ZI 3256`，Flash 约 27KB。

## 六、调试

OLED 每 6 秒在"结果页"和"诊断页"之间切换：

```
结果页            诊断页
D 290 mm          SIG  1.85
st 6  OK          AMB  0.08
avg 290  pp 7     SC 0  ST 6
ok 100 / 100      D 290
```

`SIG 511.99` 是 `0xFFFF / 128`，表示**本帧无信号**，不是信号很强。
固件已把它显示成 `NO-SIG`。

`AMB 0` 加 `NO-SIG` 表示完全没有光输入（镜头被挡或芯片未测量）。

## 七、已知限制

- **最小量程 40mm**，比这更近读数不可信，会报 25mm 左右的钳位值
- **3 米以上无效**，Short 模式上限 1.3m，Medium 上限 2.9m
- **`pp` 会偏大**（几百 mm），如果目标边缘落在 27° 视场里，会偶尔测到背景

## 八、变量一览（ST-Link 直接读 RAM）

```
g_dbg_frames  0x200004C8  累计帧数
g_dbg_okn     0x200004CC  窗口内有效帧数
g_dbg_avg     0x200004C4  窗口平均距离
g_dbg_pp      0x200004D0  窗口峰峰值
g_dbg_status  0x200004DC  当前帧 range status
g_dbg_sig100  0x200004DA  信号率 ×100
g_i2c_rx_err  0x200004E0  I2C 读错误数
```

读取：

```
STM32_Programmer_CLI.exe -c port=SWD freq=1000 -r32 0x200004C0 48
```

**注意：地址每次重新编译都会变，从 `Listings/MasterCar.map` 里 grep 确认。**
