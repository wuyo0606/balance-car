# EDC-CAN · 电赛罐端统一框架

> 「罐车协同运动控制系统」的**罐端（易拉罐内）**主控程序框架。
> 所有工具（模块驱动）已集成好、编译环境已统一，**队友只需要往「题目空壳」里填实现**。
> 协作规则见仓库根目录 `AGENTS.md`；上传代码只用 `bash scripts/ship.sh`（见最后一节）。

---

## 0. 一句话

**框架 = 工具箱齐备 + 题目留空。** 你要做的只有一件事：打开 `Core/Src/tasks.c`，往 `Task1_Loop()` ~ `Task5_Loop()` 里填对应题目的逻辑。选题（插卡识别颜色 → 切任务）已经写好了，不用你管。

> 选题机制的完整说明（哪个颜色组合 = 哪个模式、状态机四条规则、蜂鸣含义、排查表）
> 见 **`docs/CARD-MODES.md`**。改颜色判定或加新组合之前先读它。

---

## 1. 模块与引脚速查表

| 模块 | 功能脚 | STM32 引脚 | 总线 / 接口 | 地址 / 参数 |
|---|---|---|---|---|
| 蓝牙 HC-05 | TX / RX / EN | PA2 / PA3 / PA1 | USART2 | 9600，8N1 |
| 颜色 TCS34725 | SCL / SDA / LED / INT | **PB6 / PB7 / PB15 / PB14** | **I2C1** | 0x29 |
| OLED 0.96 | SCL / SDA | PB10 / PB11 | I2C2 | 0x3C |
| 激光 VL53L1X | SCL / SDA / XSHUT / GPIO1 | PB10 / PB11 / PB12 / PB13 | I2C2 | 0x29 |
| 陀螺仪 MPU6050 | SCL / SDA | PB10 / PB11 | I2C2 | 0x68 |
| 灯带 WS2812 | DIN | PB9 | 单总线 | GRB 顺序 |
| 蜂鸣器 | I/O | PA8 | GPIO | 有源，**低电平响**（见 buzzer.c 的 BUZ_ACTIVE_HIGH） |

**总线拆分（关键）**：TCS34725 单独占 **I2C1**；OLED + 激光 + 陀螺仪共用 **I2C2**。
激光和颜色地址都是 0x29，但因为分在两条总线，**互不冲突**——这就是当初拆两条 I2C 的原因。

---

## 2. 每个模块怎么用（对外接口）

所有模块在 `App_Init()` 里已初始化好，你**不用再初始化**，直接调函数即可。

### 蓝牙 `bt.h`（★ 勿大改，实战验证过）
```c
BT_SendLine("xxx");      // 发一行文本给平衡车（自动补 \r\n）
BT_LastLine / BT_LineReady // 收到的一行原文 / 有新行待解析
BT_RxRecover();          // 接收自愈，主循环已帮你调
```
- 角色：**罐端是主机，车上是 HC-05 从机**，已固定配对。
- 现有协议（车发来的遥测）：`A=角度,G=角速度,P=PWM,R=运行,V=速度,S=堵转`。
- **要发新数据给车，在现有协议末尾加字段，别动已有字段。**

### 陀螺仪 `mpu6050.h`
```c
MPU_ReadAccel(&ax, &ay, &az);   // 读三轴加速度（原始值，÷16384 = g）
```
- ⚠️ **只有读加速度，没有读角速度**（见第 5 节坑 #6）。

### 激光 `vl53_wrap.h`
```c
VL53_ReadOnce(&dist_mm);   // 阻塞读一帧距离（mm），约 50ms/帧
VL53_ReadNow(&dist_mm);    // 非阻塞读（推荐在任务里用这个，别卡主循环）
VL53_LastStatus();         // 最近一帧状态码：0=有效，1=信噪不足，2=信号弱，4=超量程
VL53_LastSignalRate();     // 信号强度 MCPS（<0.25 会 SignalFail）
```
- 返回码：`0=OK`，`-1=初始化失败`，`-2=无新数据`，`-3=本帧无效`。

### 颜色 `tcs34725.h`
```c
tcs_read_rgbc(&r, &g, &b, &c);          // 读一次原始 RGBC
color_filter_update(&r, &g, &b, &c);    // 滤波后返回稳定颜色 ColorID
color_classify(r, g, b, c);             // 单帧判色
```
- `ColorID`：`BLACK / WHITE / RED / GREEN / BLUE / UNKNOWN`（**没有 YELLOW**，见坑 #3）。

