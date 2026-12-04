/* ============================================================================
 *  bt.c  —  HC-05 主机侧串口收发（USART2，9600 8N1）
 *
 *  【2026-12-02 修复记录】接手的人请先读完这一段，再看代码。
 * ----------------------------------------------------------------------------
 *  一、现象
 *      主机板与车上的 HC-05 从机能连上，但连一会儿就"断"：
 *      OLED 第一行从 "LINK OK" 变 "LINK --"，后面几行数值全部冻结。
 *      断电重启又能连一会儿，然后再卡死。
 *
 *  二、根因（不是蓝牙断了，是 MCU 的串口接收被永久关闭）
 *      原代码这两段配合出了问题：
 *
 *      (1) 主循环每秒调 BT_SendLine() → 内部用 HAL_UART_Transmit()。
 *          HAL_UART_Transmit 第一件事是 __HAL_LOCK(huart)，
 *          直到最后一个字节发完才 __HAL_UNLOCK —— 
 *          整个发送期间（9600 波特率下 4 字节约 4.2 ms）一直持有这把锁。
 *          【见 stm32f1xx_hal_uart.c  HAL_UART_Transmit 第 15 行 / 第 64 行】
 *
 *      (2) 每收到 1 个字节进 HAL_UART_RxCpltCallback，
 *          回调里用 HAL_UART_Receive_IT() 重新装填下一个字节；
 *          而 HAL_UART_Receive_IT 开头也要 __HAL_LOCK(huart)，
 *          拿不到锁就直接 return HAL_BUSY（重新装填失败）。
 *          【见 stm32f1xx_hal_uart.c  HAL_UART_Receive_IT 第 12 行】
 *
 *      致命点在 HAL 内部的执行顺序（UART_Receive_IT 函数，第 3025~3047 行）：
 *          __HAL_UART_DISABLE_IT(huart, UART_IT_RXNE);   ← 先关掉接收中断
 *          huart->RxState = HAL_UART_STATE_READY;
 *          HAL_UART_RxCpltCallback(huart);               ← 才调用回调
 *
 *      → 只要"主循环正在发送"和"某字节接收完成"撞在一起，
 *        回调里的重新装填必然失败（返回 HAL_BUSY）。
 *      → 而接收中断在此之前已经被关掉，RxState 又被置成 READY，
 *        之后没有任何代码再把它打开。
 *      → 结论：串口从此永久收不到数据，只有复位能恢复。
 *
 *      为什么必然发生：每秒发送 1 次、每次占 4.2 ms 锁；
 *      而车端遥测 10 Hz 连续送字节，发送窗口内几乎总有字节接收完成。
 *      所以这不是"偶发"，而是"迟早且一旦发生就永久"。
 *
 *      接收停摆后 BT_LastRxTick 不再更新，app.c 中 4 秒超时判定 s_link = 0，
 *      OLED 显示 "LINK --"。看上去像蓝牙掉线，其实蓝牙链路一直是好的。
 *
 *  三、本文件的三处修复
 *      修复① BT_SendLine 改为直接写 USART2 寄存器，完全不经过 HAL，
 *            不再持有 HAL 的锁 —— 从根上消除锁竞争。
 *      修复② HAL_UART_ErrorCallback 补上清 ORE 标志 + 清 ErrorCode。
 *            原来不清，溢出（ORE）一次后错误状态残留，接收也起不来。
 *      修复③ 新增 BT_RxRecover()，主循环定期调用：超过 3 秒收不到任何字节
 *            就强制重建接收。这是兜底，保证将来若有其他原因让接收停摆，
 *            也能自愈，不必人工断电。
 *
 *  四、⚠ 接手注意事项
 *      1. 既然 BT_SendLine 已经不用 HAL，本工程就不要再混用
 *         HAL_UART_Transmit / HAL_UART_Transmit_IT 去发送 USART2，
 *         否则 gState 状态会冲突。要发就用 BT_SendLine()。
 *      2. 若以后改用 DMA 接收或空闲中断(IDLE)方案，这三处修复可以删除，
 *         但必须重新评估 HAL 锁竞争问题。
 *      3. 波特率 9600 是两端约定的（车端 USART3 也是 9600），不要单方面改。
 * ==========================================================================*/

#include "bt.h"
#include <string.h>

extern UART_HandleTypeDef huart2;

