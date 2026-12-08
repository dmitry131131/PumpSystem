/**
 ******************************************************************************
 * @file    Board.h
 * @brief   Initializes the MasterModule board clock, GPIO, CAN, and UART.
 *
 * The board module owns the peripheral handles (hcan and huart1).
 * BoardConfig.h supplies all configuration values.
 ******************************************************************************
 */

#ifndef BOARD_H
#define BOARD_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

/* Peripheral handles defined in Board.c */
extern CAN_HandleTypeDef hcan;
extern UART_HandleTypeDef huart1;

/**
 * @brief  Performs full board initialization.
 *         Initializes HAL, clocks, GPIO, CAN, and UART.
 *         main() calls this once before initializing the application.
 */
void initBoard(void);

/**
 * @brief  Halts on error by disabling interrupts and waiting indefinitely.
 */
void haltOnBoardError(void);

#ifdef __cplusplus
}
#endif

#endif /* BOARD_H */