### 灯带 `ws2812.h`
```c
ws2812_fill(r, g, b);   // 整条显示同一颜色（已按亮度缩放、颜色没变不重发）
ws2812_off();           // 全灭
```

### 蜂鸣器 `buzzer.h`
```c
Buzzer_On();  Buzzer_Off();  Buzzer_Beep(ms);   // ms 毫秒响一下（阻塞）
```

> **极性**：这只模块实测是 **低电平响**（`BUZ_ACTIVE_HIGH = 0`）。
> 换模块若又出现"一上电就响"，只翻 `buzzer.c` 里的 `BUZ_ACTIVE_HIGH`，
> 别去改 `Buzzer_On/Off` 的函数体。

### 全局状态 `app.h`（任务里直接读）
```c
g_bt_angle / g_bt_pwm / g_bt_run / g_bt_speed / g_bt_stall  // 车发来的遥测
g_ax / g_ay / g_az                                          // 罐自身加速度（g，20Hz）
g_mpu_ok                                                    // 陀螺仪读数是否正常
```

---

## 3. 题目空壳怎么填（`Core/Src/tasks.c`）

选题已经写好：主循环每 200ms 读一次颜色 → 灯带显示 → 映射题目 → 切任务 → 蜂鸣器响一声。
你只需在 `tasks.c` 里填 5 个函数（每个函数里都写了 TODO 和技术要点）：

| 函数 | 题目 | 分值 | 主要用到的模块 |
|---|---|---|---|
| `Task1_Loop()` | 倒置启动与稳定保持 | 15 | MPU6050 + 蓝牙 |
| `Task2_Loop()` | 过车计数 | 15 | VL53L1X + 蓝牙 |
| `Task3_Loop()` | 靠近即停 | 20 | VL53L1X + 蓝牙 |
| `Task4_Loop()` | 自主避障 | 30 | VL53L1X + 蓝牙 + MPU |
| `Task5_Loop()` | 放手滚测距 | 20 | MPU6050（角速度）+ 蓝牙 |

**双色卡 → 题目映射**（选题已改为双色卡序列，完整规则见 `docs/CARD-MODES.md`）：
```
绿→红 = 标定          绿→白 = 第1项(急停S0)   绿→黑 = 第2项(启控S1)   绿→蓝 = 终止(S0)
蓝→红 = 第3项(启控S1)  蓝→白 = 第4项(启控S1)   蓝→黑 = 第5项(启控S1)
```
> 不再用单色卡。第一段只认绿/蓝（A 段），第二段（B 段）决定具体题目。
> 选中即设车端状态：**第 1 项急停 S0**（静止待命，倒置再启动）；**第 2~5 项启控 S1**（车先跑起来）。

---

## 4. 程序主循环在干什么（`app.c`，一般不用改）

```
1. 蓝牙收发 + 自愈 + 解析遥测        （每拍）
2. 陀螺仪读加速度                    （20Hz）
3. 选题：读卡色 → 灯带 → 切任务      （200ms 一拍）
4. 任务调度：调当前任务的 TaskN_Loop()
5. 心跳 + 喂看门狗
```

---

## 5. ★ 必须知道的坑（血泪，接手前逐条看）

1. **陀螺仪姿态：代码按「平放」写，实际「竖直放」。**
   现有 MPU6050 驱动是按芯片平放（重力在 Z 轴）标定的。罐里板子是竖直放的，
   **判倒置的轴、判转向的轴和阈值，必须按竖直姿态重新标定，别照搬代码里的轴。**

2. **颜色补光 LED 引脚以代码为准 = PB15**（早期文档写过 PB0/PA1，已过时，别信）。

3. **UNKNOWN 不参与选题。**
   TCS34725 判色枚举没有 YELLOW，黄色/判不出会落到 `UNKNOWN`。双色卡机制里，第一段 A
   只认绿/蓝，第二段 B 只认红/白/黑——`UNKNOWN` 一个都当不了，所以"判色失败"只会让
   状态机停在"等 A"，绝不会误切题目。这正是不用单色卡的原因（见 `docs/CARD-MODES.md`）。

4. **蓝牙代码不要大改。** 它已经实战测试过、能和平衡车稳定建立联系，主机/从机角色也对。
   底层收发（HAL 锁竞争、自愈）已经修好，**只做协议层的加法，别动已验证的收发底层**。

5. **激光会周期性卡死，已有自愈。** `VL53_Init()` 里注释了 `updateDSS()`（这是之前有效率
   只有 12% 的根因）；连续 8 帧失败会自动重新初始化。如果你要自己调激光，别把这段改回。

