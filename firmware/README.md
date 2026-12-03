# 主机固件 MasterCar

STM32F103C8T6 · Keil MDK · 蓝牙遥控 + OLED 状态显示 + MPU6050 加速度

## 编译

双击 `MDK-ARM\MasterCar.uvprojx`，F7 编译。

当前产物：

```
Program Size: Code=17538  RO-data=942  RW-data=12  ZI-data=2704
0 Error(s), 0 Warning(s)
```

## 直接下载固件（不用装 Keil）

推送到 `main` 后，GitHub Actions 会自动编译并挂出产物：

1. 打开仓库 → **Actions** → 最新一次「固件构建」
2. 页面底部 **Artifacts** → 下载 `MasterCar-firmware.zip`
3. 解压得到 `MasterCar.hex`，直接用 ST-Link / OpenOCD 烧

## 烧录

ST-Link 接 3.3 / GND / SWDIO(PA13) / SWCLK(PA14)，Keil 里 F8。

或者命令行（xPack OpenOCD）：

```bat
openocd -s <scripts> -f interface/stlink.cfg -f target/stm32f1x.cfg ^
  -c "adapter speed 480" -c "init" -c "reset halt" ^
  -c "flash write_image erase <hex>" -c "verify_image <hex>" ^
  -c "reset run" -c "shutdown"
```

> hex 路径不能含中文，先复制到英文目录。

## 接线

| 外设 | 引脚 | 说明 |
|---|---|---|
| OLED SCL | PB10 | I2C2，0x3C |
| OLED SDA | PB11 | I2C2 |
| MPU6050 SCL | PB10 | I2C2，0x68 |
| MPU6050 SDA | PB11 | I2C2 |
| 蓝牙 TXD | PA3 | USART2 RX |
| 蓝牙 RXD | PA2 | USART2 TX |
| 蓝牙 EN | PA1 | 输出低（数据模式） |
| MPU INT | PA0 | EXTI 上升沿 |

## 屏幕

```
LINK OK  LEFT      连接状态 + 转向（Y 轴判断）
X+0.12 Y+0.31      三轴加速度（g）
Z+1.00 V=08        Z 轴 + 车速
P=-580 S=0 H=12    PWM / 堵转 / 心跳计数
```

- **转向**：Y > +0.15 g 左转，Y < -0.15 g 右转，其余停止
- **H**：心跳计数，每秒 +1（固件卡死会被看门狗复位，H 归零）

## 稳定性措施

| 措施 | 参数 |
|---|---|
| 心跳 | 每 1 秒发一次 `E1` |
| OLED 刷新 | 300 ms，且只在内容变化时重绘 |
| 看门狗 | IWDG 4 秒 |
| MPU 超时 | 10 ms |

## 文件

| 文件 | 作用 |
|---|---|
| `Core/Src/main.c` | 时钟、GPIO、USART2、I2C2、IWDG |
| `Core/Src/app.c` | 遥测解析、MPU、状态判断、刷屏 |
| `Core/Src/bt.c` | 逐行收发（文本协议） |
| `Core/Src/oled.c` | SSD1306 + 6×8 字库 |
| `Core/Src/mpu6050.c` | 三轴加速度 |
| `Core/Src/stm32f1xx_it.c` | 中断入口 |
| `Core/Src/stm32f1xx_hal_msp.c` | 引脚复用 |
