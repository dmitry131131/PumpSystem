// Global application state for MasterModule.
// Interrupt callbacks and the main loop share the peripheral queues.

#ifndef STATE_H
#define STATE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

#include "Device.h"
#include "FIFO.h"
#include "UART.h"

// CAN

// Latest CAN error flags captured in the HAL error callback.
extern uint32_t canError;

// Status of the latest tracked HAL call, retained for diagnostics.
extern HAL_StatusTypeDef halError;

// CAN frames queued by the RX interrupt for the main loop.
extern fifo_t canRxQueue;

// UART

// UART frame kept alive until the interrupt-driven transmission completes.
extern UartFrame uartTxFrame;

// Complete UART frames queued by the RX interrupt for the main loop.
extern fifo_t uartRxQueue;
// UART frames waiting to be sent to Monitor by the main loop.
extern fifo_t uartTxQueue;

// Application

// Nonzero while the Monitor UART session is registered.
extern int registeredByMonitor;

// Registry of known pumps, including pumps currently marked offline.
extern struct PumpList pumps;

// Flag set by the bus signal interrupt. The current main loop polls UART directly.
extern int needUartActions;
// Reserved CAN work flag. The current main loop polls its CAN queue directly.
extern int needCanAction;

#ifdef __cplusplus
}
#endif

#endif /* STATE_H */
