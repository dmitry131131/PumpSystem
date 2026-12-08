// Cortex-M3 interrupt and exception handlers.
// The vector table is in startup_stm32f103xb.s. Handler names must match
// the names in the vector table.

#include "Board.h"
#include "BoardConfig.h"

// Processor exceptions

// Halts on a non-maskable interrupt.
void NMI_Handler(void) {
  while (1) {
  }
}

// Halts on a processor fault.
void HardFault_Handler(void) {
  while (1) {
  }
}

// Halts on a memory management fault.
void MemManage_Handler(void) {
  while (1) {
  }
}

// Halts on a processor bus fault.
void BusFault_Handler(void) {
  while (1) {
  }
}

// Halts on an invalid processor operation.
void UsageFault_Handler(void) {
  while (1) {
  }
}

// Provides the vector entry for unused supervisor calls.
void SVC_Handler(void) {}

// Provides the vector entry for unused debug monitor exceptions.
void DebugMon_Handler(void) {}

// Provides the vector entry for unused deferred exceptions.
void PendSV_Handler(void) {}

// Advances the HAL millisecond tick.
void SysTick_Handler(void) { HAL_IncTick(); }

// Peripheral interrupts

// Dispatches CAN1 FIFO0 reception through the shared USB low-priority vector.
void USB_LP_CAN1_RX0_IRQHandler(void) { HAL_CAN_IRQHandler(&hcan); }

// Dispatches CAN1 status changes and error interrupts to the HAL.
void CAN1_SCE_IRQHandler(void) { HAL_CAN_IRQHandler(&hcan); }

// Dispatches USART1 RX, TX, and error events to the HAL.
void USART1_IRQHandler(void) { HAL_UART_IRQHandler(&huart1); }

// Handles EXTI lines 15 through 10, including the bus signal on PB11.
void EXTI15_10_IRQHandler(void) { HAL_GPIO_EXTI_IRQHandler(BOARD_WAKEUP_PIN); }
