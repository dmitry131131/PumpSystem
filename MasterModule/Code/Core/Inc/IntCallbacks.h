/**
 ******************************************************************************
 * @file    IntCallbacks.h
 * @brief   HAL callbacks invoked by interrupt handlers.
 *
 * IntCallbacks.c implements these callbacks. The declarations show
 * which weak HAL functions the application overrides.
 ******************************************************************************
 */

#ifndef INT_CALLBACKS_H
#define INT_CALLBACKS_H

#include "stm32f1xx_hal.h"

// Ask the HAL to receive the next Monitor byte by interrupt.
HAL_StatusTypeDef startMonitorUartRx(UART_HandleTypeDef *huart);
// Append a valid pump-originated CAN frame to the receive queue.
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *can);
// Record the latest CAN HAL error for diagnostics.
void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *can);
// Handle the board bus signal on the configured EXTI pin.
void HAL_GPIO_EXTI_Callback(uint16_t gpioPin);
// Accumulate one Monitor byte and restart reception.
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart);
// Discard a damaged UART burst and resume receiving.
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart);
// Provide the HAL completion hook for Monitor transmission.
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart);

#endif /* INT_CALLBACKS_H */