6. **陀螺仪缺「读角速度」——第 5 项必须补。** 现有驱动只有 `MPU_ReadAccel`。
   第 5 项要「角速度积分 × 33mm = 滚动距离」，得先补一个读三轴角速度的函数，再积分。

7. **I2C 总线别混。** TCS 在 I2C1（PB6/PB7），OLED+激光+陀螺仪在 I2C2（PB10/PB11）。
   OLED 刷屏会和激光争 I2C2（刷一屏约 22ms），任务里要发距离时别频繁整屏刷新。

8. **WS2812 发送期间关中断（约 0.9ms/30 颗），且必须 OLED_Init 之后再 init**（已按顺序写好）。

---

## 6. 怎么编译

用 Keil MDK 打开 `edc_can/MasterCar.uvprojx`，直接 Build（Target 名 `MasterCar`）。
- 工具链：AC6（ARMCLANG 6.16），设备 STM32F103C8。
- 新增了 `.c` 文件后，如果 Keil 里看不到，右键工程 → Manage Project Items → 把文件加进 App 组。

### ⚠️ 重要：CI 的 build 检查对 Keil 工程是「假绿」

本工程是 Keil 工程（`.uvprojx`），而仓库的 `.github/scripts/build.sh` 只识别
`platformio.ini / Makefile / CMakeLists.txt / package.json` 四种构建方式，
**本工程四个都不匹配，CI 的 build job 会直接"跳过编译"并打一条 notice 就标绿**。

也就是说：**PR 上的 build 绿了 ≠ 代码真的能编过。**

结论：**"能不能编译过"只能靠你自己在 Keil 里点 Build 确认**，CI 不兜底。
提交前务必本地 Build 通过，别指望 GitHub 帮你拦编译错误。

### 6.1 没有 Keil 的机器：GCC + make（2026-12-05 加入）

工程里补了一套 GNU 构建，不需要 Keil、不需要 License，纯命令行：

```
edc_can/Makefile                      GCC 构建脚本（含 C++，VL53L1X 那几个 .cpp）
edc_can/Startup/startup_stm32f103xb_gcc.s   GNU 语法的启动文件（Keil 那份是 ARM 语法）
edc_can/STM32F103C8TX_FLASH.ld        链接脚本（64K Flash / 20K RAM）
edc_can/openocd.cfg                   ST-Link 烧录配置
```

编译（把工具链 bin 加进 PATH 即可）：

```bash
export PATH="/d/stm32/tools/toolchain/mingw64/bin:$PATH"
cd edc_can && make -j4
# → build/MasterCar.elf / .hex / .bin
```

烧录（**注意 `reset_config none`，不能沿用 cfg 里的 `srst_only`**）：

```bash
openocd -f openocd.cfg -c "reset_config none" \
        -c "init; reset halt; flash write_image erase build/MasterCar.elf" -c shutdown
```

- 板子没接 NRST 时，`srst_only` 会导致 `timeout waiting for algorithm`，写 flash 必失败；
  改成软复位后一次通过。
- 烧完读回校验（`dump_image` 后用 `md5sum` 对比 `.bin`）比看 openocd 的 "Programming
  Finished" 更可靠 —— 有些情况下它只打一句 erase 范围就退出，其实已经写好了。
- 实测占用：FLASH 22.6 KB / 64 KB，RAM 3.4 KB / 20 KB，离 MDK-Lite 的 32 KB 限制也不远。

> **不要把 Makefile 放到仓库根目录。** CI 的 `build.sh` 只认**根目录**的 Makefile，
> 放到根目录它会真的跑 `make`，而 runner 上没有 `arm-none-eabi-gcc`，CI 立刻变红。
> 放在 `edc_can/` 下，CI 仍然按"没有构建配置"跳过，和以前一样。

---

## 7. 怎么上传（GitHub 协作，两人不打架）

**只走一条路**（在仓库根目录执行）：
```bash
bash scripts/ship.sh "feat: 任务3距离闭环"
```
它会自动：开分支 → 编译 → 提交 → 推分支 → 开 PR。**不要自己 `git push` 到 main**。

**两人同时改代码怎么不打架**（三条铁律）：
1. **永远不直推 main**（有分支保护，也推不上去）。
2. **一人一个分支**，改完各自 `ship.sh` 开 PR，由队长合并。
3. **别同时改同一个文件**——尤其是 `tasks.c`。真要同时改，各自认领不同任务函数
   （比如 A 写 Task1/Task2，B 写 Task3/Task4），冲突会少很多。

完整协作规则见仓库根目录 `START-HERE.md`（给人看）和 `AGENTS.md`（给 AI 看）。