volatile uint32_t BT_RxLines     = 0;   /* 累计收到的完整行数（调试用） */
volatile uint32_t BT_LastRxTick  = 0;   /* 最近一次收到完整行的时刻(ms)，0=从未收到 */
volatile uint8_t  BT_LineReady   = 0;   /* 有一行新数据待解析 */
char              BT_LastLine[64];      /* 最近一行的内容 */

/* 自愈统计：BT_RxRecover 实际重建接收的次数。
   正常情况下应长期为 0。若它持续增长，说明还有别的因素在打断接收。 */
volatile uint32_t BT_RxRecoveries = 0;

#define RB_SIZE 256
static uint8_t rb[RB_SIZE];
static volatile uint16_t rb_head = 0, rb_tail = 0;
static uint8_t rx_byte;

/* ---------------------------------------------------------------- 环形缓冲 */

static void rb_push(uint8_t b)
{
  uint16_t n = (uint16_t)((rb_head + 1) % RB_SIZE);
  if (n != rb_tail) { rb[rb_head] = b; rb_head = n; }
}

static int rb_pop(uint8_t *b)
{
  if (rb_head == rb_tail) return 0;
  *b = rb[rb_tail];
  rb_tail = (uint16_t)((rb_tail + 1) % RB_SIZE);
  return 1;
}

/* ------------------------------------------------------------ 接收装填/恢复 */

/* 重建 USART2 的单字节接收。
 *
 * 刻意多做两件事，目的是让装填"一定成功"，绕开 HAL 的两种卡死状态：
 *   1. RxState 强制置 READY：HAL_UART_Receive_IT 只有在 READY 时才肯干活，
 *      若上一次装填失败把状态留在 BUSY_RX，就会一直返回 HAL_BUSY。
 *   2. __HAL_UNLOCK：清掉可能残留的 HAL 锁（例如别处 transmit 中途被打断）。
 *
 * ⚠ 这里故意【不清 ORE 标志】。
 *   因为 __HAL_UART_CLEAR_OREFLAG 的实现是"读 SR 再读 DR"，
 *   而读 DR 会把数据寄存器里的字节取走。
 *   本函数会在接收完成回调里被调用，此时若清标志就会丢掉下一个刚到的字节。
 *   清 ORE 只在"错误回调"和"自愈"这两个确实出错的场合做 —— 那里丢字节无所谓。
 *
 * 调用场景：上电初始化、接收完成回调里重新装填、BT_RxRecover 自愈。
 */
static void BT_RxArm(void)
{
  huart2.RxState = HAL_UART_STATE_READY;
  __HAL_UNLOCK(&huart2);
  HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
}

void BT_Init(void)
{
  rb_head = rb_tail = 0;
  BT_RxLines = 0;
  BT_LastRxTick = 0;
  BT_LineReady = 0;
  BT_LastLine[0] = 0;
  BT_RxRecoveries = 0;
  BT_RxArm();
}

/* ---------------------------------------------------------------- 中断回调 */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *h)
{
  if (h->Instance == USART2) {
    rb_push(rx_byte);      /* 先存数据（单字节，环形缓冲不会阻塞） */
    BT_RxArm();            /* 再装填下一个字节 —— 修复①后这里不会再有锁竞争 */
  }
}

/* 修复②：原来这里只重新装填，没清错误标志。
   收到溢出（ORE）/帧错误（FE）/噪声（NE）时会进这个回调；
   不清标志的话 ORE 会一直挂在那里，RXNE 不再产生中断，接收同样卡死。 */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *h)
{
  if (h->Instance == USART2) {
    __HAL_UART_CLEAR_OREFLAG(h);        /* 读 SR + 读 DR，清掉 ORE/PE/FE/NE */
    h->ErrorCode = HAL_UART_ERROR_NONE; /* 清 HAL 内部错误码，否则状态一直异常 */
    BT_RxArm();
  }
}

/* ---------------------------------------------------------------- 接收自愈 */

/* 修复③：兜底恢复。
 *
 * 判定：距最近一次"收满一行"超过 3 秒，就认为接收链路已经停摆，强制重建。
 * 从没收到过数据（BT_LastRxTick == 0）时，以上电时刻起算。
 * 每 3 秒最多执行一次，避免无意义地反复折腾。
 *
 * 为什么需要它：任何一处未预料的异常（噪声导致的 ORE、句柄状态错乱、
 * 将来新增代码误用 HAL 发送等）都可能再次让接收停摆。
 * 有这一段，板子能自己恢复，比赛时不必靠人手拔电重启。
 *
 * 注意：车端遥测是 10 Hz，3 秒已经是 30 帧的余量，
 *      不会把"正常的短暂静默"误判成故障。
 */
