#include "app.h"
#include "bt.h"
#include "oled.h"
#include "mpu6050.h"
#include <string.h>

static float   s_angle = 0.0f;
static int32_t s_pwm   = 0;
static int32_t s_run   = 0;
static int32_t s_speed = 0;
static int32_t s_stall = 0;
static uint8_t s_link  = 0;

static float   s_ax = 0.0f, s_ay = 0.0f, s_az = 0.0f;
static uint8_t s_mpu_ok = 0;

static uint32_t s_beat = 0;
static uint32_t s_refresh = 0;
static uint32_t s_mpu_tick = 0;
static uint32_t s_hb = 0;
static uint32_t s_turn_tick = 0;
static uint8_t  s_turn_zone = 9;   /* 9 = 未知 */
static char     s_cmd[4] = "--";
static char     s_prev[4][22];
static uint8_t  s_dirty = 0;
extern IWDG_HandleTypeDef hiwdg;

/* ---------- 小工具 ---------- */
static uint8_t put_int(char *b, uint8_t n, int32_t v)
{
  char t[8];
  uint8_t k = 0;
  if (v < 0) { b[n++] = '-'; v = -v; }
  do { t[k++] = (char)('0' + (v % 10)); v /= 10; } while (v && k < 7);
  while (k) b[n++] = t[--k];
  return n;
}

/* +/-d.dd 两位小数，用于加速度（单位 g） */
static uint8_t put_g(char *b, uint8_t n, float v)
{
  int32_t s = (int32_t)(v * 100.0f + (v >= 0 ? 0.5f : -0.5f));
  if (s < 0) { b[n++] = '-'; s = -s; }
  else       { b[n++] = '+'; }
  b[n++] = (char)('0' + (s / 100) % 10);
  b[n++] = '.';
  b[n++] = (char)('0' + (s / 10) % 10);
  b[n++] = (char)('0' + s % 10);
  return n;
}

static void ShowText(uint8_t page, const char *s)
{
  char buf[22];
  uint8_t i = 0, slot = (uint8_t)(page / 2);

  while (*s && i < 21) buf[i++] = *s++;
  while (i < 21) buf[i++] = ' ';
  buf[i] = 0;

  if (slot < 4 && memcmp(s_prev[slot], buf, 22) == 0) return;   /* 没变就不画 */
  if (slot < 4) { memcpy(s_prev[slot], buf, 22); s_dirty = 1; }
  OLED_DrawString(0, page, buf);
}

/* "A=12.3,G=5,P=120,..." 取字段 */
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

  s_beat = 0;
  s_refresh = 0;
  s_mpu_tick = 0;
  memset(s_prev, 0, sizeof(s_prev));
  s_dirty = 0;

  ShowText(0, "HC05 WAIT ...");
  OLED_Flush();
  HAL_Delay(100);
  BT_SendLine("E1");
}

