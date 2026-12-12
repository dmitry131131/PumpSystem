#pragma once

#include "stm32f1xx_hal.h"
#include "FIFO.h"

// Services Monitor session expiry, frame I/O, and pending pump notifications.
void serviceUart(UART_HandleTypeDef *uart, fifo_t rxQueue, fifo_t txQueue);