void BT_RxRecover(void)
{
  static uint32_t last_try = 0;
  uint32_t now  = HAL_GetTick();
  uint32_t idle;

  if (now - last_try < 3000U) return;              /* 3 秒内最多恢复一次 */

  idle = (BT_LastRxTick == 0U) ? now : (now - BT_LastRxTick);
  if (idle < 3000U) return;                        /* 还在正常收数据 */

  last_try = now;

  /* 这里可以放心清标志：此刻已确认 3 秒没收到完整行，
     丢掉数据寄存器里的残留字节没有任何影响。 */
  __HAL_UART_CLEAR_OREFLAG(&huart2);
  huart2.ErrorCode = HAL_UART_ERROR_NONE;

  BT_RxArm();
  BT_RxRecoveries++;
}

/* ---------------------------------------------------------------- 行解析 */

/* 拼行：'\r' 丢掉，'\n' 结束一行 */
void BT_Task(void)
{
  static uint8_t idx = 0;
  uint8_t b;

  while (rb_pop(&b))
  {
    if (b == '\r') continue;
    if (b == '\n')
    {
      if (idx)
      {
        BT_LastLine[idx] = 0;
        idx = 0;
        BT_RxLines++;
        BT_LastRxTick = HAL_GetTick();
        BT_LineReady = 1;
      }
      continue;
    }
    if (b >= 0x20 && b <= 0x7E && idx < (sizeof(BT_LastLine) - 1))
      BT_LastLine[idx++] = (char)b;
    else
      idx = 0;                       /* 非文本字符（单字节遥控误码）丢弃 */
  }
}

/* ---------------------------------------------------------------- 发送 */

/* 修复①：绕开 HAL 直接写寄存器。
 *
 * 原实现用 HAL_UART_Transmit()，它在整个发送期间持有 HAL 锁，
 * 导致中断里的重新装填失败（详见文件头的根因分析）。
 * 改成直接操作 USART2->SR / USART2->DR 之后，发送不再碰 HAL 的锁，
 * 中断回调任何时候都能装填成功。
 *
 * 发送仍然是阻塞的（9600 下 4 字节约 4.2 ms），但阻塞本身无害 ——
 * 有害的是"阻塞期间持锁"，这一点已经消除。
 *
 * guard 是超时保护：万一 USART2 没被初始化（TXE 永远不置位），
 * 不会在这里死等，最多约 10 ms 就放弃当前字节，
 * 避免主循环卡死导致独立看门狗复位。
 */
static void bt_putc(uint8_t c)
{
  uint32_t guard = 0;
  while (!(USART2->SR & USART_SR_TXE)) {
    if (++guard > 200000U) return;   /* 超时放弃，不让主循环卡死 */
  }
  USART2->DR = c;
}

void BT_SendLine(const char *s)
{
  if (s == 0) return;

  while (*s) bt_putc((uint8_t)*s++);
  bt_putc('\r');
  bt_putc('\n');

  /* 等最后一个字节从移位寄存器真正移出（TC 置位），
     保证函数返回时数据已经上了线。9600 下最多再多约 1.1 ms。 */
  {
    uint32_t guard = 0;
    while (!(USART2->SR & USART_SR_TC)) {
      if (++guard > 200000U) break;
    }
  }
}

/* 发单个裸字节，不补 \r\n。给车端主控命令用：
 *   0x15 = 急停（断动力+锁存），0x16 = 启动/恢复动力。
 * 车端 handle_byte 里这两个字节是立即执行的单字节命令，不参与文本凑行；
 * 若用 BT_SendLine 发 "0x15" 那串 ASCII，车端只会当文本行，不触发急停。 */
void BT_SendByte(uint8_t c)
{
  bt_putc(c);

  /* 与 BT_SendLine 一致：等字节真正移出再返回。 */
  {
    uint32_t guard = 0;
    while (!(USART2->SR & USART_SR_TC)) {
      if (++guard > 200000U) break;
    }
  }
}
