// Defines the global application state declared in State.h.

#include "State.h"

// CAN

// Latest CAN error flags captured in the HAL error callback.
uint32_t canError = 0;
// Status of the latest tracked HAL call, retained for diagnostics.
HAL_StatusTypeDef halError;
// CAN frames queued by the RX interrupt for the main loop.
fifo_t canRxQueue = NULL;

// UART

// UART frame kept alive until the interrupt-driven transmission completes.
UartFrame uartTxFrame = {};
// Complete UART frames queued by the RX interrupt for the main loop.
fifo_t uartRxQueue = NULL;
// UART frames waiting to be sent to Monitor by the main loop.
fifo_t uartTxQueue = NULL;

// Application

// Nonzero while the Monitor UART session is registered.
int registeredByMonitor = 0;

// Registry of known pumps, including pumps currently marked offline.
struct PumpList pumps = {};

// Flag set by the bus signal interrupt. The current main loop polls UART directly.
int needUartActions = 0;
// Reserved CAN work flag. The current main loop polls its CAN queue directly.
int needCanAction = 0;
