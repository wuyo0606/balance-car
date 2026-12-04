平衡车车上代码（UpStanding_Car）
================================

目录
----
UpStanding_Car\            完整 Keil 工程
  USER\UpStanding_Car.uvprojx
  USER\main.c
  HARDWARE\CONTROL\control.c
  HARDWARE\USART3\usart3.c   ← 蓝牙层
  HARDWARE\...
  OBJ\UpStanding_Car.hex     ← 本次编译输出

UpStanding_Car-odom.hex     最后一次烧进车里的固件

编译
----
Keil MDK: 打开 USER\UpStanding_Car.uvprojx，F7。
当前工具链：ArmClang + MicroLIB，0 Error。

烧录
----
ST-Link + xPack OpenOCD，SWD:
  target/stm32f1x.cfg
  program <hex> verify
  reset run

接线
----
蓝牙模块（JDY-31 或 BLE 透传模块）:
  模块 TX  -> PB11 (USART3 RX)
  模块 RX  <- PB10 (USART3 TX)
  GND 共地
  3.3V 供电
  9600 8N1

USART1 调试:
  PA9 TX / PA10 RX / 115200 8N1

当前固件行为
------------
- 前进/后退：Target_Speed 正负，松手慢减速
- 左右转：原版 30 步进、松手清零
- 超声波：length>40 前进加速，≤40 减速；length==0 视为无效
- 蓝牙文本协议:
    P<kp> D<kd> I<ki> T<deg>
    S1 / S0 / Z / R / E1 / E0 / ? / C
- 遥测:
    A=角度,G=角速度,P=PWM,R=运行,V=速度,S=堵转,O=累计编码器
- E1 心跳：5 秒窗口，收到 E1 才发遥测
- C：累计编码器清零
- 单字节遥控: 01 前进 / 05 后退 / 03 左转 / 07 右转 / 00 停止
- 单字节优先识别，方向键会自动恢复运行
- 堵转保护：PWM 高且编码器长时间不转，先冷却再重试，三次锁死

注意
----
- 车端 UART3 固定 9600；模块也必须 9600。
- 如果使用 BLE 模块，模块必须工作在串口透传模式，不能停在 AT 模式。
- 主机代码不在这个包里，只有车上 STM32 代码。
