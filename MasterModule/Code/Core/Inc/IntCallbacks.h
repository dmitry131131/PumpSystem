// HAL callbacks invoked by interrupt handlers.
// IntCallbacks.c implements these callbacks. The declarations show
// which weak HAL functions the application overrides.

#ifndef INT_CALLBACKS_H
#define INT_CALLBACKS_H

#include "stm32f1xx_hal.h"

// Asks the HAL to receive the next Monitor byte by interrupt.
HAL_StatusTypeDef startMonitorUartRx(UART_HandleTypeDef *huart);
// Appends a standard pump-originated CAN frame with a valid payload length.
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *can);
// Records the latest CAN HAL error for diagnostics.
void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *can);
// Handles the board bus signal on the configured EXTI pin.
void HAL_GPIO_EXTI_Callback(uint16_t gpioPin);
// Accumulates one Monitor byte and restarts reception.
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart);
// Discards a damaged UART burst and resumes receiving.
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart);
// Provides the HAL completion hook for Monitor transmission.
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart);

#endif /* INT_CALLBACKS_H */
