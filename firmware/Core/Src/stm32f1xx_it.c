#include "main.h"

extern UART_HandleTypeDef huart2;

void SysTick_Handler(void)   { HAL_IncTick(); }
void USART2_IRQHandler(void) { HAL_UART_IRQHandler(&huart2); }
void EXTI0_IRQHandler(void)  { HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_0); }

void NMI_Handler(void)        { }
void HardFault_Handler(void)  { while (1) { } }
void MemManage_Handler(void)  { while (1) { } }
void BusFault_Handler(void)   { while (1) { } }
void UsageFault_Handler(void) { while (1) { } }
void SVC_Handler(void)        { }
void DebugMon_Handler(void)   { }
void PendSV_Handler(void)     { }