void App_Loop(void)
{
  uint32_t now = HAL_GetTick();

  BT_Task();

  /* ---- 接收自愈（2026-12-02 新增）----
   * 为什么需要：原代码在"主循环发送"与"字节接收完成"撞车时，
   * 会让串口接收被永久关闭（根因见 bt.c 文件头注释）。
   * bt.c 已经把发送改成直接写寄存器，从根上消除了这个竞争；
   * 这里再加一层兜底：超过 3 秒没收到任何完整行，就强制重建接收。
   * 函数内部自带 3 秒节流和超时判断，随便调用，不会误伤正常通信。 */
  BT_RxRecover();

  /* ---- 遥测解析 ---- */
  if (BT_LineReady)
  {
    char v[16];
    BT_LineReady = 0;

    if (BT_LastLine[0] == 'A' && get_field(BT_LastLine, "A=", v, sizeof(v)))
    {
      s_angle = atof_simple(v);
      if (get_field(BT_LastLine, "P=", v, sizeof(v))) s_pwm   = atoi_simple(v);
      if (get_field(BT_LastLine, "R=", v, sizeof(v))) s_run   = atoi_simple(v);
      if (get_field(BT_LastLine, "V=", v, sizeof(v))) s_speed = atoi_simple(v);
      if (get_field(BT_LastLine, "S=", v, sizeof(v))) s_stall = atoi_simple(v);
    }
  }

  /* ---- 陀螺仪：20 Hz 读一次 ---- */
  if (now - s_mpu_tick >= 50)
  {
    int16_t ax, ay, az;
    s_mpu_tick = now;
    if (MPU_ReadAccel(&ax, &ay, &az) == 0)
    {
      s_ax = (float)ax / 16384.0f;
      s_ay = (float)ay / 16384.0f;
      s_az = (float)az / 16384.0f;
      s_mpu_ok = 1;
    }
    else s_mpu_ok = 0;
  }

  /* ---- 心跳：1 s 补一次 E1（原注释写 2 s，与实际代码不符，已更正）---- */
  if (now - s_beat >= 1000)
  {
    s_beat = now;
    BT_SendLine("E1");
    s_hb++;
  }

  s_link = (BT_LastRxTick && (now - BT_LastRxTick) < 4000) ? 1 : 0;

  /* ---- 转向控制：每 500 ms 下发一次，掉字节也能补上 ---- */
  if (s_link && (now - s_turn_tick >= 500))
  {
    uint8_t zone;

    s_turn_tick = now;

    if (s_ax >  0.70f)      zone = 1;   /* 前进 */
    else if (s_ax < -0.70f) zone = 2;   /* 后退 */
    else if (s_ay >  0.70f) zone = 3;   /* 左转 */
    else if (s_ay < -0.70f) zone = 4;   /* 右转 */
    else                    zone = 0;   /* 停 */

    s_turn_zone = zone;
    /* B 方案：单字节遥控码，走车原来的遥控通路（直接置 Left/Right 标志） */
    if (zone == 1)      { BT_SendByte(0x01); s_cmd[0]='0'; s_cmd[1]='1'; s_cmd[2]=0; }   /* 前进 */
    else if (zone == 2) { BT_SendByte(0x05); s_cmd[0]='0'; s_cmd[1]='5'; s_cmd[2]=0; }   /* 后退 */
    else if (zone == 3) { BT_SendByte(0x03); s_cmd[0]='0'; s_cmd[1]='3'; s_cmd[2]=0; }   /* 左转 */
    else if (zone == 4) { BT_SendByte(0x07); s_cmd[0]='0'; s_cmd[1]='7'; s_cmd[2]=0; }   /* 右转 */
    else                { BT_SendByte(0x00); s_cmd[0]='0'; s_cmd[1]='0'; s_cmd[2]=0; }   /* 停 */
  }

  /* ---- 刷屏 300 ms ---- */
  if (now - s_refresh >= 300)
  {
    /* 缓冲区原来只有 24 字节，第 4 行最坏情况（PWM 5 位 + 堵转 5 位 +
       RUN 3 位 + 心跳计数最多 7 位 + 分隔符）会写到 29 字节，越界 5 字节。
       心跳每秒 +1，跑到 1000000（约 11.6 天）时就会踩坏后面的栈变量。
       改成 40 字节留足余量，避免长时间运行后出现莫名其妙的死机。 */
    char b[40];
    uint8_t n = 0;
    const char *st;

    s_refresh = now;

    /* 运动状态：前进 / 后退 / 转弯 / 停止 */
    /* 用 MPU 的 Y 轴判断转向：正值 = 左转，负值 = 右转，接近 0 = 停止 */
    if (!s_link)                              st = "NO LINK";
    else if (s_ax >  0.70f)                   st = "FWD";
    else if (s_ax < -0.70f)                   st = "BACK";
    else if (s_ay >  0.70f)                   st = "LEFT";
    else if (s_ay < -0.70f)                   st = "RIGHT";
    else                                      st = "STOP";

    /* 第 1 行：连接 + 状态 */
    n = 0;
    if (s_link) { b[n++]='L'; b[n++]='I'; b[n++]='N'; b[n++]='K'; b[n++]=' '; b[n++]='O'; b[n++]='K'; }
    else        { b[n++]='L'; b[n++]='I'; b[n++]='N'; b[n++]='K'; b[n++]=' '; b[n++]='-'; b[n++]='-'; }
    b[n++]=' '; b[n++]=' ';
    while (*st && n < 14) b[n++] = *st++;
    b[n++]=' '; b[n++]=' ';
    b[n++] = s_cmd[0]; b[n++] = s_cmd[1];
    if (s_cmd[2]) { b[n++] = s_cmd[2]; if (s_cmd[3]) b[n++] = s_cmd[3]; }
    b[n] = 0;
    ShowText(0, b);

    /* 第 2 行：X / Y 加速度 */
    if (s_mpu_ok)
    {
      n = 0;
      b[n++]='X'; n = put_g(b, n, s_ax);
      b[n++]=' '; b[n++]='Y'; n = put_g(b, n, s_ay);
      b[n] = 0;
    }
    else
    {
      strcpy(b, "X---  Y--- (no mpu)");
    }
    ShowText(2, b);

    /* 第 3 行：Z 加速度 + 速度 */
    n = 0;
    b[n++]='Z'; n = put_g(b, n, s_az);
    b[n++]=' '; b[n++]='V'; b[n++]='=';
    n = put_int(b, n, s_speed);
    b[n] = 0;
    ShowText(4, b);

    /* 第 4 行：PWM + 堵转 + 角度（是否运行） */
    n = 0;
    b[n++]='P'; b[n++]='=';
    n = put_int(b, n, s_pwm);
    b[n++]=' '; b[n++]='S'; b[n++]='=';
    n = put_int(b, n, s_stall);
    b[n++]=' ';
    if (s_run) { b[n++]='R'; b[n++]='U'; b[n++]='N'; }
    b[n++]=' '; b[n++]='H'; b[n++]='=';
    n = put_int(b, n, (int32_t)s_hb);
    b[n] = 0;
    ShowText(6, b);

    if (s_dirty) { OLED_Flush(); s_dirty = 0; }
  }

  HAL_IWDG_Refresh(&hiwdg);      /* 喂狗 */
}

void App_OnFrame(uint8_t cmd, const uint8_t *data, uint8_t len)
{
  (void)cmd; (void)data; (void)len;
}
