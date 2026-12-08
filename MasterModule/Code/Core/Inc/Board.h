// Initializes the MasterModule board clock, GPIO, CAN, and UART.
// The board module owns the peripheral handles (hcan and huart1).
// BoardConfig.h supplies all configuration values.

#ifndef BOARD_H
#define BOARD_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

// CAN1 HAL handle shared by the main loop and CAN interrupt handlers.
extern CAN_HandleTypeDef hcan;
// USART1 HAL handle shared by the main loop and Monitor UART interrupts.
extern UART_HandleTypeDef huart1;

// Initializes HAL, clocks, GPIO, CAN, and UART once at application startup.
void initBoard(void);

// Disables interrupts and halts indefinitely after an unrecoverable error.
void haltOnBoardError(void);

#ifdef __cplusplus
}
#endif

#endif /* BOARD_H */
