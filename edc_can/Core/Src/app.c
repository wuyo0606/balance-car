/* ============================================================================
 *  app.c  ——  电赛罐端总调度
 *
 *  职责（按顺序，全部在单线程主循环里轮询）：
 *    1. 蓝牙收发 + 自愈 + 解析平衡车遥测
 *    2. 陀螺仪读加速度（20Hz）
 *    3. 选题：颜色识别读卡色 → 灯带显示 → 映射题目 → 切任务
 *    4. 任务调度：调当前任务的 TaskN_Loop()
 *    5. 心跳 + 喂狗
 *
 *  任务实现只写在 tasks.c 的 Task1~5_Loop() 里，别改这里。
 * ==========================================================================*/

#include "app.h"
#include <string.h>

extern IWDG_HandleTypeDef hiwdg;

/* ---- 全局状态（见 app.h） ---- */
float   g_bt_angle = 0;
int32_t g_bt_pwm   = 0;
int32_t g_bt_run   = 0;
int32_t g_bt_speed = 0;
int32_t g_bt_stall = 0;
float   g_ax = 0, g_ay = 0, g_az = 0;
uint8_t g_mpu_ok = 0;

static uint32_t s_beat        = 0;
static uint32_t s_mpu_tick    = 0;
static uint32_t s_color_tick  = 0;
static ColorID  s_color       = UNKNOWN;
static uint8_t  s_color_first = 1;

/* ---- 灯带：颜色 → RGB（映射见 ws2812 接入说明） ---- */
static void ws_show(ColorID c)
{
  switch (c)
  {
    case WHITE:   ws2812_fill(255, 255, 255); break;
    case RED:     ws2812_fill(255,   0,   0); break;
    case GREEN:   ws2812_fill(  0, 255,   0); break;
    case BLUE:    ws2812_fill(  0,   0, 255); break;
    case UNKNOWN: ws2812_fill( 18,  18,  18); break;  /* 极暗白：在工作但没结果 */
    case BLACK:
    default:      ws2812_off(); break;
  }
}

/* ---- OLED：显示当前任务号（只在切换时刷一次，避免和激光争 I2C2） ---- */
static void show_task(TaskID t)
{
  const char *names[] = { "STOP", "TASK1", "TASK2", "TASK3", "TASK4", "TASK5", "NONE" };
  const char *n = (t <= TASK_NONE) ? names[t] : "?";
  OLED_Clear();
  OLED_DrawString(0, 0, "EDC-CAN");
  OLED_DrawString(0, 2, n);
  OLED_Flush();
}

/* ---- 蓝牙文本解析工具（沿用 host_bt_fix 的写法） ---- */
static int get_field(const char *line, const char *key, char *out, uint8_t max)
{
  const char *p = strstr(line, key);
  uint8_t n = 0;
  if (!p) return 0;
  p += strlen(key);
  while (*p && *p != ',' && n < (max - 1)) out[n++] = *p++;
  out[n] = 0;
  return 1;
}

static float atof_simple(const char *s)
{
  float v = 0.0f, div = 1.0f;
  int neg = 0;
  if (*s == '-') { neg = 1; s++; }
  while (*s >= '0' && *s <= '9') { v = v * 10.0f + (float)(*s - '0'); s++; }
  if (*s == '.')
  {
    s++;
    while (*s >= '0' && *s <= '9') { div *= 10.0f; v += (float)(*s - '0') / div; s++; }
  }
  return neg ? -v : v;
}

static int32_t atoi_simple(const char *s)
{
  int32_t v = 0;
  int neg = 0;
  if (*s == '-') { neg = 1; s++; }
  while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
  return neg ? -v : v;
}

void App_Init(void)
{
  OLED_Init();
  BT_Init();
  MPU_Init();
  VL53_Init();       /* 失败也继续，任务里可自行重试 */
  tcs_init();        /* 失败也继续：颜色读不到会停在 UNKNOWN/黑 */
  ws2812_init();     /* 必须在 OLED_Init 之后（见 ws2812.h） */
  Buzzer_Init();
  Tasks_Init();

  s_beat = 0;
  s_mpu_tick = 0;
  s_color_tick = 0;
  s_color = UNKNOWN;
  s_color_first = 1;

  show_task(Tasks_GetMode());
  BT_SendLine("E1");
}

void App_Loop(void)
{
  uint32_t now = HAL_GetTick();

  /* 1. 蓝牙收发 + 接收自愈 */
  BT_Task();
  BT_RxRecover();

  if (BT_LineReady)
  {
    char v[16];
    BT_LineReady = 0;
    if (BT_LastLine[0] == 'A' && get_field(BT_LastLine, "A=", v, sizeof(v)))
    {
      g_bt_angle = atof_simple(v);
      if (get_field(BT_LastLine, "P=", v, sizeof(v))) g_bt_pwm   = atoi_simple(v);
      if (get_field(BT_LastLine, "R=", v, sizeof(v))) g_bt_run   = atoi_simple(v);
      if (get_field(BT_LastLine, "V=", v, sizeof(v))) g_bt_speed = atoi_simple(v);
      if (get_field(BT_LastLine, "S=", v, sizeof(v))) g_bt_stall = atoi_simple(v);
    }
  }

  /* 2. 陀螺仪 20Hz 读加速度（单位 g） */
  if (now - s_mpu_tick >= 50)
  {
    int16_t ax, ay, az;
    s_mpu_tick = now;
    if (MPU_ReadAccel(&ax, &ay, &az) == 0)
    {
      g_ax = (float)ax / 16384.0f;
      g_ay = (float)ay / 16384.0f;
      g_az = (float)az / 16384.0f;
      g_mpu_ok = 1;
    }
    else
    {
      g_mpu_ok = 0;
    }
  }

  /* 3. 选题：颜色识别（200ms 一拍；滤波需 3 帧约 0.6s 才稳定） */
  if (now - s_color_tick >= 200)
  {
    uint16_t r, g, b, c;
    s_color_tick = now;
    if (tcs_read_rgbc(&r, &g, &b, &c) == 0)
    {
      ColorID col = color_filter_update(&r, &g, &b, &c);
      ws_show(col);
      if (s_color_first || col != s_color)
      {
        s_color_first = 0;
        s_color = col;
        Tasks_SetMode(Task_FromColor(col));
        Buzzer_Beep(60);
        show_task(Tasks_GetMode());
      }
    }
  }

  /* 4. 任务调度 */
  Tasks_Loop();

  /* 5. 心跳 1s */
  if (now - s_beat >= 1000)
  {
    s_beat = now;
    BT_SendLine("E1");
  }

  HAL_IWDG_Refresh(&hiwdg);
}

void App_OnFrame(uint8_t cmd, const uint8_t *data, uint8_t len)
{
  (void)cmd; (void)data; (void)len;
}
